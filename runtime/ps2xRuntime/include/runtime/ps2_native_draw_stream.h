#pragma once

#include "runtime/ps2_native_draw.h"

// The draw callback owns the source vertices only until it returns. Serialize
// straight into the reusable PATH1 buffer, avoiding a second 28 * count byte
// copy via PendingNativeDraw::vertices. The AOT reader still needs that vector.
namespace ps2x::drawstream
{
    inline void stage(std::vector<uint8_t> &packet, NativeDraw &saved, const NativeDraw &source)
    {
        packet.clear();
        saved = source;
        saved.packetOmitted = false; // decided only after the PATH1 filter runs
        appendNativeDrawPacket(packet, saved);
        saved.vertices = nullptr;
    }

    // A filtered kick may have changed the GS packet or inserted adjacent
    // packets. In that case discard the staged record and send the filtered GIF.
    inline bool unchanged(const std::vector<uint8_t> &original, const uint8_t *packet, size_t size,
                          const std::vector<uint8_t> &before, const std::vector<uint8_t> &extra)
    {
        return before.empty() && extra.empty() && original.size() == size &&
               std::memcmp(original.data(), packet, size) == 0;
    }

    inline void markOmitted(std::vector<uint8_t> &packet, const NativeDraw &saved)
    {
        // Word 4 of the side packet (ps2_native_draw.h) holds PRIM and the two flags.
        const uint64_t word = (saved.prim & 0x7FFull) | (1ull << 62) | (static_cast<uint64_t>(saved.hasPrim) << 63);
        std::memcpy(packet.data() + 4u * sizeof(word), &word, sizeof(word));
    }
}
