// Check the VU callback and filter handoff against the original packet encoding.
#include "runtime/ps2_native_draw_stream.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>

static void check(bool condition)
{
    if (!condition)
        std::abort();
}

int main()
{
    std::mt19937 rng(10432);
    std::vector<uint8_t> stage;
    size_t cases = 0;
    for (unsigned n = 0; n <= 341; ++n)
    {
        std::vector<NativeDrawVertex> vertices(n);
        for (auto &v : vertices)
        {
            auto *bytes = reinterpret_cast<uint8_t *>(&v);
            for (size_t i = 0; i < sizeof(v); ++i)
                bytes[i] = static_cast<uint8_t>(rng());
        }
        NativeDraw d;
        d.count = n;
        d.vertices = vertices.data();
        d.program = 1u + n % 6u;
        d.kickPc = rng();
        d.prim = rng();
        d.tag[0] = rng() | (uint64_t(rng()) << 32);
        d.tag[1] = rng() | (uint64_t(rng()) << 32);
        for (bool pre : {false, true})
            for (bool omit : {false, true})
            {
                d.hasPrim = pre;
                d.packetOmitted = omit;
                std::vector<uint8_t> reference;
                appendNativeDrawPacket(reference, d);
                std::vector<uint8_t> gif(16u + 48u * n, 0x5a), original = gif, empty, added(16, 0);
                using ps2x::drawstream::unchanged;
                check(unchanged(original, gif.data(), gif.size(), empty, empty));
                check(!unchanged(original, gif.data(), gif.size(), added, empty));
                check(!unchanged(original, gif.data(), gif.size(), empty, added));
                gif.back() ^= 1;
                check(!unchanged(original, gif.data(), gif.size(), empty, empty));
                NativeDraw saved;
                ps2x::drawstream::stage(stage, saved, d);
                check(!saved.vertices && !saved.packetOmitted);
                if (omit)
                    ps2x::drawstream::markOmitted(stage, saved);
                check(stage == reference);
                NativeDraw decoded;
                check(nativeDrawPacketSize(stage.data(), static_cast<uint32_t>(stage.size()), &decoded) == stage.size());
                check(decoded.packetOmitted == omit && decoded.count == n && decoded.hasPrim == pre);
                // A filter may discard the record. The next callback must own its
                // data even if the caller immediately reuses the vertex storage.
                auto disposable = vertices;
                d.vertices = disposable.data();
                ps2x::drawstream::stage(stage, saved, d);
                std::fill(disposable.begin(), disposable.end(), NativeDrawVertex{});
                d.vertices = vertices.data();
                if (omit)
                    ps2x::drawstream::markOmitted(stage, saved);
                check(stage == reference);
                stage.insert(stage.end(), 48u, 0xcc);
                ++cases;
            }
    }
    std::printf("Verified %zu native draw encodings, padding and storage reuse.\n", cases);
}
