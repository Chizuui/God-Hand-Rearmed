#pragma once

// A PS2 packet the game's own writers build for the GS alone: DMA tags (CNT and REF, then its last, a NEXT), each NOP or
// FLUSH (nothing to wait for: VU1 has run) and a DIRECT of all its data, or nothing.

#include <cstdint>
#include <cstring>

namespace kamite::native
{
    // direct(RAM offset, bytes) for each tag's data, in order; false: another shape, or direct said so.
    template <class Direct>
    bool walkDirects(const uint8_t *ram, uint32_t head, uint32_t tail, Direct &&direct)
    {
        constexpr uint32_t kRamSize = 0x02000000u;
        for (uint32_t at = head, tags = 0u; tags < 4096u; ++tags)
        {
            if (at + 16u > kRamSize)
                return false;
            uint64_t tag[2];
            std::memcpy(tag, ram + at, 16);
            const uint32_t size = static_cast<uint32_t>(tag[0] & 0xFFFFu) * 16u, id = (tag[0] >> 28) & 7u, first = static_cast<uint32_t>(tag[1]);
            const bool last = at == tail;
            const uint64_t data = id == 3u ? tag[0] >> 32 : at + 16u;
            if (id != (last ? 2u : id == 3u ? 3u : 1u) || (first != 0u && first != 0x11000000u) || data + size > kRamSize || (data & 15u) != 0u ||
                (tag[1] >> 32) != (size != 0u ? 0x50000000u | size / 16u : 0u) || !direct(static_cast<uint32_t>(data), size))
                return false;
            if (last)
                return true;
            at += 16u + (id == 1u ? size : 0u);
            if (at > tail)
                return false;
        }
        return false;
    }
}
