// VCDIFF decoding for disc patches (see vcdiff.h).
#include "kamite/vcdiff.h"

#include <algorithm>
#include <array>

namespace kamite::vcdiff
{
    namespace
    {
        // RFC 3284 4.3 / 5.4: instruction types; the default code table (5.6); the address cache (5.1: near 4, same 3).
        enum : uint8_t
        {
            kNoop = 0,
            kAdd = 1,
            kRun = 2,
            kCopy = 3,
        };
        constexpr int kNear = 4, kSame = 3;
        constexpr uint8_t kVcdSource = 0x01, kVcdTarget = 0x02, kVcdAdler = 0x04;            // Win_Indicator
        constexpr uint8_t kHdrDecompress = 0x01, kHdrCodeTable = 0x02, kHdrAppHeader = 0x04; // Hdr_Indicator
        constexpr uint64_t kMostWindow = 256ull << 20; // a window's target / source segment (xdelta3 writes 8 MB ones)

        struct Op
        {
            uint8_t type = kNoop, size = 0, mode = 0;
        };
        struct Code
        {
            Op first, second;
        };

        const std::array<Code, 256> &codeTable()
        {
            static const std::array<Code, 256> table = [] {
                std::array<Code, 256> t{};
                size_t i = 0;
                t[i++] = {{kRun, 0, 0}, {}};
                t[i++] = {{kAdd, 0, 0}, {}};
                for (uint8_t s = 1; s <= 17; ++s)
                    t[i++] = {{kAdd, s, 0}, {}};
                for (uint8_t m = 0; m <= 8; ++m)
                {
                    t[i++] = {{kCopy, 0, m}, {}};
                    for (uint8_t s = 4; s <= 18; ++s)
                        t[i++] = {{kCopy, s, m}, {}};
                }
                for (uint8_t m = 0; m <= 5; ++m)
                    for (uint8_t a = 1; a <= 4; ++a)
                        for (uint8_t c = 4; c <= 6; ++c)
                            t[i++] = {{kAdd, a, 0}, {kCopy, c, m}};
                for (uint8_t m = 6; m <= 8; ++m)
                    for (uint8_t a = 1; a <= 4; ++a)
                        t[i++] = {{kAdd, a, 0}, {kCopy, 4, m}};
                for (uint8_t m = 0; m <= 8; ++m)
                    t[i++] = {{kCopy, 4, m}, {kAdd, 1, 0}};
                return t;
            }();
            return table;
        }

        struct Cursor
        {
            const uint8_t *data = nullptr;
            size_t size = 0, at = 0;
            bool ok = true;

            uint8_t byte()
            {
                if (at >= size)
                {
                    ok = false;
                    return 0;
                }
                return data[at++];
            }
            uint64_t varint()
            {
                uint64_t v = 0;
                for (int n = 0; n < 10; ++n)
                {
                    const uint8_t b = byte();
                    if (!ok || (v >> 57) != 0)
                        break;
                    v = (v << 7) | (b & 0x7Fu);
                    if (!(b & 0x80u))
                        return v;
                }
                ok = false;
                return 0;
            }
        };

        struct Window
        {
            uint64_t target = 0, length = 0;          // where it writes in the target, how much
            uint64_t segment = 0, segmentLength = 0;  // its source segment (VCD_SOURCE)
            bool hasAdler = false;
            uint32_t adler = 0;
            size_t data = 0, dataLength = 0, inst = 0, instLength = 0, addr = 0, addrLength = 0; // offsets in the patch
            bool inPlace = true; // every instruction a COPY of the source's own bytes at the same offset
        };

        // Runs a window's instructions. With target == nullptr only reads them (inPlace); else writes the target window
        // (source: the window's source segment). False + error on anything out of bounds.
        bool run(const std::vector<uint8_t> &patch, Window &w, const uint8_t *source, uint8_t *target, std::string &error)
        {
            const std::array<Code, 256> &table = codeTable();
            Cursor inst{patch.data() + w.inst, w.instLength}, addr{patch.data() + w.addr, w.addrLength};
            const uint8_t *data = patch.data() + w.data;
            size_t dataAt = 0;
            uint64_t here = 0; // in the target window
            std::array<uint64_t, kNear> near{};
            std::array<uint64_t, kSame * 256> same{};
            int next = 0;
            w.inPlace = true;
            while (inst.at < inst.size)
            {
                const Code &code = table[inst.byte()];
                for (const Op *op : {&code.first, &code.second})
                {
                    if (op->type == kNoop)
                        continue;
                    uint64_t size = op->size;
                    if (size == 0)
                        size = inst.varint();
                    if (!inst.ok)
                        return error = "an instruction runs past its section", false;
                    if (size > w.length - here)
                        return error = "an instruction writes past its window", false;
                    if (op->type == kAdd)
                    {
                        if (size > w.dataLength - dataAt)
                            return error = "an ADD runs past the data section", false;
                        if (target)
                            std::copy_n(data + dataAt, static_cast<size_t>(size), target + here);
                        dataAt += static_cast<size_t>(size);
                        w.inPlace = false;
                    }
                    else if (op->type == kRun)
                    {
                        if (dataAt >= w.dataLength)
                            return error = "a RUN runs past the data section", false;
                        if (target)
                            std::fill_n(target + here, static_cast<size_t>(size), data[dataAt]);
                        ++dataAt;
                        w.inPlace = false;
                    }
                    else
                    {
                        const uint64_t at = w.segmentLength + here; // the address of "here" (RFC 5.3)
                        uint64_t a = 0;
                        if (op->mode == 0)
                            a = addr.varint();
                        else if (op->mode == 1)
                        {
                            const uint64_t back = addr.varint();
                            if (back > at)
                                return error = "a COPY address before the start", false;
                            a = at - back;
                        }
                        else if (op->mode < 2 + kNear)
                            a = near[op->mode - 2] + addr.varint();
                        else
                            a = same[(op->mode - 2 - kNear) * 256u + addr.byte()];
                        if (!addr.ok)
                            return error = "an address runs past its section", false;
                        if (a >= at)
                            return error = "a COPY from ahead of itself", false;
                        near[next] = a;
                        next = (next + 1) % kNear;
                        same[a % (kSame * 256u)] = a;
                        if (a < w.segmentLength)
                        {
                            if (size > w.segmentLength - a)
                                return error = "a COPY runs past its source segment", false;
                            if (target)
                                std::copy_n(source + a, static_cast<size_t>(size), target + here);
                            if (w.segment + a != w.target + here)
                                w.inPlace = false;
                        }
                        else
                        {
                            const uint64_t from = a - w.segmentLength; // the target window so far, byte by byte (it
                                                                        // may overlap what it writes)
                            if (target)
                                for (uint64_t k = 0; k < size; ++k)
                                    target[here + k] = target[from + k];
                            w.inPlace = false;
                        }
                    }
                    here += size;
                }
            }
            if (here != w.length)
                return error = "a window's instructions don't fill it", false;
            return true;
        }
    }

    uint32_t adler32(const uint8_t *data, size_t size)
    {
        uint32_t a = 1, b = 0;
        while (size != 0)
        {
            const size_t n = std::min<size_t>(size, 5552); // the most bytes before the sums can overflow
            for (size_t i = 0; i < n; ++i)
                b += a += data[i];
            a %= 65521u, b %= 65521u;
            data += n, size -= n;
        }
        return (b << 16) | a;
    }

    bool changes(const std::vector<uint8_t> &patch, uint64_t sourceSize, const Reader &source, Result &out)
    {
        out = Result{};
        Cursor c{patch.data(), patch.size()};
        if (patch.size() < 5 || patch[0] != 0xD6 || patch[1] != 0xC3 || patch[2] != 0xC4)
            return out.error = "not a VCDIFF / xdelta file", false;
        if (patch[3] != 0x00)
            return out.error = "a VCDIFF version this reader doesn't know (" + std::to_string(patch[3]) + ")", false;
        c.at = 4;
        const uint8_t header = c.byte();
        if (header & kHdrCodeTable)
            return out.error = "made with its own code table (not handled)", false;
        if (header & kHdrDecompress)
            c.byte(); // the secondary compressor's id: only an error if a window uses it
        if (header & kHdrAppHeader)
        {
            const uint64_t length = c.varint();
            if (!c.ok || length > c.size - c.at)
                return out.error = "its header runs past the file", false;
            c.at += static_cast<size_t>(length);
        }
        // Pass 1: the windows' layout, and which only copy the source in place.
        std::vector<Window> windows;
        uint64_t target = 0;
        while (c.ok && c.at < c.size)
        {
            Window w;
            w.target = target;
            const uint8_t indicator = c.byte();
            if (indicator & kVcdTarget)
                return out.error = "a window copies from the target (VCD_TARGET, not handled)", false;
            if (indicator & kVcdSource)
            {
                w.segmentLength = c.varint();
                w.segment = c.varint();
                if (!c.ok || w.segmentLength > kMostWindow || w.segment > sourceSize || w.segmentLength > sourceSize - w.segment)
                    return out.error = "a window's source segment lies outside the disc image", false;
            }
            const uint64_t deltaLength = c.varint();
            const size_t deltaStart = c.at;
            w.length = c.varint();
            const uint8_t delta = c.byte();
            const uint64_t dataLength = c.varint(), instLength = c.varint(), addrLength = c.varint();
            if (!c.ok)
                return out.error = "the file ends inside a window", false;
            if (delta != 0)
                return out.error = "made with secondary compression (xdelta3 -S; not handled: make it with -S none)", false;
            if (w.length > kMostWindow)
                return out.error = "a window bigger than " + std::to_string(kMostWindow >> 20) + " MB", false;
            if (indicator & kVcdAdler)
            {
                w.hasAdler = true;
                for (int k = 0; k < 4; ++k)
                    w.adler = (w.adler << 8) | c.byte();
            }
            const uint64_t sections = dataLength + instLength + addrLength;
            if (!c.ok || dataLength > c.size || instLength > c.size || addrLength > c.size || sections > c.size - c.at)
                return out.error = "a window runs past the file", false;
            w.data = c.at, w.dataLength = static_cast<size_t>(dataLength);
            w.inst = w.data + w.dataLength, w.instLength = static_cast<size_t>(instLength);
            w.addr = w.inst + w.instLength, w.addrLength = static_cast<size_t>(addrLength);
            c.at = w.addr + w.addrLength;
            if (deltaLength != c.at - deltaStart)
                return out.error = "a window's length doesn't match its sections", false;
            std::string error;
            if (!run(patch, w, nullptr, nullptr, error))
                return out.error = "window " + std::to_string(windows.size()) + ": " + error, false;
            target += w.length;
            windows.push_back(w);
        }
        if (!c.ok)
            return out.error = "the file ends inside a window", false;
        out.windows = windows.size();
        out.targetSize = target;
        if (target != sourceSize)
            return out.error = "made for a disc image of " + std::to_string(target) + " bytes (this one has " + std::to_string(sourceSize) + ")", false;
        // Pass 2: the windows that change anything, decoded against the source and compared with it.
        std::vector<uint8_t> segment, written, before;
        for (size_t i = 0; i < windows.size(); ++i)
        {
            Window &w = windows[i];
            if (w.inPlace)
                continue;
            ++out.decoded;
            segment.resize(static_cast<size_t>(w.segmentLength));
            written.assign(static_cast<size_t>(w.length), 0);
            before.resize(static_cast<size_t>(w.length));
            if ((w.segmentLength != 0 && !source(w.segment, segment.data(), segment.size())) ||
                (w.length != 0 && !source(w.target, before.data(), before.size())))
                return out.error = "the disc image can't be read at window " + std::to_string(i), false;
            std::string error;
            if (!run(patch, w, segment.data(), written.data(), error))
                return out.error = "window " + std::to_string(i) + ": " + error, false;
            if (w.hasAdler && adler32(written.data(), written.size()) != w.adler)
                return out.error = "window " + std::to_string(i) + " doesn't check out against this disc image (made for another one?)", false;
            size_t k = 0;
            while (k < written.size())
            {
                if (written[k] == before[k])
                {
                    ++k;
                    continue;
                }
                const uint64_t offset = w.target + k;
                size_t end = k + 1, same = 0;
                for (size_t j = k + 1; j < written.size() && same <= kJoin; ++j)
                {
                    if (written[j] == before[j])
                        ++same;
                    else
                        end = j + 1, same = 0;
                }
                out.changes.push_back({offset, std::vector<uint8_t>(written.begin() + static_cast<ptrdiff_t>(k), written.begin() + static_cast<ptrdiff_t>(end))});
                k = end;
            }
        }
        return true;
    }
}
