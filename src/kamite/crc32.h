#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace kamite
{
    // CRC-32 as zlib's crc32() computes it (zip entries, Redump's disc CRCs): crc32(0, data, size), or carried on over
    // consecutive chunks by passing the previous result.
    inline uint32_t crc32(uint32_t crc, const uint8_t *data, size_t size)
    {
        static const std::array<uint32_t, 256> table = []
        {
            std::array<uint32_t, 256> t{};
            for (uint32_t i = 0; i < 256; ++i)
            {
                uint32_t c = i;
                for (int k = 0; k < 8; ++k)
                    c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                t[i] = c;
            }
            return t;
        }();
        crc = ~crc;
        for (size_t i = 0; i < size; ++i)
            crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
        return ~crc;
    }
}
