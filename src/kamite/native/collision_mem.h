#pragma once

// Rung 4's collision guest memory (GridMem) and ChkLine's native run on it, shared by collision.cpp (the collision
// natives) and motion.cpp (IK_InverseKinematics fused calls ChkLine inline: claude/rung4-motion-map.md "IK fused").

#include "kamite/native/collision_core.h"
#include "kamite/native/ee_ctx.h"
#include "kamite/native/native_function.h"
#include "kamite/native/undo_log.h"

#include <cstring>
#include <type_traits>
#include <vector>

namespace kamite::native::collision
{
    // The grid functions run collision_core.h's bodies on GridMem: every access in the asm's order through the env,
    // declining (ok false) one outside plain RAM, misaligned for its width or in the frames' window; each write keeps its
    // old bytes and a decline puts them back newest first (the original then runs on RAM as it was). Reads keep nothing
    // (an env with a read() that keeps nothing, motion.cpp's JournalEnv, reads through it). The callees run inline as their
    // natives' bodies, with their checks.
    struct GridJournal
    {
        struct Entry
        {
            uint32_t at;
            uint32_t size;
            uint32_t old; // offset into bytes
        };
        std::vector<Entry> entries;
        std::vector<uint8_t> bytes;
        bool busy = false;
    };
    inline GridJournal &gridJournal()
    {
        thread_local GridJournal journal;
        return journal;
    }
    template <class Env>
    struct GridMem
    {
        Env &env;
        uint32_t low, size; // the frames' window (RAM offsets); size 0: a leaf, none
        bool ok = true;
        GridJournal *journal = nullptr;
        // the shared undo log (undo_log.h), or the old vectors (KAMITE_NATIVE_LEAN=0)
        bool lean = leanLayer();
        UndoLog *log = nullptr;
        UndoMark mark{};
        GridMem(Env &e, uint32_t windowLow, uint32_t windowSize) : env(e), low(windowLow), size(windowSize)
        {
            GridJournal &j = gridJournal();
            if (j.busy)
                ok = false;
            else
            {
                j.busy = true, journal = &j;
                if (lean)
                    log = &undoLog(), mark = undoOpen(*log);
                else
                    j.entries.clear(), j.bytes.clear();
            }
        }
        ~GridMem()
        {
            if (!journal)
                return;
            if (lean)
            {
                if (!ok)
                    undoRollback(*log, env, mark);
                undoClose(*log);
            }
            else if (!ok)
                for (size_t i = journal->entries.size(); i-- > 0u;)
                {
                    const GridJournal::Entry &w = journal->entries[i];
                    std::memcpy(env.at(w.at, w.size), journal->bytes.data() + w.old, w.size);
                }
            journal->busy = false;
        }
        GridMem(const GridMem &) = delete;
        GridMem &operator=(const GridMem &) = delete;
        KM_NATIVE_INLINE bool where(uint32_t address, uint32_t bytes, uint32_t &offset)
        {
            if (!ok)
                return false;
            if ((address & (bytes - 1u)) != 0u) // misaligned for its width
                ok = false;
            else if (lean ? !fastPlain(address, bytes, offset) : !plainRam(address, bytes, offset)) // not plain RAM
                ok = false;
            else if (size != 0u && ee::overlaps(offset, bytes, low, size)) // in the frames' window
                ok = false;
            return ok;
        }
        // plainRam's answer, quickly for RAM below the I/O range (KUSEG, KSEG0 / KSEG1: packet.cpp Journal::span's)
        static KM_NATIVE_INLINE bool fastPlain(uint32_t address, uint32_t bytes, uint32_t &offset)
        {
            const uint32_t phys = address - 0x80000000u < 0x40000000u ? address & 0x1FFFFFFFu : address;
            if (phys < PS2_IO_BASE && phys + bytes <= PS2_IO_BASE)
            {
                offset = address & PS2_RAM_MASK;
                return offset + bytes <= PS2_RAM_MASK + 1u;
            }
            return plainRam(address, bytes, offset);
        }
        const uint8_t *rd(uint32_t offset, uint32_t bytes)
        {
            if constexpr (requires { env.read(offset, bytes); })
                return env.read(offset, bytes);
            else
                return env.at(offset, bytes);
        }
        KM_NATIVE_INLINE uint8_t *keep(uint32_t offset, uint32_t bytes)
        {
            uint8_t *p = env.at(offset, bytes);
            if (lean)
            {
                if (undoSave(*log, offset, p, bytes))
                    return p;
                ok = false; // the log is full: decline (the write lands in the scratch)
                return undoScratch();
            }
            journal->entries.push_back({offset, bytes, static_cast<uint32_t>(journal->bytes.size())});
            journal->bytes.insert(journal->bytes.end(), p, p + bytes);
            return p;
        }
        uint32_t lw(uint32_t a)
        {
            uint32_t o, v = 0;
            if (where(a, 4u, o))
                std::memcpy(&v, rd(o, 4u), 4);
            return v;
        }
        uint32_t lhu(uint32_t a)
        {
            uint32_t o;
            uint16_t v = 0;
            if (where(a, 2u, o))
                std::memcpy(&v, rd(o, 2u), 2);
            return v;
        }
        uint32_t lbu(uint32_t a)
        {
            uint32_t o;
            return where(a, 1u, o) ? *rd(o, 1u) : 0u;
        }
        Vec4 lq(uint32_t a)
        {
            uint32_t o;
            return where(a & ~0xFu, 16u, o) ? load(rd(o, 16u)) : splat(0.0f);
        }
        void sw(uint32_t a, uint32_t v)
        {
            uint32_t o;
            if (where(a, 4u, o))
                std::memcpy(keep(o, 4u), &v, 4);
        }
        void sb(uint32_t a, uint32_t v)
        {
            uint32_t o;
            if (where(a, 1u, o))
                *keep(o, 1u) = static_cast<uint8_t>(v);
        }
        void sq(uint32_t a, Vec4 v)
        {
            uint32_t o;
            if (where(a & ~0xFu, 16u, o))
                store(keep(o, 16u), v);
        }
        void sd(uint32_t a, uint64_t v) // a whole doubleword (sd ra)
        {
            uint32_t o;
            if (where(a, 8u, o))
                std::memcpy(keep(o, 8u), &v, 8);
        }
        void sqBytes(uint32_t a, const void *v16) // sq of a whole 128-bit GPR (a prologue's save)
        {
            uint32_t o;
            if (where(a, 16u, o))
                std::memcpy(keep(o, 16u), v16, 16);
        }
        void call() { env.call(); }
        void loop() { env.checkpoint(32u); }
    };

    inline bool frameWindow(const R5900Context *ctx, uint32_t window, uint32_t &low)
    {
        const uint32_t sp0 = ee::u32(ctx, ee::sp);
        return (sp0 & 0xFu) == 0u && plainRam(sp0 - window, window, low);
    }

    // ---- ChkLine 0x131E10 (start a0, end a1, outPoint a2, outNormal a3, mask t0, exclude t1, hits t2, capacity t3, the
    // stack: outCount, the solids' outputs, byte stepped; asm): v0 -------------------------------------------------------
    // A 0x180 frame, then func_0012ED60 (its 0xE0 and its callees' 0x2F0: collision.cpp kQueryWindow); the thunk and
    // capVu0Length less. Not stepped one query; stepped capVu0Length, the thunk and a query per segment (chkLineTest), all on
    // one GridMem.
    constexpr uint32_t kChkLine = 0x131E10u, kChkLineFrame = 0x180u, kChkLineWindow = 0x550u;
    // ChkLine's frame as the original leaves it (dead stack, which kRenderPath compares none of; Nov 29: without it
    // limit_break_test_room_loads 30's chains moved with ChkLine live, ram.bin =: a later read of it). f = F = entry sp - 0x180,
    // in the window. The prologue: fp / s7..s0 sq at +0xC0..+0x140, ra sd at +0xB0, f20..f24 swc1 at +0x150..+0x170 (8
    // apart), a2 / a3 / t0 / t1 / t2 sw at +0x90..+0xA0 (the registers at its entry: ctx); then ChkFrame's (collision_core.h).
    inline void chkLineWriteFrame(uint8_t *f, const R5900Context *ctx, const ChkFrame &fr)
    {
        auto word = [&](uint32_t off, uint32_t v) { std::memcpy(f + off, &v, 4); };
        auto quad = [&](uint32_t off, Vec4 v) {
            uint32_t w[4];
            store(w, v);
            std::memcpy(f + off, w, 16);
        };
        const int saved[9] = {30, 23, 22, 21, 20, 19, 18, 17, 16}; // fp, s7..s0 at +0xC0, +0xD0, .. +0x140
        for (int k = 0; k < 9; ++k)
            std::memcpy(f + 0xC0u + 0x10u * k, &ctx->r[saved[k]], 16);
        std::memcpy(f + 0xB0u, &ctx->r[31], 8);
        for (int k = 0; k < 5; ++k)
            std::memcpy(f + 0x150u + 8u * k, &ctx->f[20 + k], 4);
        for (int k = 0; k < 5; ++k)
            word(0x90u + 4u * k, ee::u32(ctx, 6 + k)); // a2, a3, t0, t1, t2
        if (fr.prefix)
        {
            const Vec4 vf0 = motion::vf0Constant();
            quad(0x30u, vf0), quad(0x40u, vf0), quad(0x60u, fr.d), quad(0x50u, fr.dir), quad(0x70u, fr.dir);
            const uint64_t ra = 0x131F00u; // the thunk 0x101E28's sd ra, 0($sp) at F - 0x10
            std::memcpy(f - 0x10, &ra, 8);
        }
        if (fr.segment)
        {
            uint32_t sw[4], ew[4];
            store(sw, fr.s);
            store(ew, fr.e);
            std::memcpy(f + 0x30u, sw, 12), std::memcpy(f + 0x40u, ew, 12);
            quad(0x60u, fr.e), quad(0x80u, fr.e), quad(0x70u, fr.scaled);
        }
        if (fr.args)
            for (uint32_t k = 0; k < 6u; ++k)
                word(8u * k, fr.stack[k]);
    }

    // ChkLine's native run (its entry checks, chkLineTest on a GridMem over env, v0): ctx's sp and argument registers are
    // its entry's; on success `frame` and `low` (its window's RAM offset: its frame at low + kChkLineWindow - 0x180) are what
    // chkLineWriteFrame needs. The caller writes the frame (chkLineNative for RealEnv; IK fused at its own end).
    template <class Env>
    bool chkLineRun(Env &env, R5900Context *ctx, ChkFrame &frame, uint32_t &low)
    {
        if (!env.atEnd || !ee::vf0Constant(ctx) || !frameWindow(ctx, kChkLineWindow, low))
            return false;
        GridMem<Env> m(env, low, kChkLineWindow);
        const uint32_t r = chkLineTest(m, ee::vf(ctx, 0), ctx->vu0_status, ee::u64(ctx, ee::a0), ee::u64(ctx, ee::a1),
                                       ee::u32(ctx, ee::a2), ee::u32(ctx, ee::a3), ee::u32(ctx, ee::t0), ee::u32(ctx, ee::t1),
                                       ee::u32(ctx, ee::t2), ee::u32(ctx, ee::t3), ee::u32(ctx, ee::sp), &frame);
        if (!m.ok)
            return false;
        ee::setS32(ctx, ee::v0, r);
        return true;
    }
}
