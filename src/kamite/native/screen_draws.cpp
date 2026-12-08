#include "kamite/native/screen_draws.h"

#include "kamite/hud_layout.h"
#include "kamite/native/direct_walk.h"
#include "kamite/native/draw_list.h"
#include "kamite/native/effect_draws.h"
#include "runtime/gs/gs_pcsx2_backend.h"
#include "runtime/ps2_memory.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace kamite::native::screen_draws
{
    bool g_enabled = false;

    namespace
    {
        // The records, a ring (the game thread writes, the VU thread reads a frame or two later): about 20 a frame.
        constexpr uint32_t kRecords = 128u;
        struct Record
        {
            std::atomic<uint32_t> serial{0u};
            Packet packet;
        };
        Record g_records[kRecords];
        uint32_t g_serial = 0u;
        // game thread; VU thread
        uint64_t g_queued = 0u, g_read = 0u, g_unread = 0u;
        std::atomic<uint64_t> g_sent{0u}, g_late{0u}, g_frames{0u}, g_framesOther{0u};
        // The movie's frames, copied when the chain is walked (the decoder goes on filling its own).
        struct MovieFrame
        {
            std::atomic<uint32_t> serial{0u};
            std::vector<uint8_t> pixels;
        };
        MovieFrame g_movie[4];
        uint32_t g_movieSerial = 0u;
        std::atomic<uint64_t> g_movieSent{0u};
        uint64_t g_puffs = 0u, g_copies = 0u, g_zooms = 0u, g_fans = 0u, g_others = 0u; // haze, game thread
        std::vector<uint32_t> g_taken;              // the haze and zoom packets after the one that took them in, in the chain's order
        size_t g_takenAt = 0u;
        constexpr uint32_t kNothing = kRecord;      // serial 0: a packet already taken in

        constexpr uint32_t kTopLeft = 0x72007000u, kScreen = 0x8E009000u; // 512 x 448 at 1792, 1824
        constexpr uint32_t kHazeDepth = 0xFFF0u;                          // an effect placed on the screen, not in the world (0x2FE8A0)
        constexpr uint64_t kShownPicture = 0x2000000664120000ull; // TEX0: the last shown picture
        constexpr uint64_t kPicture = 0x80070u, kPictureColour = 0xFF00000000080070u; // FRAME; its alpha kept

        // A palette entry's place in a CSM1 upload.
        uint32_t entry(const uint8_t *image, uint32_t i)
        {
            uint32_t value;
            std::memcpy(&value, image + 4u * ((i & ~0x18u) | (i & 8u) << 1 | (i & 16u) >> 1), 4);
            return value;
        }
        // The game's mask holds a distance step as the n-th number that is no multiple of 8 (func_00299DE0).
        uint32_t code(uint32_t step) { return step + step / 7u + 1u; }
    }

    // The last shown picture's share (of 128) over this one, for a game that runs more than 30 frames a second: each frame's picture
    // holds what is left of all before it, so the same share fades twice as fast at 60. This one leaves as much of them on the
    // screen over time: g / (1 - g) = f / (1 - f) / step.
    static float frameStep(const uint8_t *ram)
    {
        float step; // GameWork +0x55C: 1 at 30, 0.5 at 60
        std::memcpy(&step, ram + 0x7479FCu, 4);
        return step > 0.0f && step < 1.0f ? step : 1.0f;
    }
    static uint32_t lastShare(uint32_t share, float step)
    {
        const float f = static_cast<float>(share) / 128.0f;
        return share >= 128u || step == 1.0f ? share : static_cast<uint32_t>(128.0f * f / (f + step * (1.0f - f)) + 0.5f);
    }

    bool Reader::vertex(uint64_t xyz, bool draws)
    {
        const uint32_t kind = reg[0] & 7u, all = kind == 6u ? 2u : 4u, c = (reg[0] >> 9) & 1u;
        if ((kind != 6u && kind != 4u) || (reg[0] & ~0x35Full) != 0u || (vertices >= all / 2u ? !draws : draws && kind == 4u && !fresh))
            return false;
        fresh = false;
        v[vertices++] = {static_cast<uint32_t>(xyz), static_cast<uint32_t>(xyz >> 32), static_cast<uint32_t>(reg[3]), static_cast<uint32_t>(reg[1])};
        if (vertices != all)
            return true;
        vertices = 0u;
        const Vertex &a = v[0], &b = v[all - 1u];
        const auto corner = [](uint32_t x, uint32_t y) { return (x & 0xFFFFu) | (y & 0xFFFF0000u); };
        if (kind == 4u)
            for (uint32_t i = 0u; i < 4u; ++i) // left, right, then the row below
                if (v[i].xy != corner(i & 1u ? b.xy : a.xy, i & 2u ? b.xy : a.xy) || v[i].uv != corner(i & 1u ? b.uv : a.uv, i & 2u ? b.uv : a.uv) ||
                    v[i].z != b.z || v[i].colour != b.colour)
                    return false;
        const uint64_t scissor = reg[0x40u + c];
        const auto part = [scissor](uint32_t at) { return static_cast<uint32_t>(scissor >> at) & 0x7FFu; };
        const bool textured = (reg[0] & 0x10u) != 0u;
        const uint64_t blend = (reg[0] & 0x40u) != 0u ? reg[0x42u + c] : 0u;
        const bool fix = (blend & 0x30u) == 0x20u; // else ALPHA's FIX is whatever the stack held
        Quad q{reg[0x4Cu + c], reg[0x4Eu + c], reg[0x47u + c], fix ? blend : blend & 0xFFu, textured ? reg[6u + c] : 0u,
               textured ? reg[0x14u + c] : 0u, textured ? reg[8u + c] : 0u, static_cast<uint32_t>(reg[0]), b.colour, a.xy, b.xy,
               textured ? a.uv : 0u, textured ? b.uv : 0u, b.z, part(0), part(16), part(32), part(48), nullptr};
        if (!quads.empty() && !quads.back().image && quads.back().right + 1u == q.left)
        {
            Quad joined = quads.back();
            joined.left = q.left, joined.right = q.right;
            if (joined == q)
            {
                quads.back().right = q.right;
                return true;
            }
        }
        quads.push_back(q);
        return quads.size() <= 64u;
    }

    bool Reader::write(uint64_t value, uint32_t r)
    {
        switch (r)
        {
            case 0x5u: return vertex(value, true);
            case 0xDu: return vertex(value, false);
            case 0xFu: return true; // NOP
            case 0x0u: vertices = 0u, fresh = true; break;
            case 0x1u: case 0x3u: case 0x3Bu: case 0x3Fu: case 0x50u: case 0x51u: case 0x52u: case 0x53u: break;
            case 0x18u: case 0x19u: if (value != 0x0000720000007000ull) return false; break;
            case 0x46u: if (value != 1u) return false; break;
            case 0x6u: case 0x7u: case 0x8u: case 0x9u: case 0x14u: case 0x15u: case 0x40u: case 0x41u: case 0x42u: case 0x43u: case 0x47u:
            case 0x48u: case 0x4Cu: case 0x4Du: case 0x4Eu: case 0x4Fu: break;
            default: return false;
        }
        reg[r] = value, seen[r >> 6] |= 1ull << (r & 63u);
        return true;
    }

    bool Reader::direct(const uint8_t *gif, uint32_t size)
    {
        for (uint32_t at = 0u; at != size;)
        {
            uint64_t tag[2];
            std::memcpy(tag, gif + at, 16), at += 16u;
            const uint32_t loops = static_cast<uint32_t>(tag[0] & 0x7FFFu), format = (tag[0] >> 58) & 3u;
            const uint32_t each = (tag[0] >> 60) != 0u ? static_cast<uint32_t>(tag[0] >> 60) : 16u, writes = loops * each;
            if (format == 2u)
            {
                // the filters' palette, the only image they send
                if (loops != 64u || size - at < 1024u || reg[0x50] != 0x00011C0400000000ull || reg[0x52] != 0x0000001000000010ull)
                    return false;
                Quad q{};
                q.image = gif + at, at += 1024u;
                quads.push_back(q);
                continue;
            }
            const uint32_t bytes = format == 0u ? writes * 16u : (writes + 1u) / 2u * 16u;
            if (format > 1u || bytes > size - at || ((tag[0] >> 46) & 1u) != 0u)
                return false;
            for (uint32_t i = 0u; i < writes; ++i)
            {
                const uint32_t name = static_cast<uint32_t>(tag[1] >> (4u * (i % each))) & 15u;
                uint64_t w[2] = {0u, name};
                std::memcpy(w, gif + at + (format == 0u ? 16u : 8u) * i, format == 0u ? 16u : 8u);
                if ((format == 0u) != (name == 0xEu) || !write(w[0], static_cast<uint32_t>(w[1] & 0xFFu)))
                    return false; // PACKED: A+D alone; REGLIST: never
            }
            at += bytes;
        }
        return true;
    }

    // The screen filters: classCFILTER_TAG_Filter_main's blocks, in the order the packet has them.
    bool Reader::filters(std::vector<NativeScreenOp> &ops) const
    {
        constexpr uint64_t kNoZ = 0x000000010A0000F8ull, kWhole = 0x700007FC00Aull, kTall = 0xE00007FC00Aull, kSmall = 0x3F0003F05ull;
        constexpr uint64_t kAlphaOnly = 0x00FFFFFF00000000ull, kPalette = 0x2003808E65B22800ull;
        constexpr uint32_t kSmallEnd = 0x82008000u; // 256 x 256
        size_t at = 0u;
        bool mask = false; // the distance mask is drawn
        const auto is = [&](uint64_t frame, uint64_t tex0, uint64_t clamp, uint64_t test, uint32_t uv0, uint32_t uv1, uint32_t xy0, uint32_t xy1,
                            uint32_t right, uint32_t bottom, uint32_t z = 0xFFFFu, uint64_t tex1 = 0u, uint32_t prim = 0x316u, uint64_t alpha = 0u)
        {
            if (at == quads.size())
                return false;
            const Quad &q = quads[at];
            const bool same = !q.image && q.frame == frame && q.tex0 == tex0 && q.clamp == clamp && q.test == test && q.uv0 == uv0 && q.uv1 == uv1 &&
                              q.xy0 == xy0 && q.xy1 == xy1 && q.left == 0u && q.right == right && q.top == 0u && q.bottom == bottom && q.z == z &&
                              q.tex1 == tex1 && q.prim == prim && q.alpha == alpha && q.zbuf == kNoZ;
            at += same;
            return same;
        };
        const auto palette = [&]() -> const uint8_t *
        {
            return at != quads.size() && quads[at].image ? quads[at++].image : nullptr;
        };
        // a byte of every pixel moved to its alpha: the picture as 16-bit columns, 8 pixels along
        const auto shuffle = [&](uint64_t tex0, uint32_t bottom, uint64_t tex1 = 0u)
        { return is(0x00003FFF02080140ull, tex0, kTall, 0x30000u, 0x00080008u, 0x38092009u, 0x72007080u, 0xAA009080u, 511u, bottom, 0xFFFFu, tex1); };

        while (at != quads.size())
        {
            const size_t first = at;
            if (!mask && is(0x80140u, 0x0000000E67A21F00ull, kWhole, 0x30000u, 0x00080008u, 0x1C092009u, kTopLeft, kScreen, 511u, 447u))
            {
                // the depth's bits 5-9, then a palette and six depth tests make the distance step of them, kept in the shown
                // picture's alpha
                const uint8_t *one = nullptr, *two = nullptr;
                const auto look = [&](uint32_t z)
                { return is(kAlphaOnly | 0x80140u, kPalette, kWhole, 0x50000u, 0x00080008u, 0x1C092009u, kTopLeft, kScreen, 511u, 447u, z); };
                if (!shuffle(0x0000000EA4222800ull, 896u) || !(one = palette()) || !look(0x1BFFu) || !(two = palette()))
                    return false;
                for (uint32_t i = 0u; i < 32u; ++i)
                    if (entry(one, 8u * i) >> 24 != code(31u - i))
                        return false;
                for (uint32_t i = 0u; i < 192u; ++i)
                    if (entry(two, code(i)) >> 24 != code(i + 32u))
                        return false;
                for (uint32_t z = 0x3FFu; z < 0x1BFFu; z += 0x400u)
                    if (!look(z))
                        return false;
                if (!is(kAlphaOnly | 0x80000u, 0x2000000E64022800ull, kWhole, 0x30000u, 0x00080008u, 0x1C092009u, kTopLeft, kScreen, 511u, 447u, 0x1BFFu))
                    return false;
                mask = true;
                continue;
            }
            const uint8_t *table = palette();
            if (table && mask && is(kAlphaOnly | 0x40140u, 0x2003808E65B20000ull, kSmall, 0x30000u, 0x00080008u, 0x1C082008u, kTopLeft, kSmallEnd, 255u, 255u))
            {
                // a 256 x 256 copy with the mask's shares in its alpha, blurred by two copies half a texel off, over the picture
                if (!is(0xFF00000000040140ull, 0x4080000E64020E00ull, kSmall, 0x30000u, 0x00080008u, 0x1C082008u, kTopLeft, kSmallEnd, 255u, 255u, 0xFFFFu, 0x60u) ||
                    !is(0x40160u, 0x4080000E20012800ull, kSmall, 0x30000u, 0u, 0x10001000u, kTopLeft, kSmallEnd, 255u, 255u, 0xFFFFu, 0x60u) ||
                    !is(0x40140u, 0x4080000E20012C00ull, kSmall, 0x30000u, 0u, 0x10001000u, kTopLeft, kSmallEnd, 255u, 255u, 0xFFFFu, 0x60u) ||
                    !is(kPictureColour, 0x2003808E20012800ull, kSmall, 0x30000u, 0x00100010u, 0x10101010u, kTopLeft, kScreen, 511u, 447u, 0xFFFFu, 0x60u,
                        0x356u, 0x44u))
                    return false;
                NativeScreenOp &op = ops.emplace_back();
                op.kind = kScreenDepthBlur;
                for (uint32_t i = 0u; i < 256u; ++i)
                    op.table[i] = entry(table, i < 224u ? code(i) : 8u * (i - 224u)) >> 24;
                continue;
            }
            at = first;
            const uint64_t filter = quads[at].tex1 & 0x60u; // (the depth blur's linear filter stays on: on texel centres, the same)
            if (shuffle(0x0000000EA4220E00ull, 895u, filter) && (table = palette()) != nullptr &&
                is(kPictureColour, kPalette, kTall, 0x30000u, 0x00080008u, 0x1C092009u, kTopLeft, kScreen, 511u, 447u, 0xFFFFu, filter, 0x356u, 0x44u))
            {
                NativeScreenOp &op = ops.emplace_back();
                op.kind = kScreenTone;
                for (uint32_t i = 0u; i < 256u; ++i)
                    op.table[i] = entry(table, i);
                continue;
            }
            at = first;
            const uint64_t blend = quads[at].alpha;
            if ((blend & ~0xFF00000000ull) == 0x64u && is(kPictureColour, 0x4080000A64020000ull, 0x6FC007FC00Aull, 0x30000u, 0u, 0x1C002000u, kTopLeft, kScreen,
                                                          511u, 447u, 0xFFFFu, 0x60u, 0x356u, blend))
            {
                NativeScreenOp &op = ops.emplace_back();
                op.kind = kScreenLastPicture;
                op.value = static_cast<uint32_t>(blend >> 32);
                continue;
            }
            return false;
        }
        return true;
    }

    // The glow's packets: three scratch images cleared, the bright parts picked, a blur each way, the sum over the picture.
    bool Reader::glow(std::vector<NativeScreenOp> &ops) const
    {
        constexpr uint64_t kNoZ = 0x000000013A0000F8ull, kFix = 0x8000000000ull;
        constexpr uint64_t kPick = 0x201C8u, kAcross = 0x201D0u, kDown = 0x201D8u;
        const Quad &q = quads[0];
        for (const Quad &o : quads)
            if (o.image || o.zbuf != kNoZ || o.prim != q.prim || o.frame != q.frame || o.tex0 != q.tex0 || o.test != q.test || o.alpha != q.alpha)
                return false;
        if (q.prim == 6u) // a clear: the passes start from nothing
            return quads.size() == 1u && q.colour == 0u && q.xy0 == kTopLeft && q.xy1 == 0x7A007800u && (q.frame == kPick || q.frame == kAcross || q.frame == kDown);
        if (q.prim != 0x15Cu || q.tex1 != 0u || q.clamp != 0u) // (the packets leave TEX1 and CLAMP as they are: linear, repeat)
            return false;
        NativeScreenOp op;
        if (quads.size() == 1u && q.frame == kPick && q.test == 0x3080Du && q.alpha == 0x48u && q.tex0 == 0x2000000664020E00ull && q.colour == 0x80808080u &&
            q.xy0 == kTopLeft && q.xy1 == 0x790077F0u && q.uv0 == 0x00080008u && q.uv1 == 0x1C082008u)
        {
            op.kind = kScreenGlowPick, op.value = 0x80u;
        }
        else if (quads.size() == 1u && q.frame == kPictureColour && q.tex0 == 0x20000005DC00BB00ull && q.alpha == (kFix | 0x68u) && q.xy0 == kTopLeft && q.xy1 == kScreen && q.uv0 == 0x00080008u &&
                 q.uv1 == 0x070807F8u)
        {
            op.kind = kScreenGlowAdd, op.value = q.colour & 0xFFFFFFu;
        }
        else if (((q.frame == kAcross && q.tex0 == 0x20000005DC00B900ull) || (q.frame == kDown && q.tex0 == 0x20000005DC00BA00ull)) && q.test == 0x30000u && q.alpha == (kFix | 0x68u))
        {
            const bool across = q.frame == kAcross;
            op.kind = across ? kScreenGlowBlurX : kScreenGlowBlurY;
            for (const Quad &o : quads)
            {
                // the copy moved whole pixels one way: its first corner or its texture's
                const auto along = [across](uint32_t xy) { return static_cast<int>(across ? xy & 0xFFFFu : xy >> 16); };
                const int moved = along(o.xy0) - along(kTopLeft), taken = along(o.uv0) - 8;
                const uint32_t weight = o.colour & 0xFFu, step = across ? 1u : 0x10000u;
                if (moved < 0 || taken < 0 || (moved & 15) != 0 || (taken & 15) != 0 || moved > 1024 || taken > 1024 || (o.colour & 0xFFFFFFu) != weight * 0x010101u ||
                    o.xy0 != kTopLeft + static_cast<uint32_t>(moved) * step || o.uv0 != 0x00080008u + static_cast<uint32_t>(taken) * step ||
                    o.uv1 - o.uv0 != 0x070007F0u - static_cast<uint32_t>(moved + taken) * step || o.xy1 - o.xy0 != o.uv1 - o.uv0)
                    return false;
                if (weight != 0u)
                    op.table[op.count++] = weight | static_cast<uint32_t>((taken - moved) / 16 + 128) << 8;
            }
        }
        else
            return false;
        ops.push_back(op);
        return true;
    }

    bool Reader::end(Packet &out)
    {
        out.ops.clear();
        out.after.clear();
        // (a room with no filter on: registers alone)
        if (vertices != 0u || (!quads.empty() && !((quads[0].prim & 0x200u) != 0u || quads[0].image ? filters(out.ops) : glow(out.ops))))
            return false;
        out.after.assign({0u, 0xEu});
        for (uint32_t r = 0u; r < 0x50u; ++r)
            if (((seen[r >> 6] >> (r & 63u)) & 1u) != 0u)
                out.after.insert(out.after.end(), {reg[r], r});
        out.after[0] = (out.after.size() / 2u - 1u) | 1ull << 15 | 1ull << 60; // EOP, PACKED, one register: A+D
        return true;
    }

    bool writer(uint32_t ra)
    {
        switch (ra)
        {
            case 0x2D457Cu: // func_002D4340: a movie's frame
            case 0x2999C0u: // GifPacket_closeAndQueue: the screen filters
            case 0x2FFA28u: case 0x2FA9E0u: // the heat haze (esp18) and the hits' zoom blur (esp07), the attacks' afterimages through func_002FF8A0: a fan, the copy of the picture before it
            case 0x2E8B04u: case 0x2E8EB8u: case 0x2E97D8u: case 0x2E9ABCu: // the glow (func_002E83D8, 2E8B38, 2E8EE8, 2E9808)
                return true;
            default:
                return false;
        }
    }

    void queued(uint32_t head, uint32_t tail, uint64_t headTag, uint32_t half)
    {
        const uint32_t record = draw_list::kScreenAtKick;
        draw_list::listPackets(half, &head, &tail, &headTag, 1u, draw_list::Source::Proven, &record);
        ++g_queued;
    }

    // The tag of the packet after a one-tag packet at: the list's empty links skipped. 0xFFFFFFFF: none to be had.
    static uint32_t nextPacket(const uint8_t *ram, uint32_t at)
    {
        for (uint32_t links = 0u; links < 64u; ++links)
        {
            uint64_t tag;
            std::memcpy(&tag, ram + at, 8);
            at = static_cast<uint32_t>(tag >> 32);
            if (((tag >> 28) & 7u) != 2u || (at & 15u) != 0u || at > 0x02000000u - 16u)
                break;
            std::memcpy(&tag, ram + at, 8);
            if ((tag & 0xFFFFu) != 0u)
                return at;
        }
        return 0xFFFFFFFFu;
    }

    // The next 16 bytes VIF1 gets after the packet whose last tag is at (its tags' upper halves are sent too). False: other tags
    // than cnt / next / ref.
    static bool bytesAfter(const uint8_t *ram, uint32_t at, uint8_t (&out)[16])
    {
        constexpr uint32_t kRamSize = 0x02000000u;
        uint32_t got = 0u;
        for (uint32_t tags = 0u; tags < 64u; ++tags)
        {
            uint64_t tag;
            std::memcpy(&tag, ram + at, 8);
            const uint32_t size = static_cast<uint32_t>(tag & 0xFFFFu) * 16u, id = (tag >> 28) & 7u, address = static_cast<uint32_t>(tag >> 32);
            at = id == 2u ? address : id == 1u ? at + 16u + size : at + 16u;
            if (id < 1u || id > 3u || (at & 15u) != 0u || at > kRamSize - 16u)
                return false;
            std::memcpy(&tag, ram + at, 8);
            const uint32_t data = ((tag >> 28) & 7u) == 3u ? static_cast<uint32_t>(tag >> 32) : at + 16u;
            std::memcpy(out + got, ram + at + 8u, 8), got += 8u;
            if (got != 16u && (tag & 0xFFFFu) != 0u)
            {
                if (data > kRamSize - 16u)
                    return false;
                std::memcpy(out + got, ram + data, 8), got += 8u;
            }
            if (got == 16u)
                return true;
        }
        return false;
    }

    // A glow packet: one tag, its VIF codes among its data (0, 0, 0 or FLUSH, DIRECT). Its last DIRECT is a quadword too long:
    // the GIF takes the next packet's first 16 bytes, VIF NOPs, as one more register (PRIM). Without the packet they are NOPs.
    static bool walkInline(const uint8_t *ram, uint32_t head, Reader &reader)
    {
        uint64_t tag[2];
        std::memcpy(tag, ram + head, 16);
        const uint32_t size = static_cast<uint32_t>(tag[0] & 0xFFFFu) * 16u, data = head + 16u;
        if (((tag[0] >> 28) & 7u) != 2u || tag[1] != 0u || data + size > 0x02000000u)
            return false;
        for (uint32_t at = 0u; at != size;)
        {
            uint32_t code[4];
            std::memcpy(code, ram + data + at, 16), at += 16u;
            const uint32_t bytes = (code[3] & 0xFFFFu) * 16u;
            if (code[0] != 0u || code[1] != 0u || (code[2] != 0u && code[2] != 0x11000000u) || (code[3] & 0xFFFF0000u) != 0x50000000u || bytes > 1024u)
                return false;
            if (bytes <= size - at)
            {
                if (!reader.direct(ram + data + at, bytes))
                    return false;
                at += bytes;
                continue;
            }
            uint8_t whole[1024], after[16];
            constexpr uint8_t kNops[16] = {};
            if (bytes != size - at + 16u || !bytesAfter(ram, head, after) || std::memcmp(after, kNops, 16) != 0)
                return false;
            std::memcpy(whole, ram + data + at, bytes - 16u);
            std::memcpy(whole + bytes - 16u, after, 16);
            return reader.direct(whole, bytes);
        }
        return true;
    }

    // A packet of func_002FF8A0's (an afterimage, ev40's haze: func_002FF748's). The heat haze: a puff (a fan around its
    // middle, which lays the half-size copy of the picture over it, most in the middle, nothing at the edge), or the copy the game makes of the whole picture before each. Only where and how strong a puff is counts
    // here: the haze itself is our own (native_screen.glsl). A heavy hit's zoom blur (esp07, func_002E9D48): the same fan over the whole
    // screen, one colour, its texture the copy or the last shown picture. Any other fan of either picture, in the world at its own depth
    // or on the screen: an attack's afterimage (the last shown picture, at the same place), an impact that bends what is behind it, the
    // cutscenes' whole-screen ones.
    enum class Haze { No, Puff, Copy, Zoom, Fan, Other };
    static bool zoomLayer(const uint8_t *ram, uint32_t at, NativeScreenOp *op)
    {
        uint64_t q[2];
        const auto is = [&](uint32_t offset, uint64_t low, uint64_t high) { std::memcpy(q, ram + at + offset, 16); return q[0] == low && q[1] == high; };
        const bool last = is(0x80u, kShownPicture, 6u), added = is(0x70u, 0x8000000048ull, 0x42u);
        if ((!last && !is(0x80u, 0x2000000620113C00ull, 6u)) || (!added && !is(0x70u, 0x8000000044ull, 0x42u)) || !is(0x20u, 0u, 8u) ||
            !is(0x30u, 0x5000Cu, 0x47u) || !is(0x40u, 0x13A0000F8ull, 0x4Eu) || !is(0x50u, kPictureColour, 0x4Cu) || !is(0x60u, 0x80u, 0x3Bu) ||
            !is(0x1B0u, 0x3A0000F8u, 0x4Eu) || !is(0x1C0u, kPicture, 0x4Cu))
            return false;
        uint32_t xy[6], colour[6];
        float st[6][2];
        for (uint32_t i = 0u; i < 6u; ++i) // ST, RGBAQ, XYZ2 each: the middle, four corners, the first again
        {
            uint64_t v[6];
            std::memcpy(v, ram + at + 0x90u + i * 0x30u, 48);
            if (v[1] != 2u || v[3] != 1u || v[5] != 5u || v[2] >> 32 != 0x3F800000u || v[4] >> 32 != 0xFFF0u)
                return false;
            std::memcpy(st[i], &v[0], 8);
            colour[i] = static_cast<uint32_t>(v[2]), xy[i] = static_cast<uint32_t>(v[4]);
            if (colour[i] != colour[0])
                return false;
        }
        // The game puts everything a pixel (0.002) down and right, which makes up for its half-size copy sitting a pixel up and left:
        // the middle stays where it is, the edges come from as far inside the picture all around. Kept exactly centred here.
        const float inset = st[1][0] - 0.002f;
        const auto same = [](float a, float b) { return a - b < 0.0005f && b - a < 0.0005f; };
        const uint32_t x = (xy[0] & 0xFFFFu) - (kTopLeft & 0xFFFFu), y = (xy[0] >> 16) - (kTopLeft >> 16);
        if (xy[1] != kTopLeft || xy[2] != ((kTopLeft & 0xFFFF0000u) | (kScreen & 0xFFFFu)) || xy[3] != kScreen ||
            xy[4] != ((kScreen & 0xFFFF0000u) | (kTopLeft & 0xFFFFu)) || xy[5] != xy[1] || x > 512u * 16u || y > 448u * 16u || !(inset > -0.001f && inset < 0.25f) ||
            !same(st[1][1], st[1][0]) || !same(st[2][0], 1.002f - inset) || !same(st[2][1], st[1][1]) || !same(st[3][0], st[2][0]) || !same(st[3][1], 0.877f - inset) ||
            !same(st[4][0], st[1][0]) || !same(st[4][1], st[3][1]) || colour[0] >> 24 > 0x80u || (colour[0] & 0xFFu) > 0x80u || (colour[0] >> 8 & 0xFFu) > 0x80u ||
            (colour[0] >> 16 & 0xFFu) > 0x80u)
            return false;
        // (the middle's own texture place is cut to a whole pixel, or a frame old: within a few pixels of it)
        if (!(st[0][0] * 512.0f - static_cast<float>(x) / 16.0f < 4.0f && st[0][0] * 512.0f - static_cast<float>(x) / 16.0f > -4.0f &&
              st[0][1] * 512.0f - static_cast<float>(y) / 16.0f < 4.0f && st[0][1] * 512.0f - static_cast<float>(y) / 16.0f > -4.0f))
            return false;
        if (op)
        {
            // (the last picture is zoomed again every frame: by less, the streak as long)
            const float step = last && !added ? frameStep(ram) : 1.0f, pixels = std::max(inset, 0.0f) * 512.0f * step;
            op->kind = kScreenZoom, op->value = (colour[0] & 0xFFFFFFu) | lastShare(colour[0] >> 24, step) << 24, op->count = (last ? 1u : 0u) | (added ? 2u : 0u);
            op->table[0] = x | y << 16;
            std::memcpy(&op->table[1], &pixels, 4);
        }
        return true;
    }
    // 14 words: ps2_native_screen.h kScreenFan. last: its texture is the last shown picture; added: not blended.
    static bool pictureFan(const uint8_t *ram, uint32_t at, uint32_t *fan, bool &last, bool &added)
    {
        uint64_t q[2];
        const auto is = [&](uint32_t offset, uint64_t low, uint64_t high) { std::memcpy(q, ram + at + offset, 16); return q[0] == low && q[1] == high; };
        last = is(0x80u, kShownPicture, 6u), added = is(0x70u, 0x8000000048ull, 0x42u);
        if ((!last && !is(0x80u, 0x2000000620113C00ull, 6u)) || (!added && !is(0x70u, 0x8000000044ull, 0x42u)) || !is(0x20u, 0u, 8u) ||
            !is(0x30u, 0x5000Cu, 0x47u) || !is(0x40u, 0x13A0000F8ull, 0x4Eu) || !is(0x50u, kPictureColour, 0x4Cu) || !is(0x60u, 0x80u, 0x3Bu) ||
            !is(0x1B0u, 0x3A0000F8u, 0x4Eu) || !is(0x1C0u, kPicture, 0x4Cu))
            return false;
        uint32_t xy[6], z[6], colour[6], from[6], depth[6];
        bool bent = false;
        for (uint32_t i = 0u; i < 6u; ++i) // ST, RGBAQ, XYZ2 each: the middle, four corners, the first again
        {
            uint64_t v[6];
            std::memcpy(v, ram + at + 0x90u + i * 0x30u, 48);
            float st[2], w;
            depth[i] = static_cast<uint32_t>(v[2] >> 32);
            std::memcpy(st, &v[0], 8), std::memcpy(&w, &depth[i], 4);
            const uint32_t x = (static_cast<uint32_t>(v[4]) - (kTopLeft & 0xFFFFu)) & 0xFFFFu, y = static_cast<uint32_t>(v[4] & 0xFFFF0000u) - (kTopLeft & 0xFFFF0000u);
            colour[i] = static_cast<uint32_t>(v[2]), z[i] = static_cast<uint32_t>(v[4] >> 32), xy[i] = x | y;
            if (v[1] != 2u || v[3] != 1u || v[5] != 5u || !(w > 0.0f) || (colour[i] & 0xFFu) > 0x80u || (colour[i] >> 8 & 0xFFu) > 0x80u || (colour[i] >> 16 & 0xFFu) > 0x80u ||
                (colour[i] >> 24) > 0x80u)
                return false;
            // how far from the vertex its part of the picture lies; the game rounds that up to a pixel: half of one taken off
            const float dx = st[0] / w * 512.0f - static_cast<float>(static_cast<int16_t>(x)) / 16.0f - 0.5f;
            const float dy = st[1] / w * 512.0f - static_cast<float>(static_cast<int16_t>(y >> 16)) / 16.0f - 0.5f;
            if (!(dx > -1000.0f && dx < 1000.0f && dy > -1000.0f && dy < 1000.0f))
                return false;
            bent |= dx < -0.75f || dx > 0.75f || dy < -0.75f || dy > 0.75f;
            from[i] = (static_cast<uint32_t>(static_cast<int32_t>(dx * 16.0f)) & 0xFFFFu) | static_cast<uint32_t>(static_cast<int32_t>(dy * 16.0f)) << 16;
        }
        for (uint32_t i = 1u; i < 6u; ++i)
            if (z[i] != z[1] || colour[i] != colour[1] || depth[i] != depth[0])
                return false;
        if (xy[5] != xy[1] || ((colour[0] ^ colour[1]) & 0xFFFFFFu) != 0u || z[0] > 0xFFFFu || z[1] > 0xFFFFu)
            return false;
        if (fan)
        {
            std::memcpy(fan, xy, 20);
            for (uint32_t i = 0u; i < 5u; ++i)
                fan[5u + i] = bent ? from[i] : 0u;
            fan[10] = z[0] | z[1] << 16, fan[11] = colour[0] & 0xFFFFFFu, fan[13] = 0u;
            const float step = last && !added ? frameStep(ram) : 1.0f;
            fan[12] = lastShare(colour[0] >> 24, step) | lastShare(colour[1] >> 24, step) << 8;
        }
        return true;
    }
    bool pictureFan(const uint8_t *packet)
    {
        uint64_t q[4], tex0;
        std::memcpy(q, packet, 32), std::memcpy(&tex0, packet + 0x80u, 8);
        return (q[0] & 0xFFFFu) == 0x1Cu && q[1] == 0x5000001C00000000ull && q[2] == 0x102EC0000000801Bull && q[3] == 0xEu &&
               (tex0 == kShownPicture || tex0 == 0x2000000620113C00ull);
    }
    static Haze puffPacket(const uint8_t *ram, uint32_t at, uint32_t (&puff)[6], float *bend)
    {
        uint64_t q[2];
        const auto qword = [&](uint32_t offset) { std::memcpy(q, ram + at + offset, 16); return q[0]; };
        const auto is = [&](uint32_t offset, uint64_t low, uint64_t high) { qword(offset); return q[0] == low && q[1] == high; };
        if (at > 0x02000000u - 0x3D0u)
            return Haze::No;
        const uint32_t words = static_cast<uint32_t>(qword(0u)) & 0xFFFFu;
        if (words == 0x3Cu && q[1] == 0u) // (a quadword too long, as the glow's: its last one is whatever lies behind it)
            return is(0x20u, 0x1000000000008004ull, 0xEu) && is(0x30u, 0xFF000000000401E0ull, 0x4Cu) && is(0x40u, 0x13A0000F8ull, 0x4Eu) &&
                           is(0x50u, 0x30000u, 0x47u) && is(0x60u, 0x8000000044ull, 0x42u) && is(0x90u, 0x116u, 0x2000000664020E00ull) &&
                           is(0x3A0u, kPicture, 0x4Cu) && is(0x3B0u, 0x3A0000F8u, 0x4Eu) ?
                       Haze::Copy : Haze::No;
        if (words != 0x1Cu || q[1] != 0x5000001C00000000ull || !is(0x10u, 0x102EC0000000801Bull, 0xEu))
            return Haze::No;
        uint32_t edge = 0u;
        for (uint32_t i = 0u; i < 6u; ++i) // ST, RGBAQ, XYZ2 each: the middle, four corners, the first again
        {
            const uint64_t colour = qword(0xA0u + i * 0x30u), rgb = colour & 0xFFFFFFu;
            const bool plain = q[1] == 1u && (rgb == 0x808080u || rgb == 0x7F7F7Fu);
            const uint64_t xyz = qword(0xB0u + i * 0x30u);
            if (!plain || q[1] != 5u || xyz >> 32 != kHazeDepth)
                return Haze::Other;
            if (i == 0u)
                puff[5] = static_cast<uint32_t>(colour >> 24) & 0xFFu;
            else
                edge |= static_cast<uint32_t>(colour >> 24) & 0xFFu;
            const uint32_t x = (static_cast<uint32_t>(xyz) - (kTopLeft & 0xFFFFu)) & 0xFFFFu, y = static_cast<uint32_t>(xyz & 0xFFFF0000u) - (kTopLeft & 0xFFFF0000u);
            if (i < 5u)
                puff[i] = x | y;
        }
        int32_t left = INT16_MAX, right = INT16_MIN;
        for (uint32_t i = 1u; i < 5u; ++i)
            left = std::min<int32_t>(left, static_cast<int16_t>(puff[i])), right = std::max<int32_t>(right, static_cast<int16_t>(puff[i]));
        if (bend) // its first corner's distance from the middle, and how far the copy is shifted there against the middle, in PS2 pixels
        {
            float st[2][2];
            std::memcpy(st[0], ram + at + 0x90u, 8), std::memcpy(st[1], ram + at + 0xC0u, 8);
            const auto half = [](uint32_t v, uint32_t i) { return static_cast<float>(static_cast<int16_t>(v >> (i * 16u))) / 16.0f; };
            const float x = half(puff[1], 0u) - half(puff[0], 0u), y = half(puff[1], 1u) - half(puff[0], 1u);
            bend[0] += std::hypot(x, y);
            bend[1] += std::hypot((st[1][0] - st[0][0]) * 512.0f - x, (st[1][1] - st[0][1]) * 512.0f - y);
        }
        // (the widest haze puff is ~190 pixels, the others 600 and up)
        return edge == 0u && right - left < 300 * 16 && is(0x30u, 0x5000Cu, 0x47u) && is(0x50u, kPictureColour, 0x4Cu) && is(0x70u, 0x8000000044ull, 0x42u) &&
                       (is(0x80u, 0x2000000620113C00ull, 6u) || is(0x80u, kShownPicture, 6u)) && is(0x1C0u, kPicture, 0x4Cu) ?
                   Haze::Puff : Haze::Other;
    }

    static Haze hazePacket(const uint8_t *ram, uint32_t at, uint32_t (&puff)[6], float *bend = nullptr)
    {
        bool last, added;
        const Haze kind = puffPacket(ram, at, puff, bend);
        return kind != Haze::Other ? kind : zoomLayer(ram, at, nullptr) ? Haze::Zoom : pictureFan(ram, at, nullptr, last, added) ? Haze::Fan : Haze::Other;
    }

    // The next haze packet behind one, past a few billboards (dust among the puffs: drawn after the haze then).
    static uint32_t nextHaze(const uint8_t *ram, uint32_t at)
    {
        for (uint32_t billboards = 0u; billboards < 32u; ++billboards)
        {
            at = nextPacket(ram, at);
            uint64_t tag[2] = {};
            if (at <= 0x02000000u - 16u)
                std::memcpy(tag, ram + at, 16);
            if ((tag[0] & 0x7000FFFFu) != 0x20000017u || tag[1] != 0x5000001700000000ull)
                break;
        }
        return at;
    }

    // The registers a fan packet, then a copy behind it (0: none), leave set.
    static void leaveSet(const uint8_t *ram, uint32_t last, uint32_t copy, Packet &out)
    {
        out.after = {0x1000000000008000ull, 0xEull};
        const auto leaves = [&](uint32_t packet, std::initializer_list<uint32_t> offsets) {
            for (const uint32_t offset : offsets)
            {
                uint64_t q[2];
                std::memcpy(q, ram + packet + offset, 16);
                out.after.insert(out.after.end(), {q[0], q[1]});
            }
        };
        out.after.insert(out.after.end(), {0x5Dull, 0ull});
        leaves(last, {0x20u, 0x30u, 0x60u, 0x70u, 0x80u, 0x1B0u, 0x1C0u});
        if (copy != 0u)
        {
            out.after.insert(out.after.end(), {0x116ull, 0ull, 0x2000000664020E00ull, 6ull});
            leaves(copy, {0x50u, 0x60u, 0x3A0u, 0x3B0u});
        }
        out.after[0] |= out.after.size() / 2u - 1u;
    }

    // The packet's puffs and those of every haze packet behind it, as one effect: one copy of the picture for all.
    static bool haze(const uint8_t *ram, uint32_t head, Packet &out)
    {
        out.ops.clear(), out.after.clear();
        g_taken.clear(), g_takenAt = 0u;
        uint32_t last = 0u, copy = 0u, puffs = 0u, puff[6] = {};
        bool copied = false; // the last one taken is a copy
        float bend[2] = {}, one[2];
        for (uint32_t at = head; puffs < 1024u;)
        {
            one[0] = one[1] = 0.0f;
            const Haze kind = hazePacket(ram, at, puff, one);
            if (kind != Haze::Puff && kind != Haze::Copy)
            {
                if (kind != Haze::No && copied) // the next draw's
                    g_taken.pop_back(), copied = false, --g_copies;
                break;
            }
            if (kind == Haze::Puff)
            {
                if (puffs % 42u == 0u)
                {
                    if (puffs != 0u)
                        out.ops.back().value = 1u;
                    out.ops.emplace_back().kind = kScreenHaze;
                }
                std::memcpy(out.ops.back().table + 6u * out.ops.back().count++, puff, 24);
                ++puffs, last = at;
                bend[0] += one[0], bend[1] += one[1];
            }
            else
                ++g_copies, copy = at;
            copied = kind == Haze::Copy;
            if (at != head)
                g_taken.push_back(at);
            else if (copied && hazePacket(ram, nextHaze(ram, at), puff) != Haze::Puff)
            {
                --g_copies;
                return false;
            }
            at = nextHaze(ram, at);
        }
        if (puffs == 0u)
            return false;
        g_puffs += puffs;
        // ev40's puffs only lay the last shown picture over the new one, unbent: they get ev5f's bend (2.17 pixels at 42)
        const float bent = bend[0] > 0.0f ? bend[1] / bend[0] : 0.0f;
        out.ops.back().pad = static_cast<uint32_t>(std::min(bent < 0.01f ? 0.051f : bent, 0.15f) * 65536.0f);
        leaveSet(ram, last, copied ? copy : 0u, out);
        return true;
    }

    // The zoom blur's layers and the other fans in a row, each from the picture the one before it left: the copies between them are the
    // passes' own.
    static bool layers(const uint8_t *ram, uint32_t head, Packet &out)
    {
        out.ops.clear(), out.after.clear();
        g_taken.clear(), g_takenAt = 0u;
        uint32_t last = 0u, taken = 0u, puff[6];
        for (uint32_t at = head; taken < 256u; at = nextPacket(ram, at))
        {
            const Haze kind = hazePacket(ram, at, puff);
            if (kind == Haze::Copy)
            {
                // only with the layer it is for (a puff's, or one the GS draws, stays)
                const Haze next = hazePacket(ram, nextPacket(ram, at), puff);
                if (next != Haze::Zoom && next != Haze::Fan)
                    break;
                ++g_copies;
            }
            else if (kind == Haze::Zoom)
            {
                NativeScreenOp &op = out.ops.emplace_back();
                zoomLayer(ram, at, &op);
                if (op.value >> 24 == 0u) // faded out
                    out.ops.pop_back();
                last = at, ++g_zooms;
            }
            else if (kind == Haze::Fan)
            {
                uint32_t fan[kScreenFanWords];
                bool shown, added;
                pictureFan(ram, at, fan, shown, added);
                const uint32_t value = (shown ? 1u : 0u) | (added ? 2u : 0u);
                if (out.ops.empty() || out.ops.back().kind != kScreenFan || !shown || out.ops.back().value != value || out.ops.back().count == 18u)
                    out.ops.emplace_back().kind = kScreenFan, out.ops.back().value = value;
                NativeScreenOp &op = out.ops.back();
                std::memcpy(op.table + kScreenFanWords * op.count++, fan, sizeof(fan));
                last = at, ++g_fans;
            }
            else
                break;
            if (at != head)
                g_taken.push_back(at);
            ++taken;
        }
        if (last == 0u)
            return false;
        leaveSet(ram, last, 0u, out);
        return true;
    }

    // A movie's frame (cMovie's track: func_002D45B0 builds the packet, func_002D4340 points it at the decoder's picture): an upload
    // for every 16 pixels of its width, then one sprite over the whole screen.
    static bool movie(const uint8_t *ram, uint32_t head, uint32_t tail, Packet &out)
    {
        constexpr uint32_t kRamSize = 0x02000000u, kColumn = 0x60u, kSprite = 0x120u;
        if (tail > kRamSize - 16u || tail < head + 0x40u + kColumn + kSprite || (tail - head - 0x40u - kSprite) % kColumn != 0u)
            return false;
        uint32_t at = head;
        uint64_t q[2];
        const auto next = [&] { std::memcpy(q, ram + at, 16), at += 16u; };
        const auto is = [&](uint64_t low, uint64_t high) { next(); return q[0] == low && q[1] == high; };
        const uint32_t columns = (tail - head - 0x40u - kSprite) / kColumn, w = columns * 16u;
        if (!is(0x10000003u, 0x5000000311000000ull) || !is(0x1000000000008002ull, 0xEu) || !is(0x2800ull << 32 | static_cast<uint64_t>(w / 64u) << 48, 0x50u))
            return false;
        next();
        const uint32_t h = static_cast<uint32_t>(q[0] >> 32), quads = h * 4u;
        if (q[1] != 0x52u || static_cast<uint32_t>(q[0]) != 16u || h == 0u || h > 512u || w > 1024u || (w & 63u) != 0u)
            return false;
        uint32_t pixels = 0u;
        for (uint32_t i = 0u; i < columns; ++i)
        {
            if (!is(0x10000004u, 0x5000000411000000ull) || !is(0x1000000000008002ull, 0xEu) || !is(static_cast<uint64_t>(i * 16u) << 32, 0x51u) || !is(0u, 0x53u) ||
                !is(quads | 0x8000u | 2ull << 58, 0u))
                return false;
            next();
            const uint32_t from = static_cast<uint32_t>(q[0] >> 32);
            if (i == 0u)
                pixels = from;
            if (static_cast<uint32_t>(q[0]) != (0x30000000u | quads) || q[1] != static_cast<uint64_t>(0x50000000u | quads) << 32 || from != pixels + i * h * 64u)
                return false;
        }
        if ((pixels & 15u) != 0u || pixels > kRamSize || kRamSize - pixels < w * h * 4u || !is(0x10000002u, 0x5000000200000000ull) || !is(0x1000000000008001ull, 0xEu) ||
            !is(0xFFu, 0x3Fu) || !is(0x1000000Eu, 0x5000000E11000000ull) || !is(0x1000000000000007ull, 0xEu) || !is(0xFFu, 0x3Fu))
            return false;
        out.ops.clear();
        out.after = {0x1000000000008009ull, 0xEull, 0x156ull, 0ull};
        constexpr uint64_t kAny = ~0ull, kState[8][2] = {{0x44u, 0x42u}, {0x3000Du, 0x47u}, {5u, 8u}, {kAny, 6u}, {0x60u, 0x14u}, {0x8000u, 0x3Bu}, {0x10AB400000008005ull, 0xEu}, {0x180808080ull, 1u}};
        for (const auto &s : kState)
        {
            next();
            if (q[1] != s[1] || (s[0] != kAny && q[0] != s[0]))
                return false;
            if (s[1] != 0xEu)
                out.after.insert(out.after.end(), {q[0], q[1]});
        }
        if (!is(0u, 3u))
            return false;
        next();
        const uint64_t z = q[0] >> 32;
        if (q[1] != 0xDu || static_cast<uint32_t>(q[0]) != kTopLeft || z > 0xFFFFu || !is(w * 16u | static_cast<uint64_t>(h * 16u) << 16, 3u) || !is(kScreen | z << 32, 5u))
            return false;
        out.after.insert(out.after.end(), {0ull, 3ull});
        g_movieSerial = g_movieSerial % 0xFFFFFFFFu + 1u;
        MovieFrame &frame = g_movie[g_movieSerial % 4u];
        frame.serial.store(0u, std::memory_order_release);
        frame.pixels.assign(ram + pixels, ram + pixels + w * h * 4u);
        frame.serial.store(g_movieSerial, std::memory_order_release);
        out.movie = g_movieSerial, out.size = w | h << 16, out.depth = static_cast<uint32_t>(z) | static_cast<uint32_t>(hud::filmShape(ram) * 0x7FFF) << 16;
        return true;
    }
    static void sendMovie(PS2Memory &memory, const Packet &packet)
    {
        const MovieFrame &frame = g_movie[packet.movie % 4u];
        const uint32_t columns = (packet.size & 0xFFFFu) / 16u, bytes = (packet.size >> 16) * 64u;
        thread_local std::vector<uint8_t> side;
        thread_local std::vector<NativeDrawVertex> units;
        for (uint32_t first = 0u; first < columns; first += kScreenMovieColumns)
        {
            if (frame.serial.load(std::memory_order_acquire) != packet.movie)
            {
                g_late.fetch_add(1u, std::memory_order_relaxed);
                return;
            }
            const uint32_t n = std::min(columns - first, kScreenMovieColumns);
            const uint32_t head[4] = {kScreenMovie, packet.size, first | n << 16, packet.depth | (first + n == columns ? 0x80000000u : 0u)};
            NativeDraw draw;
            draw.program = kNativeDrawScreen, draw.packetOmitted = true;
            draw.count = std::max(kNativeDrawScreenUnits, static_cast<uint32_t>((sizeof(head) + n * bytes + sizeof(NativeDrawVertex) - 1u) / sizeof(NativeDrawVertex)));
            units.resize(draw.count);
            std::memcpy(static_cast<void *>(units.data()), head, sizeof(head));
            std::memcpy(reinterpret_cast<uint8_t *>(units.data()) + sizeof(head), frame.pixels.data() + first * bytes, n * bytes);
            draw.vertices = units.data();
            side.clear();
            appendNativeDrawPacket(side, draw);
            memory.submitGifPacket(GifPathId::Path2, side.data(), static_cast<uint32_t>(side.size()));
        }
        g_movieSent.fetch_add(1u, std::memory_order_relaxed);
    }

    bool drawn() { return g_enabled && gsPcsx2NativeOn(); }

    uint32_t recordAt(const uint8_t *ram, uint32_t head, uint32_t tail)
    {
        if (!ram || !drawn()) // (Direct3D 11, or Vulkan that fell back to it: the GS's own)
            return 0u;
        if (g_takenAt < g_taken.size() && g_taken[g_takenAt] == head)
        {
            ++g_takenAt;
            return kNothing;
        }
        uint32_t puff[6];
        const Haze kind = head == tail ? hazePacket(ram, head, puff) : Haze::No;
        if (kind == Haze::Other)
        {
            ++g_others;
            return 0u;
        }
        g_serial = g_serial % 0x3FFFFFFEu + 1u;
        Record &r = g_records[g_serial % kRecords];
        r.serial.store(0u, std::memory_order_release);
        Reader reader;
        uint64_t codes;
        std::memcpy(&codes, ram + head + 8u, 8);
        r.packet.movie = 0u;
        if (head != tail && movie(ram, head, tail, r.packet))
        {
            // its pixels are copied, its registers noted
        }
        else if (kind != Haze::No)
        {
            const Haze layer = kind == Haze::Copy ? hazePacket(ram, nextPacket(ram, head), puff) : kind;
            if (!(layer == Haze::Zoom || layer == Haze::Fan ? layers(ram, head, r.packet) : haze(ram, head, r.packet)))
                return 0u;
        }
        else if (!(head == tail && codes == 0u ? walkInline(ram, head, reader) :
                                            walkDirects(ram, head, tail, [&](uint32_t at, uint32_t size) { return reader.direct(ram + at, size); })) ||
            !reader.end(r.packet))
        {
            ++g_unread;
            return 0u;
        }
        for (NativeScreenOp &op : r.packet.ops)
            if (op.kind == kScreenLastPicture)
                op.value = lastShare(op.value, frameStep(ram));
        r.serial.store(g_serial, std::memory_order_release);
        ++g_read;
        return g_serial | kRecord;
    }

    void appendOp(std::vector<uint8_t> &out, const NativeScreenOp &op, bool packetFollows)
    {
        NativeDrawVertex units[kNativeDrawScreenUnits] = {};
        std::memcpy(units, &op, sizeof(op));
        NativeDraw draw;
        draw.program = kNativeDrawScreen, draw.count = kNativeDrawScreenUnits, draw.packetOmitted = !packetFollows, draw.vertices = units;
        appendNativeDrawPacket(out, draw);
    }

    bool replace(PS2Memory &memory, uint32_t record)
    {
        const uint32_t serial = record & ~kRecord;
        if (record == kNothing)
            return true;
        const Record &r = g_records[serial % kRecords];
        if (r.serial.load(std::memory_order_acquire) != serial)
        {
            g_late.fetch_add(1u, std::memory_order_relaxed);
            return false;
        }
        if (r.packet.movie != 0u)
            sendMovie(memory, r.packet);
        thread_local std::vector<uint8_t> side;
        for (const NativeScreenOp &op : r.packet.ops)
        {
            side.clear();
            appendOp(side, op);
            memory.submitGifPacket(GifPathId::Path2, side.data(), static_cast<uint32_t>(side.size()));
        }
        memory.submitGifPacket(GifPathId::Path2, reinterpret_cast<const uint8_t *>(r.packet.after.data()), static_cast<uint32_t>(r.packet.after.size() * 8u));
        g_sent.fetch_add(1u, std::memory_order_relaxed);
        return true;
    }

    // The game's two packets between frames, always the same but for a colour: func_0030B870's, which copies the finished picture to
    // the shown one (GIF DMA, 0x752D80), and libgs's draw environment with its clear (sceGsSwapDBuff, 0x747710 / 0x747880).
    static bool betweenFrames(const uint8_t *data, uint32_t size, std::vector<uint8_t> &out)
    {
        constexpr uint64_t kAny = ~0ull;
        static constexpr uint64_t kShow[30][2] = {
            {0x100000000000801Dull, 0xEu}, {0x80000u, 0x4Du}, {0u, 0x3Fu}, {0u, 0x15u}, {0u, 0x49u}, {0x8000000029ull, 0x43u}, {0x30000u, 0x48u},
            {0x664020E00ull, 7u}, {0x316u, 0u}, {kAny, 1u}, {0x720000007000ull, 0x19u}, {0x1BF000001FF0000ull, 0x41u}, {0x80008u, 3u},
            {0x10072007000ull, 4u}, {0x1C082008u, 3u}, {0x1008E009000ull, 4u}, {0x356u, 0u}, {kAny, 1u}, {0x1BF000001FF0000ull, 0x41u},
            {0x80008u, 3u}, {0x10071F07000ull, 4u}, {0x1C082008u, 3u}, {0x1008DF09000ull, 4u}, {0x1BF000001FF0000ull, 0x41u}, {0x80008u, 3u},
            {0x10072107000ull, 4u}, {0x1C082008u, 3u}, {0x1008E109000ull, 4u}, {0x50000u, 0x48u}, {0u, 0u}};
        static constexpr uint64_t kClear[23][2] = {
            {0x1000000000008016ull, 0xEu}, {kPicture, 0x4Cu}, {0xA0000F8u, 0x4Eu}, {0x720000007000ull, 0x18u}, {0x1BF000001FF0000ull, 0x40u}, {1u, 0x1Au},
            {1u, 0x46u}, {0u, 0x45u}, {0x50000u, 0x47u}, {kPicture, 0x4Du}, {0xA0000F8u, 0x4Fu}, {0x720000007000ull, 0x19u}, {0x1BF000001FF0000ull, 0x41u},
            {1u, 0x1Au}, {1u, 0x46u}, {0u, 0x45u}, {0x50000u, 0x48u}, {0x30000u, 0x47u}, {6u, 0u}, {kAny, 1u}, {kTopLeft, 5u}, {kScreen, 5u}, {0x50000u, 0x47u}};
        const bool show = size == sizeof(kShow);
        if ((!show && size != sizeof(kClear)) || !drawn())
            return false;
        const uint64_t(*const like)[2] = show ? kShow : kClear;
        uint64_t packet[30][2], after[31][2] = {{0x1000000000008000ull, 0xEu}};
        std::memcpy(packet, data, size);
        uint32_t colours[2] = {}, n = 0u, left = 0u;
        for (uint32_t i = 0u; i < size / 16u; ++i)
        {
            if (packet[i][1] != like[i][1] || (like[i][0] != kAny && packet[i][0] != like[i][0]))
            {
                g_framesOther.fetch_add(1u, std::memory_order_relaxed);
                return false;
            }
            if (like[i][0] == kAny)
                colours[n++] = static_cast<uint32_t>(packet[i][0]);
            if (i != 0u && packet[i][1] != 4u && packet[i][1] != 5u) // the registers it leaves; no vertices
                std::memcpy(after[++left], packet[i], 16);
        }
        NativeScreenOp op;
        op.kind = show ? kScreenShow : kScreenClear, op.value = show ? colours[0] & 0xFFu : colours[0], op.count = size / 16u;
        if (show && (op.value > 0x80u || colours[0] != (0x80000000u | op.value * 0x010101u) || colours[1] != (0x80000000u | (0x80u - op.value) / 2u * 0x010101u)))
        {
            g_framesOther.fetch_add(1u, std::memory_order_relaxed);
            return false;
        }
        std::memcpy(op.table, data, size);
        after[0][0] |= left;
        out.clear();
        appendOp(out, op, true); // the registers
        out.insert(out.end(), reinterpret_cast<const uint8_t *>(after), reinterpret_cast<const uint8_t *>(after + left + 1u));
        g_frames.fetch_add(1u, std::memory_order_relaxed);
        return true;
    }

    void enable(bool on)
    {
        g_enabled = on && effect_draws::g_enabled;
        g_path3Filter.store(g_enabled ? betweenFrames : nullptr, std::memory_order_release);
    }

#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file)
    {
        std::fprintf(file, "screen effects: records %s, packets queued %llu, read at the kick %llu, another shape (run as packets) %llu, sent %llu "
                           "(overwritten before they ran %llu), haze puffs %llu, zoom layers %llu (copies left out %llu), other fans %llu (the GS's: %llu), between frames %llu (another shape %llu), movie frames %llu\n",
                     g_enabled ? "on" : "off", static_cast<unsigned long long>(g_queued), static_cast<unsigned long long>(g_read),
                     static_cast<unsigned long long>(g_unread), static_cast<unsigned long long>(g_sent.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(g_late.load(std::memory_order_relaxed)), static_cast<unsigned long long>(g_puffs),
                     static_cast<unsigned long long>(g_zooms), static_cast<unsigned long long>(g_copies),
                     static_cast<unsigned long long>(g_fans), static_cast<unsigned long long>(g_others),
                     static_cast<unsigned long long>(g_frames.load(std::memory_order_relaxed)), static_cast<unsigned long long>(g_framesOther.load(std::memory_order_relaxed)), static_cast<unsigned long long>(g_movieSent.load(std::memory_order_relaxed)));
    }
#endif
}
