#include "kamite/native/hud_draws.h"

#include "kamite/native/draw_list.h"
#include "kamite/native/effect_draws.h"

#include <cstring>

namespace kamite::native::hud_draws
{
    bool g_enabled = false;

    namespace
    {
        constexpr uint32_t kRamSize = 0x02000000u;
        uint64_t g_queued = 0u, g_read = 0u, g_unread = 0u, g_deepZ = 0u;

        // One of the packet's two uploads (0xB0 bytes, func_0015DDF8 / 0x15E510 / 0x15E708 / 0x15E8B8): BITBLTBUF, TRXPOS,
        // TRXREG, TRXDIR and the IMAGE tag, the data by REF, TEXFLUSH.
        bool readUpload(const uint8_t *ram, const uint8_t *p, effect_draws::Upload &u)
        {
            uint64_t w[22];
            std::memcpy(w, p, sizeof(w));
            const uint64_t qwc = w[12] & 0x7FFFu; // the IMAGE tag's NLOOP
            const uint64_t data = w[14] >> 32;
            if (w[0] != 0x10000006u || w[1] != 0x5000000611000000ull || (w[2] & ~0x8000ull) != 0x1000000000000004ull || w[3] != 0xEu ||
                w[5] != 0x50u || w[7] != 0x51u || w[9] != 0x52u || w[10] != 0u || w[11] != 0x53u || ((w[12] >> 58) & 3u) != 2u || qwc == 0u ||
                static_cast<uint32_t>(w[14]) != (0x30000000u | qwc) || w[15] != ((0x50000000ull | qwc) << 32) || data + qwc * 16u > kRamSize ||
                w[16] != 0x10000002u || (w[17] != 0x5000000200000000ull && w[17] != 0x5000000211000000ull) ||
                w[18] != 0x1000000000008001ull || w[19] != 0xEu || w[21] != 0x3Fu)
                return false;
            std::memcpy(u.setup, w + 2, sizeof(u.setup));
            u.texels = ram + data;
            u.bytes = static_cast<uint32_t>(qwc) * 16u;
            return true;
        }

        // polyFT4's packet (0x290 bytes): two uploads, then A+D TEXFLUSH, ALPHA, TEST, CLAMP, TEX0, TEX1 and the strip
        // (RGBAQ, then ST / XYZ four times, the first vertex an XYZ3).
        bool readQuad(const uint8_t *ram, const uint8_t *p, effect_draws::Draw &d, NativeDrawVertex (&v)[4])
        {
            uint64_t w[36];
            std::memcpy(w, p + 0x160u, sizeof(w));
            if (w[0] != 0x10000011u || w[1] != 0x5000001111000000ull || w[2] != 0x1000000000000006ull || w[3] != 0xEu || w[5] != 0x3Fu ||
                w[7] != 0x42u || w[9] != 0x47u || w[11] != 8u || w[13] != 6u || w[15] != 0x14u || w[16] != 0x102A400000008009ull ||
                w[17] != 0xEu || w[19] != 1u || !readUpload(ram, p, d.upload[0]) || !readUpload(ram, p + 0xB0u, d.upload[1]))
                return false;
            d.hud = true;
            d.alpha = w[6], d.test = w[8], d.clamp = w[10], d.tex0 = w[12], d.tex1 = w[14];
            for (uint32_t i = 0u; i < 4u; ++i)
            {
                const uint64_t *at = w + 20u + 4u * i;
                if (at[1] != 2u || at[3] != (i == 0u ? 0xDu : 5u))
                    return false;
                std::memcpy(&v[i].s, at, 8);
                std::memcpy(&v[i].q, reinterpret_cast<const uint8_t *>(w + 18) + 4, 4);
                v[i].rgba = static_cast<uint32_t>(w[18]);
                v[i].x = static_cast<uint16_t>(at[2]), v[i].y = static_cast<uint16_t>(at[2] >> 16), v[i].z = static_cast<uint32_t>(at[2] >> 32);
                v[i].fog = 0u, v[i].pad = 0u;
                v[i].adc = i == 0u;
            }
            d.v = v, d.count = 4u;
            return true;
        }
    }

    void queued(uint32_t head, uint64_t headTag, uint32_t half)
    {
        const uint32_t tail = head + kQuadTail, record = draw_list::kReadAtKick;
        draw_list::listPackets(half, &head, &tail, &headTag, 1u, draw_list::Source::Proven, &record);
        ++g_queued;
    }

    uint32_t recordAt(const uint8_t *ram, uint32_t head)
    {
        NativeDrawVertex vertices[4];
        effect_draws::Draw draw;
        if (!ram || head + kQuadTail + 0x10u > kRamSize || !readQuad(ram, ram + head, draw, vertices))
        {
            ++g_unread;
            return 0u;
        }
        const uint32_t record = effect_draws::store(draw);
        ++(record != 0u ? g_read : g_deepZ);
        return record;
    }

    void enable(bool on) { g_enabled = on && effect_draws::g_enabled; }

#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file)
    {
        std::fprintf(file, "2D: records %s, quads queued %llu, read at the kick %llu, run as packets: another shape %llu, Z past 24 bits %llu\n",
                     g_enabled ? "on" : "off", static_cast<unsigned long long>(g_queued), static_cast<unsigned long long>(g_read),
                     static_cast<unsigned long long>(g_unread), static_cast<unsigned long long>(g_deepZ));
    }
#endif
}
