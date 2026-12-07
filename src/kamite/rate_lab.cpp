// rate_lab.h. A trial (a line of the KAMITE_LAB file):
//     <name> <who> <frames> <field>=<value> ...
// who = gene or em<i> (the i-th of the enemy list); frames in 30 FPS frames; field = a hex offset into the object with
// :1 / :2 / :4 bytes (4 without), value = hex, f<float>, gene or em<i> (an object's address). KAMITE_LAB_OUT: one record an
// update: u32 trial, u32 update, u32 address, 0x1A00 bytes of the object, 16 bytes of its position, Gene's and em0's positions.
#include "kamite/rate_lab.h"

#ifdef KAMITE_RATE_LAB
#include "kamite/frame_patches.h"
#include "kamite/game/frame_rate.h"
#include "kamite/game_layout.h"
#include "kamite/log.h"
#include "kamite/npc_tools.h"
#include "runtime/ps2_memory.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace kamite::rate_lab
{
    namespace
    {
        constexpr uint32_t kObject = 0x1A00u, kSettle = 4u; // 30 FPS frames before the pokes
        struct Poke
        {
            uint32_t offset = 0, bytes = 4, value = 0;
            int object = -2; // -1 Gene, i: em<i>
        };
        struct Trial
        {
            std::string name;
            int who = -1;
            uint32_t frames = 60;
            std::vector<Poke> pokes;
        };
        std::vector<Trial> g_trials;
        size_t g_at = 0;
        uint32_t g_since = 0, g_update = 0, g_object = 0;
        bool g_poked = false;
        std::FILE *g_out = nullptr;
        std::unordered_map<uint32_t, uint32_t> g_rolls;
        uint32_t rd32(const uint8_t *rdram, uint32_t at)
        {
            uint32_t v = 0;
            std::memcpy(&v, rdram + (at & PS2_RAM_MASK), 4);
            return v;
        }
        std::vector<uint32_t> enemies(const uint8_t *rdram);
        int who(const std::string &s) { return s == "gene" ? -1 : std::atoi(s.c_str() + 2); }
        uint32_t objectOf(const uint8_t *rdram, int w)
        {
            if (w < 0)
                return rd32(rdram, game::GameWork::address(game::GameWork::kPlayerObj));
            const std::vector<uint32_t> list = enemies(rdram);
            return static_cast<size_t>(w) < list.size() ? list[static_cast<size_t>(w)] : 0u;
        }
        std::vector<uint32_t> enemies(const uint8_t *rdram)
        {
            std::vector<uint32_t> out;
            // cEmManage's list, as test_mode reads it
            uint32_t slot = rd32(rdram, 0x5864F0u + 0x500u);
            for (int guard = 0; guard < 64 && slot >= 0x100000u && slot < 0x1FFFFF0u; ++guard)
            {
                const uint32_t em = rd32(rdram, slot + 8u);
                slot = rd32(rdram, slot + 4u);
                if (em < 0x100000u || em >= 0x1FFE000u)
                    continue;
                const uint32_t kind = rd32(rdram, em + 0x2FCu) >> 16;
                if (kind >= 0x200u && kind < 0x280u)
                    out.push_back(em);
            }
            return out;
        }
        void position(const uint8_t *rdram, uint32_t obj, float *p)
        {
            std::memset(p, 0, 16);
            const uint32_t at = obj ? rd32(rdram, obj + 0xF0u) : 0u;
            if (at >= 0x100000u && at < 0x2000000u)
                std::memcpy(p, rdram + at, 16);
        }
        bool load()
        {
            static bool ok = [] {
                const char *path = std::getenv("KAMITE_LAB");
                if (!path || !*path)
                    return false;
                std::ifstream in(path);
                for (std::string line; std::getline(in, line);)
                {
                    std::istringstream s(line);
                    Trial t;
                    std::string w, field;
                    if (!(s >> t.name >> w >> t.frames))
                        continue;
                    t.who = who(w);
                    while (s >> field)
                    {
                        Poke p;
                        const size_t eq = field.find('='), colon = field.find(':');
                        p.offset = static_cast<uint32_t>(std::strtoul(field.c_str(), nullptr, 16));
                        if (colon < eq)
                            p.bytes = static_cast<uint32_t>(std::atoi(field.c_str() + colon + 1));
                        const std::string v = field.substr(eq + 1);
                        if (v == "gene" || v.rfind("em", 0) == 0)
                            p.object = who(v);
                        else if (v[0] == 'F')
                        {
                            const float f = std::strtof(v.c_str() + 1, nullptr);
                            std::memcpy(&p.value, &f, 4);
                        }
                        else
                            p.value = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 16));
                        t.pokes.push_back(p);
                    }
                    g_trials.push_back(t);
                }
                if (const char *from = std::getenv("KAMITE_LAB_FROM"))
                    g_at = static_cast<size_t>(std::atoi(from));
                if (const char *out = std::getenv("KAMITE_LAB_OUT"))
                    g_out = std::fopen(out, "ab");
                return true;
            }();
            return ok;
        }
    }

    bool on() { return load(); }

    void loaded() { g_since = g_update = 0, g_poked = false; }

    uint32_t roll(uint32_t site, uint32_t object, bool real)
    {
        uint32_t h = site * 0x9E3779B1u ^ (static_cast<uint32_t>(g_at) + 1u) * 0x85EBCA77u ^ ++g_rolls[site ^ object * 31u] * 0xC2B2AE3Du;
        h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 13;
        if (!real)
            return h & 0x7FFFFFFFu;
        const float f = static_cast<float>(h >> 9) * (1.0f / 8388608.0f);
        std::memcpy(&h, &f, 4);
        return h;
    }

    Next frame(uint8_t *rdram)
    {
        g_rolls.clear();
        if (g_at >= g_trials.size())
            return Next::Finish;
        const Trial &t = g_trials[g_at];
        const uint32_t k = fps60() ? 2u : 1u;
        if (!g_poked)
        {
            npc_tools::setAiOff(true);
            if (++g_since <= kSettle * k || (k > 1u && game::rate::tick(rdram))) // the counter moves before the update: its 30 FPS frame's first
                return Next::Continue;
            g_object = objectOf(rdram, t.who);
            if (g_object == 0u)
            {
                ++g_at;
                return Next::Reload;
            }
            for (const Poke &p : t.pokes)
            {
                const uint32_t v = p.object == -2 ? p.value : objectOf(rdram, p.object);
                std::memcpy(rdram + ((g_object + p.offset) & PS2_RAM_MASK), &v, p.bytes);
            }
            g_poked = true;
            KM_INFO(Game, "lab: trial " << g_at << " " << t.name);
        }
        if (g_out)
        {
            const uint32_t head[3] = {static_cast<uint32_t>(g_at), g_update, g_object};
            float p[12];
            position(rdram, g_object, p), position(rdram, objectOf(rdram, -1), p + 4), position(rdram, objectOf(rdram, 0), p + 8);
            std::fwrite(head, 4, 3, g_out);
            std::fwrite(rdram + (g_object & PS2_RAM_MASK), 1, kObject, g_out);
            std::fwrite(p, 4, 12, g_out);
        }
        if (g_update++ < t.frames * k)
            return Next::Continue;
        ++g_at;
        if (g_out)
            std::fflush(g_out);
        return g_at < g_trials.size() ? Next::Reload : Next::Finish;
    }
}
#endif
