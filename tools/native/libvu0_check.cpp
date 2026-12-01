// The libvu0 natives' maths (src/kamite/native/libvu0_core.h) on its own, without the runtime: replays the vectors
// shadow_test wrote (a matrix, a vector, and the recompiled sceVu0ApplyMatrix's ACC and result under the game thread's
// float rules) and compares bit for bit. Plain C++ and the core header only, so it builds for any target (README.md):
// SSE, plain C++ (-DKAMITE_VU_SCALAR) and AArch64 NEON under qemu.
#include "kamite/native/libvu0_core.h"
#include "kamite/native/motion_core.h"
#include "kamite/native/collision_core.h"
#ifdef KAMITE_CHECK_CLOTH
#include "kamite/native/cloth_core.h" // needs the runtime's headers and ps2_ee_float.cpp (README)
#endif

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifdef KAMITE_CHECK_CLOTH
#define CLO_BAD cloBad
#else
#define CLO_BAD 0
#endif
int main(int argc, char **argv)
{
    using namespace kamite::native;
    if (argc < 2)
    {
        std::printf("usage: libvu0_check <vectors.bin>\n");
        return 2;
    }
    std::FILE *f = std::fopen(argv[1], "rb");
    if (!f)
        return 2;
    VuFloatEnv env; // round toward zero, denormals flushed: the game thread's MXCSR
    unsigned char record[112];
    int count = 0, bad = 0;
    while (std::fread(record, 1, sizeof(record), f) == sizeof(record))
    {
        const Vec4 m0 = load(record), m1 = load(record + 16), m2 = load(record + 32), m3 = load(record + 48);
        const Vec4 b = load(record + 64);
        if (!libvu0::finiteInputs(m0) || !libvu0::finiteInputs(m1) || !libvu0::finiteInputs(m2) ||
            !libvu0::finiteInputs(m3) || !libvu0::finiteInputs(b))
            continue;
        const libvu0::RowResult row = libvu0::mulRow(m0, m1, m2, m3, b);
        unsigned char acc[16], r[16];
        store(acc, row.acc);
        store(r, row.r);
        ++count;
        if (std::memcmp(acc, record + 80, 16) != 0 || std::memcmp(r, record + 96, 16) != 0)
        {
            if (++bad <= 5)
                std::printf("vector %d differs\n", count);
        }
    }
    std::fclose(f);

    // RotMatrixX / Y / Z (<vectors>.rot): ecossin, the rotation rows and the four rows of the product.
    int rotCount = 0, rotBad = 0;
    if (std::FILE *r = std::fopen((std::string(argv[1]) + ".rot").c_str(), "rb"))
    {
        unsigned char in[4 + 16 * 7 + 12 + 64], out[64 + 96 + 16 + 8];
        while (std::fread(in, 1, sizeof(in), r) == sizeof(in) && std::fread(out, 1, sizeof(out), r) == sizeof(out))
        {
            uint32_t axis, status, negative;
            float q;
            std::memcpy(&axis, in, 4);
            const unsigned char *p = in + 4;
            const Vec4 vf0 = load(p), coefficients = load(p + 16);
            libvu0::VuRegs v{load(p + 32), load(p + 48), load(p + 64), load(p + 80), load(p + 96), 0.0f, 0};
            std::memcpy(&q, p + 112, 4), std::memcpy(&status, p + 116, 4), std::memcpy(&negative, p + 120, 4);
            v.q = q;
            v.status = static_cast<uint16_t>(status);
            const unsigned char *matrix = p + 124;
            libvu0::ecossin(vf0, coefficients, negative != 0u, v);
            Vec4 vf4 = v.vf4;
            const libvu0::RotationRows m = axis == 0   ? libvu0::rotationRows<0>(vf0, v.vf5, vf4)
                                           : axis == 1 ? libvu0::rotationRows<1>(vf0, v.vf5, vf4)
                                                       : libvu0::rotationRows<2>(vf0, v.vf5, vf4);
            unsigned char got[sizeof(out)] = {};
            libvu0::RowResult row{};
            Vec4 last{};
            for (int k = 0; k < 4; ++k)
            {
                last = load(matrix + 16 * k);
                row = libvu0::mulRow(m.r0, m.r1, m.r2, m.r3, last);
                store(got + 16 * k, row.r);
            }
            store(got + 64, last);    // vf4
            store(got + 80, row.r);   // vf5
            store(got + 96, m.r0);    // vf6-vf9
            store(got + 112, m.r1);
            store(got + 128, m.r2);
            store(got + 144, m.r3);
            store(got + 160, row.acc);
            const uint32_t statusOut = v.status;
            std::memcpy(got + 176, &v.q, 4);
            std::memcpy(got + 180, &statusOut, 4);
            ++rotCount;
            if (std::memcmp(got, out, sizeof(out)) != 0 && ++rotBad <= 5)
            {
                for (size_t i = 0; i < sizeof(out); ++i)
                    if (got[i] != out[i])
                    {
                        std::printf("rot vector %d (axis %u) differs at byte %zu\n", rotCount, axis, i);
                        break;
                    }
            }
        }
        std::fclose(r);
    }
    bad += rotBad;

    // Rung 3's batch 1 (<vectors>.ops, written by shadow_test from the recompiled functions): OuterProduct, Normalize,
    // capVu0Length, InversMatrix, ScaleVector, MulVector, TransMatrix; records the natives would decline are skipped.
    int opsCount = 0, opsBad = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".ops").c_str(), "rb"))
    {
        unsigned char rec[256];
        const Vec4 vf0 = bitsOf(0u, 0u, 0u, 0x3F800000u);
        while (std::fread(rec, 1, sizeof(rec), o) == sizeof(rec))
        {
            uint32_t kind;
            uint16_t status;
            float s;
            std::memcpy(&kind, rec, 4), std::memcpy(&s, rec + 132, 4), std::memcpy(&status, rec + 136, 2);
            const Vec4 a = load(rec + 4), b = load(rec + 68), vf5 = load(rec + 84), vf6 = load(rec + 100), acc = load(rec + 116);
            unsigned char got[64], want[64];
            size_t size = 0;
            auto put = [&](const void *mine, const void *theirs, size_t n) {
                std::memcpy(got + size, mine, n), std::memcpy(want + size, theirs, n), size += n;
            };
            unsigned char t[16], u[16];
            if (kind == 1)
            {
                if (!libvu0::finiteXyz(a) || !libvu0::finiteXyz(b) || libvu0::exponent255(laneBits<3>(vf6)))
                    continue;
                const libvu0::OuterResult r = libvu0::outerProduct(a, b);
                store(t, blend<8>(r.r, sub(vf6, vf6))), put(t, rec + 140, 16);
                store(u, blend<7>(acc, r.acc)), put(u, rec + 220, 16);
            }
            else if (kind == 2)
            {
                if (!libvu0::finiteXyz(a) || !libvu0::ordinaryLength(libvu0::squaresSummed(a, a)))
                    continue;
                const libvu0::NormalizeResult n = libvu0::normalize(vf0, a, vf5, status);
                store(t, n.vf6), put(t, rec + 140, 16);
                store(u, n.vf5), put(u, rec + 242, 14);
                put(&n.q, rec + 236, 4), put(&n.status, rec + 240, 2);
            }
            else if (kind == 3)
            {
                if (!libvu0::finiteXyz(a))
                    continue;
                const libvu0::LengthResult l = libvu0::length(vf0, a, status);
                store(t, l.vf4), put(t, rec + 204, 16);
                put(&l.q, rec + 236, 4), put(&l.status, rec + 240, 2);
            }
            else if (kind == 4)
            {
                libvu0::Words r[4];
                bool ok = true;
                for (int k = 0; k < 4; ++k)
                    std::memcpy(r[k].w, rec + 4 + 16 * k, 16), ok = ok && libvu0::finiteXyz(load(r[k].w));
                if (!ok)
                    continue;
                const Vec4 v5 = load(r[3].w), v9 = blend<7>(v5, sub(v5, v5));
                store(r[3].w, v9);
                const libvu0::Words t4 = libvu0::pextlw(r[1], r[0]), t5 = libvu0::pextuw(r[1], r[0]);
                const libvu0::Words t6 = libvu0::pextlw(r[3], r[2]), t7 = libvu0::pextuw(r[3], r[2]);
                const libvu0::Words c0 = libvu0::pcpyld(t6, t4), c1 = libvu0::pcpyud(t4, t6), c2 = libvu0::pcpyld(t7, t5);
                const libvu0::InversResult x = libvu0::inversRows(load(c0.w), load(c1.w), load(c2.w), v5, v9, acc);
                unsigned char m[64];
                std::memcpy(m, c0.w, 16), std::memcpy(m + 16, c1.w, 16), std::memcpy(m + 32, c2.w, 16), store(m + 48, x.vf4);
                put(m, rec + 140, 48);
                store(t, x.vf4), put(t, rec + 188, 16);
            }
            else if (kind == 5)
            {
                if (!libvu0::finiteInputs(a) || (floatBits(s) & 0x7FFFFFFFu) >= 0x5E800000u)
                    continue;
                store(t, mul(a, splat(s))), put(t, rec + 140, 16);
            }
            else if (kind == 6)
            {
                if (!libvu0::finiteInputs(a) || !libvu0::finiteInputs(b))
                    continue;
                store(t, mul(a, b)), put(t, rec + 140, 16);
            }
            else
            {
                const Vec4 row3 = load(rec + 52);
                if (!libvu0::finiteXyz(row3) || !libvu0::finiteXyz(b))
                    continue;
                put(rec + 4, rec + 140, 48);
                store(t, blend<7>(row3, add(row3, b))), put(t, rec + 188, 16);
            }
            ++opsCount;
            if (std::memcmp(got, want, size) != 0 && ++opsBad <= 5)
                std::printf("ops vector %d (kind %u) differs\n", opsCount, kind);
        }
        std::fclose(o);
    }
    bad += opsBad;
#if defined(KAMITE_VU_SSE)
    const char *path = "SSE";
#elif defined(KAMITE_VU_NEON)
    const char *path = "NEON";
#else
    const char *path = "plain C++";
#endif
    // Rung 3's batch 2 (<vectors>.b2): the FPU scalar ops, VU0 max / min, cvt.w.s, mul by 1 / add, in the natives'
    // domains (as their entry checks keep them), against the runtime's results.
    int b2Count = 0, b2Bad = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".b2").c_str(), "rb"))
    {
        uint32_t rec[16];
        auto fl = [](uint32_t b) { float x; std::memcpy(&x, &b, 4); return x; };
        while (std::fread(rec, 4, 16, o) == 16)
        {
            uint32_t got[8] = {}, want[8] = {};
            int words = 0;
            switch (rec[0])
            {
            case 1:
            {
                constexpr uint32_t kLimit = 0x7E800000u;
                if ((rec[1] & 0x7FFFFFFFu) >= kLimit || (rec[2] & 0x7FFFFFFFu) >= kLimit || (rec[3] & 0x7FFFFFFFu) >= kLimit)
                    continue;
                const float d = subScalar(fl(rec[2]), fl(rec[1]));
                const uint32_t ed = (floatBits(d) >> 23) & 0xFFu;
                if (ed == 0u || ed == 255u)
                    continue;
                const float q0 = divScalar(fl(rec[1]), d), q1 = divScalar(fl(rec[3]), d);
                const float s0 = addScalar(q0, 1.0f), s1 = subScalar(s0, q1), m = mulScalar(s1, 255.0f);
                if (fpuPastMax(q0) || fpuPastMax(q1) || fpuPastMax(s0) || fpuPastMax(s1) || fpuPastMax(m))
                    continue;
                const float r[6] = {d, q0, q1, s0, s1, m};
                for (int k = 0; k < 6; ++k)
                    got[k] = floatBits(r[k]), want[k] = rec[4 + k];
                words = 6;
                break;
            }
            case 2:
            {
                const Vec4 a = load(rec + 1), b = load(rec + 5);
                store(got, vuMax(a, b));
                store(got + 4, vuMin(a, b));
                std::memcpy(want, rec + 9, 28);
                words = 7;
                break;
            }
            case 3:
                got[0] = static_cast<uint32_t>(fpuToWord(fl(rec[1])));
                want[0] = rec[2];
                words = 1;
                break;
            case 4:
            {
                const Vec4 a = load(rec + 1), b = load(rec + 5);
                if (!magnitudesBelow(blend<8>(a, splat(0.0f)), 0x7F7FFFFFu))
                    continue;
                volatile float one = 1.0f; // as the game's: from a register (a constant folds x * 1 to x)
                store(got, mul(a, splat(one)));
                std::memcpy(want, rec + 9, 12);
                words = 3;
                if (libvu0::finiteInputs(a) && libvu0::finiteInputs(b)) // the box test's add (inputs below 2^62)
                {
                    store(got + 3, add(a, b));
                    std::memcpy(want + 3, rec + 12, 16);
                    words = 7;
                }
                break;
            }
            default:
            {
                if ((rec[1] & 0x7FFFFFFFu) >= 0x7E800000u)
                    continue;
                const float k = fl(0x437F0000u);
                const float q0 = divScalar(fpuFromSmallWord(static_cast<int32_t>(rec[2])), k);
                const float q1 = divScalar(fpuFromSmallWord(static_cast<int32_t>(rec[3])), k);
                const float q2 = divScalar(fpuFromSmallWord(static_cast<int32_t>(rec[4])), k);
                const float pr = mulScalar(mulScalar(mulScalar(fl(rec[1]), q0), q1), q2);
                got[0] = floatBits(q0), got[1] = floatBits(q1), got[2] = floatBits(q2), got[3] = floatBits(pr);
                std::memcpy(want, rec + 5, 16);
                words = 4;
                break;
            }
            }
            ++b2Count;
            if (std::memcmp(got, want, 4u * static_cast<unsigned>(words)) != 0 && ++b2Bad <= 5)
                std::printf("batch-2 vector %d (kind %u) differs\n", b2Count, rec[0]);
        }
        std::fclose(o);
    }
    bad += b2Bad;

    // Rung 4 (<vectors>.motion, motion_core.h): Adjust_theta_vec, MtxInitRotVec, MtxMulRotVec, MtxMulScaleVec, MtxInverse against
    // the recompiled functions' results; records the natives would decline are skipped.
    int motionCount = 0, motionBad = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".motion").c_str(), "rb"))
    {
        unsigned char rec[4 + 4 + 16 + 48 + 16 + 64 + 64];
        while (std::fread(rec, 1, sizeof(rec), o) == sizeof(rec))
        {
            uint32_t kind, order;
            std::memcpy(&kind, rec, 4), std::memcpy(&order, rec + 4, 4);
            unsigned char got[64] = {};
            if (kind == 4u)
            {
                const motion::Mat4 a{{load(rec + 88), load(rec + 104), load(rec + 120), load(rec + 136)}};
                motion::Mat4 m;
                if (!motion::inverseInputs(a) || !motion::inverse(a, m))
                    continue;
                for (int k = 0; k < 4; ++k)
                    store(got + 16 * k, m.r[k]);
            }
            else if (kind == 0u)
            {
                motion::ThetaTable t;
                t.c = load(rec + 24);
                std::memcpy(t.one, rec + 40, 16), std::memcpy(t.mask, rec + 56, 16);
                const Vec4 v = load(rec + 8);
                if (!motion::thetaInputs(v, t))
                    continue;
                store(got, motion::adjustTheta(v, t));
            }
            else
            {
                motion::Mat4 b = motion::unit();
                if (kind == 3u)
                {
                    uint32_t s3[3];
                    std::memcpy(s3, rec + 8, 12);
                    b.r[0] = bitsOf(s3[0], 0u, 0u, 0u), b.r[1] = bitsOf(0u, s3[1], 0u, 0u), b.r[2] = bitsOf(0u, 0u, s3[2], 0u);
                }
                else
                {
                    float angles[3];
                    std::memcpy(angles, rec + 8, 12);
                    const Vec4 coefficients = load(rec + 72);
                    if ((order <= 5u && !libvu0::finiteInputs(coefficients)) ||
                        !motion::rotationByOrder(b, order, angles, motion::vf0Constant(), coefficients))
                        continue;
                }
                if (kind != 1u)
                {
                    const motion::Mat4 a{{load(rec + 88), load(rec + 104), load(rec + 120), load(rec + 136)}};
                    if (!motion::productInputs(a, b))
                        continue;
                    b = motion::product(a, b);
                }
                for (int k = 0; k < 4; ++k)
                    store(got + 16 * k, b.r[k]);
            }
            ++motionCount;
            if (std::memcmp(got, rec + 152, kind == 0u ? 16u : 64u) != 0 && ++motionBad <= 5)
                std::printf("motion vector %d (kind %u, order %u) differs\n", motionCount, kind, order);
        }
        std::fclose(o);
    }
    bad += motionBad;

    // The blend (<vectors>.blend: A, B, t, the atan table, next -> func_00156D70's out), motion_core.h's blendTrs.
    int blendCount = 0, blendBad = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".blend").c_str(), "rb"))
    {
        unsigned char rec[64 + 64 + 4 + 36 + 12 + 64];
        while (std::fread(rec, 1, sizeof(rec), o) == sizeof(rec))
        {
            const motion::Mat4 a{{load(rec), load(rec + 16), load(rec + 32), load(rec + 48)}};
            const motion::Mat4 b{{load(rec + 64), load(rec + 80), load(rec + 96), load(rec + 112)}};
            float t;
            motion::BlendTables tb;
            std::memcpy(&t, rec + 128, 4), std::memcpy(tb.atan, rec + 132, 36), std::memcpy(tb.next, rec + 168, 12);
            motion::Exact x;
            int calls = 0;
            const motion::Mat4 m = motion::blendTrs(x, a, b, t, tb, calls);
            if (!x.ok)
                continue;
            unsigned char got[64];
            for (int k = 0; k < 4; ++k)
                store(got + 16 * k, m.r[k]);
            ++blendCount;
            if (std::memcmp(got, rec + 180, 64) != 0 && ++blendBad <= 5)
                std::printf("blend vector %d differs\n", blendCount);
        }
        std::fclose(o);
    }
    bad += blendBad;

    // The twist (<vectors>.twist: parent world, local, axis, angle, the cos table -> func_001501D0's world with partFlags
    // 0x800 on its scaled path), motion_core.h's product + twist.
    int twistCount = 0, twistBad = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".twist").c_str(), "rb"))
    {
        unsigned char rec[64 + 64 + 16 + 4 + 16 + 64];
        while (std::fread(rec, 1, sizeof(rec), o) == sizeof(rec))
        {
            const motion::Mat4 pw{{load(rec), load(rec + 16), load(rec + 32), load(rec + 48)}};
            const motion::Mat4 local{{load(rec + 64), load(rec + 80), load(rec + 96), load(rec + 112)}};
            float axis[4], angle, c[4];
            std::memcpy(axis, rec + 128, 16), std::memcpy(&angle, rec + 144, 4), std::memcpy(c, rec + 148, 16);
            if (!motion::productInputs(pw, local))
                continue;
            motion::Mat4 w = motion::product(pw, local);
            motion::Exact x;
            int calls = 0;
            if (!motion::twist(x, w, axis, angle, c, calls))
                continue;
            unsigned char got[64];
            for (int k = 0; k < 4; ++k)
                store(got + 16 * k, w.r[k]);
            ++twistCount;
            if (std::memcmp(got, rec + 164, 64) != 0 && ++twistBad <= 5)
                std::printf("twist vector %d differs\n", twistCount);
        }
        std::fclose(o);
    }
    bad += twistBad;

    // The track (<vectors>.track, M3: n, t, the 0x156550 table, the track -> func_00158CD0's f0), motion_core's
    // trackSample.
    int trackCount = 0, trackBad = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".track").c_str(), "rb"))
    {
        unsigned char rec[4 + 4 + 64 + 0xC + 4 * 64 + 4];
        while (std::fread(rec, 1, sizeof(rec), o) == sizeof(rec))
        {
            uint32_t n, table[16], want;
            float t;
            std::memcpy(&n, rec, 4), std::memcpy(&t, rec + 4, 4), std::memcpy(table, rec + 8, 64);
            std::memcpy(&want, rec + 72 + 0xC + 4 * 64, 4);
            motion::Exact x;
            int calls = 0, loops = 0;
            const float v = motion::trackSample(x, rec + 72, n, t, table, calls, loops);
            if (!x.ok)
                continue;
            ++trackCount;
            uint32_t got;
            std::memcpy(&got, &v, 4);
            if (got != want && ++trackBad <= 5)
                std::printf("track vector %d differs\n", trackCount);
        }
        std::fclose(o);
    }
    bad += trackBad;

    // The decode (<vectors>.decode, M3 batch 2: the block, the cursor, t, the 0x156550 table -> func_00159AD0's f0 and
    // the cursor after), motion_core's RecDecoder over the block and the table alone (a read elsewhere declines).
    int decodeCount = 0, decodeBad = 0, decodeDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".decode").c_str(), "rb"))
    {
        static unsigned char rec[16 + 64 + 0x20 + 0x800 + 4 + 0x20];
        struct Mem
        {
            uint32_t block, cursor;
            const unsigned char *bytes, *table;
            const uint8_t *read(uint32_t address, uint32_t size)
            {
                if (address < cursor + 0x20u && cursor < address + size)
                    return nullptr;
                if (address >= block && address + size <= block + 0x800u && address + size > address)
                    return bytes + (address - block);
                if (address >= 0x41EDF0u && address + size <= 0x41EE30u)
                    return table + (address - 0x41EDF0u);
                return nullptr;
            }
        };
        while (std::fread(rec, 1, sizeof(rec), o) == sizeof(rec))
        {
            uint32_t head[4], want;
            std::memcpy(head, rec, 16);
            std::memcpy(&want, rec + 112 + 0x800, 4);
            float t;
            std::memcpy(&t, &head[3], 4);
            Mem mem{head[0], head[1], rec + 112, rec + 16};
            motion::Exact x;
            motion::RecDecoder<Mem> d{mem, x};
            std::memcpy(d.o, rec + 80, 0x20);
            const uint32_t got = d.decode(head[0], head[2], t);
            if (!d.ok || !x.ok)
            {
                ++decodeDeclined;
                continue;
            }
            ++decodeCount;
            if ((got != want || std::memcmp(d.o, rec + 116 + 0x800, 0x20) != 0) && ++decodeBad <= 5)
                std::printf("decode vector %d differs: f0 %08X want %08X\n", decodeCount, got, want);
        }
        std::fclose(o);
    }
    bad += decodeBad;

    // Kind 3 (<vectors>.kind3, M4: n, t, the track -> func_00158FC8's f0), motion_core's kind3Sample.
    int kind3Count = 0, kind3Bad = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".kind3").c_str(), "rb"))
    {
        unsigned char rec[4 + 4 + 0x18 + 8 * 33 + 4];
        while (std::fread(rec, 1, sizeof(rec), o) == sizeof(rec))
        {
            uint32_t n, want;
            float t;
            std::memcpy(&n, rec, 4), std::memcpy(&t, rec + 4, 4), std::memcpy(&want, rec + 8 + 0x18 + 8 * 33, 4);
            motion::Exact x;
            int loops = 0;
            const float v = motion::kind3Sample(x, rec + 8, n, t, loops);
            if (!x.ok)
                continue;
            ++kind3Count;
            uint32_t got;
            std::memcpy(&got, &v, 4);
            if (got != want && ++kind3Bad <= 5)
                std::printf("kind-3 vector %d differs: %08X want %08X\n", kind3Count, got, want);
        }
        std::fclose(o);
    }
    bad += kind3Bad;
    std::printf("kind 3: %d vectors, %d differ\n", kind3Count, kind3Bad);

    // Euler / asinf (<vectors>.euler / .asinf, M5: func_00147C88's x, y, z, func_003A1B78's f0), motion_core's
    // rowLengths + matToEuler and asinfWrapper (a decline: not compared).
    int eulerCount = 0, eulerBad = 0, asinCount = 0, asinBad = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".euler").c_str(), "rb"))
    {
        unsigned char rec[48 + 4 + 4 + 36 + 12];
        while (std::fread(rec, 1, sizeof(rec), o) == sizeof(rec))
        {
            float m[12], c[9], sc[3], got[3];
            uint32_t order, want[3];
            int32_t lib;
            std::memcpy(m, rec, 48), std::memcpy(&order, rec + 48, 4), std::memcpy(&lib, rec + 52, 4);
            std::memcpy(c, rec + 56, 36), std::memcpy(want, rec + 92, 12);
            motion::Exact x;
            int calls = 0, loops = 0;
            motion::rowLengths(x, m, sc);
            if (!motion::matToEuler(x, m, sc, order & 0xFFu, c, lib, got, calls, loops) || !x.ok)
                continue;
            ++eulerCount;
            if (std::memcmp(got, want, 12) != 0 && ++eulerBad <= 5)
                std::printf("euler vector %d (order %u) differs\n", eulerCount, order & 0xFFu);
        }
        std::fclose(o);
    }
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".asinf").c_str(), "rb"))
    {
        unsigned char rec[12];
        while (std::fread(rec, 1, sizeof(rec), o) == sizeof(rec))
        {
            float v, got;
            int32_t lib;
            uint32_t want;
            std::memcpy(&v, rec, 4), std::memcpy(&lib, rec + 4, 4), std::memcpy(&want, rec + 8, 4);
            motion::Exact x;
            int calls = 0, loops = 0;
            if (!motion::asinfWrapper(x, v, lib, got, calls, loops) || !x.ok)
                continue;
            ++asinCount;
            if (std::memcmp(&got, &want, 4) != 0 && ++asinBad <= 5)
                std::printf("asinf vector %d differs\n", asinCount);
        }
        std::fclose(o);
    }
    bad += eulerBad + asinBad;
    std::printf("euler: %d vectors, %d differ; asinf: %d vectors, %d differ\n", eulerCount, eulerBad, asinCount, asinBad);

    // The IK leaves (<vectors>.aim, M5 batch 2: 64 words, w[0] the kind, inputs from w[1], the recompiled result from
    // w[40]): 0 applyXyz, 1 quatRotatePoint (out.w = 1.0), 2 lookQuat (a decline: not compared), 3 inversRigid.
    int aimCount[4] = {}, aimBad = 0, aimDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".aim").c_str(), "rb"))
    {
        uint32_t w[64];
        while (std::fread(w, 4, 64, o) == 64)
        {
            uint32_t got[16] = {};
            size_t bytes = 16;
            const uint32_t kind = w[0] & 3u;
            motion::Exact x;
            if (kind == 0u)
            {
                const Vec4 r0 = load(w + 1), r1 = load(w + 5), r2 = load(w + 9), v = load(w + 13);
                if (!motion::applyXyzInputs(r0, r1, r2, v))
                {
                    ++aimDeclined;
                    continue;
                }
                store(got, motion::applyXyz(r0, r1, r2, v).r);
            }
            else if (kind == 1u)
            {
                float q[4], p[3], out[3];
                std::memcpy(q, w + 1, 16), std::memcpy(p, w + 5, 12);
                motion::quatRotatePoint(x, q, p, out);
                std::memcpy(got, out, 12);
                got[3] = 0x3F800000u;
            }
            else if (kind == 2u)
            {
                float a[3], b[3], q[4];
                std::memcpy(a, w + 1, 12), std::memcpy(b, w + 4, 12);
                if (w[8] != 1u || w[9] != 2u || w[10] != 0u || !motion::lookQuat(x, a, b, w + 8, q))
                    x.ok = false; // another next table: the native declines (blendTables)
                std::memcpy(got, q, 16);
            }
            else
            {
                motion::Mat4 in;
                for (int k = 0; k < 4; ++k)
                    in.r[k] = load(w + 1 + 4 * k);
                if (!motion::inversRigidInputs(in))
                    x.ok = false;
                else
                {
                    const motion::Mat4 out = motion::inversRigid(in);
                    for (int k = 0; k < 4; ++k)
                        store(got + 4 * k, out.r[k]);
                }
                bytes = 64;
            }
            if (!x.ok)
            {
                ++aimDeclined;
                continue;
            }
            ++aimCount[kind];
            if (std::memcmp(got, w + 40, bytes) != 0 && ++aimBad <= 5)
                std::printf("IK-leaf vector (kind %u) differs\n", kind);
        }
        std::fclose(o);
    }
    bad += aimBad;
    std::printf("IK leaves: apply %d, rotate %d, look %d, invers %d vectors (%d declined), %d differ\n", aimCount[0],
                aimCount[1], aimCount[2], aimCount[3], aimDeclined, aimBad);

    // IK's two-bone solve (<vectors>.ik, M5 batch 3: 96 words, inputs from w[0], the recompiled A / B matrices from w[60]
    // / w[76], w[50] the native's own decision on the same inputs, which this check must match): the native's maths and
    // its declines in its order (the debug bit, the next table, ikSolveFirst, quat2mat, ikSolveSecond, the final apply's
    // inputs); A's row 3 xyz = posA's (the restore), B's row 3 = the apply.
    int ikCount = 0, ikBad = 0, ikDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".ik").c_str(), "rb"))
    {
        uint32_t w[96];
        while (std::fread(w, 4, 96, o) == 96)
        {
            motion::IkSolveIn in;
            in.posA = load(w + 1), in.posC = load(w + 5);
            std::memcpy(&in.la, w + 9, 4), std::memcpy(&in.lb, w + 10, 4), std::memcpy(in.qA, w + 11, 16);
            std::memcpy(in.xAxis, w + 15, 12);
            for (int k = 0; k < 3; ++k)
                in.wA[k] = load(w + 18 + 4 * k);
            std::memcpy(in.atan, w + 34, 36), std::memcpy(in.next, w + 43, 12), std::memcpy(in.cos, w + 46, 16);
            motion::Exact x;
            motion::IkSolveHalf h;
            int calls = 0, calls2 = 0;
            bool ok = w[0] == 0u && in.next[0] == 1u && in.next[1] == 2u && in.next[2] == 0u &&
                      motion::ikSolveFirst(x, in, h, calls);
            motion::Mat4 a, b;
            if (ok)
            {
                a = motion::quat2mat(x, h.qa);
                a.r[3] = blend<7>(a.r[3], in.posA);
                float qb[4];
                motion::ikSolveSecond(x, h, in.cos, qb, calls2);
                b = motion::quat2mat(x, qb);
                const Vec4 v = load(w + 30);
                ok = x.ok && libvu0::finiteInputs(a.r[0]) && libvu0::finiteInputs(a.r[1]) &&
                     libvu0::finiteInputs(a.r[2]) && libvu0::finiteInputs(a.r[3]) && libvu0::finiteInputs(v);
                if (ok)
                    b.r[3] = libvu0::mulRow(a.r[0], a.r[1], a.r[2], a.r[3], v).r;
            }
            if (ok != (w[50] == 1u) && ++ikBad <= 5) // the native's own decision on the same inputs
                std::printf("two-bone IK vector %d: the check %s, the native %s\n", ikCount + ikDeclined, ok ? "ran" : "declined",
                            w[50] ? "ran" : "declined");
            if (!ok)
            {
                ++ikDeclined;
                continue;
            }
            uint32_t got[32];
            for (int k = 0; k < 4; ++k)
                store(got + 4 * k, a.r[k]), store(got + 16 + 4 * k, b.r[k]);
            ++ikCount;
            if (std::memcmp(got, w + 60, 128) != 0 && ++ikBad <= 5)
                std::printf("two-bone IK vector %d differs\n", ikCount);
        }
        std::fclose(o);
    }
    bad += ikBad;
    std::printf("two-bone IK: %d vectors (%d declined), %d differ\n", ikCount, ikDeclined, ikBad);

    // Collision C1 (<vectors>.coll, rung 4 collision: 64 words, w[0] the kind, w[1] the native's own decision on the same
    // inputs, which this check must match; inputs from w[4], the recompiled results from w[40]; collision_core.h).
    int collCount[6] = {}, collBad = 0, collDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".coll").c_str(), "rb"))
    {
        uint32_t w[64];
        const Vec4 vf0 = bitsOf(0u, 0u, 0u, 0x3F800000u);
        while (std::fread(w, 4, 64, o) == 64)
        {
            const uint32_t kind = w[0];
            bool ok = true;
            uint32_t got[8] = {}, n = 0;
            if (kind == 0)
            {
                const Vec4 a = load(w + 4), b = load(w + 8);
                ok = libvu0::innerInputs(a, b);
                if (ok)
                {
                    const Vec4 r = libvu0::innerSummed(a, b);
                    got[0] = laneBits<0>(r), store(got + 1, r), n = 5;
                }
            }
            else if (kind == 1)
            {
                const Vec4 a = load(w + 4), b = load(w + 8);
                store(got, vuMin(a, b)), store(got + 4, vuMax(a, b)), n = 8;
            }
            else if (kind == 2)
            {
                float v[4][3];
                for (int k = 0; k < 4; ++k)
                    std::memcpy(v[k], w + 4 + 4 * k, 12);
                int loops = 0;
                got[0] = collision::boxesOverlap(v[0], v[1], v[2], v[3], loops) ? 1u : 0u;
                got[1] = 32u * static_cast<uint32_t>(loops), n = 2;
            }
            else if (kind == 3 || kind == 5)
            {
                Vec4 q[4];
                for (int k = 0; k < 4; ++k)
                    q[k] = load(w + 16 + 4 * k);
                const collision::PlaneHit h = collision::planeHit(vf0, load(w + 4), load(w + 8), load(w + 12),
                                                                  kind == 3 ? load(w + 16) : q[0], 0u);
                ok = h.ok;
                int hit = h.hit;
                uint32_t calls = kind == 3 ? 4u : 5u, loops = 0;
                if (ok && kind == 5 && h.hit)
                {
                    const collision::QuadInside qi = collision::quadInside(vf0, q, blend<7>(vf0, h.point), h.status);
                    ok = qi.ok, hit = qi.inside, calls += 1u + static_cast<uint32_t>(qi.calls), loops = 1;
                }
                if (ok)
                {
                    std::memcpy(got, w + 36, 12);
                    if (hit)
                        got[0] = laneBits<0>(h.point), got[1] = laneBits<1>(h.point), got[2] = laneBits<2>(h.point);
                    got[3] = static_cast<uint32_t>(hit), got[4] = 8u * calls + 32u * loops, n = 5;
                }
            }
            else
            {
                Vec4 q[4];
                for (int k = 0; k < 4; ++k)
                    q[k] = load(w + 4 + 4 * k);
                const collision::QuadInside qi = collision::quadInside(vf0, q, load(w + 20), 0u);
                ok = qi.ok;
                got[0] = static_cast<uint32_t>(qi.inside), got[1] = 32u + 8u * static_cast<uint32_t>(qi.calls), n = 2;
            }
            if (ok != (w[1] == 1u) && ++collBad <= 5)
                std::printf("collision vector (kind %u): the check %s, the native %s\n", kind, ok ? "ran" : "declined",
                            w[1] ? "ran" : "declined");
            if (!ok)
            {
                ++collDeclined;
                continue;
            }
            ++collCount[kind < 6 ? kind : 0];
            if (std::memcmp(got, w + 40, 4u * n) != 0 && ++collBad <= 5)
                std::printf("collision vector (kind %u) differs\n", kind);
        }
        std::fclose(o);
    }
    bad += collBad;
    std::printf("collision C1: inner %d, sort %d, overlap %d, plane %d, quad %d, probe %d vectors (%d declined), %d differ\n",
                collCount[0], collCount[1], collCount[2], collCount[3], collCount[4], collCount[5], collDeclined, collBad);

    // Collision C2 (<vectors>.grid, the grid: whole calls, 16 words + the image before and after the recompiled function;
    // shadow_test's writer has the layout). The cores run on the image (ImageMem: an access outside it declines); the
    // decision must be the native's, then the image, v0 (the three that return one) and the cycles the recompiled ones.
    struct ImageMem
    {
        std::vector<uint8_t> &img;
        uint32_t at;
        bool ok = true;
        uint32_t calls = 0, loops = 0;
        uint8_t *where(uint32_t a, uint32_t n)
        {
            const uint32_t o = (a & 0x1FFFFFFu) - at;
            if (!ok || (a & (n - 1u)) != 0u || o >= img.size() || o + n > img.size())
            {
                ok = false;
                return nullptr;
            }
            return img.data() + o;
        }
        uint32_t lw(uint32_t a)
        {
            uint32_t v = 0;
            if (uint8_t *p = where(a, 4u))
                std::memcpy(&v, p, 4);
            return v;
        }
        uint32_t lhu(uint32_t a)
        {
            uint16_t v = 0;
            if (uint8_t *p = where(a, 2u))
                std::memcpy(&v, p, 2);
            return v;
        }
        uint32_t lbu(uint32_t a)
        {
            const uint8_t *p = where(a, 1u);
            return p ? *p : 0u;
        }
        Vec4 lq(uint32_t a)
        {
            const uint8_t *p = where(a & ~0xFu, 16u);
            return p ? load(p) : splat(0.0f);
        }
        void sw(uint32_t a, uint32_t v)
        {
            if (uint8_t *p = where(a, 4u))
                std::memcpy(p, &v, 4);
        }
        void sb(uint32_t a, uint32_t v)
        {
            if (uint8_t *p = where(a, 1u))
                *p = static_cast<uint8_t>(v);
        }
        void sq(uint32_t a, Vec4 v)
        {
            if (uint8_t *p = where(a & ~0xFu, 16u))
                store(p, v);
        }
        void call() { ++calls; }
        void loop() { ++loops; }
    };
    int gridCount[6] = {}, gridBad = 0, gridDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".grid").c_str(), "rb"))
    {
        uint32_t w[16], bytes;
        const Vec4 vf0 = bitsOf(0u, 0u, 0u, 0x3F800000u);
        while (std::fread(w, 4, 16, o) == 16 && std::fread(&bytes, 4, 1, o) == 1)
        {
            std::vector<uint8_t> img(bytes), after(bytes);
            if (std::fread(img.data(), 1, bytes, o) != bytes || std::fread(after.data(), 1, bytes, o) != bytes)
                break;
            const uint32_t kind = w[0];
            ImageMem m{img, w[15]};
            const uint16_t status = static_cast<uint16_t>(w[12]);
            uint32_t v0 = 0;
            bool returns = true;
            if (kind <= 1u)
            {
                Vec4 v[3];
                const uint32_t tri = kind == 0u ? w[2] : w[4];
                for (uint32_t k = 0; k < 3u; ++k)
                    v[k] = m.lq((tri & ~0xFu) + 16u * k);
                if (kind == 0u)
                {
                    const collision::TriInside t = collision::triangleInside(vf0, v, m.lq(w[3]), status);
                    m.ok = m.ok && t.ok, m.calls = static_cast<uint32_t>(t.calls), v0 = static_cast<uint32_t>(t.inside);
                }
                else
                {
                    const collision::TriProbe t = collision::triangleProbe(vf0, m.lq(w[2]), m.lq(w[3]), v, status);
                    m.ok = m.ok && t.ok, m.calls = static_cast<uint32_t>(t.calls), v0 = static_cast<uint32_t>(t.hit);
                    if (m.ok && t.hit && w[5] != 0u) // out: x, z, y
                        m.sw(w[5], laneBits<0>(t.point)), m.sw(w[5] + 8u, laneBits<2>(t.point)), m.sw(w[5] + 4u, laneBits<1>(t.point));
                }
            }
            else if (kind == 2u)
                v0 = collision::gridRange(m, w[2], (uint64_t{w[10]} << 32) | w[3], (uint64_t{w[11]} << 32) | w[4]);
            else if (kind == 3u)
                collision::clearSeen(m, w[2], w[3], w[4]), returns = false;
            else if (kind == 4u)
            {
                returns = false;
                if (!collision::gridWalkBounded(w[3], w[4], w[5], w[6], w[7], w[8]))
                    m.ok = false;
                else
                    collision::clearRange(m, w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9]);
            }
            else
                collision::polygonTest(m, vf0, status, w[2], w[3]), returns = false;
            if (m.ok != (w[1] == 1u) && ++gridBad <= 5)
                std::printf("grid vector (kind %u): the check %s, the native %s\n", kind, m.ok ? "ran" : "declined",
                            w[1] ? "ran" : "declined");
            if (!m.ok)
            {
                ++gridDeclined;
                continue;
            }
            ++gridCount[kind < 6u ? kind : 0u];
            const uint32_t cycles = 8u * m.calls + 32u * m.loops;
            if ((img != after || (returns && v0 != w[13]) || cycles != w[14]) && ++gridBad <= 5)
                std::printf("grid vector (kind %u) differs: image %s, v0 %u / %u, cycles %u / %u\n", kind,
                            img == after ? "same" : "differs", v0, w[13], cycles, w[14]);
        }
        std::fclose(o);
    }
    bad += gridBad;
    std::printf("collision C2: triangle %d, triangle probe %d, range %d, cell %d, cells %d, polygon %d vectors (%d declined), "
                "%d differ\n", gridCount[0], gridCount[1], gridCount[2], gridCount[3], gridCount[4], gridCount[5],
                gridDeclined, gridBad);

    // Collision C3 (<vectors>.solid, the solids and the query: whole calls, 24 words + the image before and after the
    // recompiled function; shadow_test's writer has the layout). The cores run on the image as C2's; the frames' window
    // below sp (w[16] - w[17] .. w[16]: the recompiled function's frames) is not compared.
    // SolidMem: the image and the corner tables (0x41D600..6FF, read only); anything else declines
    struct SolidMem
    {
        ImageMem image;
        std::vector<uint8_t> &tables;
        bool ok = true;
        uint32_t calls = 0, loops = 0;
        bool inTables(uint32_t a, uint32_t n) const { return (a & 0x1FFFFFFu) - 0x41D600u < 0x100u && (a & 0x1FFFFFFu) - 0x41D600u + n <= 0x100u; }
        uint32_t lw(uint32_t a)
        {
            if (inTables(a, 4u) && (a & 3u) == 0u)
            {
                uint32_t v;
                std::memcpy(&v, tables.data() + ((a & 0x1FFFFFFu) - 0x41D600u), 4);
                return v;
            }
            const uint32_t v = image.lw(a);
            ok = ok && image.ok;
            return v;
        }
        uint32_t lhu(uint32_t a)
        {
            const uint32_t v = image.lhu(a);
            ok = ok && image.ok;
            return v;
        }
        uint32_t lbu(uint32_t a)
        {
            const uint32_t v = image.lbu(a);
            ok = ok && image.ok;
            return v;
        }
        Vec4 lq(uint32_t a)
        {
            const Vec4 v = image.lq(a);
            ok = ok && image.ok;
            return v;
        }
        void sw(uint32_t a, uint32_t v) { image.sw(a, v), ok = ok && image.ok; }
        void sb(uint32_t a, uint32_t v) { image.sb(a, v), ok = ok && image.ok; }
        void sq(uint32_t a, Vec4 v) { image.sq(a, v), ok = ok && image.ok; }
        void call() { ++calls; }
        void loop() { ++loops; }
    };
    int solidCount[2] = {}, solidBad = 0, solidDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".solid").c_str(), "rb"))
    {
        uint32_t w[24], bytes;
        const Vec4 vf0 = bitsOf(0u, 0u, 0u, 0x3F800000u);
        while (std::fread(w, 4, 24, o) == 24 && std::fread(&bytes, 4, 1, o) == 1)
        {
            std::vector<uint8_t> img(bytes), after(bytes), tables(0x100u);
            if (std::fread(img.data(), 1, bytes, o) != bytes || std::fread(after.data(), 1, bytes, o) != bytes ||
                std::fread(tables.data(), 1, 0x100u, o) != 0x100u)
                break;
            const uint32_t kind = w[0];
            SolidMem m{ImageMem{img, w[15]}, tables};
            const uint16_t status = static_cast<uint16_t>(w[12]);
            uint32_t v0 = 0;
            if (kind == 0u)
                collision::solidsTest(m, vf0, status, w[2], w[3], w[4], w[5]);
            else
                v0 = collision::queryTest(m, vf0, status, w[2], (uint64_t{w[10]} << 32) | w[3], (uint64_t{w[11]} << 32) | w[4],
                                          w[5], w[6], w[7], w[8], w[9], w[16]);
            if (m.ok != (w[1] == 1u) && ++solidBad <= 5)
                std::printf("solid vector (kind %u): the check %s, the native %s\n", kind, m.ok ? "ran" : "declined",
                            w[1] ? "ran" : "declined");
            if (!m.ok)
            {
                ++solidDeclined;
                continue;
            }
            ++solidCount[kind < 2u ? kind : 0u];
            const uint32_t frame = (w[16] - w[17]) - w[15];
            std::memcpy(img.data() + frame, after.data() + frame, w[17]);
            const uint32_t cycles = 8u * m.calls + 32u * m.loops;
            if ((img != after || (kind == 1u && v0 != w[13]) || cycles != w[14]) && ++solidBad <= 5)
                std::printf("solid vector (kind %u) differs: image %s, v0 %u / %u, cycles %u / %u\n", kind,
                            img == after ? "same" : "differs", v0, w[13], cycles, w[14]);
        }
        std::fclose(o);
    }
    bad += solidBad;
    std::printf("collision C3: solids %d, query %d vectors (%d declined), %d differ\n", solidCount[0], solidCount[1],
                solidDeclined, solidBad);

    // Collision C4 (<vectors>.chk, ChkLine: whole calls, 24 words + the image, the scroll D_005CAE50's 0x1A0 bytes and the
    // corner tables; shadow_test's writer has the layout). chkLineTest on ChkMem: the scroll block, the corner tables, else
    // the image; the frames' window below sp is not compared.
    struct ChkMem
    {
        SolidMem solid;
        std::vector<uint8_t> &scroll;
        bool ok = true;
        static bool inScroll(uint32_t a, uint32_t n)
        {
            const uint32_t o = (a & 0x1FFFFFFu) - collision::kChkLineScroll;
            return o < 0x1A0u && o + n <= 0x1A0u;
        }
        uint32_t get(uint32_t a, uint32_t n) // n bytes of the scroll block (aligned for its width, else a decline)
        {
            uint32_t v = 0;
            if ((a & (n - 1u)) != 0u)
                ok = false;
            else
                std::memcpy(&v, scroll.data() + ((a & 0x1FFFFFFu) - collision::kChkLineScroll), n);
            return v;
        }
        void put(uint32_t a, uint32_t v, uint32_t n)
        {
            if ((a & (n - 1u)) != 0u)
                ok = false;
            else
                std::memcpy(scroll.data() + ((a & 0x1FFFFFFu) - collision::kChkLineScroll), &v, n);
        }
        void sync() { ok = ok && solid.ok; }
        uint32_t lw(uint32_t a)
        {
            if (inScroll(a, 4u))
                return get(a, 4u);
            const uint32_t v = solid.lw(a);
            sync();
            return v;
        }
        uint32_t lhu(uint32_t a)
        {
            if (inScroll(a, 2u))
                return get(a, 2u);
            const uint32_t v = solid.lhu(a);
            sync();
            return v;
        }
        uint32_t lbu(uint32_t a)
        {
            if (inScroll(a, 1u))
                return get(a, 1u);
            const uint32_t v = solid.lbu(a);
            sync();
            return v;
        }
        Vec4 lq(uint32_t a)
        {
            if (inScroll(a & ~0xFu, 16u))
            {
                Vec4 v;
                std::memcpy(&v, scroll.data() + (((a & ~0xFu) & 0x1FFFFFFu) - collision::kChkLineScroll), 16);
                return v;
            }
            const Vec4 v = solid.lq(a);
            sync();
            return v;
        }
        void sw(uint32_t a, uint32_t v) { inScroll(a, 4u) ? put(a, v, 4u) : (solid.sw(a, v), sync()); }
        void sb(uint32_t a, uint32_t v) { inScroll(a, 1u) ? put(a, v & 0xFFu, 1u) : (solid.sb(a, v), sync()); }
        void sq(uint32_t a, Vec4 v)
        {
            if (inScroll(a & ~0xFu, 16u))
                std::memcpy(scroll.data() + (((a & ~0xFu) & 0x1FFFFFFu) - collision::kChkLineScroll), &v, 16);
            else
                solid.sq(a, v), sync();
        }
        void call() { solid.call(); }
        void loop() { solid.loop(); }
    };
    int chkCount = 0, chkBad = 0, chkDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".chk").c_str(), "rb"))
    {
        uint32_t w[24], bytes;
        const Vec4 vf0 = bitsOf(0u, 0u, 0u, 0x3F800000u);
        while (std::fread(w, 4, 24, o) == 24 && std::fread(&bytes, 4, 1, o) == 1)
        {
            std::vector<uint8_t> img(bytes), after(bytes), scroll(0x1A0u), scrollAfter(0x1A0u), tables(0x100u);
            if (std::fread(img.data(), 1, bytes, o) != bytes || std::fread(after.data(), 1, bytes, o) != bytes ||
                std::fread(scroll.data(), 1, 0x1A0u, o) != 0x1A0u || std::fread(scrollAfter.data(), 1, 0x1A0u, o) != 0x1A0u ||
                std::fread(tables.data(), 1, 0x100u, o) != 0x100u)
                break;
            ChkMem m{SolidMem{ImageMem{img, w[15]}, tables}, scroll};
            const uint32_t v0 = collision::chkLineTest(m, vf0, static_cast<uint16_t>(w[12]), (uint64_t{w[10]} << 32) | w[2],
                                                       (uint64_t{w[11]} << 32) | w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[16]);
            if (m.ok != (w[1] == 1u) && ++chkBad <= 5)
                std::printf("chk vector: the check %s, the native %s\n", m.ok ? "ran" : "declined", w[1] ? "ran" : "declined");
            if (!m.ok)
            {
                ++chkDeclined;
                continue;
            }
            ++chkCount;
            const uint32_t frame = (w[16] - w[17]) - w[15];
            std::memcpy(img.data() + frame, after.data() + frame, w[17]);
            const uint32_t cycles = 8u * m.solid.calls + 32u * m.solid.loops;
            if ((img != after || scroll != scrollAfter || v0 != w[13] || cycles != w[14]) && ++chkBad <= 5)
                std::printf("chk vector differs: image %s, scroll %s, v0 %u / %u, cycles %u / %u\n", img == after ? "same" : "differs",
                            scroll == scrollAfter ? "same" : "differs", v0, w[13], cycles, w[14]);
        }
        std::fclose(o);
    }
    bad += chkBad;
    std::printf("collision C4: ChkLine %d vectors (%d declined), %d differ\n", chkCount, chkDeclined, chkBad);

    // IK fused (<vectors>.ikg, IK_InverseKinematics' own maths and its ray: whole calls up to the solve; shadow_test's
    // writer has the layout): the ray's ends, ChkLine on the image (chkLineTest on ChkMem, as C4's), the ground step (hard
    // or smoothed) and the hit's lift, against the recompiled function's F +0xA4 / +0xB4 / +0x84 and A +0x1B0.
    int ikgCount = 0, ikgBad = 0, ikgHits = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".ikg").c_str(), "rb"))
    {
        uint32_t w[32];
        const Vec4 vf0 = bitsOf(0u, 0u, 0u, 0x3F800000u);
        while (std::fread(w, 4, 32, o) == 32)
        {
            std::vector<uint8_t> img(w[3]), scroll(0x1A0u), tables(0x100u);
            if (std::fread(img.data(), 1, w[3], o) != w[3] || std::fread(scroll.data(), 1, 0x1A0u, o) != 0x1A0u ||
                std::fread(tables.data(), 1, 0x100u, o) != 0x100u)
                break;
            auto f = [&](int k) { return bitsFloat(w[k]); };
            ChkMem m{SolidMem{ImageMem{img, w[2]}, tables}, scroll};
            const uint32_t F = w[1];
            motion::Exact x;
            const float posy = f(5), la = f(6), lb = f(7), argf = f(8), kb = f(9), ay = f(10), scale = f(11), ty0 = f(13);
            const float startY = motion::ikRayStart(x, posy, la, lb), endY = motion::ikRayEnd(x, posy, argf, kb, ay, scale);
            const Vec4 t = bitsOf(w[12], w[13], w[14], w[15]);
            m.sq(F + 0x90u, t);
            m.sq(F + 0xA0u, bitsOf(w[12], floatBits(startY), w[14], w[15]));
            m.sq(F + 0xB0u, bitsOf(w[12], floatBits(endY), w[14], w[15]));
            m.sw(F + 0x20u, 1u);
            for (uint32_t k = 0; k < 4u; ++k)
                m.sw(F + 8u * k, 0u);
            const uint32_t hit = collision::chkLineTest(m, vf0, static_cast<uint16_t>(w[4]), F + 0xA0u, F + 0xB0u, F + 0x90u, 0u, 2u,
                                                        0u, 0u, 0u, F);
            const float hy = bitsFloat(m.lw(F + 0x94u));
            float ty = ty0, g = f(16);
            if (w[18])
                ty = hy, g = bitsFloat(0u);
            else
            {
                const float step = motion::ikGroundStep(x, hy, ty0, ay, scale, g, f(17));
                g = x.add(g, step);
                ty = motion::ikGroundTarget(x, g, ay, scale, ty0);
            }
            if (hit)
            {
                const float y1 = motion::ikHitPoint(x, ty, ay, scale);
                if (motion::ikHitLift(x, ty, ay))
                    ty = y1;
                ++ikgHits;
            }
            ++ikgCount;
            if ((!m.ok || !x.ok || floatBits(startY) != w[19] || floatBits(endY) != w[20] || floatBits(ty) != w[21] ||
                 floatBits(g) != w[22]) && ++ikgBad <= 5)
                std::printf("ikg vector differs: ok %d/%d, start %08X / %08X, end %08X / %08X, ty %08X / %08X, g %08X / %08X\n",
                            m.ok, x.ok, floatBits(startY), w[19], floatBits(endY), w[20], floatBits(ty), w[21], floatBits(g), w[22]);
        }
        std::fclose(o);
    }
    bad += ikgBad;
    std::printf("IK fused: %d vectors (%d with a hit), %d differ\n", ikgCount, ikgHits, ikgBad);

    // C5's floor (<vectors>.flr, func_001329C0 fused: whole calls; shadow_test's writer has the layout): floorBody on FloorMem
    // (ChkMem: the scroll block, the corner tables, else the image; sq of a whole register / sd as words) against the
    // recompiled function's image, scroll, v0 and cycles; the frames' window below the floor's own frame is not compared.
    struct FloorMem
    {
        ChkMem &c;
        bool ok = true;
        void sync() { ok = ok && c.ok; }
        uint32_t lw(uint32_t a) { const uint32_t v = c.lw(a); sync(); return v; }
        uint32_t lhu(uint32_t a) { const uint32_t v = c.lhu(a); sync(); return v; }
        uint32_t lbu(uint32_t a) { const uint32_t v = c.lbu(a); sync(); return v; }
        Vec4 lq(uint32_t a) { const Vec4 v = c.lq(a); sync(); return v; }
        void sw(uint32_t a, uint32_t v) { c.sw(a, v), sync(); }
        void sb(uint32_t a, uint32_t v) { c.sb(a, v), sync(); }
        void sq(uint32_t a, Vec4 v) { c.sq(a, v), sync(); }
        void sd(uint32_t a, uint64_t v)
        {
            if ((a & 7u) != 0u)
                ok = false;
            c.sw(a, static_cast<uint32_t>(v)), c.sw(a + 4u, static_cast<uint32_t>(v >> 32)), sync();
        }
        void sqBytes(uint32_t a, const void *v16)
        {
            uint32_t w[4];
            std::memcpy(w, v16, 16);
            if ((a & 15u) != 0u)
                ok = false;
            for (uint32_t k = 0; k < 4u; ++k)
                c.sw(a + 4u * k, w[k]);
            sync();
        }
        void call() { c.call(); }
        void loop() { c.loop(); }
    };
    int flrCount = 0, flrBad = 0, flrDeclined = 0, flrLoops = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".flr").c_str(), "rb"))
    {
        uint32_t w[64], bytes;
        while (std::fread(w, 4, 64, o) == 64 && std::fread(&bytes, 4, 1, o) == 1)
        {
            std::vector<uint8_t> img(bytes), after(bytes), scroll(0x1A0u), scrollAfter(0x1A0u), tables(0x100u);
            if (std::fread(img.data(), 1, bytes, o) != bytes || std::fread(after.data(), 1, bytes, o) != bytes ||
                std::fread(scroll.data(), 1, 0x1A0u, o) != 0x1A0u || std::fread(scrollAfter.data(), 1, 0x1A0u, o) != 0x1A0u ||
                std::fread(tables.data(), 1, 0x100u, o) != 0x100u)
                break;
            ChkMem cm{SolidMem{ImageMem{img, w[16]}, tables}, scroll};
            FloorMem m{cm};
            collision::FloorIn in;
            in.vf0 = bitsOf(0u, 0u, 0u, 0x3F800000u), in.status = static_cast<uint16_t>(w[15]);
            for (int k = 0; k < 4; ++k)
                in.a[k] = w[2 + k];
            in.f12 = w[6], in.ra = (uint64_t{w[8]} << 32) | w[7];
            for (int k = 0; k < 6; ++k)
                in.f[k] = w[9 + k];
            for (int k = 0; k < 9; ++k)
                std::memcpy(in.saved[k], &w[20 + 4 * k], 16);
            collision::FloorEnd end;
            const uint32_t F = w[17] - 0x170u;
            const uint32_t v0 = collision::floorBody(m, in, F, end);
            if (m.ok != (w[1] == 1u) && ++flrBad <= 5)
                std::printf("flr vector: the check %s, the native %s\n", m.ok ? "ran" : "declined", w[1] ? "ran" : "declined");
            if (!m.ok)
            {
                ++flrDeclined;
                continue;
            }
            ++flrCount, flrLoops += end.loop;
            const uint32_t window = (F - 0x550u) - w[16];
            std::memcpy(img.data() + window, after.data() + window, 0x550u);
            const uint32_t cycles = 8u * cm.solid.calls + 32u * cm.solid.loops;
            if ((img != after || scroll != scrollAfter || v0 != w[18] || cycles != w[19]) && ++flrBad <= 5)
                std::printf("flr vector differs: image %s, scroll %s, v0 %u / %u, cycles %u / %u\n", img == after ? "same" : "differs",
                            scroll == scrollAfter ? "same" : "differs", v0, w[18], cycles, w[19]);
        }
        std::fclose(o);
    }
    bad += flrBad;
    std::printf("collision C5: the floor %d vectors (%d stepped, %d declined), %d differ\n", flrCount, flrLoops, flrDeclined, flrBad);

    // C5 W2 (<vectors>.wal: 0x12FC20 / 0x1311A0 / 0x1321D8; shadow_test's writer has the layout): their bodies on WallMem
    // (FloorMem's, plus the debug word 0x747A34 as recorded) against the recompiled function's image (the window below its
    // own frame not compared), scroll, v0 and cycles
    struct WallMem
    {
        FloorMem &f;
        uint32_t debug;
        bool ok = true;
        void sync() { ok = ok && f.ok; }
        uint32_t lw(uint32_t a)
        {
            if ((a & 0x1FFFFFFu) == 0x747A34u)
                return debug;
            const uint32_t v = f.lw(a);
            sync();
            return v;
        }
        uint32_t lhu(uint32_t a) { const uint32_t v = f.lhu(a); sync(); return v; }
        uint32_t lbu(uint32_t a) { const uint32_t v = f.lbu(a); sync(); return v; }
        Vec4 lq(uint32_t a) { const Vec4 v = f.lq(a); sync(); return v; }
        void sw(uint32_t a, uint32_t v) { f.sw(a, v), sync(); }
        void sb(uint32_t a, uint32_t v) { f.sb(a, v), sync(); }
        void sq(uint32_t a, Vec4 v) { f.sq(a, v), sync(); }
        void sd(uint32_t a, uint64_t v) { f.sd(a, v), sync(); }
        void sqBytes(uint32_t a, const void *v16) { f.sqBytes(a, v16), sync(); }
        void call() { f.call(); }
        void loop() { f.loop(); }
    };
    int walCount[3] = {}, walBad = 0, walDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".wal").c_str(), "rb"))
    {
        uint32_t w[96], bytes;
        while (std::fread(w, 4, 96, o) == 96 && std::fread(&bytes, 4, 1, o) == 1)
        {
            std::vector<uint8_t> img(bytes), after(bytes), scroll(0x1A0u), scrollAfter(0x1A0u), tables(0x100u);
            if (std::fread(img.data(), 1, bytes, o) != bytes || std::fread(after.data(), 1, bytes, o) != bytes ||
                std::fread(scroll.data(), 1, 0x1A0u, o) != 0x1A0u || std::fread(scrollAfter.data(), 1, 0x1A0u, o) != 0x1A0u ||
                std::fread(tables.data(), 1, 0x100u, o) != 0x100u)
                break;
            ChkMem cm{SolidMem{ImageMem{img, w[26]}, tables}, scroll};
            FloorMem fm{cm};
            WallMem m{fm, w[30]};
            const int which = static_cast<int>(w[0]);
            uint64_t a[8];
            for (int k = 0; k < 8; ++k)
                a[k] = (uint64_t{w[3 + 2 * k]} << 32) | w[2 + 2 * k];
            collision::SphereRegs regs;
            for (int k = 0; k < 8; ++k)
                std::memcpy(regs.s[k], &w[32 + 4 * k], 16);
            std::memcpy(regs.fp, &w[64], 16);
            regs.ra = (uint64_t{w[21]} << 32) | w[20];
            for (int k = 0; k < 3; ++k)
                regs.f[k] = w[22 + k];
            collision::WallVu vu;
            vu.vf0 = bitsOf(0u, 0u, 0u, 0x3F800000u), vu.vf6w = w[19], vu.status = static_cast<uint16_t>(w[25]);
            motion::Exact x;
            const uint32_t frame = which == 0 ? collision::kPushPolygonFrame : which == 1 ? collision::kSolidsFrame
                                                                                         : collision::kWallQueryFrame;
            const uint32_t window = which == 0 ? 0x420u : which == 1 ? 0x3C0u : 0x510u;
            const uint32_t F = w[27] - frame;
            uint32_t v0 = 0;
            if (which == 0)
                collision::pushPolygonBody(m, x, vu, regs, F, a[0], a[1]);
            else if (which == 1)
                collision::solidsBody(m, x, vu, regs, F, a[0], a[1]);
            else
            {
                collision::WallArgs wa;
                wa.a0 = a[0], wa.a1 = a[1], wa.a2 = a[2], wa.a3 = a[3], wa.t0 = a[4], wa.t1 = a[5], wa.t2 = a[6], wa.t3 = a[7];
                std::memcpy(&wa.f12, &w[18], 4);
                v0 = collision::wallQueryBody(m, x, vu, regs, F, wa);
            }
            const bool ran = m.ok && x.ok && regs.ra == ((uint64_t{w[21]} << 32) | w[20]);
            if (ran != (w[1] == 1u) && ++walBad <= 5)
                std::printf("wal vector (%d): the check %s, the native %s\n", which, ran ? "ran" : "declined", w[1] ? "ran" : "declined");
            if (!ran)
            {
                ++walDeclined;
                continue;
            }
            ++walCount[which];
            const uint32_t below = ((w[27] & 0x1FFFFFFu) - window) - w[26];
            std::memcpy(img.data() + below, after.data() + below, window - frame);
            const uint32_t cycles = 8u * cm.solid.calls + 32u * cm.solid.loops;
            if ((img != after || scroll != scrollAfter || (which == 2 && v0 != w[28]) || cycles != w[29]) && ++walBad <= 5)
                std::printf("wal vector (%d) differs: image %s, scroll %s, v0 %u / %u, cycles %u / %u\n", which,
                            img == after ? "same" : "differs", scroll == scrollAfter ? "same" : "differs", v0, w[28], cycles,
                            w[29]);
        }
        std::fclose(o);
    }
    bad += walBad;
    std::printf("collision C5 W2: 0x12FC20 %d / 0x1311A0 %d / 0x1321D8 %d vectors (%d declined), %d differ\n", walCount[0],
                walCount[1], walCount[2], walDeclined, walBad);

    // C5 W1 (<vectors>.sph: the sphere leaves; shadow_test's writer has the layout): their bodies on SphMem (the operands'
    // 0x400 bytes and the frames' window; misaligned or elsewhere: a decline) against the recompiled function's operands,
    // window, v0, saved registers' reloads and cycles.
    struct SphMem
    {
        std::vector<uint8_t> &ops, &win;
        uint32_t opsAt, winAt;
        bool ok = true;
        uint32_t calls = 0;
        uint8_t *where(uint32_t a, uint32_t n)
        {
            const uint32_t o = a & 0x1FFFFFFu;
            if (!ok || (a & (n - 1u)) != 0u)
                return ok = false, nullptr;
            if (o - opsAt < ops.size() && o - opsAt + n <= ops.size())
                return ops.data() + (o - opsAt);
            if (o - winAt < win.size() && o - winAt + n <= win.size())
                return win.data() + (o - winAt);
            return ok = false, nullptr;
        }
        uint32_t lw(uint32_t a)
        {
            uint32_t v = 0;
            if (uint8_t *p = where(a, 4u))
                std::memcpy(&v, p, 4);
            return v;
        }
        Vec4 lq(uint32_t a)
        {
            const uint8_t *p = where(a & ~0xFu, 16u);
            return p ? load(p) : splat(0.0f);
        }
        void sw(uint32_t a, uint32_t v)
        {
            if (uint8_t *p = where(a, 4u))
                std::memcpy(p, &v, 4);
        }
        void sq(uint32_t a, Vec4 v)
        {
            if (uint8_t *p = where(a & ~0xFu, 16u))
                store(p, v);
        }
        void sd(uint32_t a, uint64_t v)
        {
            if (uint8_t *p = where(a, 8u))
                std::memcpy(p, &v, 8);
        }
        void sqBytes(uint32_t a, const void *v16)
        {
            if (uint8_t *p = where(a, 16u))
                std::memcpy(p, v16, 16);
        }
        void call() { ++calls; }
    };
    int sphCount[3] = {}, sphBad = 0, sphDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".sph").c_str(), "rb"))
    {
        uint32_t w[96];
        while (std::fread(w, 4, 96, o) == 96)
        {
            const int which = static_cast<int>(w[0]);
            const uint32_t window = which == 0 ? 0x1A0u : which == 1 ? 0x230u : 0x240u;
            const uint32_t frame = which == 0 ? 0x1A0u : which == 1 ? 0x90u : 0xA0u;
            std::vector<uint8_t> ops(0x400u), opsAfter(0x400u), win(window), winAfter(window);
            if (std::fread(ops.data(), 1, 0x400u, o) != 0x400u || std::fread(opsAfter.data(), 1, 0x400u, o) != 0x400u ||
                std::fread(win.data(), 1, window, o) != window || std::fread(winAfter.data(), 1, window, o) != window)
                break;
            const uint32_t sp = w[25];
            SphMem m{ops, win, w[26] & 0x1FFFFFFu, (sp & 0x1FFFFFFu) - window};
            motion::Exact x;
            collision::SphereVu vu{bitsOf(0u, 0u, 0u, 0x3F800000u), w[15]};
            collision::SphereRegs r;
            for (int k = 0; k < 8; ++k)
                std::memcpy(r.s[k], &w[32 + 4 * k], 16);
            std::memcpy(r.fp, &w[64], 16);
            std::memcpy(&r.ra, &w[16], 8);
            std::memcpy(r.f, &w[18], 28);
            uint64_t a64[6];
            std::memcpy(a64, &w[2], 48);
            const float f12 = bitsFloat(w[14]);
            const uint32_t F = sp - frame;
            uint32_t v0 = 0;
            if (which == 0)
                collision::closestBody(m, x, vu, r, F, a64[0], a64[1], a64[2], a64[3], a64[4]);
            else if (which == 1)
                v0 = collision::sphereTriangleBody(m, x, vu, r, F, a64, a64[4], f12);
            else
                v0 = collision::sphereSquareBody(m, x, vu, r, F, a64, a64[4], a64[5], f12);
            uint64_t ra;
            std::memcpy(&ra, &w[16], 8);
            const bool took = m.ok && x.ok && r.ra == ra;
            if (took != (w[1] == 1u) && ++sphBad <= 5)
                std::printf("sph vector: the check %s, the native %s\n", took ? "ran" : "declined", w[1] ? "ran" : "declined");
            if (!took)
            {
                ++sphDeclined;
                continue;
            }
            ++sphCount[which];
            const uint32_t cycles = 8u * m.calls;
            if ((ops != opsAfter || win != winAfter || (which != 0 && v0 != w[27]) || cycles != w[28]) && ++sphBad <= 5)
                std::printf("sph vector %d differs: operands %s, window %s, v0 %u / %u, cycles %u / %u\n", which,
                            ops == opsAfter ? "same" : "differ", win == winAfter ? "same" : "differs", v0, w[27], cycles, w[28]);
        }
        std::fclose(o);
    }
    bad += sphBad;
    std::printf("collision C5 W1: the sphere leaves %d / %d / %d vectors (0x135348 / SphereTriangle / SphereSquare; %d declined), "
                "%d differ\n", sphCount[0], sphCount[1], sphCount[2], sphDeclined, sphBad);

    // C5 W1 (<vectors>.vul): capVu0LengthSq, sceVu0SubVector, sceVu0DivVector as their natives compute them
    int vulCount = 0, vulBad = 0, vulDeclined = 0;
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".vul").c_str(), "rb"))
    {
        uint32_t w[24];
        while (std::fread(w, 4, 24, o) == 24)
        {
            const Vec4 a = bitsOf(w[2], w[3], w[4], w[5]), b = bitsOf(w[6], w[7], w[8], w[9]);
            uint16_t status = static_cast<uint16_t>(w[11]);
            Vec4 r = splat(0.0f);
            float q = 0.0f;
            bool took = true;
            if (w[0] == 0u)
                took = libvu0::finiteXyz(a), r = libvu0::squaresSummed(a, a);
            else if (w[0] == 1u)
                took = libvu0::finiteInputs(a) && libvu0::finiteInputs(b), r = sub(a, b);
            else
            {
                const uint32_t ex = (w[10] >> 23) & 0xFFu;
                took = ex >= 64u && ex <= 190u && libvu0::finiteInputs(a);
                q = libvu0::vuDiv(status, motion::one(), bitsFloat(w[10]));
                r = mul(a, splat(q));
            }
            if (took != (w[1] == 1u) && ++vulBad <= 5)
                std::printf("vul vector %u: the check %s, the native %s\n", w[0], took ? "ran" : "declined", w[1] ? "ran" : "declined");
            if (!took)
            {
                ++vulDeclined;
                continue;
            }
            ++vulCount;
            uint32_t got[4];
            store(got, r);
            const bool same = std::memcmp(got, &w[12], 16) == 0 && (w[0] != 2u || (floatBits(q) == w[16] && status == w[17]));
            if (!same && ++vulBad <= 5)
                std::printf("vul vector %u differs: %08X %08X %08X %08X / %08X %08X %08X %08X\n", w[0], got[0], got[1], got[2],
                            got[3], w[12], w[13], w[14], w[15]);
        }
        std::fclose(o);
    }
    bad += vulBad;
    std::printf("collision C5 W1: the VU leaves %d vectors (%d declined), %d differ\n", vulCount, vulDeclined, vulBad);

#ifdef KAMITE_CHECK_CLOTH
    // Rung 4 cloth K1 (<vectors>.clo; shadow_test's writer has the layout): cloth_core.h's pieces against the recompiled
    // leaves, then whole bodies (segmentBody, volumeEntry) against shadow_test's build of them. The cloth natives use the
    // runtime's own FPU / VU ops: this check needs the runtime's headers (x86: SSE; no plain C++ or NEON build of them).
    int cloCount = 0, cloBad = 0, cloBodies = 0;
    // the game thread's float environment, as shadow_test and the game run them (round toward zero, denormals flushed)
    _mm_setcsr((_mm_getcsr() & ~0x6000u) | 0x6000u | 0x8040u);
    if (std::FILE *o = std::fopen((std::string(argv[1]) + ".clo").c_str(), "rb"))
    {
        namespace cl = kamite::native::cloth;
        uint32_t w[64];
        const uint32_t vf0w[4] = {0u, 0u, 0u, 0x3F800000u};
        __m128 vf0;
        std::memcpy(&vf0, vf0w, 16);
        const float atanC[9] = {cl::bitsf(0x3F7FFFF5u), cl::bitsf(0xBEAAA61Cu), cl::bitsf(0x3E4C40A6u), cl::bitsf(0xBE0E6C63u),
                                cl::bitsf(0x3DC577DFu), cl::bitsf(0xBD6501C4u), cl::bitsf(0x3CB31652u), cl::bitsf(0xBB84D7E7u),
                                cl::bitsf(0x3F490FDBu)};
        long pos = 0;
        // the leaf records come first (64 words, kind 1-9); the bodies after (kind 100 / 101)
        while (std::fread(w, 4, 1, o) == 1)
        {
            if (w[0] >= 100u)
            {
                uint32_t ni, no;
                if (std::fread(&ni, 4, 1, o) != 1)
                    break;
                std::vector<uint8_t> in(ni);
                if (std::fread(in.data(), 1, ni, o) != ni || std::fread(&no, 4, 1, o) != 1)
                    break;
                std::vector<uint8_t> want(no), got;
                if (std::fread(want.data(), 1, no, o) != no)
                    break;
                ++cloBodies;
                const uint32_t sp = 0xF0000u - 0x190u;
                if (w[0] == 100u)
                {
                    cl::SegFrame F;
                    size_t at = 0;
                    std::memcpy(F.b, in.data(), sizeof(F.b)), at += sizeof(F.b);
                    float nl[3], n[3];
                    int32_t cnt;
                    std::memcpy(nl, in.data() + at, 12), at += 12;
                    std::memcpy(n, in.data() + at, 12), at += 12;
                    std::memcpy(&cnt, in.data() + at, 4), at += 4;
                    std::vector<cl::SegVolume> vols(static_cast<size_t>(cnt));
                    if (cnt)
                        std::memcpy(vols.data(), in.data() + at, sizeof(cl::SegVolume) * vols.size());
                    cl::SegResult r;
                    cl::segmentBody(F, sp, vf0, nl, n, cnt, vols.data(), r);
                    const uint32_t res[3] = {r.writeBack ? 1u : 0u, static_cast<uint32_t>(r.calls), static_cast<uint32_t>(r.loops)};
                    got.assign(F.b, F.b + sizeof(F.b));
                    got.insert(got.end(), reinterpret_cast<const uint8_t *>(res), reinterpret_cast<const uint8_t *>(res) + 12);
                }
                else
                {
                    cl::FrameImage<0x150> F;
                    alignas(16) uint8_t rec[0xC0];
                    uint32_t recGuest;
                    cl::VolDesc d;
                    size_t at = 0;
                    std::memcpy(F.b, in.data(), sizeof(F.b)), at += sizeof(F.b);
                    std::memcpy(rec, in.data() + at, sizeof(rec)), at += sizeof(rec);
                    std::memcpy(&recGuest, in.data() + at, 4), at += 4;
                    std::memcpy(&d, in.data() + at, sizeof(d));
                    int calls = 0;
                    cl::volumeEntry(F, rec, recGuest, sp, vf0, d, calls);
                    got.assign(F.b, F.b + sizeof(F.b));
                    got.insert(got.end(), rec, rec + sizeof(rec));
                    got.insert(got.end(), reinterpret_cast<const uint8_t *>(&calls), reinterpret_cast<const uint8_t *>(&calls) + 4);
                }
                if (got != want && ++cloBad <= 5)
                    std::printf("clo body %u differs\n", w[0]);
                continue;
            }
            if (std::fread(w + 1, 4, 63, o) != 63)
                break;
            ++cloCount;
            uint32_t g[16] = {};
            auto F = [](uint32_t b) { return cl::bitsf(b); };
            __m128 a, b, c;
            switch (w[0])
            {
            case 1:
                g[0] = cl::fbits(cl::atan2Exact(F(w[1]), F(w[2]), atanC, vf0));
                break;
            case 2:
                g[0] = cl::fbits(cl::acosExact(F(w[1]), atanC, vf0));
                break;
            case 3:
            {
                const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&w[4]);
                cl::mtxInverseExact(bytes + w[1], bytes + (w[1] & ~0xFu), reinterpret_cast<uint8_t *>(g), vf0);
                break;
            }
            case 4:
                std::memcpy(&a, &w[4], 16), std::memcpy(&b, &w[8], 16), std::memcpy(&c, &w[12], 16);
                c = cl::outerExact(a, b, c);
                std::memcpy(g, &c, 16);
                break;
            case 5:
            {
                __m128 m[4];
                std::memcpy(m, &w[4], 64), std::memcpy(&b, &w[20], 16);
                c = cl::segApply(m, b);
                std::memcpy(g, &c, 16);
                break;
            }
            case 6:
                std::memcpy(&a, &w[4], 16);
                g[0] = cl::fbits(cl::segLength(vf0, a));
                break;
            case 7:
                std::memcpy(&a, &w[4], 16);
                g[0] = cl::fbits(cl::lengthSqExact(a));
                break;
            case 8:
            {
                R5900Context ctx{};
                std::memcpy(&ctx.f[12], &w[1], 4);
                cl::adjustTheta(&ctx);
                std::memcpy(g, &ctx.f[0], 4);
                break;
            }
            default:
            {
                R5900Context ctx{};
                std::memcpy(&ctx.f[12], &w[1], 4);
                std::memcpy(&ctx.vu0_vf[0], vf0w, 16);
                cl::capVu0Sin(&ctx, reinterpret_cast<const uint8_t *>(&w[4]));
                std::memcpy(g, &ctx.f[0], 4);
                break;
            }
            }
            const uint32_t *want = (w[0] == 3u || w[0] == 5u) ? &w[32] : &w[16];
            const size_t words = w[0] == 3u ? 16 : (w[0] == 4u || w[0] == 5u) ? 4 : 1;
            if (std::memcmp(g, want, 4 * words) != 0 && ++cloBad <= 5)
                std::printf("clo vector kind %u differs: %08X / %08X (in %08X %08X)\n", w[0], g[0], want[0], w[1], w[2]);
            (void)pos;
        }
        std::fclose(o);
    }
    bad += cloBad;
    std::printf("cloth K1: %d leaf vectors, %d whole bodies, %d differ\n", cloCount, cloBodies, cloBad);
#endif
    std::printf("%s: %d vectors, %d differ; RotMatrix %d vectors, %d differ; batch 1 maths %d vectors, %d differ; batch 2 "
                "maths %d vectors, %d differ; motion %d vectors, %d differ; blend %d vectors, %d differ; twist %d vectors, "
                "%d differ; track %d vectors, %d differ; decode %d vectors (%d declined), %d differ\n", path, count,
                bad - CLO_BAD - rotBad - opsBad - b2Bad - motionBad - blendBad - twistBad - trackBad - decodeBad - kind3Bad - eulerBad - asinBad - aimBad - ikBad - collBad - gridBad - solidBad - chkBad - ikgBad - flrBad - sphBad - vulBad - walBad, rotCount, rotBad,
                opsCount, opsBad, b2Count, b2Bad, motionCount, motionBad, blendCount, blendBad, twistCount, twistBad,
                trackCount, trackBad, decodeCount, decodeDeclined, decodeBad);
    return bad ? 1 : 0;
}
