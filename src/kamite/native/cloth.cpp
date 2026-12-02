// Native cloth functions (rung 4, claude/rung4-cloth-map.md; K, Dec 1: K1 the cloth step's helpers and leaves, K2 the
// step 0x104010 fused). Switch: KAMITE_NATIVE_CLOTH (unset = the checked ones, 1 = all, 0 = none); a native that is not
// checked yet runs in the shadow harness during dev replays only.
//
// The bodies are cloth_core.h's: the recompiled code's own float functions, so no float declines (grill 10). The leaves
// (Adjust_theta, capVu0Sin) leave the whole context as the recompiled code does (no caller scan needed).

#include "kamite/native/native.h"
#include "kamite/native/cloth_core.h"
#include "kamite/native/collision_mem.h"
#include "kamite/native/ee_ctx.h"
#include "kamite/native/libvu0_core.h"
#include "kamite/native/motion_core.h"
#include "kamite/cloth_pace.h"

#include <algorithm>
#include <cstring>
#include <type_traits>
#include <vector>

#if defined(KAMITE_STEP_AUDIT)
void kmStepAuditMiss(uint32_t offset, uint32_t size, bool write); // the sandbox's shadow_test (K2's audit build)
#endif

namespace kamite::native::cloth
{
    namespace
    {
        namespace e = kamite::native::ee;

        // jr ra at `jr` with a real delay slot (done by the body): branch_pc = the jr's address
        void returnFrom(R5900Context *ctx, uint32_t jr)
        {
            ctx->pc = e::u32(ctx, e::ra);
            ctx->branch_pc = jr;
            ctx->in_delay_slot = false;
        }

        constexpr uint32_t kAdjustTheta = 0x1F7D48u, kCapVu0Sin = 0x1F7EF0u, kSinTable = 0x3BF140u;

        template <class Env>
        bool adjustThetaNative(Env &, R5900Context *ctx)
        {
            if (!adjustTheta(ctx))
                return false; // the add overflows: the recompiled code raises the exception
            returnFrom(ctx, 0x1F7D94u);
            return true;
        }

        template <class Env>
        bool capVu0SinNative(Env &env, R5900Context *ctx)
        {
            uint32_t table;
            if (!plainRam(kSinTable, 16u, table))
                return false;
            capVu0Sin(ctx, env.at(table, 16u));
            returnFrom(ctx, 0x1F7FACu);
            return true;
        }

        // ---- strcmp 0x3A5678 (newlib's EE strcmp; asm, a leaf, kChargeAtEnd): (a0 | a1) & 7 -> the byte loop; & 0xF ->
        // the doubleword scan (ld, the dsubu / nor / and zero-byte test with a3 = 0x0101.., a2 = 0x8080..); else the
        // quadword scan (lq, psubw equal test, psubb / pnor / pand zero-byte test, pcpyud folds); a mismatch or a zero
        // byte ends in the byte loop (lb / lbu), v0 = *a0 - *a1 as bytes. Every register write the generated code makes
        // (whole 128-bit for lq / pcpyld / psubw / pnor / psubb / pand / pcpyud; low 64 bits else, upper kept), branch_pc of
        // each branch with a real delay slot, the back-edges charged 32 (at the end). Any byte outside plain RAM declines
        // (before anything is written: the registers live in locals).
        inline uint32_t laneBitsAt(Vec4 v, int k)
        {
            alignas(16) uint32_t w[4];
            store(w, v);
            return w[k];
        }
        constexpr uint32_t kStrcmp = 0x3A5678u;
        struct Gpr
        {
            __m128i r[11];
            uint64_t lo(int i) const { return static_cast<uint64_t>(_mm_cvtsi128_si64(r[i])); }
            void setLo(int i, uint64_t v) { r[i] = _mm_insert_epi64(r[i], static_cast<int64_t>(v), 0); }
            void setS32(int i, uint32_t v) { setLo(i, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v)))); }
            uint32_t u32(int i) const { return static_cast<uint32_t>(lo(i)); }
        };
        template <class Env>
        bool strcmpNative(Env &env, R5900Context *ctx)
        {
            Gpr g;
            for (int i = 2; i <= 10; ++i)
                g.r[i] = ctx->r[i];
            g.r[0] = _mm_setzero_si128();
            uint32_t branchPc = ctx->branch_pc;
            bool ok = true;
            auto rd8 = [&](uint32_t a) -> uint8_t {
                uint32_t o;
                if (!plainRam(a, 1u, o))
                    return ok = false, 0u;
                return *env.at(o, 1u);
            };
            auto rd64 = [&](uint32_t a) -> uint64_t {
                uint32_t o;
                uint64_t v = 0;
                if (!plainRam(a, 8u, o))
                    return ok = false, 0u;
                std::memcpy(&v, env.at(o, 8u), 8);
                return v;
            };
            auto rd128 = [&](uint32_t a) -> __m128i {
                uint32_t o;
                __m128i v = _mm_setzero_si128();
                if (!plainRam(a & ~0xFu, 16u, o))
                    return ok = false, v;
                std::memcpy(&v, env.at(o, 16u), 16);
                return v;
            };
            enum { v0 = 2, v1 = 3, a0 = 4, a1 = 5, a2 = 6, a3 = 7, t0 = 8, t1 = 9, t2 = 10 };
            g.setLo(t0, g.lo(a0) | g.lo(a1));
            g.setLo(v0, g.lo(t0) & 7u);
            if (g.lo(v0) != 0u)
            {
                branchPc = 0x3A5680u;
                g.setS32(v0, static_cast<uint32_t>(static_cast<int8_t>(rd8(g.u32(a0)))));
                goto byteTest;
            }
            g.setLo(t1, g.lo(t0) & 15u);
            {
                const uint64_t k01 = ((((0x8080ull << 16) | 0x8080u) << 16 | 0x8080u) << 9) | 0x101u;
                const uint64_t k80 = ((((0x8080ull << 16) | 0x8080u) << 16 | 0x8080u) << 16) | 0x8080u;
                g.setLo(a3, k01);
                g.setLo(a2, k80);
            }
            branchPc = 0x3A56C4u;
            g.setLo(v0, rd64(g.u32(a1)));
            if (g.lo(t1) != 0u)
                goto dword;
            g.r[v1] = rd128(g.u32(a0));
            g.r[t0] = PS2_PCPYLD(g.r[a3], g.r[a3]);
            g.r[v0] = rd128(g.u32(a1));
            g.r[t2] = PS2_PCPYLD(g.r[a2], g.r[a2]);
            g.r[a3] = PS2_PSUBW(g.r[v0], g.r[v1]);
            g.r[a2] = _mm_unpackhi_epi64(g.r[a3], g.r[a0]);
            g.setLo(v1, g.lo(a2) | g.lo(a3));
            if (g.lo(v1) != 0u)
            {
                branchPc = 0x3A56E8u;
                g.setS32(v0, static_cast<uint32_t>(static_cast<int8_t>(rd8(g.u32(a0)))));
                goto byteTest;
            }
            g.r[v0] = rd128(g.u32(a0));
            g.r[v1] = PS2_PNOR(g.r[0], g.r[v0]);
        qword:
            if (!ok)
                return false;
            g.r[v0] = PS2_PSUBB(g.r[v0], g.r[t0]);
            g.r[v0] = PS2_PAND(g.r[v0], g.r[v1]);
            g.r[v0] = PS2_PAND(g.r[v0], g.r[t2]);
            g.r[v1] = _mm_unpackhi_epi64(g.r[v0], g.r[a0]);
            g.setLo(a2, g.lo(v1) | g.lo(v0));
            branchPc = 0x3A570Cu;
            {
                const bool zero = g.lo(a2) == 0u;
                g.setS32(a0, g.u32(a0) + 16u);
                if (!zero)
                {
                    branchPc = 0x3A5714u;
                    g.setLo(v0, 0u);
                    goto done;
                }
            }
            g.setS32(a1, g.u32(a1) + 16u);
            g.r[v0] = rd128(g.u32(a0));
            g.r[v1] = rd128(g.u32(a1));
            g.r[a3] = PS2_PSUBW(g.r[v0], g.r[v1]);
            g.r[a2] = _mm_unpackhi_epi64(g.r[a3], g.r[a0]);
            g.setLo(t1, g.lo(a2) | g.lo(a3));
            if (g.lo(t1) == 0u)
            {
                branchPc = 0x3A5734u;
                g.r[v1] = PS2_PNOR(g.r[0], g.r[v0]);
                env.checkpoint(32u);
                goto qword;
            }
            branchPc = 0x3A573Cu;
            g.setS32(v0, static_cast<uint32_t>(static_cast<int8_t>(rd8(g.u32(a0)))));
            goto byteTest;
        dword:
            g.setLo(v1, rd64(g.u32(a0)));
            if (g.lo(v1) != g.lo(v0))
            {
                branchPc = 0x3A5748u;
                g.setS32(v0, static_cast<uint32_t>(static_cast<int8_t>(rd8(g.u32(a0)))));
                goto byteTest;
            }
            g.setLo(v0, rd64(g.u32(a0)));
            g.setLo(t0, ~g.lo(v0));
        dwordLoop:
            if (!ok)
                return false;
            g.setLo(v0, g.lo(v0) - g.lo(a3));
            g.setLo(v0, g.lo(v0) & g.lo(t0));
            g.setLo(v0, g.lo(v0) & g.lo(a2));
            branchPc = 0x3A5764u;
            {
                const bool zero = g.lo(v0) == 0u;
                g.setS32(a0, g.u32(a0) + 8u);
                if (!zero)
                {
                    branchPc = 0x3A576Cu;
                    g.setLo(v0, 0u);
                    goto done;
                }
            }
            g.setS32(a1, g.u32(a1) + 8u);
            g.setLo(v0, rd64(g.u32(a0)));
            g.setLo(v1, rd64(g.u32(a1)));
            if (g.lo(v1) == g.lo(v0))
            {
                branchPc = 0x3A5780u;
                g.setLo(t0, ~g.lo(v0));
                env.checkpoint(32u);
                goto dwordLoop;
            }
            branchPc = 0x3A5788u;
            g.setS32(v0, static_cast<uint32_t>(static_cast<int8_t>(rd8(g.u32(a0)))));
            goto byteTest;
        byteLoop:
            g.setS32(v0, g.u32(v1) << 24);
            g.setS32(v1, static_cast<uint32_t>(static_cast<int8_t>(rd8(g.u32(a1)))));
            g.setS32(v0, static_cast<uint32_t>(static_cast<int32_t>(g.u32(v0)) >> 24));
            if (g.lo(v0) != g.lo(v1))
            {
                branchPc = 0x3A579Cu;
                g.setLo(v1, rd8(g.u32(a0)));
                goto tail;
            }
            g.setS32(a0, g.u32(a0) + 1u);
            g.setS32(a1, g.u32(a1) + 1u);
            g.setS32(v0, static_cast<uint32_t>(static_cast<int8_t>(rd8(g.u32(a0)))));
        byteTest:
            if (!ok)
                return false;
            branchPc = 0x3A57B0u;
            g.setLo(v1, rd8(g.u32(a0)));
            if (g.lo(v0) != 0u)
            {
                env.checkpoint(32u);
                goto byteLoop;
            }
        tail:
            g.setLo(v0, rd8(g.u32(a1)));
            if (!ok)
                return false;
            branchPc = 0x3A57BCu;
            g.setS32(v0, g.u32(v1) - g.u32(v0));
        done:
            if (!ok)
                return false;
            for (int i = 2; i <= 10; ++i)
                ctx->r[i] = g.r[i];
            ctx->branch_pc = branchPc;
            ctx->in_delay_slot = false;
            ctx->pc = e::u32(ctx, e::ra);
            return true;
        }

        // ---- func_0015AF30 (out a0, dir a1, pos a2, roll f12; src/cod/0015af30.c): fused, kRenderPath | kChargeAtEnd ----
        // dir.x == 0 and dir.z == 0 (c.eq.s): a = -capVu0Atan2(dir.y, 0), m = RotMatrixZ(D_003C3C40, a); else a =
        // capVu0Atan2(dir.z, dir.x), m = RotMatrixY(D_003C3C40, a), a = -capVu0Atan2(dir.y, sqrt.s(x x + z z)), m =
        // RotMatrixZ(m, a). inv (+0x40) = TransposeMatrix(m), m = RotMatrixX(m, roll), out = MulMatrix(inv, m), v (+0x80)
        // = ApplyMatrix(out, pos), out row 3 = SubVector(pos, v), out +0x3C = 1.0. Every callee is a checked native that
        // writes no frame of its own: its outputs in this frame are written (m +0x00, inv, v) and the frame's saves (sq s0
        // +0xC0, s1 +0xB0, s2 +0xA0, swc1 f20 +0xD0, sd ra +0x90). The callee natives' value checks (motion_core.h's Exact,
        // rotationInputs, finiteInputs) decline before anything but the frame is written. Charges: 6-8 calls of its own, 8
        // for each RotMatrix's ecossin, MulMatrix's three back-edges.
        constexpr uint32_t kRotDir = 0x15AF30u, kRotDirFrame = 0xE0u, kAtanTable = 0x42C350u, kEcosCoefficients = 0x3C3C90u,
                           kUnitRows = 0x3C3C40u;
        struct RotDirIn
        {
            float dx, dy, dz, roll, c[9];
            motion::Mat4 unit;
            Vec4 vf0, eco, pos;
        };
        struct RotDirOut
        {
            motion::Mat4 m, inv, out;
            Vec4 v;
            int calls = 0, loops = 0;
        };
        inline bool rotDirBody(const RotDirIn &in, RotDirOut &o)
        {
            motion::Exact x;
            const float zero = motion::registerConstant(bitsf(0u));
            motion::Mat4 m = in.unit;
            if (FPU_C_EQ_S(opaque(in.dx), zero) && FPU_C_EQ_S(opaque(in.dz), zero))
            {
                const float a = FPU_NEG_S(motion::atan2Body(x, in.dy, zero, in.c));
                if (!motion::rotationInputs(a, m))
                    return false;
                motion::rotate<2>(m, a, in.vf0, in.eco);
                o.calls += 3; // atan2, RotMatrixZ and its ecossin
                o.loops += 3; // RotMatrixZ's rows
            }
            else
            {
                const float a = motion::atan2Body(x, in.dz, in.dx, in.c);
                if (!motion::rotationInputs(a, m))
                    return false;
                motion::rotate<1>(m, a, in.vf0, in.eco);
                const float r = x.sqrt(x.add(x.mul(in.dx, in.dx), x.mul(in.dz, in.dz)));
                const float b = FPU_NEG_S(motion::atan2Body(x, in.dy, r, in.c));
                if (!motion::rotationInputs(b, m))
                    return false;
                motion::rotate<2>(m, b, in.vf0, in.eco);
                o.calls += 6; // atan2, RotMatrixY + ecossin, atan2, RotMatrixZ + ecossin
                o.loops += 6; // their rows
            }
            if (!x.ok)
                return false;
            {
                alignas(16) uint32_t w[4][4], t[4][4];
                for (int k = 0; k < 4; ++k)
                    store(w[k], m.r[k]);
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 4; ++j)
                        t[i][j] = w[j][i];
                for (int k = 0; k < 4; ++k)
                    o.inv.r[k] = load(t[k]);
            }
            if (!motion::rotationInputs(in.roll, m))
                return false;
            motion::rotate<0>(m, in.roll, in.vf0, in.eco);
            o.m = m;
            for (int k = 0; k < 4; ++k)
                if (!libvu0::finiteInputs(o.inv.r[k]) || !libvu0::finiteInputs(m.r[k]))
                    return false;
            for (int k = 0; k < 4; ++k)
                o.out.r[k] = libvu0::mulRow(o.inv.r[0], o.inv.r[1], o.inv.r[2], o.inv.r[3], m.r[k]).r;
            for (int k = 0; k < 4; ++k)
                if (!libvu0::finiteInputs(o.out.r[k]))
                    return false;
            if (!libvu0::finiteInputs(in.pos))
                return false;
            o.v = libvu0::mulRow(o.out.r[0], o.out.r[1], o.out.r[2], o.out.r[3], in.pos).r;
            if (!libvu0::finiteInputs(o.v))
                return false;
            o.out.r[3] = sub(in.pos, o.v); // SubVector's sqc2 (all four lanes); then swc1 1.0 at out + 0x3C (the caller's)
            o.calls += 6; // Transpose, RotMatrixX + its ecossin, MulMatrix, ApplyMatrix, SubVector
            o.loops += 6; // RotMatrixX's rows, MulMatrix's rows
            return true;
        }
        template <class Env>
        bool rotDirNative(Env &env, R5900Context *ctx)
        {
            if (!env.atEnd || !e::vf0Constant(ctx))
                return false;
            const uint32_t out = e::u32(ctx, e::a0), dir = e::u32(ctx, e::a1), pos = e::u32(ctx, e::a2), sp0 = e::u32(ctx, e::sp);
            uint32_t fr, od, oo, op, oc, oa, ou, ow;
            if ((sp0 & 0xFu) || !plainRam(sp0 - kRotDirFrame, kRotDirFrame, fr) || (dir & 3u) || !plainRam(dir, 12u, od) ||
                (out & 3u) || !plainRam(out + 0x3Cu, 4u, ow) ||
                !plainRam(out & ~0xFu, 64u, oo) || !plainRam(pos & ~0xFu, 16u, op) || !plainRam(kEcosCoefficients, 16u, oc) ||
                !plainRam(kAtanTable, 36u, oa) || !plainRam(kUnitRows, 64u, ou))
                return false;
            // out and the frame are written; dir is read first, pos after out is written: no overlap between any of them
            // (but pos with dir: both read only)
            if (e::overlaps(oo, 64u, fr, kRotDirFrame) || e::overlaps(od, 12u, fr, kRotDirFrame) ||
                e::overlaps(op, 16u, fr, kRotDirFrame) || e::overlaps(oo, 64u, op, 16u) || e::overlaps(oo, 64u, od, 12u) ||
                e::overlaps(oo, 64u, oa, 36u) || e::overlaps(oo, 64u, oc, 16u) || e::overlaps(oo, 64u, ou, 64u) ||
                e::overlaps(fr, kRotDirFrame, oa, 36u) || e::overlaps(fr, kRotDirFrame, oc, 16u) ||
                e::overlaps(fr, kRotDirFrame, ou, 64u) || e::overlaps(ow, 4u, fr, kRotDirFrame) ||
                e::overlaps(ow, 4u, od, 12u) || e::overlaps(ow, 4u, oa, 36u) || e::overlaps(ow, 4u, oc, 16u) ||
                e::overlaps(ow, 4u, ou, 64u))
                return false;
            RotDirIn in;
            std::memcpy(&in.dx, env.at(od, 4u), 4);
            std::memcpy(&in.dy, env.at(od + 4u, 4u), 4);
            std::memcpy(&in.dz, env.at(od + 8u, 4u), 4);
            in.roll = ctx->f[12];
            std::memcpy(in.c, env.at(oa, 36u), 36);
            for (int k = 0; k < 4; ++k)
                in.unit.r[k] = e::read128(env, ou + 16u * k);
            in.eco = e::read128(env, oc);
            in.pos = e::read128(env, op);
            in.vf0 = e::vf(ctx, 0);
            RotDirOut o;
            if (!rotDirBody(in, o))
                return false;
            // the frame's saves (the prologue's order), then the callees' outputs in it, then out
            const uint32_t f = fr + kRotDirFrame; // the entry sp's offset
            std::memcpy(env.at(f - 0x20u, 16u), &ctx->r[e::s0], 16);
            std::memcpy(env.at(f - 0x30u, 16u), &ctx->r[e::s1], 16);
            std::memcpy(env.at(f - 0x40u, 16u), &ctx->r[e::s2], 16);
            e::write32(env, f - 0x10u, floatBits(ctx->f[20]));
            e::write64(env, f - 0x50u, e::u64(ctx, e::ra));
            for (int k = 0; k < 4; ++k)
                e::write128(env, fr + 16u * k, o.m.r[k]);
            for (int k = 0; k < 4; ++k)
                e::write128(env, fr + 0x40u + 16u * k, o.inv.r[k]);
            e::write128(env, fr + 0x80u, o.v);
            for (int k = 0; k < 4; ++k)
                e::write128(env, oo + 16u * k, o.out.r[k]);
            e::write32(env, ow, 0x3F800000u); // lui at, 0x3F80; swc1 f0, 0x3C(s1)
            for (int k = 0; k < o.calls; ++k)
                env.call();
            for (int k = 0; k < o.loops; ++k)
                env.checkpoint(32u);
            ctx->pc = e::u32(ctx, e::ra);
            ctx->in_delay_slot = false;
            return true;
        }

        // ---- func_00107C68 (self a0, work a1, model a2; asm): every node's position from its part's pose ----------------
        // Per node i < work+0 (re-read each turn): id = work+4's byte; obj = work+0x54 ? work+0x54[id] : (id < self +0x2B4
        // ? (*(self +0x278))[id] : 0) (the second path stores self +0x2B4 as a word at frame +0x00); n = model + id 0xA0 (mult:
        // LO, scratch); +0x20 = n+0x00 (sqc2), ApplyMatrix(+0x20, obj +0x80, +0x20) (a checked native: no frame), +0x10 =
        // +0x20; n+0x40.xyz = +0x10 (swc1 x, y, z unless n+0x40 is +0x10), n+0x50.xyz = n+0x40, n+0x30 / +0x38 / +0x34 = 0.
        // Frame 0xD0: sq s3 +0x90, s4 +0x80, s5 +0x70, s7 +0x50, s0 +0xC0, s1 +0xB0, s2 +0xA0, s6 +0x60, fp +0x40, sd ra +0x30.
        // No journal (grill 10): every node's inputs read and ApplyMatrix's checks done first; a write that overlaps any
        // later read (the work block, the id list, the tables, a matrix, a node's +0x00) or the frame declines.
        constexpr uint32_t kNodePose = 0x107C68u, kNodePoseFrame = 0xD0u, kMaxNodes = 255u;
        struct Range
        {
            uint32_t at, size;
        };
        inline bool anyOverlap(const Range *w, size_t nw, const Range *r, size_t nr)
        {
            for (size_t i = 0; i < nw; ++i)
                for (size_t j = 0; j < nr; ++j)
                    if (e::overlaps(w[i].at, w[i].size, r[j].at, r[j].size))
                        return true;
            return false;
        }
        template <class Env>
        bool nodePoseNative(Env &env, R5900Context *ctx)
        {
            if (!env.atEnd)
                return false;
            const uint32_t self = e::u32(ctx, e::a0), work = e::u32(ctx, e::a1), model = e::u32(ctx, e::a2),
                           sp0 = e::u32(ctx, e::sp);
            uint32_t fr, ow;
            if ((sp0 & 0xFu) || !plainRam(sp0 - kNodePoseFrame, kNodePoseFrame, fr) || (work & 3u) || !plainRam(work, 0x58u, ow))
                return false;
            const uint32_t count = e::read32(env, ow), list = e::read32(env, ow + 4u), table = e::read32(env, ow + 0x54u);
            if (count > kMaxNodes)
                return false;
            std::vector<Range> reads{{ow, 4u}, {ow + 4u, 4u}, {ow + 0x54u, 4u}}, writes{{fr, kNodePoseFrame}};
            struct Node
            {
                uint32_t n, matrix;
                Vec4 r;
            };
            std::vector<Node> nodes(count);
            uint32_t ownBound = 0, bound = 0, selfOff = 0, partsOff = 0, parts = 0;
            bool storedBound = false;
            for (uint32_t i = 0; i < count; ++i)
            {
                uint32_t ol;
                if (!plainRam(list + i, 1u, ol))
                    return false;
                reads.push_back({ol, 1u});
                const uint32_t id = *env.at(ol, 1u);
                uint32_t obj = 0;
                if (table)
                {
                    uint32_t ot;
                    if (((table + 4u * id) & 3u) || !plainRam(table + 4u * id, 4u, ot))
                        return false;
                    reads.push_back({ot, 4u});
                    obj = e::read32(env, ot);
                }
                else
                {
                    if (!storedBound)
                    {
                        if (!plainRam(self + 0x2B4u, 1u, selfOff) || ((self + 0x278u) & 3u) || !plainRam(self + 0x278u, 4u, partsOff))
                            return false;
                        storedBound = true;
                    }
                    reads.push_back({selfOff, 1u});
                    bound = *env.at(selfOff, 1u);
                    ownBound = bound;
                    if (id < bound)
                    {
                        reads.push_back({partsOff, 4u});
                        parts = e::read32(env, partsOff);
                        uint32_t ot;
                        if (((parts + 4u * id) & 3u) || !plainRam(parts + 4u * id, 4u, ot))
                            return false;
                        reads.push_back({ot, 4u});
                        obj = e::read32(env, ot);
                    }
                }
                Node &nd = nodes[i];
                const uint32_t n = model + id * 0xA0u;
                uint32_t on, om;
                // lqc2 n+0x00 (& ~0xF), ApplyMatrix's plain checks, the swc1 words at n+0x30..+0x5B (word-aligned)
                if ((n & 3u) || !plainRam(n & ~0xFu, 16u, on) || !plainRam((obj + 0x80u) & ~0xFu, 64u, om) ||
                    !plainRam(n + 0x30u, 0x2Cu, nd.n))
                    return false;
                reads.push_back({on, 16u});
                reads.push_back({om, 64u});
                writes.push_back({nd.n, 0x2Cu});
                const Vec4 m0 = e::read128(env, om), m1 = e::read128(env, om + 16u), m2 = e::read128(env, om + 32u),
                           m3 = e::read128(env, om + 48u), v = e::read128(env, on);
                if (!libvu0::finiteInputs(m0) || !libvu0::finiteInputs(m1) || !libvu0::finiteInputs(m2) ||
                    !libvu0::finiteInputs(m3) || !libvu0::finiteInputs(v))
                    return false;
                nd.r = libvu0::mulRow(m0, m1, m2, m3, v).r;
                nd.matrix = om;
            }
            if (anyOverlap(writes.data(), writes.size(), reads.data(), reads.size()))
                return false;
            // the frame: the prologue's saves, then the last turn's words
            const uint32_t f = fr + kNodePoseFrame;
            std::memcpy(env.at(f - 0x40u, 16u), &ctx->r[19], 16); // s3 +0x90
            std::memcpy(env.at(f - 0x50u, 16u), &ctx->r[20], 16); // s4 +0x80
            std::memcpy(env.at(f - 0x60u, 16u), &ctx->r[21], 16); // s5 +0x70
            std::memcpy(env.at(f - 0x80u, 16u), &ctx->r[23], 16); // s7 +0x50
            std::memcpy(env.at(f - 0x10u, 16u), &ctx->r[16], 16); // s0 +0xC0
            std::memcpy(env.at(f - 0x20u, 16u), &ctx->r[17], 16); // s1 +0xB0
            std::memcpy(env.at(f - 0x30u, 16u), &ctx->r[18], 16); // s2 +0xA0
            std::memcpy(env.at(f - 0x70u, 16u), &ctx->r[22], 16); // s6 +0x60
            std::memcpy(env.at(f - 0x90u, 16u), &ctx->r[30], 16); // fp +0x40
            e::write64(env, f - 0xA0u, e::u64(ctx, e::ra));       // ra +0x30
            for (uint32_t i = 0; i < count; ++i)
            {
                const Node &nd = nodes[i];
                if (!table)
                    e::write32(env, fr, ownBound); // sw v1, 0(sp): self +0x2B4
                e::write128(env, fr + 0x20u, nd.r);
                e::write128(env, fr + 0x10u, nd.r);
                const uint32_t n40 = nd.n + 0x10u, n50 = nd.n + 0x20u; // nd.n = n + 0x30
                for (int k = 0; k < 3; ++k)
                    e::write32(env, n40 + 4u * k, laneBitsAt(nd.r, k));
                for (int k = 0; k < 3; ++k)
                    e::write32(env, n50 + 4u * k, laneBitsAt(nd.r, k));
                e::write32(env, nd.n, 0u);
                e::write32(env, nd.n + 8u, 0u);
                e::write32(env, nd.n + 4u, 0u);
                env.call();
                if (i + 1u < count)
                    env.checkpoint(32u);
            }
            (void)bound, (void)parts;
            ctx->pc = e::u32(ctx, e::ra);
            ctx->in_delay_slot = false;
            return true;
        }

        // ---- func_00107360 (n a0, n_l a1, list a2; asm): one link's segment against the body volumes ------------------
        // cloth_core.h's segmentBody on a copy of the frame [sp - 0x10, sp + 0x190) (the thunk's ra word below it), copied
        // back whole at the end, then n_l.x / .z / .y and n.x / .z / .y (the end's swc1 order). Frame: sq s0 +0x150, s6
        // +0xF0, s7 +0xE0, s1 +0x140, s2 +0x130, s3 +0x120, s4 +0x110, s5 +0x100, fp +0xD0, sd ra +0xC0, swc1 f25 .. f20
        // +0x188 .. +0x160, sqc2 vf0 +0x00 .. +0x30. Everything is read before anything is written (no journal, grill 10):
        // the list, every volume's fields for its type, n_l and n; none may overlap the frame (the original would read its
        // own frame there). n_l / n are written after every read, in the original's order (they may overlap each other).
        constexpr uint32_t kSegment = 0x107360u, kSegmentFrame = 0x190u;
        constexpr int32_t kMaxVolumes = 255;
        template <class Env>
        bool segmentNative(Env &env, R5900Context *ctx)
        {
            if (!env.atEnd)
                return false;
            const uint32_t n = e::u32(ctx, e::a0), nl = e::u32(ctx, e::a1), list = e::u32(ctx, e::a2),
                           sp0 = e::u32(ctx, e::sp), sp = sp0 - kSegmentFrame;
            uint32_t fr; // [sp - 0x10, sp + 0x190)
            if ((sp0 & 0xFu) || !plainRam(sp - 0x10u, kSegmentFrame + 0x10u, fr))
                return false;
            const uint32_t frSize = kSegmentFrame + 0x10u;
            SegFrame F;
            std::memcpy(F.b, env.at(fr, frSize), frSize);
            std::memcpy(F.b + 0x10 + 0x150, &ctx->r[16], 16); // s0
            std::memcpy(F.b + 0x10 + 0xF0, &ctx->r[22], 16);  // s6
            std::memcpy(F.b + 0x10 + 0xE0, &ctx->r[23], 16);  // s7
            for (int k = 1; k <= 5; ++k)                       // s1 +0x140 .. s5 +0x100
                std::memcpy(F.b + 0x10 + 0x150 - 0x10 * k, &ctx->r[16 + k], 16);
            std::memcpy(F.b + 0x10 + 0xD0, &ctx->r[30], 16); // fp
            F.sd(0xC0, e::u64(ctx, e::ra));
            for (int k = 0; k < 6; ++k) // f25 +0x188 .. f20 +0x160
                F.sf(0x188 - 8 * k, ctx->f[25 - k]);
            const __m128 vf0 = ctx->vu0_vf[0];
            for (int k = 0; k < 4; ++k)
                F.sq(0x10 * k, vf0);
            SegResult res;
            uint32_t onl = 0, on = 0;
            if (list != 0u)
            {
                uint32_t ol;
                if ((list & 3u) || !plainRam(list, 8u, ol) || e::overlaps(ol, 8u, fr, frSize) || (nl & 3u) ||
                    !plainRam(nl, 12u, onl) || e::overlaps(onl, 12u, fr, frSize) || (n & 3u) || !plainRam(n, 12u, on) ||
                    e::overlaps(on, 12u, fr, frSize))
                    return false;
                const int32_t count = static_cast<int32_t>(e::read32(env, ol));
                const uint32_t first = e::read32(env, ol + 4u);
                if (count < 0 || count > kMaxVolumes)
                    return false;
                float a[3], b[3];
                std::memcpy(a, env.at(onl, 12u), 12);
                std::memcpy(b, env.at(on, 12u), 12);
                thread_local SegVolume vols[kMaxVolumes]; // ~40 KB: off the stack
                for (int32_t k = 0; k < count; ++k)
                {
                    const uint32_t v = first + 0xC0u * static_cast<uint32_t>(k);
                    SegVolume &sv = vols[k];
                    uint32_t ot, oc, orr;
                    if ((v & 3u) || !plainRam(v, 4u, ot) || e::overlaps(ot, 4u, fr, frSize))
                        return false;
                    sv.type = e::read32(env, ot);
                    if (sv.type == 0u)
                    {
                        if (!plainRam(v + 0x90u, 12u, oc) || !plainRam(v + 0xB0u, 4u, orr) || e::overlaps(oc, 12u, fr, frSize) ||
                            e::overlaps(orr, 4u, fr, frSize))
                            return false;
                        std::memcpy(sv.c, env.at(oc, 12u), 12);
                        std::memcpy(&sv.r, env.at(orr, 4u), 4);
                        continue;
                    }
                    uint32_t ol50, ol10;
                    if (!plainRam(v + 0xB0u, 8u, orr) || e::overlaps(orr, 8u, fr, frSize) ||
                        !plainRam((v + 0x50u) & ~0xFu, 64u, ol50) || e::overlaps(ol50, 64u, fr, frSize) ||
                        !plainRam((v + 0x10u) & ~0xFu, 64u, ol10) || e::overlaps(ol10, 64u, fr, frSize))
                        return false;
                    std::memcpy(&sv.r, env.at(orr, 8u), 4);
                    std::memcpy(&sv.h, env.at(orr, 8u) + 4, 4);
                    for (int i = 0; i < 4; ++i)
                    {
                        std::memcpy(&sv.toLocal[i], env.at(ol50 + 16u * i, 16u), 16);
                        std::memcpy(&sv.toWorld[i], env.at(ol10 + 16u * i, 16u), 16);
                    }
                }
                segmentBody(F, sp, vf0, a, b, count, vols, res);
            }
            std::memcpy(env.at(fr, frSize), F.b, frSize);
            if (res.writeBack)
            {
                e::write32(env, onl, fbits(F.lf(0x00))); // A
                e::write32(env, onl + 8u, fbits(F.lf(0x08)));
                e::write32(env, onl + 4u, fbits(F.lf(0x04)));
                e::write32(env, on, fbits(F.lf(0x10))); // B
                e::write32(env, on + 8u, fbits(F.lf(0x18)));
                e::write32(env, on + 4u, fbits(F.lf(0x14)));
            }
            for (int k = 0; k < res.calls; ++k)
                env.call();
            for (int k = 0; k < res.loops; ++k)
                env.checkpoint(32u);
            ctx->pc = e::u32(ctx, e::ra);
            ctx->in_delay_slot = false;
            return true;
        }

        // ---- func_00106218 (self a0, desc a1, count a2; asm) -> v0: the body volume list 0x461600 (or 0) ------------
        // desc, count or self 0 -> v0 = 0. Else 0x461600 = count, +4 = 0x461608 (the records, 0xC0 each: rec = 8 mod 16,
        // so MtxInverse's quadwords sit 8 bytes before its words, and 0x107360's matrices too, as in the original); per
        // entry cloth_core.h's volumeEntry on a copy of its record and the frame, then sw index + 1 at +0x94. Frame 0x150:
        // sq s4 +0xF0, s5 +0xE0, s0 +0x130, s1 +0x120, s2 +0x110, s3 +0x100, s6 +0xD0, s7 +0xC0, fp +0xB0, sd ra +0xA0, swc1
        // f21 +0x148, f20 +0x140, sw a2 +0x90, sqc2 vf0 +0x00 .. +0x50; +0x94 the index, +0x98 sp + 0x50. Everything read
        // up front (no journal, grill 10): a read overlapping the list's header / records or the frame declines.
        constexpr uint32_t kVolumes = 0x106218u, kVolumesFrame = 0x150u, kVolumeList = 0x461600u, kMaxVolumeDescs = 64u;
        template <class Env>
        bool volumesNative(Env &env, R5900Context *ctx)
        {
            if (!env.atEnd)
                return false;
            const uint32_t self = e::u32(ctx, e::a0), desc = e::u32(ctx, e::a1), count = e::u32(ctx, e::a2),
                           sp0 = e::u32(ctx, e::sp), sp = sp0 - kVolumesFrame;
            uint32_t fr;
            if ((sp0 & 0xFu) || !plainRam(sp - 0x10u, kVolumesFrame + 0x10u, fr))
                return false;
            const uint32_t frSize = kVolumesFrame + 0x10u;
            FrameImage<0x150> F;
            std::memcpy(F.b, env.at(fr, frSize), frSize);
            const int saves[][2] = {{20, 0xF0}, {21, 0xE0}, {16, 0x130}, {17, 0x120}, {18, 0x110},
                                    {19, 0x100}, {22, 0xD0}, {23, 0xC0}, {30, 0xB0}};
            for (const auto &sv : saves)
                std::memcpy(F.b + 0x10 + sv[1], &ctx->r[sv[0]], 16);
            F.sd(0xA0, e::u64(ctx, e::ra));
            F.sf(0x148, ctx->f[21]);
            F.sf(0x140, ctx->f[20]);
            F.sw(0x90, count);
            const __m128 vf0 = ctx->vu0_vf[0];
            for (int k = 0; k < 6; ++k)
                F.sq(0x10 * k, vf0);
            const bool none = e::u64(ctx, e::a1) == 0u || count == 0u || e::u64(ctx, e::a0) == 0u;
            int calls = 0, loops = 0;
            if (!none)
            {
                if (count > kMaxVolumeDescs || (desc & 3u) || (self & 3u))
                    return false;
                uint32_t oh;
                const uint32_t listSize = 8u + 0xC0u * count;
                if (!plainRam(kVolumeList, listSize, oh) || e::overlaps(oh, listSize, fr, frSize))
                    return false;
                const auto clear = [&](uint32_t at, uint32_t size) {
                    return !e::overlaps(at, size, fr, frSize) && !e::overlaps(at, size, oh, listSize);
                };
                uint32_t oBound, oParts, oScale;
                if (!plainRam(self + 0x2B4u, 1u, oBound) || !clear(oBound, 1u))
                    return false;
                const uint32_t bound = *env.at(oBound, 1u);
                thread_local VolDesc descs[kMaxVolumeDescs];
                bool partsRead = false, scaleRead = false;
                uint32_t parts = 0;
                float scale = 0.0f;
                for (uint32_t k = 0; k < count; ++k)
                {
                    VolDesc &d = descs[k];
                    const uint32_t at = desc + 0x30u * k;
                    uint32_t ow, oe0, oe1;
                    if (!plainRam(at, 12u, ow) || !clear(ow, 12u) || !plainRam((at + 0x10u) & ~0xFu, 16u, oe0) ||
                        !clear(oe0, 16u) || !plainRam((at + 0x20u) & ~0xFu, 16u, oe1) || !clear(oe1, 16u))
                        return false;
                    const uint8_t *w = env.at(ow, 12u);
                    std::memcpy(&d.type, w, 2);
                    std::memcpy(&d.t, w + 4, 4);
                    std::memcpy(&d.r, w + 8, 4);
                    std::memcpy(&d.ends[0], env.at(oe0, 16u), 16);
                    std::memcpy(&d.ends[1], env.at(oe1, 16u), 16);
                    d.bound = bound;
                    uint32_t obj[2] = {0u, 0u};
                    for (int e2 = 0; e2 < 2; ++e2)
                    {
                        const uint32_t part = w[2 + e2];
                        if (part >= bound)
                            continue;
                        if (!partsRead)
                        {
                            if (!plainRam(self + 0x278u, 4u, oParts) || !clear(oParts, 4u))
                                return false;
                            parts = e::read32(env, oParts);
                            partsRead = true;
                        }
                        uint32_t ot;
                        if (((parts + 4u * part) & 3u) || !plainRam(parts + 4u * part, 4u, ot) || !clear(ot, 4u))
                            return false;
                        obj[e2] = e::read32(env, ot);
                    }
                    for (int e2 = 0; e2 < 2; ++e2)
                    {
                        uint32_t om;
                        if (!plainRam((obj[e2] + 0x80u) & ~0xFu, 64u, om) || !clear(om, 64u))
                            return false;
                        std::memcpy(e2 ? d.mb : d.ma, env.at(om, 64u), 64);
                    }
                    if (d.type != 1u)
                    {
                        if (!scaleRead)
                        {
                            if (((self + 0x114u) & 3u) || !plainRam(self + 0x114u, 4u, oScale) || !clear(oScale, 4u))
                                return false;
                            std::memcpy(&scale, env.at(oScale, 4u), 4);
                            scaleRead = true;
                        }
                        d.scale = scale;
                    }
                }
                // the writes: the header, then each record from its copy
                F.sw(0x94, 0u);
                F.sw(0x98, sp + 0x50u);
                e::write32(env, oh, count);
                e::write32(env, oh + 4u, kVolumeList + 8u);
                for (uint32_t k = 0; k < count; ++k)
                {
                    alignas(16) uint8_t rec[0xC0];
                    uint8_t *const ram = env.at(oh + 8u + 0xC0u * k, 0xC0u);
                    std::memcpy(rec, ram, 0xC0);
                    volumeEntry(F, rec, kVolumeList + 8u + 0xC0u * k, sp, vf0, descs[k], calls);
                    std::memcpy(ram, rec, 0xC0);
                    F.sw(0x94, k + 1u);
                    if (k + 1u < count)
                        ++loops;
                }
            }
            std::memcpy(env.at(fr, frSize), F.b, frSize);
            e::setS32(ctx, e::v0, none ? 0u : kVolumeList);
            for (int k = 0; k < calls; ++k)
                env.call();
            for (int k = 0; k < loops; ++k)
                env.checkpoint(32u);
            ctx->pc = e::u32(ctx, e::ra);
            ctx->in_delay_slot = false;
            return true;
        }

        // ---- func_001067B8 (p a0, q a1, list a2; asm) -> v0: 1 when p was moved (the bend helper) ----------------------
        // L = |p - q| (capVu0LengthSq, sqrt.s; the sqrtf after `c.eq.s f21, f21` never runs). Per volume (the list's
        // records; their sphere fields +0x90 / +0xB0 whatever the type) with p inside it (|p - c|^2 < r^2): d = |c - q|,
        // a = capVu0Acos((r^2 - L^2 - d^2) / (-2 L d)); 0.01 < a < 3.1316: p = q + R(axis (c - q) x (p - q), a) n(c - q) L
        // (OuterProduct, 0x15AF30 into the frame's +0x00, the thunk, vmulx, ApplyMatrix); else p = c + n(c - q) (r + 1).
        // Fused on a frame image [sp - 0xE0, sp + 0x160): its callees' dead frames as the original leaves them (capVu0Acos
        // sd ra at -0x10, 0x15AF30's 0xE0 frame with the saves of s0 / s1 / s2 as they are at that call, f20, ra, then
        // the thunk's ra at -0x10). capVu0Acos / Atan2 exact (cloth_core.h); 0x15AF30 by rotDirBody (motion_core's
        // checked bodies: their Exact declines come up front, before any write). p kept here and written at the end (it may not overlap anything read).
        // Frame 0x160: sq s1 +0x110, s3 +0xF0, s4 +0xE0, s0 +0x120, s2 +0x100, s5 +0xD0, s6 +0xC0, s7 +0xB0, fp +0xA0, sd
        // ra +0x90, swc1 f24 .. f20 +0x150 .. +0x130, sqc2 vf0 +0x40 / +0x50 / +0x60.
        static_assert(sizeof(Vec4) == 16, "a Vec4 is a quadword");
        constexpr uint32_t kBend = 0x1067B8u, kBendFrame = 0x160u, kBendBelow = 0xE0u, kMaxBendVolumes = 64u,
                           kRotDirPos = 0x3BD880u;
        template <class Env>
        bool bendNative(Env &env, R5900Context *ctx)
        {
            if (!env.atEnd || !e::vf0Constant(ctx))
                return false;
            const uint32_t p = e::u32(ctx, e::a0), q = e::u32(ctx, e::a1), list = e::u32(ctx, e::a2), sp0 = e::u32(ctx, e::sp),
                           sp = sp0 - kBendFrame;
            using Frame = FrameImage<0x160, 0xE0>;
            uint32_t fr;
            if ((sp0 & 0xFu) || !plainRam(sp - kBendBelow, Frame::kSize, fr))
                return false;
            Frame F;
            std::memcpy(F.b, env.at(fr, Frame::kSize), Frame::kSize);
            const int saves[][2] = {{17, 0x110}, {19, 0xF0}, {20, 0xE0}, {16, 0x120}, {18, 0x100},
                                    {21, 0xD0},  {22, 0xC0}, {23, 0xB0}, {30, 0xA0}};
            for (const auto &sv : saves)
                std::memcpy(F.at(sv[1]), &ctx->r[sv[0]], 16);
            F.sd(0x90, e::u64(ctx, e::ra));
            for (int k = 0; k < 5; ++k) // f24 +0x150 .. f20 +0x130
                F.sf(0x150 - 8 * k, ctx->f[24 - k]);
            const __m128 vf0 = ctx->vu0_vf[0];
            F.sq(0x40, vf0), F.sq(0x50, vf0), F.sq(0x60, vf0);
            uint32_t v1 = 0, op = 0;
            int calls = 0, loops = 0;
            float P[3] = {};
            bool wroteP = false;
            if (e::u64(ctx, e::a2) != 0u)
            {
                const auto clearOfFrame = [&](uint32_t at, uint32_t size) { return !e::overlaps(at, size, fr, Frame::kSize); };
                uint32_t ol, opq, oq, oqq;
                if ((list & 3u) || !plainRam(list, 8u, ol) || !clearOfFrame(ol, 8u) || (p & 3u) || !plainRam(p, 12u, op) ||
                    !clearOfFrame(op, 12u) || !plainRam(p & ~0xFu, 16u, opq) || !clearOfFrame(opq, 16u) || (q & 3u) ||
                    !plainRam(q, 12u, oq) || !clearOfFrame(oq, 12u) || !plainRam(q & ~0xFu, 16u, oqq) ||
                    !clearOfFrame(oqq, 16u) || e::overlaps(op, 12u, ol, 8u) || e::overlaps(op, 12u, oq, 12u))
                    return false;
                const uint32_t count = e::read32(env, ol), first = e::read32(env, ol + 4u);
                if (count > kMaxBendVolumes)
                    return false;
                struct Vol
                {
                    float c[3], r;
                };
                Vol vols[kMaxBendVolumes];
                for (uint32_t k = 0; k < count; ++k)
                {
                    const uint32_t v = first + 0xC0u * k;
                    uint32_t oc, orr;
                    if ((v & 3u) || !plainRam(v + 0x90u, 12u, oc) || !plainRam(v + 0xB0u, 4u, orr) || !clearOfFrame(oc, 12u) ||
                        !clearOfFrame(orr, 4u) || e::overlaps(op, 12u, oc, 12u) || e::overlaps(op, 12u, orr, 4u))
                        return false;
                    std::memcpy(vols[k].c, env.at(oc, 12u), 12);
                    std::memcpy(&vols[k].r, env.at(orr, 4u), 4);
                }
                // 0x15AF30's and capVu0Atan2's tables (read only on a bend: checked up front anyway)
                RotDirIn rin;
                uint32_t oa, oc2, ou, opos;
                if (!plainRam(kAtanTable, 36u, oa) || !plainRam(kEcosCoefficients, 16u, oc2) || !plainRam(kUnitRows, 64u, ou) ||
                    !plainRam(kRotDirPos, 16u, opos) || !clearOfFrame(oa, 36u) || !clearOfFrame(oc2, 16u) ||
                    !clearOfFrame(ou, 64u) || !clearOfFrame(opos, 16u) || e::overlaps(op, 12u, oa, 36u) ||
                    e::overlaps(op, 12u, oc2, 16u) || e::overlaps(op, 12u, ou, 64u) || e::overlaps(op, 12u, opos, 16u))
                    return false;
                std::memcpy(rin.c, env.at(oa, 36u), 36);
                for (int k = 0; k < 4; ++k)
                    std::memcpy(&rin.unit.r[k], env.at(ou + 16u * k, 16u), 16);
                std::memcpy(&rin.eco, env.at(oc2, 16u), 16);
                std::memcpy(&rin.pos, env.at(opos, 16u), 16);
                rin.vf0 = e::vf(ctx, 0);
                float Q[3];
                std::memcpy(P, env.at(op, 12u), 12);
                std::memcpy(Q, env.at(oq, 12u), 12);
                uint32_t fcr = 0;
                const float one = bitsf(0x3F800000u), zero = bitsf(0u);
                // L: vf4 = p's quadword, vf5 = q's, vsub.xyz, sq +0x80, +0x70 = it, capVu0LengthSq(+0x70)
                F.sq(0x80, vf0);
                {
                    __m128 a, b;
                    std::memcpy(&a, env.at(opq, 16u), 16);
                    std::memcpy(&b, env.at(oqq, 16u), 16);
                    F.sq(0x80, lanes(a, vsub(a, b), 7));
                }
                F.sq(0x70, F.lq(0x80));
                const float f21 = ps2FpuSqrt(fcr, lengthSqExact(F.lq(0x70)));
                calls += 1;
                const float f24 = f21;
                for (uint32_t k = 0; k < count; ++k)
                {
                    if (k)
                        ++loops;
                    const Vol &v = vols[k];
                    float f2 = fsub(P[0], v.c[0]);
                    F.sf(0x40, f2);
                    f2 = fmul(f2, f2);
                    float f1 = fsub(P[1], v.c[1]);
                    F.sf(0x44, f1);
                    f1 = fmul(f1, f1);
                    float f3 = fsub(P[2], v.c[2]);
                    f2 = fadd(f2, f1);
                    F.sf(0x48, f3);
                    f3 = fmul(f3, f3);
                    f2 = fadd(f2, f3);
                    const float f4 = fmul(v.r, v.r);
                    if (!FPU_C_OLT_S(f2, f4))
                        continue;
                    f2 = fsub(v.c[0], Q[0]);
                    F.sf(0x40, f2);
                    f2 = fmul(f2, f2);
                    float f0 = fsub(v.c[1], Q[1]);
                    F.sf(0x44, f0);
                    f0 = fmul(f0, f0);
                    f1 = fsub(v.c[2], Q[2]);
                    f2 = fadd(f2, f0);
                    f0 = fmul(f1, f1);
                    F.sf(0x48, f1);
                    f2 = fadd(f2, f0);
                    f2 = ps2FpuSqrt(fcr, f2);
                    f0 = fmul(f21, f21);
                    float f12 = bitsf(0xC0000000u);
                    f1 = fmul(f2, f2);
                    f12 = fmul(f21, f12);
                    f0 = fsub(f4, f0);
                    f12 = fmul(f12, f2);
                    f0 = fsub(f0, f1);
                    f12 = ps2FpuDivide(fcr, f0, f12);
                    // capVu0Acos(f12): sd ra at -0x10; f12 = sqrt.s(1 - x x); capVu0Atan2(f12, x)
                    F.sd(-0x10, 0x106980u);
                    const float f20 = acosExact(f12, rin.c, vf0);
                    calls += 2;
                    float add[3];
                    if (FPU_C_OLT_S(bitsf(0x3C23D70Au), f20) && FPU_C_OLT_S(f20, bitsf(0x40486C04u)))
                    {
                        // turn p about q: axis (c - q) x (p - q), by a
                        f3 = fsub(P[0], Q[0]);
                        f2 = fsub(P[1], Q[1]);
                        f0 = fsub(P[2], Q[2]);
                        F.sf(0x50, f3), F.sf(0x54, f2), F.sf(0x58, f0);
                        F.sq(0x60, outerExact(F.lq(0x40), F.lq(0x50), _mm_setzero_ps()));
                        calls += 1;
                        // 0x15AF30(out sp, dir sp + 0x60, pos 0x3BD880, roll f20): its frame below sp, then out
                        rin.dx = F.lf(0x60), rin.dy = F.lf(0x64), rin.dz = F.lf(0x68), rin.roll = f20;
                        RotDirOut ro;
                        if (!rotDirBody(rin, ro))
                            return false;
                        {
                            __m128i s0v = ctx->r[16], s1v = ctx->r[17], s2v = ctx->r[18];
                            const int64_t s0lo = static_cast<int32_t>(first + 0xC0u * k), s2lo = static_cast<int32_t>(sp + 0x40u);
                            const int64_t s1lo = static_cast<int64_t>(e::u64(ctx, e::a0));
                            std::memcpy(&s0v, &s0lo, 8), std::memcpy(&s1v, &s1lo, 8), std::memcpy(&s2v, &s2lo, 8);
                            std::memcpy(F.at(-0x20), &s0v, 16);
                            std::memcpy(F.at(-0x30), &s1v, 16);
                            std::memcpy(F.at(-0x40), &s2v, 16);
                            F.sf(-0x10, f20);
                            F.sd(-0x50, 0x106A18u);
                            for (int r = 0; r < 4; ++r)
                                std::memcpy(F.at(-0xE0 + 16 * r), &ro.m.r[r], 16);
                            for (int r = 0; r < 4; ++r)
                                std::memcpy(F.at(-0xA0 + 16 * r), &ro.inv.r[r], 16);
                            std::memcpy(F.at(-0x60), &ro.v, 16);
                            for (int r = 0; r < 4; ++r)
                                std::memcpy(F.at(16 * r), &ro.out.r[r], 16);
                            F.sw(0x3C, 0x3F800000u);
                        }
                        calls += 1 + ro.calls;
                        loops += ro.loops;
                        F.sq(0x80, vf0);
                        F.sd(-0x10, 0x106A24u);
                        f0 = segLength(vf0, F.lq(0x40));
                        calls += 2;
                        f3 = F.lf(0x40);
                        if (FPU_C_OLT_S(zero, f0))
                        {
                            f2 = ps2FpuDivide(fcr, one, f0);
                            const float f4b = F.lf(0x44);
                            f1 = F.lf(0x48);
                            F.sf(0x8C, F.lf(0x4C));
                            F.sf(0x88, fmul(f1, f2)), F.sf(0x80, fmul(f3, f2)), F.sf(0x84, fmul(f4b, f2));
                        }
                        F.sq(0x70, F.lq(0x80));
                        F.sf(0x40, F.lf(0x70)), F.sf(0x44, F.lf(0x74)), F.sf(0x48, F.lf(0x78));
                        {
                            const __m128 a = F.lq(0x40);
                            F.sq(0x40, lanes(a, vmul(a, _mm_set1_ps(f24)), 7)); // vmulx.xyz vf4, vf4, vf5x (vf5.x = f24)
                        }
                        __m128 m[4];
                        for (int r = 0; r < 4; ++r)
                            m[r] = F.lq(16 * r);
                        F.sq(0x40, segApply(m, F.lq(0x40)));
                        calls += 1;
                        add[0] = fadd(Q[0], F.lf(0x40)), add[1] = fadd(Q[1], F.lf(0x44)), add[2] = fadd(Q[2], F.lf(0x48));
                    }
                    else
                    {
                        // push p out along c - q to r + 1 from c
                        F.sq(0x80, vf0);
                        F.sd(-0x10, 0x106AE4u);
                        f0 = segLength(vf0, F.lq(0x40));
                        calls += 2;
                        f3 = F.lf(0x40);
                        if (FPU_C_OLT_S(zero, f0))
                        {
                            f2 = ps2FpuDivide(fcr, one, f0);
                            const float f4b = F.lf(0x44);
                            f1 = F.lf(0x48);
                            F.sf(0x8C, F.lf(0x4C));
                            F.sf(0x88, fmul(f1, f2)), F.sf(0x80, fmul(f3, f2)), F.sf(0x84, fmul(f4b, f2));
                        }
                        F.sq(0x70, F.lq(0x80));
                        F.sf(0x40, F.lf(0x70)), F.sf(0x44, F.lf(0x74)), F.sf(0x48, F.lf(0x78));
                        const float scale = fadd(v.r, one);
                        {
                            const __m128 a = F.lq(0x40);
                            F.sq(0x40, lanes(a, vmul(a, _mm_set1_ps(scale)), 7));
                        }
                        add[0] = fadd(v.c[0], F.lf(0x40)), add[1] = fadd(v.c[1], F.lf(0x44)), add[2] = fadd(v.c[2], F.lf(0x48));
                    }
                    P[0] = add[0], P[1] = add[1], P[2] = add[2];
                    wroteP = true;
                    v1 = 1;
                }
            }
            std::memcpy(env.at(fr, Frame::kSize), F.b, Frame::kSize);
            if (wroteP)
            {
                e::write32(env, op, fbits(P[0]));
                e::write32(env, op + 4u, fbits(P[1]));
                e::write32(env, op + 8u, fbits(P[2]));
            }
            e::setS32(ctx, e::v0, v1);
            for (int k = 0; k < calls; ++k)
                env.call();
            for (int k = 0; k < loops; ++k)
                env.checkpoint(32u);
            ctx->pc = e::u32(ctx, e::ra);
            ctx->in_delay_slot = false;
            return true;
        }

        // ---- func_00106BF8 (p a0, q a1, list a2; asm) -> v0: 1 when p was moved (the bend helper with +0x5C & 0x80) ---
        // L^2 = |p - q|^2 (FPU; 0 -> v0 = 0), L = sqrt.s. Per type-0 record (countdown): skip when q is inside (|c - q|^2 <
        // r^2, (c - q) = 0 counted with y = 1.0); p outside: skip unless the link reaches the sphere ((L + r)^2 >= |c -
        // q|^2, the closest point t in [0, 1] within r). Then L^2 < |c - q|^2 - r^2: a = capVu0Acos(((r + 1e-4)^2 - L^2 -
        // d^2) / (-2 L d)); 0.01 < a < 3.1316: p = q + R((c - q) x (p - q), a) n(c - q) L (OuterProduct, 0x15AF30, the
        // thunk, mul.s, ApplyMatrix), else p = c + n(c - q) (r + 1e-4). **Else the tangent case (asinf, the libm wrapper
        // and its error path): declined up front (K, Dec 1: option 1)**, the whole call before any write. Frame image
        // [sp - 0xE0, sp + 0x190) as func_001067B8's (capVu0Acos ra, 0x15AF30's frame with s0 / s1 / s2 as at that call).
        // Frame 0x190: sq s2 +0x120, s3 +0x110, s0 +0x140, s1 +0x130, s4 +0x100, s5 +0xF0, s6 +0xE0, s7 +0xD0, fp +0xC0, sd
        // ra +0xB0, swc1 f26 .. f20 +0x180 .. +0x150, sqc2 vf0 +0x40 .. +0x70.
        constexpr uint32_t kBend2 = 0x106BF8u;
        constexpr int32_t kMaxBend2Volumes = 64;
        template <class Env>
        bool bend2Native(Env &env, R5900Context *ctx)
        {
            if (!env.atEnd || !e::vf0Constant(ctx))
                return false;
            const uint32_t p = e::u32(ctx, e::a0), q = e::u32(ctx, e::a1), list = e::u32(ctx, e::a2), sp0 = e::u32(ctx, e::sp),
                           sp = sp0 - 0x190u;
            using Frame = FrameImage<0x190, 0xE0>;
            uint32_t fr;
            if ((sp0 & 0xFu) || !plainRam(sp - 0xE0u, Frame::kSize, fr))
                return false;
            Frame F;
            std::memcpy(F.b, env.at(fr, Frame::kSize), Frame::kSize);
            const int saves[][2] = {{18, 0x120}, {19, 0x110}, {16, 0x140}, {17, 0x130}, {20, 0x100},
                                    {21, 0xF0},  {22, 0xE0},  {23, 0xD0},  {30, 0xC0}};
            for (const auto &sv : saves)
                std::memcpy(F.at(sv[1]), &ctx->r[sv[0]], 16);
            F.sd(0xB0, e::u64(ctx, e::ra));
            for (int k = 0; k < 7; ++k) // f26 +0x180 .. f20 +0x150
                F.sf(0x180 - 8 * k, ctx->f[26 - k]);
            const __m128 vf0 = ctx->vu0_vf[0];
            for (int k = 0; k < 4; ++k)
                F.sq(0x40 + 0x10 * k, vf0);
            uint32_t a0 = 0, op = 0;
            int calls = 0, loops = 0;
            float P[3] = {};
            bool wroteP = false;
            if (e::u64(ctx, e::a2) != 0u)
            {
                const auto clearOfFrame = [&](uint32_t at, uint32_t size) { return !e::overlaps(at, size, fr, Frame::kSize); };
                uint32_t ol, opq, oq, oqq;
                if ((list & 3u) || !plainRam(list, 8u, ol) || !clearOfFrame(ol, 8u) || (p & 3u) || !plainRam(p, 12u, op) ||
                    !clearOfFrame(op, 12u) || !plainRam(p & ~0xFu, 16u, opq) || !clearOfFrame(opq, 16u) || (q & 3u) ||
                    !plainRam(q, 12u, oq) || !clearOfFrame(oq, 12u) || !plainRam(q & ~0xFu, 16u, oqq) ||
                    !clearOfFrame(oqq, 16u) || e::overlaps(op, 12u, oq, 12u))
                    return false;
                F.sq(0x90, vf0);
                {
                    __m128 a, b;
                    std::memcpy(&a, env.at(opq, 16u), 16);
                    std::memcpy(&b, env.at(oqq, 16u), 16);
                    F.sq(0x90, lanes(a, vsub(a, b), 7));
                }
                F.sq(0x80, F.lq(0x90));
                uint32_t fcr = 0;
                const float one = bitsf(0x3F800000u), zero = bitsf(0u);
                float f0 = F.lf(0x80), f2 = F.lf(0x84);
                float f3 = fmul(f0, f0), f1 = F.lf(0x88), f5 = fmul(f2, f2);
                F.sf(0x40, f0);
                float f4 = fmul(f1, f1);
                F.sf(0x44, f2);
                f3 = fadd(f3, f5);
                const float f25 = fadd(f3, f4);
                F.sf(0x48, f1);
                if (!FPU_C_EQ_S(f25, zero))
                {
                    const float f26 = ps2FpuDivide(fcr, one, f25), f22 = ps2FpuSqrt(fcr, f25), f23 = one, f24 = zero;
                    // e::overlaps(op, 12, ol, 8): the list is read once here (lw count / first before any p write)
                    const int32_t count = static_cast<int32_t>(e::read32(env, ol));
                    const uint32_t first = e::read32(env, ol + 4u);
                    if (count < 0 || count > kMaxBend2Volumes)
                        return false;
                    struct Vol
                    {
                        uint32_t type;
                        float c[3], r;
                    };
                    Vol vols[kMaxBend2Volumes];
                    for (int32_t k = 0; k < count; ++k)
                    {
                        const uint32_t v = first + 0xC0u * static_cast<uint32_t>(k);
                        uint32_t ot, oc, orr;
                        if ((v & 3u) || !plainRam(v, 4u, ot) || !clearOfFrame(ot, 4u) || e::overlaps(op, 12u, ot, 4u))
                            return false;
                        vols[k].type = e::read32(env, ot);
                        if (vols[k].type != 0u)
                            continue;
                        if (!plainRam(v + 0x90u, 12u, oc) || !plainRam(v + 0xB0u, 4u, orr) || !clearOfFrame(oc, 12u) ||
                            !clearOfFrame(orr, 4u) || e::overlaps(op, 12u, oc, 12u) || e::overlaps(op, 12u, orr, 4u))
                            return false;
                        std::memcpy(vols[k].c, env.at(oc, 12u), 12);
                        std::memcpy(&vols[k].r, env.at(orr, 4u), 4);
                    }
                    RotDirIn rin;
                    uint32_t oa, oc2, ou, opos;
                    if (!plainRam(kAtanTable, 36u, oa) || !plainRam(kEcosCoefficients, 16u, oc2) || !plainRam(kUnitRows, 64u, ou) ||
                        !plainRam(kRotDirPos, 16u, opos) || !clearOfFrame(oa, 36u) || !clearOfFrame(oc2, 16u) ||
                        !clearOfFrame(ou, 64u) || !clearOfFrame(opos, 16u) || e::overlaps(op, 12u, oa, 36u) ||
                        e::overlaps(op, 12u, oc2, 16u) || e::overlaps(op, 12u, ou, 64u) || e::overlaps(op, 12u, opos, 16u))
                        return false;
                    std::memcpy(rin.c, env.at(oa, 36u), 36);
                    for (int k = 0; k < 4; ++k)
                        std::memcpy(&rin.unit.r[k], env.at(ou + 16u * k, 16u), 16);
                    std::memcpy(&rin.eco, env.at(oc2, 16u), 16);
                    std::memcpy(&rin.pos, env.at(opos, 16u), 16);
                    rin.vf0 = e::vf(ctx, 0);
                    float Q[3];
                    std::memcpy(P, env.at(op, 12u), 12);
                    std::memcpy(Q, env.at(oq, 12u), 12);
                    for (int32_t k = 0; k < count; ++k)
                    {
                        if (k)
                            ++loops;
                        const Vol &v = vols[k];
                        if (v.type != 0u)
                            continue;
                        float f7, f8, f9, f10, f6, f12;
                        f4 = P[0];
                        f3 = fsub(f4, v.c[0]);
                        f0 = P[1];
                        f2 = P[2];
                        f7 = Q[0], f8 = Q[1];
                        F.sf(0x60, f3);
                        f4 = fsub(f4, f7);
                        f6 = fsub(f0, f8);
                        f3 = fmul(f3, f3);
                        f9 = Q[2];
                        f0 = fsub(f0, v.c[1]);
                        f5 = fsub(f2, f9);
                        f10 = zero;
                        F.sf(0x64, f0);
                        f0 = fmul(f0, f0);
                        F.sf(0x40, f4);
                        f2 = fsub(f2, v.c[2]);
                        F.sf(0x44, f6);
                        F.sf(0x48, f5);
                        f3 = fadd(f3, f0);
                        F.sf(0x68, f2);
                        f2 = fmul(f2, f2);
                        f1 = fsub(v.c[0], f7);
                        f3 = fadd(f3, f2); // |p - c|^2
                        F.sf(0x50, f1);
                        const bool x0 = FPU_C_EQ_S(f1, f10);
                        f1 = fsub(v.c[1], f8);
                        F.sf(0x54, f1);
                        f0 = fsub(v.c[2], f9);
                        F.sf(0x58, f0);
                        if (x0 && FPU_C_EQ_S(f1, f10) && FPU_C_EQ_S(f0, f10))
                            F.sf(0x54, f23);
                        f0 = fmul(F.lf(0x50), F.lf(0x50));
                        f2 = fmul(F.lf(0x54), F.lf(0x54));
                        f1 = fmul(F.lf(0x58), F.lf(0x58));
                        f4 = v.r;
                        f5 = fmul(f4, f4);
                        f0 = fadd(f0, f2);
                        f6 = fadd(f0, f1); // |c - q|^2
                        if (FPU_C_OLT_S(f6, f5))
                            continue; // q inside
                        if (FPU_C_OLT_S(f5, f3))
                        {
                            // p outside: does the link reach the sphere?
                            f0 = fadd(f22, f4);
                            f0 = fmul(f0, f0);
                            if (FPU_C_OLT_S(f0, f6))
                                continue;
                            f5 = F.lf(0x40);
                            f2 = fsub(v.c[0], f9 = Q[0]);
                            f10 = Q[1];
                            f8 = Q[2];
                            f7 = F.lf(0x44);
                            F.sf(0x60, f2);
                            f2 = fmul(f2, f5);
                            f4 = F.lf(0x48);
                            f0 = fsub(v.c[1], f10);
                            F.sf(0x64, f0);
                            f0 = fmul(f0, f7);
                            f1 = fsub(v.c[2], f8);
                            f2 = fadd(f2, f0);
                            f0 = fmul(f1, f4);
                            f3 = fadd(f2, f0);
                            f3 = fmul(f3, f26);
                            F.sf(0x68, f1);
                            if (FPU_C_OLT_S(f3, f24) || FPU_C_OLT_S(f23, f3))
                                continue;
                            f2 = fmul(f5, f3);
                            f1 = fmul(f7, f3);
                            f3 = fmul(f4, f3);
                            f2 = fadd(f2, f9), f1 = fadd(f1, f10), f3 = fadd(f3, f8);
                            f2 = fsub(f2, v.c[0]);
                            F.sf(0x60, f2);
                            f2 = fmul(f2, f2);
                            f1 = fsub(f1, v.c[1]);
                            F.sf(0x64, f1);
                            f1 = fmul(f1, f1);
                            f3 = fsub(f3, v.c[2]);
                            f2 = fadd(f2, f1);
                            F.sf(0x68, f3);
                            f3 = fmul(f3, f3);
                            f0 = fmul(v.r, v.r);
                            f2 = fadd(f2, f3);
                            if (FPU_C_OLT_S(f0, f2))
                                continue;
                        }
                        f0 = fsub(f6, fmul(v.r, v.r));
                        if (!FPU_C_OLT_S(f25, f0))
                            return false; // the tangent case: asinf (declined up front, K's option 1)
                        F.sq(0x80, vf0);
                        f2 = fsub(v.c[0], Q[0]);
                        F.sf(0x60, f2);
                        f2 = fmul(f2, f2);
                        f0 = fsub(v.c[1], Q[1]);
                        F.sf(0x64, f0);
                        f0 = fmul(f0, f0);
                        f1 = fsub(v.c[2], Q[2]);
                        f2 = fadd(f2, f0);
                        F.sf(0x68, f1);
                        f1 = fmul(f1, f1);
                        const float f21 = fadd(v.r, bitsf(0x38D1B717u));
                        f2 = fadd(f2, f1);
                        f2 = ps2FpuSqrt(fcr, f2);
                        f3 = fmul(f22, f22);
                        f12 = fmul(f21, f21);
                        f1 = fmul(f2, f2);
                        f0 = fmul(f22, bitsf(0xC0000000u));
                        f12 = fsub(f12, f3);
                        f0 = fmul(f0, f2);
                        f12 = fsub(f12, f1);
                        f12 = ps2FpuDivide(fcr, f12, f0);
                        F.sd(-0x10, 0x106FD4u); // capVu0Acos's sd ra
                        const float f20 = acosExact(f12, rin.c, vf0);
                        calls += 2;
                        auto normalize60 = [&](uint32_t ra) {
                            F.sq(0xA0, vf0);
                            F.sd(-0x10, ra);
                            const float len = segLength(vf0, F.lq(0x60));
                            calls += 2;
                            const float g3 = F.lf(0x60);
                            if (FPU_C_OLT_S(f24, len))
                            {
                                const float g2 = ps2FpuDivide(fcr, f23, len);
                                const float g4 = F.lf(0x64), g1 = F.lf(0x68);
                                F.sf(0xAC, F.lf(0x6C));
                                F.sf(0xA8, fmul(g1, g2)), F.sf(0xA0, fmul(g3, g2)), F.sf(0xA4, fmul(g4, g2));
                            }
                            F.sq(0x90, F.lq(0xA0));
                        };
                        float add[3];
                        if (FPU_C_OLT_S(bitsf(0x3C23D70Au), f20) && FPU_C_OLT_S(f20, bitsf(0x40486C04u)))
                        {
                            F.sf(0x80, fsub(P[0], Q[0])), F.sf(0x84, fsub(P[1], Q[1])), F.sf(0x88, fsub(P[2], Q[2]));
                            F.sq(0x70, outerExact(F.lq(0x60), F.lq(0x80), _mm_setzero_ps()));
                            calls += 1;
                            rin.dx = F.lf(0x70), rin.dy = F.lf(0x74), rin.dz = F.lf(0x78), rin.roll = f20;
                            RotDirOut ro;
                            if (!rotDirBody(rin, ro))
                                return false;
                            {
                                __m128i s0v = ctx->r[16], s1v = ctx->r[17], s2v = ctx->r[18];
                                const int64_t s0lo = static_cast<int32_t>(first + 0xC0u * static_cast<uint32_t>(k)),
                                              s1lo = static_cast<int32_t>(sp + 0x60u);
                                const int64_t s2lo = static_cast<int64_t>(e::u64(ctx, e::a1));
                                std::memcpy(&s0v, &s0lo, 8), std::memcpy(&s1v, &s1lo, 8), std::memcpy(&s2v, &s2lo, 8);
                                std::memcpy(F.at(-0x20), &s0v, 16);
                                std::memcpy(F.at(-0x30), &s1v, 16);
                                std::memcpy(F.at(-0x40), &s2v, 16);
                                F.sf(-0x10, f20);
                                F.sd(-0x50, 0x107068u);
                                for (int r = 0; r < 4; ++r)
                                    std::memcpy(F.at(-0xE0 + 16 * r), &ro.m.r[r], 16);
                                for (int r = 0; r < 4; ++r)
                                    std::memcpy(F.at(-0xA0 + 16 * r), &ro.inv.r[r], 16);
                                std::memcpy(F.at(-0x60), &ro.v, 16);
                                for (int r = 0; r < 4; ++r)
                                    std::memcpy(F.at(16 * r), &ro.out.r[r], 16);
                                F.sw(0x3C, 0x3F800000u);
                            }
                            calls += 1 + ro.calls;
                            loops += ro.loops;
                            normalize60(0x107074u);
                            F.sf(0x60, fmul(F.lf(0x90), f22)), F.sf(0x64, fmul(F.lf(0x94), f22)), F.sf(0x68, fmul(F.lf(0x98), f22));
                            __m128 m[4];
                            for (int r = 0; r < 4; ++r)
                                m[r] = F.lq(16 * r);
                            F.sq(0x60, segApply(m, F.lq(0x60)));
                            calls += 1;
                            add[0] = fadd(Q[0], F.lf(0x60)), add[1] = fadd(Q[1], F.lf(0x64)), add[2] = fadd(Q[2], F.lf(0x68));
                        }
                        else
                        {
                            normalize60(0x107134u);
                            const float g1 = fmul(F.lf(0x90), f21), g2 = fmul(F.lf(0x94), f21), g3 = fmul(F.lf(0x98), f21);
                            F.sf(0x60, g1), F.sf(0x64, g2), F.sf(0x68, g3);
                            add[0] = fadd(v.c[0], g1), add[1] = fadd(v.c[1], g2), add[2] = fadd(v.c[2], g3);
                        }
                        P[0] = add[0], P[1] = add[1], P[2] = add[2];
                        wroteP = true;
                        a0 = 1;
                    }
                }
            }
            std::memcpy(env.at(fr, Frame::kSize), F.b, Frame::kSize);
            if (wroteP)
            {
                e::write32(env, op, fbits(P[0]));
                e::write32(env, op + 4u, fbits(P[1]));
                e::write32(env, op + 8u, fbits(P[2]));
            }
            e::setS32(ctx, e::v0, a0);
            for (int k = 0; k < calls; ++k)
                env.call();
            for (int k = 0; k < loops; ++k)
                env.checkpoint(32u);
            ctx->pc = e::u32(ctx, e::ra);
            ctx->in_delay_slot = false;
            return true;
        }

#include "kamite/native/cloth_step.inc"
    }

    void registerFunctions()
    {
        // K1 (Dec 1): the cloth step's leaves and helpers. Checked from K's plain run of 6791af7 (46 replays: ~22M calls
        // shadowed, every one matched, 0 declines); func_00106BF8 stays shadowed: no case calls it (rung 3's rule).
        registerFunction(NativeFunction{"Adjust_theta", kAdjustTheta, "cloth", true, &adjustThetaNative<RealEnv>,
                                        &adjustThetaNative<ShadowEnv>, nullptr});
        registerFunction(NativeFunction{"capVu0Sin", kCapVu0Sin, "cloth", true, &capVu0SinNative<RealEnv>,
                                        &capVu0SinNative<ShadowEnv>, nullptr});
        {
            NativeFunction fn{"strcmp", kStrcmp, "cloth", true, &strcmpNative<RealEnv>, &strcmpNative<ShadowEnv>, nullptr};
            fn.flags = NativeFunction::kChargeAtEnd;
            registerFunction(fn);
        }
        {
            NativeFunction fn{"func_0015AF30", kRotDir, "cloth", true, &rotDirNative<RealEnv>, &rotDirNative<ShadowEnv>,
                              nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = 0u;
            registerFunction(fn);
        }
        {
            NativeFunction fn{"func_00107C68", kNodePose, "cloth", true, &nodePoseNative<RealEnv>,
                              &nodePoseNative<ShadowEnv>, nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = 0u;
            registerFunction(fn);
        }
        {
            NativeFunction fn{"func_00107360", kSegment, "cloth", true, &segmentNative<RealEnv>, &segmentNative<ShadowEnv>,
                              nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = 0u;
            registerFunction(fn);
        }
        {
            NativeFunction fn{"func_00106218", kVolumes, "cloth", true, &volumesNative<RealEnv>, &volumesNative<ShadowEnv>,
                              nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = NativeFunction::kReturnsV0;
            registerFunction(fn);
        }
        {
            NativeFunction fn{"func_001067B8", kBend, "cloth", true, &bendNative<RealEnv>, &bendNative<ShadowEnv>, nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = NativeFunction::kReturnsV0;
            registerFunction(fn);
        }
        {
            NativeFunction fn{"func_00106BF8", kBend2, "cloth", false, &bend2Native<RealEnv>, &bend2Native<ShadowEnv>, nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = NativeFunction::kReturnsV0;
            registerFunction(fn);
        }
        // K2 (Dec 2): the step 0x104010 fused (cloth_step.inc). Checked from K's plain run of 7abbfa0 (48 replays: 59,639
        // calls, 58,067 shadowed and every one matched, 1,572 interrupted at the original's own checkpoint, 0 declines;
        // the floor path shadowed in room 0x704): live, RealEnv declines the floor path (grill 13). caller_scan (ELF + 81
        // DLLs): 7 ELF sites, none reads a scratch register after it; void. Its footprint: the nodes, the objects, the
        // twister's state, the volume list and ChkLine's grid on the floor path.
        {
            NativeFunction fn{"func_00104010", kStep, "cloth", true, &stepNative<RealEnv>, &stepNative<ShadowEnv>, nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = 0u;
            fn.maxBytes = 1u << 20;
            fn.maxRanges = 16384u;
            registerFunction(fn);
        }
    }
}
