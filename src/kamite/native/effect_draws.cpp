#include "kamite/native/effect_draws.h"

#include "kamite/native/draw_list.h"
#include "kamite/native/hud_draws.h"
#include "kamite/native/screen_draws.h"
#include "runtime/ps2_listed_packets.h"
#include "runtime/ps2_memory.h"
#include "runtime/ps2_save_state.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <vector>

namespace kamite::native::effect_draws
{
    bool g_enabled = false;

    namespace
    {
        // The records, a ring (the game thread writes, the VU thread reads a frame or two later): a record's number is its
        // serial, its slot the serial's low bits. The fullest frame holds ~400 (the particle pool: 1,024), so a slot comes
        // round after several frames; a record already overwritten (by its serial or its vertices' place) isn't sent: its
        // packet runs.
        constexpr uint32_t kDraws = 8192u, kVertices = 1u << 17;
        struct Record
        {
            Draw draw;
            uint32_t serial = 0u;
            uint64_t firstVertex = 0u; // counted from the start; its place: the low bits
        };
        std::vector<Record> g_records;
        std::vector<NativeDrawVertex> g_vertices;
        uint32_t g_serial = 0u;
        std::atomic<uint64_t> g_vertexEnd{0u};
        bool g_alone = true;
        // game thread
        uint64_t g_listed = 0u, g_deepZ = 0u, g_read = 0u, g_unread = 0u;
        // VU thread
        std::atomic<uint64_t> g_sent{0u}, g_late{0u};

        inline uint32_t writeSidePacket(uint8_t *p, const NativeDraw &draw)
        {
            const uint32_t words = kNativeDrawHeadWords + (28u * draw.count + 7u) / 8u;
            const uint32_t totalBytes = 16u + (words * 8u + 15u) / 16u * 16u;
            const uint64_t lo = static_cast<uint64_t>(words) | (1ull << 58) | (1ull << 60); // NLOOP, FLG REGLIST, NREG 1
            const uint64_t hi = 0xFull;                                                      // NOP
            const uint64_t head[kNativeDrawHeadWords] = {
                kNativeDrawMagic, static_cast<uint64_t>(draw.program) | static_cast<uint64_t>(draw.kickPc) << 32,
                (draw.prim & 0x7FFull) | (draw.packetOmitted ? 1ull << 62 : 0ull) | (draw.hasPrim ? 1ull << 63 : 0ull), draw.count,
                draw.tag[0], draw.tag[1]};
            std::memcpy(p, &lo, 8);
            std::memcpy(p + 8, &hi, 8);
            std::memcpy(p + 16, head, sizeof(head));
            const uint32_t headerBytes = 16u + 8u * kNativeDrawHeadWords;
            const uint32_t vertexBytes = 28u * draw.count;
            if (vertexBytes)
                std::memcpy(p + headerBytes, draw.vertices, vertexBytes);
            const uint32_t usedBytes = headerBytes + vertexBytes;
            if (totalBytes > usedBytes)
                std::memset(p + usedBytes, 0, totalBytes - usedBytes);
            return totalBytes;
        }

        // The VU thread, where the packet would run (PS2Memory::processVIF1Listed): its GS work as three PATH2 packets.
        bool replace(PS2Memory &memory, uint32_t serial)
        {
            if ((serial & hud_draws::kRecord) != 0u)
                return (serial & screen_draws::kRecord) == screen_draws::kRecord ? screen_draws::replace(memory, serial) : hud_draws::replace(memory, serial);
            const Record &r = g_records[serial % kDraws];
            if (serial == 0u || r.serial != serial || g_vertexEnd.load(std::memory_order_acquire) - r.firstVertex > kVertices)
            {
                g_late.fetch_add(1u, std::memory_order_relaxed);
                return false;
            }
            const Draw &q = r.draw;
            constexpr uint64_t kAd = 0xEu, kEop = 1ull << 15, kOneReg = 1ull << 60;
            const uint64_t pre = 1ull << 46 | static_cast<uint64_t>(q.prim) << 47;
            uint64_t before[16] = {5u | kEop | pre | kOneReg, kAd, q.clamp, 0x08u, q.test, 0x47u, q.zbuf, 0x4Eu, q.alpha, 0x42u, q.tex0, 0x06u};
            uint64_t after[8] = {1u | kEop | kOneReg, kAd, q.zbufAfter, 0x4Eu};
            uint32_t first = 5u, last = 1u; // registers in each
            const auto put = [](uint64_t *to, uint32_t &n, uint64_t value, uint64_t reg) { ++to[0], to[2u * ++n] = value, to[2u * n + 1u] = reg; };
            if (q.ownFrame)
                put(before, first, q.frame, 0x4Cu), put(after, last, q.frameAfter, 0x4Cu);
            if (q.ownTex1)
                put(before, first, q.tex1, 0x14u);
            if (q.primAfter != 0u)
                put(after, last, q.primAfter, 0x00u);
            memory.submitGifPacket(GifPathId::Path2, reinterpret_cast<const uint8_t *>(before), 16u * (first + 1u));
            constexpr uint32_t kStackMaxVerts = 96u;
            if (g_alone && q.count <= kStackMaxVerts)
            {
                // Common case: emit the side packet on the stack to avoid Android dynamic-TLS descriptor overhead.
                alignas(16) uint8_t sideBuf[16u + 8u * kNativeDrawHeadWords + 28u * kStackMaxVerts + 16u];
                NativeDraw draw;
                draw.program = kNativeDrawEffects;
                draw.prim = q.prim;
                draw.hasPrim = true;
                draw.count = q.count;
                draw.tag[0] = q.count | 1ull << 15 | 1ull << 46 | static_cast<uint64_t>(q.prim) << 47 | 3ull << 60;
                draw.tag[1] = 0x412u;
                draw.packetOmitted = true;
                draw.vertices = q.v;
                const uint32_t bytes = writeSidePacket(sideBuf, draw);
                memory.submitGifPacket(GifPathId::Path2, sideBuf, bytes);
            }
            else
            {
                thread_local std::vector<uint8_t> side;
                side.clear();
                appendStrip(side, kNativeDrawEffects, q.prim, q.v, q.count);
                memory.submitGifPacket(GifPathId::Path2, side.data(), static_cast<uint32_t>(side.size()));
            }
            memory.submitGifPacket(GifPathId::Path2, reinterpret_cast<const uint8_t *>(after), 16u * (last + 1u));
            g_sent.fetch_add(1u, std::memory_order_relaxed);
            return true;
        }

        // A packet's GS writes as a record (A+D only): the state registers, then one strip or triangle list with nothing
        // but ST / RGBAQ / XYZ in it, then ZBUF and FRAME (or no FRAME in the packet at all).
        bool readPacket(const uint8_t *packet, uint32_t size, Draw &d, NativeDrawVertex *vertices)
        {
            uint64_t reg[0x64] = {}, seen[2] = {}, tag[2];
            std::memcpy(tag, packet, 16);
            const uint32_t first = static_cast<uint32_t>(tag[1]);
            if ((first != 0u && first != 0x11000000u) || (tag[1] >> 32) != (0x50000000u | (size / 16u - 1u)))
                return false; // not NOP or FLUSH (nothing to wait for here: VU1 has run), then DIRECT with all of it
            const auto has = [&](uint32_t r) { return ((seen[r >> 6] >> (r & 63u)) & 1u) != 0u; };
            uint32_t prim = 0u, n = 0u, ended = 0u; // ended: FRAME (1) and ZBUF (2) written after the vertices
            for (uint32_t at = 16u; at < size;)
            {
                std::memcpy(tag, packet + at, 16), at += 16u;
                if ((tag[0] >> 58) != 4u || tag[1] != 0xEu) // PACKED, one register: A+D
                    return false;
                if ((tag[0] >> 46) & 1u)
                {
                    if (n != 0u)
                        return false;
                    prim = (tag[0] >> 47) & 0x7FFu;
                }
                const uint32_t count = static_cast<uint32_t>(tag[0] & 0x7FFFu);
                if (count * 16u > size - at)
                    return false;
                for (const uint32_t end = at + count * 16u; at != end; at += 16u)
                {
                    uint64_t w[2];
                    std::memcpy(w, packet + at, 16);
                    const bool vertex = w[1] == 5u || w[1] == 0xDu, state = w[1] == 0x4Cu || w[1] == 0x4Eu;
                    if (!vertex && !state && w[1] != 1u && w[1] != 2u && (n != 0u || (w[1] != 8u && w[1] != 0x47u && w[1] != 0x42u && w[1] != 6u && w[1] != 0x14u)))
                        return false;
                    const uint32_t r = static_cast<uint32_t>(w[1]);
                    reg[r] = w[0], seen[r >> 6] |= 1ull << (r & 63u);
                    if (!vertex)
                    {
                        if (n != 0u && state)
                            ended |= r == 0x4Cu ? 1u : 2u;
                        continue;
                    }
                    if (ended != 0u || n == kMaxPacketVertices)
                        return false;
                    if (n == 0u)
                    {
                        d.ownFrame = has(0x4Cu), d.ownTex1 = has(0x14u), d.tex1 = reg[0x14];
                        if (!has(8u) || !has(0x47u) || !has(0x4Eu) || !has(0x42u) || !has(6u) || !has(1u) || !has(2u) ||
                            ((prim & ~8u) != 0x54u && (prim & ~8u) != 0x53u))
                            return false;
                        d.frame = reg[0x4C], d.clamp = reg[8], d.test = reg[0x47], d.zbuf = reg[0x4E], d.alpha = reg[0x42], d.tex0 = reg[6];
                    }
                    NativeDrawVertex &v = vertices[n];
                    const uint32_t st[3] = {static_cast<uint32_t>(reg[2]), static_cast<uint32_t>(reg[2] >> 32), static_cast<uint32_t>(reg[1] >> 32)};
                    std::memcpy(&v.s, st, 12);
                    v.rgba = static_cast<uint32_t>(reg[1]);
                    v.x = static_cast<uint16_t>(w[0]), v.y = static_cast<uint16_t>(w[0] >> 16), v.z = static_cast<uint32_t>(w[0] >> 32);
                    v.fog = 0u, v.pad = 0u;
                    v.adc = r == 0xDu || ((prim & 7u) == 3u && n % 3u != 2u); // (a list as a strip: each third vertex draws)
                    ++n;
                }
            }
            const bool list = (prim & 7u) == 3u;
            if (ended != (d.ownFrame ? 3u : 2u) || (list && n % 3u != 0u))
                return false;
            d.zbufAfter = reg[0x4E], d.frameAfter = reg[0x4C];
            d.prim = list ? (prim & 8u) | 0x54u : prim;
            d.primAfter = list ? prim : 0u;
            d.v = vertices, d.count = n;
            return true;
        }
    }

    void appendStrip(std::vector<uint8_t> &side, uint32_t program, uint32_t prim, const NativeDrawVertex *v, uint32_t count)
    {
        NativeDraw draw;
        draw.program = program;
        draw.prim = prim;
        draw.hasPrim = true;
        draw.count = count;
        draw.tag[0] = count | 1ull << 15 | 1ull << 46 | static_cast<uint64_t>(prim) << 47 | 3ull << 60; // EOP, PRE, PACKED ST, RGBAQ, XYZF2
        draw.tag[1] = 0x412u;
        draw.packetOmitted = g_alone;
        draw.vertices = v;
        appendNativeDrawPacket(side, draw);
        if (!g_alone)
            appendNativeDrawRebuiltPacket(side, draw);
    }

    void queued(const Draw &draw, uint32_t half, uint64_t headTag)
    {
        if (!g_enabled || draw.packet == 0u || draw.count == 0u)
            return;
        // the record's Z has 24 bits: a drawn triangle past them leaves the packet to run as it is
        for (uint32_t i = 2u; i < draw.count; ++i)
            if (!draw.v[i].adc && (draw.v[i].z | draw.v[i - 1u].z | draw.v[i - 2u].z) > 0xFFFFFFu)
            {
                ++g_deepZ;
                return;
            }
        uint64_t first = g_vertexEnd.load(std::memory_order_relaxed);
        if ((first & (kVertices - 1u)) + draw.count > kVertices) // a strip lies in one piece
            first = (first | (kVertices - 1u)) + 1u;
        if (++g_serial == 0u)
            ++g_serial;
        Record &r = g_records[g_serial % kDraws];
        r.serial = 0u;
        g_vertexEnd.store(first + draw.count, std::memory_order_release);
        NativeDrawVertex *at = g_vertices.data() + (first & (kVertices - 1u));
        std::copy(draw.v, draw.v + draw.count, at);
        r.draw = draw;
        r.draw.v = at;
        r.firstVertex = first;
        r.serial = g_serial;
        const uint32_t head = draw.packet & 0x01FFFFFFu;
        draw_list::listPackets(half, &head, &head, &headTag, 1u, draw_list::Source::Proven, &g_serial);
        ++g_listed;
    }

    void queuedPacket(uint32_t at, const uint8_t *packet, uint32_t size, uint32_t half)
    {
        static NativeDrawVertex vertices[kMaxPacketVertices]; // the game thread's
        Draw draw;
        if (size < 32u || !readPacket(packet, size, draw, vertices))
        {
            ++g_unread;
            return;
        }
        draw.packet = at;
        uint64_t headTag;
        std::memcpy(&headTag, packet, 8);
        ++g_read;
        queued(draw, half, headTag);
    }

    void enable(bool on, bool alone)
    {
        g_enabled = on && draw_list::g_on;
        g_alone = alone;
        if (g_enabled)
        {
            g_records.assign(kDraws, Record{});
            g_vertices.assign(kVertices, NativeDrawVertex{});
            ps2x::listed::setReplace(&replace);
            ps2x::savestate::onLoaded(&draw_list::dropRecords);
        }
    }

#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file)
    {
        std::fprintf(file, "effects: records %s, listed %llu, sent %llu (overwritten before they ran %llu), Z past 24 bits %llu, "
                           "read from packets %llu (other shapes, run as they are: %llu)\n",
                     g_enabled ? "on" : "off", static_cast<unsigned long long>(g_listed),
                     static_cast<unsigned long long>(g_sent.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(g_late.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(g_deepZ), static_cast<unsigned long long>(g_read), static_cast<unsigned long long>(g_unread));
    }
#endif
}
