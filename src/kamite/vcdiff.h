#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// VCDIFF (RFC 3284) as xdelta3 writes it (.xdelta disc patches; claude/uncensor-patch.md, claude/mod-support.md):
// the default code table, xdelta3's per-window Adler-32 of the target (Win_Indicator 0x04) and its app header
// (Hdr_Indicator 0x04). Not handled (an error names it): secondary compression (xdelta3 -S djw / fgk / lzma), a
// custom code table, windows copying from the target (VCD_TARGET). The patch is untrusted input: every length and
// address is checked. Plain std, no runtime.
namespace kamite::vcdiff
{
    // Reads size bytes of the source (the disc image as it is) at offset into out; false past its end.
    using Reader = std::function<bool(uint64_t offset, uint8_t *out, size_t size)>;

    struct Change
    {
        uint64_t offset = 0; // in the target (= the source's offset: the patch changes the image in place)
        std::vector<uint8_t> bytes;
    };

    struct Result
    {
        uint64_t targetSize = 0;
        size_t windows = 0, decoded = 0; // windows; the ones that write anything but the source's own bytes in place
        std::vector<Change> changes;     // sorted; within a window apart by more than kJoin unchanged bytes
        std::string error;               // why the patch can't be used ("" when it can)
    };

    // Changed bytes in a window closer than this are one Change.
    constexpr size_t kJoin = 32;

    // The bytes the patch writes that differ from the source's at the same offsets, for a patch whose target is as big
    // as the source (sourceSize). Only the windows that write something other than the source's own bytes in place are
    // decoded (their source segments and target ranges read); each is checked against its Adler-32 when it has one.
    bool changes(const std::vector<uint8_t> &patch, uint64_t sourceSize, const Reader &source, Result &out);

    uint32_t adler32(const uint8_t *data, size_t size);
}
