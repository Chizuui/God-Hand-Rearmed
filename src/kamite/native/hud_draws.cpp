#include "kamite/native/hud_draws.h"

#include "kamite/native/direct_walk.h"
#include "kamite/native/draw_list.h"
#include "kamite/native/effect_draws.h"
#include "kamite/native/screen_draws.h"
#include "runtime/gs/gs_pcsx2_backend.h"
#include "runtime/ps2_memory.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>

namespace kamite::native::hud_draws
{
    bool g_enabled = false;

    namespace
    {
        // A record: what its packet does, in order, as 64-bit words. An op's word: its kind, its size (<< 8), a strip's PRIM
        // (<< 48).
        enum Op : uint32_t
        {
            kGif = 1,   // size bytes of GIF packet, in the words that follow
            kTexels,    // size bytes of it in RAM, where the next word points
            kStrip,     // size vertices, in the words that follow
            kFill,      // a plain rectangle: the same, 4 vertices, the screen effects' own pass (ps2_native_screen.h kScreenFill)
        };
        constexpr uint32_t kAdded = 0x8000u; // a kFill's PRIM: added, not blended
        constexpr size_t vertexWords(size_t count) { return (count * sizeof(NativeDrawVertex) + 7u) / 8u; }

        // The records, two rings (the game thread writes, the VU thread reads a frame or two later), as effect_draws.cpp's.
        constexpr uint32_t kRecords = 4096u, kWords = 1u << 18;
        struct Record
        {
            uint32_t serial = 0u, count = 0u;
            uint64_t first = 0u; // counted from the start; its place: the low bits
        };
        std::vector<Record> g_records;
        std::vector<uint64_t> g_words;
        uint32_t g_serial = 0u;
        std::atomic<uint64_t> g_wordEnd{0u};
        const uint8_t *g_ram = nullptr;

        // game thread; VU thread
        uint64_t g_queued = 0u, g_read = 0u, g_unread = 0u, g_strips = 0u, g_sprites = 0u, g_kept = 0u, g_fills = 0u;
        std::atomic<uint64_t> g_sent{0u}, g_late{0u};

        // Reads one packet's GIF stream (its DIRECT payloads, piece by piece) into ops.
        struct Reader
        {
            std::vector<uint64_t> &ops;
            uint64_t regs[2u * 24u];              // A+D writes waiting for the next op
            uint32_t waiting = 0u;
            NativeDrawVertex vertices[64];
            uint32_t count = 0u;
            uint32_t prim = 0u, image = 0u;       // image: bytes of an IMAGE tag still to come
            uint32_t gsPrim = ~0u;                // PRIM as the ops so far leave it (~0: not set by them)
            uint64_t rgbaq = 0u, st = 0u, uv = 0u, tex0 = 0u;
            uint64_t alpha = ~0ull, test = ~0ull; // ~0: not the packet's
            bool hasPrim = false, hasColour = false, hasSt = false, hasUv = false, hasTex0 = false;
            bool asSprite = false, half = false; // a sprite kept as one, its first vertex sent

            explicit Reader(std::vector<uint64_t> &to) : ops(to) {}

            void op(Op kind, uint64_t size, uint64_t extra = 0u) { ops.push_back(kind | size << 8 | extra << 48); }
            // The waiting registers as a GIF packet, with `image` (an IMAGE tag) behind them.
            void state(const uint64_t *imageTag)
            {
                if (waiting == 0u && !imageTag)
                    return;
                const uint32_t bytes = (waiting != 0u ? 16u + 16u * waiting : 0u) + (imageTag ? 16u : 0u);
                op(kGif, bytes);
                if (waiting != 0u)
                {
                    ops.push_back(waiting | 1ull << 15 | 1ull << 60); // EOP, PACKED, one register: A+D
                    ops.push_back(0xEu);
                    ops.insert(ops.end(), regs, regs + 2u * waiting);
                }
                if (imageTag)
                    ops.insert(ops.end(), imageTag, imageTag + 2);
                waiting = 0u;
            }
            // One colour, no texture, over everything before it, blended as a fade or added.
            bool plainRectangle(const NativeDrawVertex *v, uint32_t as) const
            {
                if (!screen_draws::g_enabled || !gsPcsx2NativeOn() || (as & ~8u) != 0x44u || test != 0x30000u || v[2].adc || v[3].adc)
                    return false;
                for (uint32_t i = 1u; i < 4u; ++i)
                    if (v[i].rgba != v[0].rgba || v[i].z != v[0].z)
                        return false;
                const bool along = v[0].y == v[1].y && v[2].y == v[3].y && v[0].x == v[2].x && v[1].x == v[3].x;
                const bool down = v[0].x == v[1].x && v[2].x == v[3].x && v[0].y == v[2].y && v[1].y == v[3].y;
                // (the fades lie far outside the screen, a corner a little off)
                const auto beyond = [&](uint32_t i) { return (v[i].x <= 0x7000u ? 1u : v[i].x >= 0x9000u ? 2u : 0u) * 3u + (v[i].y <= 0x7200u ? 1u : v[i].y >= 0x8E00u ? 2u : 0u); };
                const uint32_t a = beyond(0u), b = beyond(1u), c = beyond(2u), d = beyond(3u); // the screen's corners: 4 5 7 8
                const bool whole = a >= 4u && a != 6u && b >= 4u && b != 6u && c >= 4u && c != 6u && d >= 4u && d != 6u && a != b && a + d == 12u && b + c == 12u;
                const uint32_t blend = static_cast<uint32_t>(alpha) & 0xFFu;
                // (over 0x80: more than the whole colour; black is black)
                return alpha != ~0ull && (along || down || whole) && (blend == 0x48u || (blend == 0x44u && (v[0].rgba >> 24 <= 0x80u || (v[0].rgba & 0xFFFFFFu) == 0u)));
            }
            void strip(const NativeDrawVertex *v, uint32_t n, uint32_t as)
            {
                state(nullptr);
                const bool fills = n == 4u && plainRectangle(v, as);
                op(fills ? kFill : kStrip, n, fills && (alpha & 0xFFu) == 0x48u ? as | kAdded : as);
                gsPrim = fills ? ~0u : as;
                g_fills += fills;
                const size_t at = ops.size();
                ops.resize(at + vertexWords(n));
                std::memcpy(ops.data() + at, v, n * sizeof(NativeDrawVertex));
                ++g_strips;
            }
            bool put(uint64_t value, uint64_t reg)
            {
                if (waiting == 24u)
                    state(nullptr);
                regs[2u * waiting] = value, regs[2u * waiting + 1u] = reg;
                ++waiting;
                return true;
            }
            // The vertices so far, before anything else the packet does.
            bool draw()
            {
                if (half || (count != 0u && (prim & 7u) == 6u))
                    return false; // half a sprite
                if (count == 0u)
                    return true;
                strip(vertices, count, prim);
                count = 0u;
                return true;
            }
            bool vertex(uint64_t xyz, bool adc)
            {
                const uint32_t kind = prim & 7u;
                const bool textured = (prim & 0x10u) != 0u, texels = (prim & 0x100u) != 0u;
                if (!hasPrim || !hasColour || (kind != 4u && kind != 5u && kind != 6u) || (prim & ~0x15Fu) != 0u || count == 64u ||
                    (textured && (texels ? !hasUv || !hasTex0 || kind != 6u : !hasSt)) || (xyz >> 56) != 0u) // (a record's Z: 24 bits)
                    return false;
                // Alpha over 0x80 (the memory card's text) on a GS that draws everything itself: it blends several sprites exactly
                // only while they are sprites: kept as they are
                if (kind == 6u && count == 0u && ((rgbaq >> 24) & 0xFFu) > 0x80u && !gsPcsx2NativeOn())
                    asSprite = true;
                if (asSprite)
                {
                    if (gsPrim != prim)
                        put(prim, 0u), gsPrim = prim;
                    put(rgbaq, 1u);
                    if (textured)
                        put(texels ? uv : st, texels ? 3u : 2u);
                    half = !half;
                    asSprite = half;
                    g_kept += !half;
                    return put(xyz, adc ? 0xDu : 5u);
                }
                NativeDrawVertex &v = vertices[count++];
                std::memset(&v, 0, sizeof(v));
                uint64_t coordinates = st;
                if (textured && texels)
                {
                    // 10.4 texels as a part of the texture's size: exact (powers of two)
                    const float at[2] = {std::ldexp(static_cast<float>(uv & 0x3FFFu), -4 - static_cast<int>((tex0 >> 26) & 15u)),
                                         std::ldexp(static_cast<float>((uv >> 16) & 0x3FFFu), -4 - static_cast<int>((tex0 >> 30) & 15u))};
                    std::memcpy(&coordinates, at, 8);
                }
                std::memcpy(&v.s, &coordinates, 8);
                const uint32_t q = texels ? 0x3F800000u : static_cast<uint32_t>(rgbaq >> 32);
                std::memcpy(&v.q, &q, 4);
                v.rgba = static_cast<uint32_t>(rgbaq);
                v.x = static_cast<uint16_t>(xyz), v.y = static_cast<uint16_t>(xyz >> 16), v.z = static_cast<uint32_t>(xyz >> 32);
                v.adc = adc;
                if (kind != 6u || count < 2u)
                    return true;
                // A sprite: two corners, flat; as the strip PCSX2's renderer makes of it (tfx.glsl VS_EXPAND_SPRITE's corners
                // in its order), the second vertex's colour, Z and Q everywhere
                if (adc)
                    return false;
                const NativeDrawVertex a = vertices[0], b = vertices[1];
                for (uint32_t i = 0u; i < 4u; ++i)
                {
                    vertices[i] = b;
                    if (i & 1u)
                        vertices[i].x = a.x, vertices[i].s = a.s;
                    if (i & 2u)
                        vertices[i].y = a.y, vertices[i].t = a.t;
                    vertices[i].adc = i < 2u;
                }
                strip(vertices, 4u, (prim & ~0x107u) | 4u);
                count = 0u;
                ++g_sprites;
                return true;
            }
            bool write(uint64_t value, uint64_t reg)
            {
                switch (reg)
                {
                    case 1u: rgbaq = value, hasColour = true; return true;
                    case 2u: st = value, hasSt = true; return true;
                    case 3u: uv = value, hasUv = true; return true;
                    case 5u: return vertex(value, false);
                    case 0xDu: return vertex(value, true);
                    case 6u: tex0 = value, hasTex0 = true; break;
                    case 8u: case 0x14u: case 0x3Fu: case 0x42u: case 0x47u: case 0x50u: case 0x51u: case 0x52u: case 0x53u: break;
                    default: return false;
                }
                if (!draw())
                    return false;
                if (reg == 0x42u)
                    alpha = value;
                else if (reg == 0x47u)
                    test = value;
                return put(value, reg);
            }
            // `size` bytes at RAM offset `at`.
            bool direct(const uint8_t *ram, uint32_t at, uint32_t size)
            {
                for (const uint32_t end = at + size; at != end;)
                {
                    if (image != 0u)
                    {
                        const uint32_t n = std::min(image, end - at);
                        op(kTexels, n);
                        ops.push_back(at);
                        image -= n, at += n;
                        continue;
                    }
                    uint64_t tag[2];
                    std::memcpy(tag, ram + at, 16), at += 16u;
                    const uint32_t loops = static_cast<uint32_t>(tag[0] & 0x7FFFu), format = (tag[0] >> 58) & 3u;
                    if (format == 2u && loops != 0u)
                    {
                        if (!draw())
                            return false;
                        state(tag);
                        image = loops * 16u;
                        continue;
                    }
                    const uint32_t each = (tag[0] >> 60) != 0u ? static_cast<uint32_t>(tag[0] >> 60) : 16u;
                    const uint64_t used = each == 16u ? ~0ull : (1ull << (4u * each)) - 1u;
                    const uint32_t writes = loops * each;
                    if (format != 0u || (tag[1] & used) != (0xEEEEEEEEEEEEEEEEull & used) || writes > (end - at) / 16u)
                        return false; // A+D, whole in this piece
                    if (((tag[0] >> 46) & 1u) != 0u && loops != 0u)
                    {
                        if (!draw())
                            return false;
                        prim = (tag[0] >> 47) & 0x7FFu, hasPrim = true;
                    }
                    for (uint32_t i = 0u; i < writes; ++i, at += 16u)
                    {
                        uint64_t w[2];
                        std::memcpy(w, ram + at, 16);
                        if (!write(w[0], w[1] & 0xFFu))
                            return false;
                    }
                }
                return true;
            }
            bool end()
            {
                if (!draw() || image != 0u)
                    return false;
                if (hasPrim && gsPrim != prim) // PRIM as the packet leaves it
                    put(prim, 0u);
                state(nullptr);
                return true;
            }
        };

        void appendFill(std::vector<uint8_t> &side, uint32_t prim, const NativeDrawVertex *v)
        {
            NativeScreenOp op;
            const uint32_t share = v[0].rgba >> 24;
            const bool added = (prim & kAdded) != 0u;
            op.kind = kScreenFill, op.pad = added ? 1u : 0u, op.value = added || share <= 0x80u ? v[0].rgba : 0x80000000u;
            // the packet itself, for a GS that has to draw it
            uint64_t packet[7][2] = {{6u | 1ull << 15 | 1ull << 60, 0xEu}, {prim & 0x7FFu, 0u}, {v[0].rgba | 0x3F80000000000000ull, 1u}};
            uint32_t left = ~0u, top = ~0u, right = 0u, bottom = 0u;
            for (uint32_t i = 0u; i < 4u; ++i)
            {
                packet[3u + i][0] = v[i].x | static_cast<uint64_t>(v[i].y) << 16 | static_cast<uint64_t>(v[i].z) << 32, packet[3u + i][1] = v[i].adc ? 0xDu : 5u;
                const auto clip = [](uint32_t at, uint32_t from, uint32_t size) { return at < from ? 0u : std::min(at - from, size); };
                const uint32_t x = clip(v[i].x, 0x7000u, 512u * 16u), y = clip(v[i].y, 0x7200u, 448u * 16u);
                left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
            }
            op.count = 7u;
            std::memcpy(op.table, packet, sizeof(packet));
            op.table[kScreenFillAt] = left | top << 16, op.table[kScreenFillAt + 1u] = right | bottom << 16, op.table[kScreenFillAt + 2u] = std::min(v[0].z, 0xFFFFu);
            screen_draws::appendOp(side, op);
        }

        bool readPacket(const uint8_t *ram, uint32_t head, uint32_t tail, std::vector<uint64_t> &ops)
        {
            Reader reader(ops);
            return walkDirects(ram, head, tail, [&](uint32_t at, uint32_t size) { return reader.direct(ram, at, size); }) && reader.end();
        }
    }

    bool writer(uint32_t ra)
    {
        switch (ra)
        {
            case 0x15C3B8u: case 0x15C3D8u: // Gp_draw_polyFT4: 91% of the HUD's packets
            case 0x15D690u: case 0x15D6B4u: case 0x15DAF8u: case 0x15DDB0u: // the sprites: func_0015D168, 0x15D6E8, 0x15DB30
            case 0x15C8C4u: case 0x15C8E4u: // func_0015C410: fans
            case 0x15BCA0u: case 0x15BCBCu: case 0x15D118u: case 0x15D134u: // Gp_draw_poly4, polyG4: untextured quads
            case 0x2A5988u: // BuildGifPacket_2A5930: text
                return true;
            default:
                return false;
        }
    }

    void queued(uint32_t head, uint32_t tail, uint64_t headTag, uint32_t half)
    {
        const uint32_t record = draw_list::kReadAtKick;
        draw_list::listPackets(half, &head, &tail, &headTag, 1u, draw_list::Source::Proven, &record);
        ++g_queued;
    }

    uint32_t recordAt(const uint8_t *ram, uint32_t head, uint32_t tail)
    {
        static std::vector<uint64_t> ops; // game thread only
        ops.clear();
        if (!g_enabled || !ram || !readPacket(ram, head, tail, ops) || ops.empty() || ops.size() > kWords / 8u)
        {
            ++g_unread;
            return 0u;
        }
        g_ram = ram;
        uint64_t first = g_wordEnd.load(std::memory_order_relaxed);
        if ((first & (kWords - 1u)) + ops.size() > kWords) // a record lies in one piece
            first = (first | (kWords - 1u)) + 1u;
        g_serial = g_serial % 0x3FFFFFFFu + 1u;
        Record &r = g_records[g_serial % kRecords];
        r.serial = 0u;
        g_wordEnd.store(first + ops.size(), std::memory_order_release);
        std::copy(ops.begin(), ops.end(), g_words.begin() + static_cast<ptrdiff_t>(first & (kWords - 1u)));
        r.first = first;
        r.count = static_cast<uint32_t>(ops.size());
        r.serial = g_serial;
        ++g_read;
        return g_serial | kRecord;
    }

    bool replace(PS2Memory &memory, uint32_t record)
    {
        const uint32_t serial = record & ~kRecord;
        const Record &r = g_records[serial % kRecords];
        if (r.serial != serial || g_wordEnd.load(std::memory_order_acquire) - r.first > kWords)
        {
            g_late.fetch_add(1u, std::memory_order_relaxed);
            return false;
        }
        const auto send = [&memory](const void *data, uint32_t bytes) { memory.submitGifPacket(GifPathId::Path2, static_cast<const uint8_t *>(data), bytes); };
        thread_local std::vector<uint8_t> side;
        const uint64_t *w = g_words.data() + (r.first & (kWords - 1u));
        for (const uint64_t *const end = w + r.count; w != end;)
        {
            const uint64_t op = *w++;
            const uint32_t size = static_cast<uint32_t>(op >> 8) & 0xFFFFFFu;
            switch (op & 0xFFu)
            {
                case kGif:
                    send(w, size);
                    w += size / 8u;
                    break;
                case kTexels:
                    send(g_ram + *w++, size);
                    break;
                case kFill:
                    side.clear();
                    appendFill(side, static_cast<uint32_t>(op >> 48), reinterpret_cast<const NativeDrawVertex *>(w));
                    send(side.data(), static_cast<uint32_t>(side.size()));
                    w += vertexWords(size);
                    break;
                default:
                    side.clear();
                    effect_draws::appendStrip(side, kNativeDrawHud, static_cast<uint32_t>(op >> 48), reinterpret_cast<const NativeDrawVertex *>(w), size);
                    send(side.data(), static_cast<uint32_t>(side.size()));
                    w += vertexWords(size);
                    break;
            }
        }
        g_sent.fetch_add(1u, std::memory_order_relaxed);
        return true;
    }

    void enable(bool on)
    {
        g_enabled = on && effect_draws::g_enabled;
        if (g_enabled && g_records.empty())
            g_records.resize(kRecords), g_words.resize(kWords);
    }

#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file)
    {
        std::fprintf(file, "2D: records %s, packets queued %llu, read at the kick %llu, another shape (run as packets) %llu, sent %llu "
                           "(overwritten before they ran %llu); strips %llu (sprites %llu), sprites kept (alpha over 0x80) %llu, plain rectangles %llu\n",
                     g_enabled ? "on" : "off", static_cast<unsigned long long>(g_queued), static_cast<unsigned long long>(g_read),
                     static_cast<unsigned long long>(g_unread), static_cast<unsigned long long>(g_sent.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(g_late.load(std::memory_order_relaxed)), static_cast<unsigned long long>(g_strips),
                     static_cast<unsigned long long>(g_sprites), static_cast<unsigned long long>(g_kept),
                     static_cast<unsigned long long>(g_fills));
    }
#endif
}
