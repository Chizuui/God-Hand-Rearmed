#include "kamite/native/effect_draws.h"

#include "kamite/native/draw_list.h"
#include "runtime/ps2_listed_packets.h"
#include "runtime/ps2_memory.h"
#include "runtime/ps2_save_state.h"

#include <atomic>
#include <cstring>
#include <vector>

namespace kamite::native::effect_draws
{
    uint32_t g_pendingPacket = 0u;

    namespace
    {
        // The frame allocator's two areas (PostInc 0x15B0F0: 0x60000 bytes a half, half 0 first) and the billboards'
        // packet size: packets lie at least that far apart, so each has a slot of its own, and a slot is rewritten only
        // when its half is built again (two frames on, after its chain ran: what the packets read in place rely on too).
        constexpr uint32_t kArea = 0x4A6E10u, kAreaBytes = 0xC0000u, kPacketBytes = 0x180u, kSlots = kAreaBytes / kPacketBytes;
        std::vector<Quad> g_quads;
        Quad g_pending;
        bool g_enabled = false, g_alone = true;
        // game thread
        uint64_t g_listed = 0u, g_deepZ = 0u, g_outside = 0u, g_pendingDropped = 0u;
        // VU thread
        std::atomic<uint64_t> g_sent{0u};

        constexpr uint32_t kPrim = 0x54u; // triangle strip, flat, textured, blended

        // The VU thread, where the packet would run (PS2Memory::processVIF1Listed): its GS work as three PATH2 packets.
        bool replace(PS2Memory &memory, uint32_t record)
        {
            if (record == 0u || record > g_quads.size())
                return false;
            const Quad &q = g_quads[record - 1u];
            constexpr uint64_t kAd = 0xEu, kEop = 1ull << 15, kOneReg = 1ull << 60;
            const uint64_t before[14] = {6u | kEop | 1ull << 46 | static_cast<uint64_t>(kPrim) << 47 | kOneReg, kAd,
                                         q.frame, 0x4Cu, q.clamp, 0x08u, q.test, 0x47u, q.zbuf, 0x4Eu, q.alpha, 0x42u, q.tex0, 0x06u};
            const uint64_t after[6] = {2u | kEop | kOneReg, kAd, q.zbufAfter, 0x4Eu, q.frameAfter, 0x4Cu};
            NativeDraw draw;
            draw.program = kNativeDrawEffects;
            draw.prim = kPrim;
            draw.hasPrim = true;
            draw.count = 4u;
            draw.tag[0] = 4u | kEop | 1ull << 46 | static_cast<uint64_t>(kPrim) << 47 | 3ull << 60; // PACKED ST, RGBAQ, XYZF2
            draw.tag[1] = 0x412u;
            draw.packetOmitted = g_alone;
            draw.vertices = q.v;
            thread_local std::vector<uint8_t> side;
            side.clear();
            appendNativeDrawPacket(side, draw);
            if (!g_alone)
                appendNativeDrawRebuiltPacket(side, draw);
            memory.submitGifPacket(GifPathId::Path2, reinterpret_cast<const uint8_t *>(before), sizeof(before));
            memory.submitGifPacket(GifPathId::Path2, side.data(), static_cast<uint32_t>(side.size()));
            memory.submitGifPacket(GifPathId::Path2, reinterpret_cast<const uint8_t *>(after), sizeof(after));
            g_sent.fetch_add(1u, std::memory_order_relaxed);
            return true;
        }

        // The record's values where the packet has them (a shadowed call's: what the original wrote)
        bool matches(const Quad &q, const uint8_t *packet)
        {
            uint64_t w[48];
            std::memcpy(w, packet, sizeof(w));
            if (w[1] != 0x5000001700000000ull || w[4] != q.frame || w[6] != q.clamp || w[8] != q.test || w[10] != q.zbuf ||
                w[12] != q.alpha || w[14] != q.tex0 || w[44] != q.zbufAfter || w[46] != q.frameAfter)
                return false;
            for (uint32_t i = 0; i < 4u; ++i)
            {
                const NativeDrawVertex &v = q.v[i];
                uint32_t st[3];
                std::memcpy(st, &v.s, 12);
                const uint64_t *o = w + 18u + 6u * i;
                if (o[0] != (st[0] | static_cast<uint64_t>(st[1]) << 32) || o[2] != (v.rgba | static_cast<uint64_t>(st[2]) << 32) ||
                    o[4] != (v.x | static_cast<uint64_t>(v.y) << 16 | static_cast<uint64_t>(v.z) << 32))
                    return false;
            }
            return true;
        }
    }

    void queued(const Quad &quad, uint32_t half, uint64_t headTag)
    {
        if (!g_enabled || quad.packet == 0u)
            return;
        const uint32_t head = quad.packet & PS2_RAM_MASK, slot = (head - kArea) / kPacketBytes;
        if (head < kArea || slot >= kSlots)
        {
            ++g_outside;
            return;
        }
        for (const NativeDrawVertex &v : quad.v)
            if (v.z > 0xFFFFFFu) // the record's Z has 24 bits: the packet runs as it is
            {
                ++g_deepZ;
                return;
            }
        g_quads[slot] = quad;
        const uint32_t record = slot + 1u;
        draw_list::listPackets(half, &head, &head, &headTag, 1u, draw_list::Source::Proven, &record);
        ++g_listed;
    }

    void pending(const Quad &quad)
    {
        if (!g_enabled)
            return;
        g_pending = quad;
        g_pendingPacket = quad.packet & PS2_RAM_MASK;
    }

    void takePending(uint32_t half, const uint8_t *packet)
    {
        g_pendingPacket = 0u;
        if (!matches(g_pending, packet))
        {
            ++g_pendingDropped;
            return;
        }
        uint64_t headTag;
        std::memcpy(&headTag, packet, 8);
        queued(g_pending, half, headTag);
    }

    void enable(bool on, bool alone)
    {
        g_enabled = on && draw_list::g_on;
        g_alone = alone;
        if (g_enabled)
        {
            g_quads.assign(kSlots, Quad{});
            ps2x::listed::setReplace(&replace);
            ps2x::savestate::onLoaded(&draw_list::dropRecords);
        }
    }

#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file)
    {
        std::fprintf(file, "effects: records %s, listed %llu, sent %llu, Z past 24 bits %llu, outside the frame area %llu, "
                           "shadowed records unlike the packet %llu\n",
                     g_enabled ? "on" : "off", static_cast<unsigned long long>(g_listed),
                     static_cast<unsigned long long>(g_sent.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(g_deepZ), static_cast<unsigned long long>(g_outside),
                     static_cast<unsigned long long>(g_pendingDropped));
    }
#endif
}
