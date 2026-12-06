// The shadow harness: shadow.h says what it does, claude/native-next.md "Rung 2 as built" why. Dev builds only.

#include "kamite/native/shadow.h"

#if !defined(KAMITE_RELEASE)

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>
#include <xmmintrin.h>

#include "minicoro.h" // its implementation is in kamite/game/guest_call.cpp
#include "kamite/game/frame_rate.h" // kRateFix: compared at k = 1 only
#include "kamite/game/step_hold.h"  // a hook's host call (the lockstep's host calls)
#include "runtime/ee_scheduler.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace kamite::native::shadow
{
    namespace
    {
        constexpr uint32_t kMaxBytes = 64u * 1024u; // a call's footprint, all ranges
        constexpr int kMaxDepth = 8;                // shadowed calls inside the original of a shadowed call

        struct Slot
        {
            NativeFunction fn;
            GuestFunction held = nullptr;
            Stats stats;
            std::string details; // the saved mismatches' differing fields, for the summary
        };

        // One shadowed call's buffers (a nested shadowed call gets the next one).
        struct Frame
        {
            R5900Context before;
            R5900Context native;
            std::vector<Footprint::Range> ranges; // the footprint: declared, or recorded by the native's first run
            std::vector<uint32_t> offsets;
            uint32_t total = 0;
            bool recorded = false, firstRun = false, strayed = false;
            const uint8_t *realRam = nullptr;
            Recording rec, rerun;
            std::vector<uint8_t> in, nativeBytes;
            uint64_t charged = 0;
            int checkpoints = 0;
        };

        Settings g_settings;
        std::vector<Slot> g_slots; // sorted by address; fixed once the game runs
        uint8_t *g_scratch = nullptr;
        Frame *g_frames = nullptr;
        int g_depth = 0;
        std::FILE *g_bin = nullptr;
        std::string g_output; // set at the first checked call
        bool g_binOpen = false;
        std::mutex g_writeMutex;
        uint64_t g_sinceWrite = 0;
        std::chrono::steady_clock::time_point g_lastWrite;

        uint8_t *allocateScratch()
        {
            // The runtime's whole backing, so a native addresses it exactly as the real RAM; pages are touched only
            // where footprints land.
#if defined(_WIN32)
            return static_cast<uint8_t *>(VirtualAlloc(nullptr, PS2_RDRAM_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
#else
            void *p = mmap(nullptr, PS2_RDRAM_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            return p == MAP_FAILED ? nullptr : static_cast<uint8_t *>(p);
#endif
        }

        Slot *find(uint32_t address)
        {
            const auto it = std::lower_bound(g_slots.begin(), g_slots.end(), address,
                                             [](const Slot &slot, uint32_t value) { return slot.fn.address < value; });
            return it != g_slots.end() && it->fn.address == address ? &*it : nullptr;
        }

        // ---- comparison ------------------------------------------------------------------------------------------
        enum : uint32_t
        {
            kCtx = 1u,
            kRam = 2u,
            kCycles = 4u,
        };

        uint32_t ulpDistance(uint32_t a, uint32_t b)
        {
            auto key = [](uint32_t x) -> int64_t {
                return (x & 0x80000000u) ? -static_cast<int64_t>(x & 0x7FFFFFFFu) : static_cast<int64_t>(x);
            };
            const int64_t d = key(a) - key(b);
            return static_cast<uint32_t>(std::min<int64_t>(d < 0 ? -d : d, 0xFFFFFFFF));
        }

        // The context's float words (where a loose function may differ by its ulps).
        bool floatWord(size_t offset)
        {
            auto in = [offset](size_t begin, size_t size) { return offset >= begin && offset < begin + size; };
            return in(offsetof(R5900Context, vu0_vf), sizeof(R5900Context::vu0_vf)) ||
                   in(offsetof(R5900Context, vu0_q), 12) || // q, p, i
                   in(offsetof(R5900Context, vu0_r), 16) || in(offsetof(R5900Context, vu0_acc), 16) ||
                   in(offsetof(R5900Context, vu0_cf), 16) || in(offsetof(R5900Context, f), sizeof(R5900Context::f)) ||
                   in(offsetof(R5900Context, f_acc), 4);
        }

        bool ignored(const NativeFunction &fn, size_t offset)
        {
            if ((fn.flags & NativeFunction::kRenderPath) && !lastingContextByte(fn, offset))
                return true;
            for (int i = 0; i < fn.dontCareCount; ++i)
                if (offset - fn.dontCare[i].offset < fn.dontCare[i].size)
                    return true;
            return false;
        }

        // Equal bytes, or (ulps > 0, float words) within ulps; worst = the largest float difference seen.
        bool sameWords(const uint8_t *a, const uint8_t *b, size_t size, uint32_t ulps, uint32_t &worst,
                       bool (*isFloat)(size_t), const NativeFunction *fn)
        {
            if (ulps == 0u && !fn)
                return std::memcmp(a, b, size) == 0;
            bool same = true;
            for (size_t at = 0; at < size; at += 4)
            {
                const size_t n = std::min<size_t>(4, size - at);
                if (std::memcmp(a + at, b + at, n) == 0)
                    continue;
                if (fn && ignored(*fn, at))
                {
                    bool lastingDiff = false; // a word only partly scratch (none in R5900Context today): its other bytes
                    for (size_t k = 1; k < n; ++k)
                        lastingDiff |= a[at + k] != b[at + k] && !ignored(*fn, at + k);
                    if (!lastingDiff)
                        continue;
                }
                if (ulps != 0u && n == 4 && (!isFloat || isFloat(at)))
                {
                    uint32_t x, y;
                    std::memcpy(&x, a + at, 4);
                    std::memcpy(&y, b + at, 4);
                    const uint32_t d = ulpDistance(x, y);
                    if (d <= ulps)
                    {
                        worst = std::max(worst, d);
                        continue;
                    }
                }
                same = false;
            }
            return same;
        }

        uint32_t compare(Slot &slot, Frame &f, const R5900Context *real, const uint8_t *rdram, uint64_t realCycles)
        {
            const NativeFunction &fn = slot.fn;
            uint32_t worst = 0, kinds = 0;
            const bool renderPath = (fn.flags & NativeFunction::kRenderPath) != 0u;
            const bool plain = fn.ulps == 0u && fn.dontCareCount == 0 && !renderPath;
            if (!sameWords(reinterpret_cast<const uint8_t *>(&f.native), reinterpret_cast<const uint8_t *>(real),
                           sizeof(R5900Context), fn.ulps, worst, &floatWord, plain ? nullptr : &fn))
                kinds |= kCtx;
            for (int i = 0, at = 0; i < static_cast<int>(f.ranges.size()); at += static_cast<int>(f.ranges[i].size), ++i)
            {
                if (!renderPath)
                {
                    if (!sameWords(f.nativeBytes.data() + at, rdram + f.offsets[i], f.ranges[i].size, fn.ulps, worst,
                                   nullptr, nullptr))
                        kinds |= kRam;
                    continue;
                }
                // kRenderPath: the dead stack below the entry sp is don't-care, byte by byte.
                for (uint32_t b = 0; b < f.ranges[i].size; ++b)
                    if (f.nativeBytes[at + b] != rdram[f.offsets[i] + b] && !deadStackByte(fn, f.before, f.offsets[i] + b))
                    {
                        kinds |= kRam;
                        break;
                    }
            }
            if (f.strayed) // a rerun touched bytes the first run hadn't: its input there is unknown
                kinds |= kRam;
            if (f.charged != realCycles)
                kinds |= kCycles;
            if (kinds == 0u)
                slot.stats.worstUlps = std::max(slot.stats.worstUlps, worst);
            return kinds;
        }

        // ---- the native's run on the scratch copy ----------------------------------------------------------------
        bool runNative(Slot &slot, Frame &f, int dueAt)
        {
            Recording *rec = nullptr;
            if (!f.recorded)
                for (int i = 0, at = 0; i < static_cast<int>(f.ranges.size()); at += static_cast<int>(f.ranges[i].size), ++i)
                    std::memcpy(g_scratch + f.offsets[i], f.in.data() + at, f.ranges[i].size);
            else if (f.firstRun)
            {
                f.rec.reset(f.realRam, slot.fn.maxBytes, slot.fn.maxRanges);
                rec = &f.rec;
            }
            else
            {
                // A rerun (an early exit): the first run's input, filled where it read; anything new reads 0 (strayed).
                for (int i = 0, at = 0; i < static_cast<int>(f.ranges.size()); at += static_cast<int>(f.ranges[i].size), ++i)
                    std::memcpy(g_scratch + f.offsets[i], f.in.data() + at, f.ranges[i].size);
                f.rerun.reset(nullptr, 0u);
                f.rerun.ranges = f.ranges;
                f.rerun.mark();
                rec = &f.rerun;
            }
            std::memcpy(static_cast<void *>(&f.native), &f.before, sizeof(R5900Context));
            ShadowEnv env{g_scratch};
            env.dueAt = dueAt;
            env.loopCycles = g_settings.loopCycles;
            env.record = rec;
            const bool ran = kamite::native::runNative(slot.fn, slot.fn.runShadow, env, &f.native);
            f.charged = env.charged;
            f.checkpoints = env.checkpoints;
            f.strayed = rec && rec->strayed;
            if (rec == &f.rec)
            {
                f.ranges = f.rec.ranges;
                f.offsets.resize(f.ranges.size());
                for (size_t i = 0; i < f.ranges.size(); ++i)
                    f.offsets[i] = f.ranges[i].address;
                f.in = f.rec.in;
                f.total = f.rec.bytes;
                f.firstRun = false;
            }
            f.nativeBytes.resize(f.total);
            for (int i = 0, at = 0; i < static_cast<int>(f.ranges.size()); at += static_cast<int>(f.ranges[i].size), ++i)
                std::memcpy(f.nativeBytes.data() + at, g_scratch + f.offsets[i], f.ranges[i].size);
            // After all of them (ranges may overlap): a later read outside sees 0s.
            if (rec)
            {
                for (const Footprint::Range &r : rec->ranges) // a rerun's strayed ranges included
                    std::memset(g_scratch + r.address, 0, r.size);
                rec->unmark();
            }
            else
                for (int i = 0; i < static_cast<int>(f.ranges.size()); ++i)
                    std::memset(g_scratch + f.offsets[i], 0, f.ranges[i].size);
            return ran;
        }

        // ---- reports ---------------------------------------------------------------------------------------------
        struct Field
        {
            const char *name;
            size_t offset, size;
        };
        std::vector<Field> contextFields()
        {
            std::vector<Field> fields;
            static const char *const gpr[32] = {"zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2",
                                                "t3",   "t4", "t5", "t6", "t7", "s0", "s1", "s2", "s3", "s4", "s5",
                                                "s6",   "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"};
            for (int i = 0; i < 32; ++i)
                fields.push_back({gpr[i], offsetof(R5900Context, r) + 16u * i, 16});
            static const char *const vf[32] = {"vf0",  "vf1",  "vf2",  "vf3",  "vf4",  "vf5",  "vf6",  "vf7",
                                               "vf8",  "vf9",  "vf10", "vf11", "vf12", "vf13", "vf14", "vf15",
                                               "vf16", "vf17", "vf18", "vf19", "vf20", "vf21", "vf22", "vf23",
                                               "vf24", "vf25", "vf26", "vf27", "vf28", "vf29", "vf30", "vf31"};
            for (int i = 0; i < 32; ++i)
                fields.push_back({vf[i], offsetof(R5900Context, vu0_vf) + 16u * i, 16});
            static const char *const fr[32] = {"f0",  "f1",  "f2",  "f3",  "f4",  "f5",  "f6",  "f7",
                                               "f8",  "f9",  "f10", "f11", "f12", "f13", "f14", "f15",
                                               "f16", "f17", "f18", "f19", "f20", "f21", "f22", "f23",
                                               "f24", "f25", "f26", "f27", "f28", "f29", "f30", "f31"};
            for (int i = 0; i < 32; ++i)
                fields.push_back({fr[i], offsetof(R5900Context, f) + 4u * i, 4});
#define KM_FIELD(member) fields.push_back({#member, offsetof(R5900Context, member), sizeof(R5900Context::member)})
            KM_FIELD(pc);
            KM_FIELD(hi);
            KM_FIELD(lo);
            KM_FIELD(hi1);
            KM_FIELD(lo1);
            KM_FIELD(sa);
            KM_FIELD(vi);
            KM_FIELD(vu0_q);
            KM_FIELD(vu0_p);
            KM_FIELD(vu0_i);
            KM_FIELD(vu0_r);
            KM_FIELD(vu0_acc);
            KM_FIELD(vu0_status);
            KM_FIELD(vu0_mac_flags);
            KM_FIELD(vu0_clip_flags);
            KM_FIELD(f_acc);
            KM_FIELD(fcr31);
#undef KM_FIELD
            return fields;
        }

        void appendHex(std::string &out, const uint8_t *bytes, size_t size)
        {
            char text[12];
            for (size_t at = 0; at < size; at += 4)
            {
                uint32_t word = 0;
                std::memcpy(&word, bytes + at, std::min<size_t>(4, size - at));
                std::snprintf(text, sizeof(text), " %08X", word);
                out += text;
            }
        }

        std::string describe(const Slot &slot, const Frame &f, const R5900Context *real, const uint8_t *rdram,
                             uint64_t realCycles, uint32_t kinds)
        {
            static const std::vector<Field> fields = contextFields();
            std::string out;
            char line[160];
            std::snprintf(line, sizeof(line), "  call %llu:%s%s%s\n", static_cast<unsigned long long>(slot.stats.calls),
                          (kinds & kCtx) ? " context" : "", (kinds & kRam) ? " ram" : "", (kinds & kCycles) ? " cycles" : "");
            out += line;
            const auto *n = reinterpret_cast<const uint8_t *>(&f.native);
            const auto *r = reinterpret_cast<const uint8_t *>(real);
            std::vector<bool> named(sizeof(R5900Context), false);
            const bool renderPath = (slot.fn.flags & NativeFunction::kRenderPath) != 0u;
            auto lastingDiff = [&](size_t offset, size_t size) {
                for (size_t k = offset; k < offset + size; ++k)
                    if (n[k] != r[k] && (!renderPath || lastingContextByte(slot.fn, k)))
                        return true;
                return false;
            };
            for (const Field &field : fields)
            {
                std::fill(named.begin() + field.offset, named.begin() + field.offset + field.size, true);
                if (!lastingDiff(field.offset, field.size))
                    continue;
                out += "    ";
                out += field.name;
                out += " native";
                appendHex(out, n + field.offset, field.size);
                out += " / real";
                appendHex(out, r + field.offset, field.size);
                out += '\n';
            }
            for (size_t at = 0; at < sizeof(R5900Context); ++at)
                if (!named[at] && lastingDiff(at, 1))
                {
                    std::snprintf(line, sizeof(line), "    context +0x%zX native %02X / real %02X\n", at, n[at], r[at]);
                    out += line;
                }
            for (int i = 0, at = 0; i < static_cast<int>(f.ranges.size()); at += static_cast<int>(f.ranges[i].size), ++i)
                for (uint32_t w = 0; w < f.ranges[i].size; w += 16)
                {
                    const uint32_t size = std::min<uint32_t>(16, f.ranges[i].size - w);
                    if (std::memcmp(f.nativeBytes.data() + at + w, rdram + f.offsets[i] + w, size) == 0)
                        continue;
                    std::snprintf(line, sizeof(line), "    ram %08X native", f.ranges[i].address + w);
                    out += line;
                    appendHex(out, f.nativeBytes.data() + at + w, size);
                    out += " / real";
                    appendHex(out, rdram + f.offsets[i] + w, size);
                    out += '\n';
                }
            if (kinds & kCycles)
            {
                std::snprintf(line, sizeof(line), "    cycles native %llu / real %llu\n",
                              static_cast<unsigned long long>(f.charged), static_cast<unsigned long long>(realCycles));
                out += line;
            }
            return out;
        }

        void put(std::FILE *file, const void *data, size_t size) { std::fwrite(data, 1, size, file); }

        // One record (tools/native/shadow_test rerun reads them): "GHRSHDW1", the sizes, the function, the call, then
        // the input (context + footprint bytes) and both results.
        void save(const Slot &slot, const Frame &f, const R5900Context *real, const uint8_t *rdram, uint64_t realCycles,
                  uint32_t kinds)
        {
            if (!g_binOpen)
            {
                g_binOpen = true;
                g_bin = std::fopen((g_output + ".native.bin").c_str(), "wb");
            }
            if (!g_bin)
                return;
            const uint32_t ctxSize = sizeof(R5900Context), count = static_cast<uint32_t>(static_cast<int>(f.ranges.size()));
            char name[32] = {};
            std::snprintf(name, sizeof(name), "%s", slot.fn.name);
            put(g_bin, "GHRSHDW1", 8);
            put(g_bin, &ctxSize, 4);
            put(g_bin, &slot.fn.address, 4);
            put(g_bin, name, sizeof(name));
            put(g_bin, &slot.stats.calls, 8);
            put(g_bin, &kinds, 4);
            put(g_bin, &f.charged, 8);
            put(g_bin, &realCycles, 8);
            put(g_bin, &count, 4);
            for (int i = 0; i < static_cast<int>(f.ranges.size()); ++i)
            {
                put(g_bin, &f.ranges[i].address, 4);
                put(g_bin, &f.ranges[i].size, 4);
            }
            put(g_bin, &f.before, ctxSize);
            put(g_bin, &f.native, ctxSize);
            put(g_bin, real, ctxSize);
            put(g_bin, f.in.data(), f.total);
            put(g_bin, f.nativeBytes.data(), f.total);
            for (int i = 0; i < static_cast<int>(f.ranges.size()); ++i)
                put(g_bin, rdram + f.offsets[i], f.ranges[i].size);
            std::fflush(g_bin);
        }

        void maybeWriteSummary()
        {
            if (++g_sinceWrite < 4096u)
                return;
            g_sinceWrite = 0;
            const auto now = std::chrono::steady_clock::now();
            if (now - g_lastWrite >= std::chrono::seconds(3))
                writeSummary();
        }

        // ---- the lockstep check (NativeFunction::kGuestCalls: natives that call guest code; native-60-map.md "Batch 2
        // design") ----------------------------------------------------------------------------------------------------
        // The native runs on a fiber, on the scratch (a recorded footprint: first touches filled from the real RAM),
        // up to its first guest call, where it parks. The original then runs for real with the slot of the callee the
        // native asked for swapped for interceptorEntry; when the original calls it from its own body (ra inside it),
        // the segments are compared (the call's argument registers and sp, the bytes the native touched outside the
        // callee's stack, the cycles since the last call), the callee runs once, for real, its effects are copied
        // into the scratch and its results (v0 / v1 / f0 / f1) into the native's context, and the native runs on to
        // its next call. At the original's end the whole call is compared as a plain check is. A call the original or
        // a callee stopped part-way (a yield, a wait) is counted as interrupted, not compared.
        struct Lockstep
        {
            Slot *slot = nullptr;
            Frame *frame = nullptr;
            uint8_t *rdram = nullptr;
            PS2Runtime *runtime = nullptr;
            mco_coro *co = nullptr;
            ShadowEnv env{nullptr};
            bool ran = false, done = false, interrupted = false;
            bool pending = false; // the native waits at a guest call
            bool host = false;    // ... a host call (ShadowEnv::hostCall: the original makes it from a hook, not a jal)
            uint32_t target = 0;
            int ints = 0, floats = 0;
            uint64_t segCycles = 0, segCharged = 0; // the real cycles / the native's charge at the segment's start
            uint32_t installed = 0;                 // the slot swapped for interceptorEntry (0 = none)
            PS2Runtime::RecompiledFunction saved = nullptr;
            uint32_t kinds = 0;
            int calls = 0;
            std::string notes; // the first differing segment, for the summary
            unsigned int mxcsr = 0; // the resumer's float mode, set on the fiber at each start / resume
        };
        Lockstep *g_lock = nullptr;

        uint64_t realCycles() { return g_settings.cycles ? g_settings.cycles() : 0u; }

        void lockstepMain(mco_coro *co)
        {
            Lockstep &ls = *static_cast<Lockstep *>(mco_get_user_data(co));
            _mm_setcsr(ls.mxcsr); // the game thread's float mode (a Windows fiber starts with the default one)
            ls.ran = kamite::native::runNative(ls.slot->fn, ls.slot->fn.runShadow, ls.env, &ls.frame->native);
            ls.done = true;
        }

        void lockstepCall(ShadowEnv &env, R5900Context *, uint32_t target, bool, int ints, int floats)
        {
            Lockstep &ls = *static_cast<Lockstep *>(env.user);
            ls.pending = true;
            ls.host = env.host;
            ls.target = target;
            ls.ints = ints;
            ls.floats = floats;
            mco_yield(ls.co);
            _mm_setcsr(ls.mxcsr); // resumed: the resumer's float mode (Windows fibers switch it)
        }

        void interceptorEntry(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);

        void install(Lockstep &ls)
        {
            if (!ls.runtime->hasFunction(ls.target))
            {
                ls.installed = 0;
                return;
            }
            ls.saved = ls.runtime->lookupFunction(ls.target);
            ls.installed = ls.target;
            ls.runtime->registerFunction(ls.target, &interceptorEntry);
        }
        void uninstall(Lockstep &ls)
        {
            if (ls.installed != 0u)
                ls.runtime->registerFunction(ls.installed, ls.saved);
            ls.installed = 0;
        }

        // The native runs on to its next guest call (or its end).
        void resumeNative(Lockstep &ls)
        {
            ls.pending = false;
            ls.mxcsr = _mm_getcsr();
            mco_resume(ls.co);
        }

        // At a call: the argument registers and sp, the native's bytes outside the callee's stack, the cycles.
        void compareSegment(Lockstep &ls, const R5900Context *real)
        {
            const R5900Context &n = ls.frame->native;
            uint32_t kinds = 0;
            char line[200];
            std::string notes;
            auto reg32 = [](const R5900Context &c, int r) {
                uint32_t v;
                std::memcpy(&v, &c.r[r], 4);
                return v;
            };
            static const int kInts[8] = {4, 5, 6, 7, 8, 9, 10, 11};
            for (int i = 0; i < ls.ints && i < 8; ++i)
                if (reg32(n, kInts[i]) != reg32(*real, kInts[i]))
                {
                    kinds |= kCtx;
                    std::snprintf(line, sizeof(line), "    arg r%d native %08X / real %08X\n", kInts[i], reg32(n, kInts[i]),
                                  reg32(*real, kInts[i]));
                    notes += line;
                }
            for (int i = 0; i < ls.floats && i < 8; ++i)
                if (std::memcmp(&n.f[12 + i], &real->f[12 + i], 4) != 0)
                {
                    kinds |= kCtx;
                    notes += "    arg f" + std::to_string(12 + i) + " differs\n";
                }
            const uint32_t sp = reg32(*real, 29);
            if (reg32(n, 29) != sp)
            {
                kinds |= kCtx;
                std::snprintf(line, sizeof(line), "    sp native %08X / real %08X\n", reg32(n, 29), sp);
                notes += line;
            }
            // The callee's stack: the dead-stack window right below its sp (deadStackByte's rule). Until Dec 6 every byte
            // below sp was skipped: wherever the stack sits above the objects (the sandbox's setups; in the game, not yet
            // checked) every object write a native made before a guest call went uncompared, and the callee's effects
            // are copied over the native's bytes after it, so the end compare never saw them either (batch A's planted
            // bugs: 6 of 13 missed).
            const uint32_t spRam = sp & PS2_RAM_MASK;
            const uint32_t window = ls.slot->fn.deadStack ? ls.slot->fn.deadStack : NativeFunction::kDefaultDeadStack;
            auto calleeStack = [&](uint32_t at) { return spRam >= window ? at - (spRam - window) < window : at < spRam; };
            for (const Footprint::Range &r : ls.frame->rec.ranges)
                for (uint32_t b = 0; b < r.size; ++b)
                {
                    const uint32_t at = r.address + b;
                    if (g_scratch[at] == ls.rdram[at] || calleeStack(at))
                        continue;
                    kinds |= kRam;
                    std::snprintf(line, sizeof(line), "    ram +%08X native %02X / real %02X\n", at, g_scratch[at],
                                  ls.rdram[at]);
                    notes += line;
                    break;
                }
            const uint64_t nativeSeg = ls.env.charged - ls.segCharged, realSeg = realCycles() - ls.segCycles;
            if (nativeSeg != realSeg)
            {
                kinds |= kCycles;
                std::snprintf(line, sizeof(line), "    cycles native %llu / real %llu\n",
                              static_cast<unsigned long long>(nativeSeg), static_cast<unsigned long long>(realSeg));
                notes += line;
            }
            if (kinds != 0u && ls.kinds == 0u)
            {
                std::snprintf(line, sizeof(line), "  call %llu: at guest call %d (0x%08X):\n",
                              static_cast<unsigned long long>(ls.slot->stats.calls), ls.calls, ls.target);
                ls.notes = line + notes;
            }
            ls.kinds |= kinds;
        }

        void interceptorEntry(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            Lockstep *ls = g_lock;
            const uint32_t target = ctx->pc;
            uint32_t ra;
            std::memcpy(&ra, &ctx->r[31], 4);
            if (!ls || ls->installed != target)
            {
                std::fprintf(stderr, "[native-shadow] lockstep interceptor entered at 0x%08X with nothing swapped there\n",
                             target);
                runtime->requestStop();
                return;
            }
            // The original's own call: a jal from its body (ra inside it), or, for a native's host call, the original's hook
            // making it (step_hold.h inHookCall) on the original's frame (sp = the native's: a hook in a callee has its own).
            // Mode 1's dispatcher reaches its hold with no jal made (ra still its caller's), so ra can't tell those apart.
            uint32_t sp, nativeSp;
            std::memcpy(&sp, &ctx->r[29], 4);
            std::memcpy(&nativeSp, &ls->frame->native.r[29], 4);
            const bool fromBody = ls->host ? kamite::game::rate::hold::inHookCall() && sp == nativeSp
                                           : ra - ls->slot->fn.address < ls->slot->fn.size;
            const bool ours = ls->pending && target == ls->target && fromBody;
            const PS2Runtime::RecompiledFunction callee = ls->saved;
            if (!ours) // a nested call of the same function, from a callee: as it is
            {
                callee(rdram, ctx, runtime);
                return;
            }
            ++ls->calls;
            compareSegment(*ls, ctx);
            uninstall(*ls);
            try
            {
                callee(rdram, ctx, runtime); // once, for real
            }
            catch (...)
            {
                ls->interrupted = true;
                throw;
            }
            if (ctx->pc != ra || runtime->eeScheduler().unwinding() || runtime->eeScheduler().transferPending())
            {
                ls->interrupted = true; // the callee stopped part-way: the original unwinds now
                return;
            }
            // The callee's effects into the scratch (the native's touches so far matched the real RAM), its results
            // into the native's context.
            for (const Footprint::Range &r : ls->frame->rec.ranges)
                std::memcpy(g_scratch + r.address, rdram + r.address, r.size);
            R5900Context &n = ls->frame->native;
            std::memcpy(&n.r[2], &ctx->r[2], sizeof(n.r[2]));
            std::memcpy(&n.r[3], &ctx->r[3], sizeof(n.r[3]));
            n.f[0] = ctx->f[0];
            n.f[1] = ctx->f[1];
            ls->segCycles = realCycles();
            ls->segCharged = ls->env.charged;
            resumeNative(*ls);
            if (ls->pending)
                install(*ls);
        }

        void lockstep(Slot &slot, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            Stats &stats = slot.stats;
            if (g_lock || g_depth >= kMaxDepth) // one lockstep at a time
            {
                ++stats.skipped;
                slot.held(rdram, ctx, runtime);
                return;
            }
            Frame &f = g_frames[g_depth];
            std::memcpy(static_cast<void *>(&f.before), ctx, sizeof(R5900Context));
            std::memcpy(static_cast<void *>(&f.native), ctx, sizeof(R5900Context));
            f.rec.reset(rdram, slot.fn.maxBytes, slot.fn.maxRanges);
            f.strayed = false;

            Lockstep ls;
            ls.slot = &slot;
            ls.frame = &f;
            ls.rdram = rdram;
            ls.runtime = runtime;
            ls.env.ram = g_scratch;
            ls.env.loopCycles = g_settings.loopCycles;
            ls.env.record = &f.rec;
            ls.env.guestCall = &lockstepCall;
            ls.env.user = &ls;
            mco_desc desc = mco_desc_init(&lockstepMain, 0u);
            desc.user_data = &ls;
            if (mco_create(&ls.co, &desc) != MCO_SUCCESS)
            {
                ++stats.skipped;
                slot.held(rdram, ctx, runtime);
                return;
            }
            auto clearScratch = [&] {
                for (const Footprint::Range &r : f.rec.ranges)
                    std::memset(g_scratch + r.address, 0, r.size);
                f.rec.unmark();
            };
            auto finish = [&] {
                uninstall(ls);
                g_lock = nullptr;
                mco_destroy(ls.co);
                clearScratch();
            };

            ls.segCycles = realCycles();
            ls.segCharged = 0;
            ls.mxcsr = _mm_getcsr();
            mco_resume(ls.co); // to the native's first guest call, or its end
            if (ls.done && !ls.ran)
            {
                finish();
                ++stats.declined;
                slot.held(rdram, ctx, runtime);
                return;
            }
            g_lock = &ls;
            if (ls.pending)
                install(ls);
            ++g_depth;
            try
            {
                slot.held(rdram, ctx, runtime); // the real call, its callees intercepted
            }
            catch (...)
            {
                --g_depth;
                finish();
                ++stats.interrupted;
                throw;
            }
            --g_depth;
            uninstall(ls);
            g_lock = nullptr;

            uint32_t ra;
            std::memcpy(&ra, &f.before.r[31], 4);
            if (ls.interrupted || ctx->pc != ra)
            {
                mco_destroy(ls.co);
                clearScratch();
                ++stats.interrupted;
                maybeWriteSummary();
                return;
            }
            ++stats.checked;
            if (f.rec.overflow)
            {
                mco_destroy(ls.co);
                clearScratch();
                --stats.checked;
                ++stats.skipped;
                return;
            }
            uint32_t kinds = ls.kinds;
            if (!ls.done) // the native still waits at a call the original never made
            {
                kinds |= kCtx;
                if (ls.notes.empty())
                    ls.notes = "  call " + std::to_string(stats.calls) + ": the native's guest call " +
                               std::to_string(ls.calls + 1) + " was never made by the original\n";
            }
            // The whole call, as a plain check compares it (the last segment's cycles in the total).
            f.ranges = f.rec.ranges;
            f.offsets.resize(f.ranges.size());
            for (size_t i = 0; i < f.ranges.size(); ++i)
                f.offsets[i] = f.ranges[i].address;
            f.in = f.rec.in;
            f.total = f.rec.bytes;
            f.nativeBytes.resize(f.total);
            for (int i = 0, at = 0; i < static_cast<int>(f.ranges.size()); at += static_cast<int>(f.ranges[i].size), ++i)
                std::memcpy(f.nativeBytes.data() + at, g_scratch + f.offsets[i], f.ranges[i].size);
            f.charged = ls.env.charged;
            f.checkpoints = ls.env.checkpoints;
            const uint64_t lastNative = ls.env.charged - ls.segCharged, lastReal = realCycles() - ls.segCycles;
            const uint64_t realTotal = f.charged - lastNative + lastReal; // the earlier segments matched or are noted
            kinds |= compare(slot, f, ctx, rdram, realTotal);
            mco_destroy(ls.co);
            clearScratch();
            if (kinds == 0u)
                ++stats.matched;
            else
            {
                ++stats.mismatches;
                stats.mismatchCtx += (kinds & kCtx) ? 1u : 0u;
                stats.mismatchRam += (kinds & kRam) ? 1u : 0u;
                stats.mismatchCycles += (kinds & kCycles) ? 1u : 0u;
                if (stats.saved < g_settings.savedPerFunction)
                {
                    ++stats.saved;
                    save(slot, f, ctx, rdram, realTotal, kinds);
                    slot.details += ls.notes;
                    slot.details += describe(slot, f, ctx, rdram, realTotal, kinds);
                    writeSummary();
                }
            }
            maybeWriteSummary();
        }

        void check(Slot &slot, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            Stats &stats = slot.stats;
            ++stats.calls;
            if (g_output.empty())
            {
                g_output = g_settings.output ? g_settings.output() : std::string("native_shadow");
                std::error_code ec;
                std::filesystem::create_directories(std::filesystem::path(g_output).parent_path(), ec);
                std::filesystem::remove(g_output + ".native.bin", ec); // a previous run's
            }
            if ((slot.fn.flags & NativeFunction::kRateFix) && kamite::game::rate::k() != 1u) // fixed at 60: proved at 30
            {
                ++stats.skipped;
                slot.held(rdram, ctx, runtime);
                return;
            }
            if (slot.fn.flags & NativeFunction::kGuestCalls)
            {
                lockstep(slot, rdram, ctx, runtime);
                return;
            }
            if (g_depth >= kMaxDepth || (slot.fn.every > 1u && stats.calls % slot.fn.every != 0u))
            {
                if (g_depth >= kMaxDepth)
                    ++stats.skipped;
                slot.held(rdram, ctx, runtime);
                return;
            }
            Frame &f = g_frames[g_depth];
            std::memcpy(static_cast<void *>(&f.before), ctx, sizeof(R5900Context));
            f.recorded = slot.fn.footprint == nullptr;
            f.strayed = false;
            if (!f.recorded)
            {
                Footprint fp;
                slot.fn.footprint(ctx, fp);
                bool shadowable = !fp.overflow;
                f.total = 0;
                f.ranges.assign(fp.ranges, fp.ranges + fp.count);
                f.offsets.resize(f.ranges.size());
                for (size_t i = 0; shadowable && i < f.ranges.size(); ++i)
                {
                    shadowable = plainRam(f.ranges[i].address, f.ranges[i].size, f.offsets[i]);
                    f.total += f.ranges[i].size;
                }
                if (!shadowable || f.total > kMaxBytes)
                {
                    ++stats.skipped;
                    slot.held(rdram, ctx, runtime);
                    return;
                }
                f.in.resize(f.total);
                f.nativeBytes.resize(f.total);
                for (int i = 0, at = 0; i < static_cast<int>(f.ranges.size()); at += static_cast<int>(f.ranges[i].size), ++i)
                    std::memcpy(f.in.data() + at, rdram + f.offsets[i], f.ranges[i].size);
            }
            else
            {
                f.firstRun = true;
                f.realRam = rdram;
            }

            if (!runNative(slot, f, 0))
            {
                ++stats.declined;
                slot.held(rdram, ctx, runtime);
                return;
            }
            if (f.recorded && f.rec.overflow) // too many ranges / bytes to keep: not checked
            {
                ++stats.skipped;
                slot.held(rdram, ctx, runtime);
                return;
            }
            const int checkpoints = f.checkpoints;
            const uint64_t cyclesBefore = g_settings.cycles ? g_settings.cycles() : 0u;
            ++g_depth;
            slot.held(rdram, ctx, runtime); // the real call
            --g_depth;
            const uint64_t realCycles = (g_settings.cycles ? g_settings.cycles() : 0u) - cyclesBefore;
            ++stats.checked;

            // kChargeAtEnd: the original stopped at one of its own checkpoints (a resume pc, not the native's return):
            // a whole run can't be compared with half of one.
            if ((slot.fn.flags & NativeFunction::kChargeAtEnd) && ctx->pc != f.native.pc)
            {
                --stats.checked;
                ++stats.interrupted;
                maybeWriteSummary();
                return;
            }
            uint32_t kinds = compare(slot, f, ctx, rdram, realCycles);
            // The original stopped at a checkpoint (it left a resume pc): find the native's checkpoint that matches.
            if (kinds != 0u && ctx->pc != f.native.pc)
                for (int due = 1; due <= checkpoints; ++due)
                {
                    runNative(slot, f, due);
                    if (compare(slot, f, ctx, rdram, realCycles) == 0u)
                    {
                        kinds = 0u;
                        ++stats.earlyExits;
                        break;
                    }
                }
            if (kinds == 0u)
                ++stats.matched;
            else
            {
                if (ctx->pc != f.native.pc && checkpoints > 0)
                    runNative(slot, f, 0); // report against the full run
                ++stats.mismatches;
                stats.mismatchCtx += (kinds & kCtx) ? 1u : 0u;
                stats.mismatchRam += (kinds & kRam) ? 1u : 0u;
                stats.mismatchCycles += (kinds & kCycles) ? 1u : 0u;
                if (stats.saved < g_settings.savedPerFunction)
                {
                    ++stats.saved;
                    save(slot, f, ctx, rdram, realCycles, kinds);
                    slot.details += describe(slot, f, ctx, rdram, realCycles, kinds);
                    writeSummary();
                }
            }
            maybeWriteSummary();
        }
    }

    void begin(const Settings &settings)
    {
        g_settings = settings;
        g_scratch = allocateScratch();
        g_frames = new Frame[kMaxDepth];
        g_lastWrite = std::chrono::steady_clock::now();
    }

    void add(const NativeFunction &function, GuestFunction held)
    {
        if (!g_scratch)
            return;
        Slot slot;
        slot.fn = function;
        slot.held = held;
        g_slots.push_back(slot);
        std::sort(g_slots.begin(), g_slots.end(), [](const Slot &a, const Slot &b) { return a.fn.address < b.fn.address; });
    }

    void entry(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        // The dispatcher stores the called address in ctx->pc before it invokes the slot.
        Slot *slot = find(ctx->pc);
        if (!slot)
        {
            std::fprintf(stderr, "[native-shadow] entered with unknown pc 0x%08X\n", ctx->pc);
            runtime->requestStop();
            return;
        }
        check(*slot, rdram, ctx, runtime);
    }

    void writeSummary()
    {
        std::lock_guard<std::mutex> lock(g_writeMutex);
        g_lastWrite = std::chrono::steady_clock::now();
        if (g_slots.empty() || g_output.empty())
            return;
        const std::string path = g_output + ".native.txt", temp = path + ".tmp";
        std::FILE *f = std::fopen(temp.c_str(), "wb");
        if (!f)
            return;
        std::fprintf(f, "# GHR native shadow v1 %s\n", g_settings.header ? g_settings.header().c_str() : "");
        std::fprintf(f, "# function address calls checked matched declined skipped early_exits mismatches (context ram "
                        "cycles) saved worst_ulps\n");
        for (const Slot &slot : g_slots)
        {
            const Stats &s = slot.stats;
            std::fprintf(f, "%s 0x%08X %llu %llu %llu %llu %llu %llu %llu (%llu %llu %llu) %u %u\n", slot.fn.name,
                         slot.fn.address, static_cast<unsigned long long>(s.calls),
                         static_cast<unsigned long long>(s.checked), static_cast<unsigned long long>(s.matched),
                         static_cast<unsigned long long>(s.declined), static_cast<unsigned long long>(s.skipped),
                         static_cast<unsigned long long>(s.earlyExits), static_cast<unsigned long long>(s.mismatches),
                         static_cast<unsigned long long>(s.mismatchCtx), static_cast<unsigned long long>(s.mismatchRam),
                         static_cast<unsigned long long>(s.mismatchCycles), s.saved, s.worstUlps);
        }
        for (const Slot &slot : g_slots)
        {
            for (int i = 0; i < slot.fn.dontCareCount; ++i)
                std::fprintf(f, "# %s ignores context +0x%X (%u bytes): %s\n", slot.fn.name, slot.fn.dontCare[i].offset,
                             slot.fn.dontCare[i].size, slot.fn.dontCare[i].reason);
            if (slot.fn.flags & NativeFunction::kRenderPath)
                std::fprintf(f, "# %s render path: compares what lasts (scratch registers, the %u bytes below sp dead)\n",
                             slot.fn.name, slot.fn.deadStack ? slot.fn.deadStack : NativeFunction::kDefaultDeadStack);
            if (slot.fn.flags & NativeFunction::kChargeAtEnd)
                std::fprintf(f, "# %s charged at end: interrupted %llu (the original stopped at its own checkpoint)\n",
                             slot.fn.name, static_cast<unsigned long long>(slot.stats.interrupted));
            if (slot.fn.flags & NativeFunction::kGuestCalls)
                std::fprintf(f, "# %s lockstep (guest calls): interrupted %llu (the original or a callee stopped part-way)\n",
                             slot.fn.name, static_cast<unsigned long long>(slot.stats.interrupted));
            if (!slot.details.empty())
                std::fprintf(f, "\n%s 0x%08X mismatches:\n%s", slot.fn.name, slot.fn.address, slot.details.c_str());
        }
        std::fclose(f);
        std::error_code ec;
        std::filesystem::rename(temp, path, ec);
        if (ec)
        {
            std::filesystem::remove(path, ec);
            std::filesystem::rename(temp, path, ec);
        }
    }

    const Stats *stats(uint32_t address)
    {
        const Slot *slot = find(address);
        return slot ? &slot->stats : nullptr;
    }
}

#else // KAMITE_RELEASE: no shadow harness

namespace kamite::native::shadow
{
    void begin(const Settings &) {}
    void add(const NativeFunction &, GuestFunction) {}
    void entry(uint8_t *, R5900Context *, PS2Runtime *) {}
    void writeSummary() {}
    const Stats *stats(uint32_t) { return nullptr; }
}

#endif
