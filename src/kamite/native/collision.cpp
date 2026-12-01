// Native collision functions (rung 4, claude/rung4-collision-map.md): ChkLine's tree from the leaves up (K, Nov 27:
// C1 the probes' leaves, C2 the grid, C3 the solids and func_0012ED60, C4 ChkLine fused). Switch: KAMITE_NATIVE_COLLISION
// (unset = the checked ones, 1 = all, 0 = none); a native that is not checked yet runs in the shadow harness during dev
// replays only.
//
// Every native here is kRenderPath | kChargeAtEnd (rung 4's rules, rung4-motion-map.md "Grilled" 8 and 9): the harness
// compares what lasts (RAM outside the dead stack, the return value, the callee-saved registers, pc, in_delay_slot, the
// EE cycles); temporaries are don't-care. Allowed per batch by the caller scan (tools/native/caller_scan.py over the ELF
// and the 81 room DLLs: no caller reads a scratch register after any of them). C1's read and check everything first,
// compute, then write; C2's (the grid) run in the asm's order on a journal that puts their writes back on a decline:
// either way a decline changes nothing. A function with a frame declines any pointer into its frames' window (the
// original's saves would be read or overwritten).

#include "kamite/native/native.h"
#include "kamite/native/collision_core.h"
#include "kamite/native/collision_mem.h"
#include "kamite/native/ee_ctx.h"

#include <cstring>
#include <type_traits>
#include <vector>

namespace kamite::native::collision
{
    namespace
    {
        namespace e = kamite::native::ee;

        // jr ra with a real delay slot, or a path through one (the generated code clears in_delay_slot after it)
        void returnFrom(R5900Context *ctx)
        {
            ctx->pc = e::u32(ctx, e::ra);
            ctx->in_delay_slot = false;
        }
        // lqc2 / sqc2: the quadword at address & ~0xF, plain RAM
        bool plain16(uint32_t address, uint32_t &offset) { return plainRam(address & ~0xFu, 16u, offset); }
        // A function's frames: sp 16-aligned, [sp - window, sp) plain RAM (offset `low`)
        // An output written by swc1 x, z, y (words): 0 (none), or word-aligned plain RAM clear of the window
        bool outWords(uint32_t address, uint32_t low, uint32_t window, uint32_t &offset)
        {
            if (address == 0u)
                return true;
            return (address & 3u) == 0u && plainRam(address, 12u, offset) && !e::overlaps(offset, 12u, low, window);
        }
        template <class Env>
        void writeXzy(Env &env, uint32_t offset, Vec4 p)
        {
            e::write32(env, offset, laneBits<0>(p));
            e::write32(env, offset + 8u, laneBits<2>(p));
            e::write32(env, offset + 4u, laneBits<1>(p));
        }

        // ==== C1: the probes' leaves (claude/rung4-collision-map.md "C1") =================================================
        // caller_scan (ELF + 81 DLLs): 0x133948 2, 0x133408 5, 0x135EC8 3, 0x1361A0 1, HitProbe 4 sites; none reads a
        // scratch register after the call, no j, no code pointer. sceVu0InnerProduct is libvu0.cpp's (whole context).

        // ---- func_00133948 (a0 unused, a1, a2; src/cod/00133948.c; a leaf, jr ra + nop): a1 = vmini, a2 = vmax (xyzw) ----
        constexpr uint32_t kBoxSort = 0x133948u;
        template <class Env>
        bool boxSortNative(Env &env, R5900Context *ctx)
        {
            uint32_t a, b;
            if (!env.atEnd || !plain16(e::u32(ctx, e::a1), a) || !plain16(e::u32(ctx, e::a2), b))
                return false;
            const Vec4 va = e::read128(env, a), vb = e::read128(env, b);
            e::write128(env, a, vuMin(va, vb));
            e::write128(env, b, vuMax(va, vb)); // a1 == a2: the max, written last
            ctx->pc = e::u32(ctx, e::ra);       // a nop delay slot: in_delay_slot as it was
            return true;
        }

        // ---- func_00133408 (a0 unused, a1 = amin, a2 = amax, a3 = bmin, t0 = bmax; src/cod/00133408.c): v0 = overlap -----
        // lwc1 throughout (word-aligned, 12 bytes each). Every exit passes a real delay slot.
        constexpr uint32_t kOverlap = 0x133408u;
        template <class Env>
        bool overlapNative(Env &env, R5900Context *ctx)
        {
            const uint32_t p[4] = {e::u32(ctx, e::a1), e::u32(ctx, e::a2), e::u32(ctx, e::a3), e::u32(ctx, e::t0)};
            float v[4][3];
            if (!env.atEnd)
                return false;
            for (int k = 0; k < 4; ++k)
            {
                uint32_t o;
                if ((p[k] & 3u) != 0u || !plainRam(p[k], 12u, o))
                    return false;
                for (int i = 0; i < 3; ++i)
                    v[k][i] = bitsFloat(e::read32(env, o + 4u * i));
            }
            int loops = 0;
            const bool hit = boxesOverlap(v[0], v[1], v[2], v[3], loops);
            if (loops)
                env.checkpoint(32u);
            e::setS32(ctx, e::v0, hit ? 1u : 0u);
            returnFrom(ctx);
            return true;
        }

        // ---- func_00135EC8 (a0 = start, a1 = end, a2 = normal, a3 = a point of the plane, t0 = out; src/cod/00135ec8.c) ----
        // A 0xB0 frame (s0-s3, ra, f20 saved first); start / end / normal / point by lqc2 (& ~0xF), out by swc1 x, z, y.
        // Calls: Normalize, InnerProduct x3 (leaves: no frames of their own).
        constexpr uint32_t kPlaneHit = 0x135EC8u, kPlaneHitFrame = 0xB0u;
        template <class Env>
        bool planeHitNative(Env &env, R5900Context *ctx)
        {
            uint32_t low, s, en, n, pt, out = 0;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, kPlaneHitFrame, low) ||
                !plain16(e::u32(ctx, e::a0), s) || !plain16(e::u32(ctx, e::a1), en) || !plain16(e::u32(ctx, e::a2), n) ||
                !plain16(e::u32(ctx, e::a3), pt) || !outWords(e::u32(ctx, e::t0), low, kPlaneHitFrame, out))
                return false;
            for (uint32_t o : {s, en, n, pt})
                if (e::overlaps(o, 16u, low, kPlaneHitFrame))
                    return false;
            const PlaneHit h = planeHit(e::vf(ctx, 0), e::read128(env, s), e::read128(env, en), e::read128(env, n),
                                        e::read128(env, pt), ctx->vu0_status);
            if (!h.ok)
                return false;
            for (int k = 0; k < 4; ++k)
                env.call();
            if (h.hit && e::u32(ctx, e::t0) != 0u)
                writeXzy(env, out, h.point);
            e::setS32(ctx, e::v0, static_cast<uint32_t>(h.hit));
            returnFrom(ctx);
            return true;
        }

        // ---- func_001361A0 (a0 = the quad: four quadwords, a1 = the point; asm): v0 = inside ------------------------------
        // A 0x150 frame (s0-s7, fp, ra, f20 saved first; the vf0 clear loop: one backward branch). The quad's rows and the
        // point by lqc2. Calls: Normalize x6, OuterProduct, then OuterProduct + InnerProduct per edge tested.
        constexpr uint32_t kQuadInside = 0x1361A0u, kQuadInsideFrame = 0x150u;
        template <class Env>
        bool quadInsideNative(Env &env, R5900Context *ctx)
        {
            uint32_t low, quad, pt;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, kQuadInsideFrame, low) ||
                !plainRam(e::u32(ctx, e::a0) & ~0xFu, 64u, quad) || !plain16(e::u32(ctx, e::a1), pt) ||
                e::overlaps(quad, 64u, low, kQuadInsideFrame) || e::overlaps(pt, 16u, low, kQuadInsideFrame))
                return false;
            Vec4 v[4];
            for (uint32_t k = 0; k < 4u; ++k)
                v[k] = e::read128(env, quad + 16u * k);
            const QuadInside q = quadInside(e::vf(ctx, 0), v, e::read128(env, pt), ctx->vu0_status);
            if (!q.ok)
                return false;
            env.checkpoint(32u);
            for (int k = 0; k < q.calls; ++k)
                env.call();
            e::setS32(ctx, e::v0, static_cast<uint32_t>(q.inside));
            returnFrom(ctx);
            return true;
        }

        // ---- HitProbe_probeHitPoint (a0 = start, a1 = end, a2 = the quad, a3 = its normal, t0 = out; src/cod/001365b8.c) --
        // A 0x40 frame: hit = vf0 at sp, func_00135EC8(start, end, normal, quad row 0, hit), then func_001361A0(quad, hit)
        // (the deeper frame: 0x150), out = hit (x, z, y) when both say so. v0 = 1 / 0.
        constexpr uint32_t kHitProbe = 0x1365B8u, kHitProbeWindow = 0x40u + kQuadInsideFrame;
        template <class Env>
        bool hitProbeNative(Env &env, R5900Context *ctx)
        {
            uint32_t low, s, en, n, quad, out = 0;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, kHitProbeWindow, low) ||
                !plain16(e::u32(ctx, e::a0), s) || !plain16(e::u32(ctx, e::a1), en) || !plain16(e::u32(ctx, e::a3), n) ||
                !plainRam(e::u32(ctx, e::a2) & ~0xFu, 64u, quad) ||
                !outWords(e::u32(ctx, e::t0), low, kHitProbeWindow, out) || e::overlaps(quad, 64u, low, kHitProbeWindow))
                return false;
            for (uint32_t o : {s, en, n})
                if (e::overlaps(o, 16u, low, kHitProbeWindow))
                    return false;
            const Vec4 vf0 = e::vf(ctx, 0);
            Vec4 v[4];
            for (uint32_t k = 0; k < 4u; ++k)
                v[k] = e::read128(env, quad + 16u * k);
            const PlaneHit h = planeHit(vf0, e::read128(env, s), e::read128(env, en), e::read128(env, n), v[0],
                                        ctx->vu0_status);
            if (!h.ok)
                return false;
            int inside = 0, calls = 1 + 4;
            if (h.hit)
            {
                // the hit buffer: vf0 (w = 1.0), x / z / y from 0x135EC8
                const QuadInside q = quadInside(vf0, v, blend<7>(vf0, h.point), h.status);
                if (!q.ok)
                    return false;
                env.checkpoint(32u);
                calls += 1 + q.calls;
                inside = q.inside;
            }
            for (int k = 0; k < calls; ++k)
                env.call();
            if (inside && e::u32(ctx, e::t0) != 0u)
                writeXzy(env, out, h.point);
            e::setS32(ctx, e::v0, static_cast<uint32_t>(inside));
            returnFrom(ctx);
            return true;
        }

        // ==== C2: the grid (claude/rung4-collision-map.md "C2") ==========================================================
        // caller_scan (ELF + 81 DLLs): 0x12F288 3, 0x12F4C8 3, 0x12F600 1, 0x12F750 3, 0x136458 1, 0x136030 1 sites; none
        // reads a scratch register after the call, no j, no code pointer.
        //
        // The grid functions run collision_core.h's bodies on GridMem: every access in the asm's order through the env,
        // declining (ok false) one outside plain RAM, misaligned for its width or in the frames' window; each write keeps
        // its old bytes and a decline puts them back newest first (the original then runs on RAM as it was). Reads keep
        // nothing. The callees run inline as their natives' bodies, with their checks. (GridMem: collision_mem.h.)

        // ---- func_0012F288 (scroll a0, boxMin a1, boxMax a2; src/cod/0012f288.c): v0 = the query box covers cells ------
        // A 0x40 frame (its callees are leaves).
        constexpr uint32_t kGridRange = 0x12F288u, kGridRangeFrame = 0x40u;
        template <class Env>
        bool gridRangeNative(Env &env, R5900Context *ctx)
        {
            uint32_t low;
            if (!env.atEnd || !frameWindow(ctx, kGridRangeFrame, low))
                return false;
            GridMem<Env> m(env, low, kGridRangeFrame);
            const uint32_t r = gridRange(m, e::u32(ctx, e::a0), e::u64(ctx, e::a1), e::u64(ctx, e::a2));
            if (!m.ok)
                return false;
            e::setS32(ctx, e::v0, r);
            returnFrom(ctx);
            return true;
        }

        // ---- func_0012F4C8 (scroll a0, x0 a1, x1 a2, y0 a3, y1 t0, z0 t1, z1 t2, mask t3; src/cod/0012f4c8.c) ------------
        // A 0xC0 frame (0x12F600 is a leaf). The loops compare the 64-bit registers: words sign-extended (as lw leaves
        // them) are u32 compares, anything else declines; a walk past kMaxGridCells declines.
        constexpr uint32_t kGridClear = 0x12F4C8u, kGridClearFrame = 0xC0u;
        template <class Env>
        bool gridClearNative(Env &env, R5900Context *ctx)
        {
            uint32_t low;
            if (!env.atEnd || !frameWindow(ctx, kGridClearFrame, low))
                return false;
            static constexpr int kRegs[6] = {e::a1, e::a2, e::a3, e::t0, e::t1, e::t2};
            uint32_t r[6];
            for (int k = 0; k < 6; ++k)
            {
                r[k] = e::u32(ctx, kRegs[k]);
                if (e::u64(ctx, kRegs[k]) != signExtend(r[k]))
                    return false;
            }
            if (!gridWalkBounded(r[0], r[1], r[2], r[3], r[4], r[5]))
                return false;
            GridMem<Env> m(env, low, kGridClearFrame);
            clearRange(m, e::u32(ctx, e::a0), r[0], r[1], r[2], r[3], r[4], r[5], e::u32(ctx, e::t3));
            if (!m.ok)
                return false;
            returnFrom(ctx);
            return true;
        }

        // ---- func_0012F600 (scroll a0, cell a1, mask a2; src/cod/0012f600.c): a leaf, no stack access -------------------
        constexpr uint32_t kGridSeen = 0x12F600u;
        template <class Env>
        bool gridSeenNative(Env &env, R5900Context *ctx)
        {
            if (!env.atEnd)
                return false;
            GridMem<Env> m(env, 0u, 0u);
            clearSeen(m, e::u32(ctx, e::a0), e::u32(ctx, e::a1), e::u32(ctx, e::a2));
            if (!m.ok)
                return false;
            returnFrom(ctx); // its first branch passed a real delay slot
            return true;
        }

        // ---- func_0012F750 (scroll a0, polygon id a1; asm): one polygon of the query ----------------------------------
        // A 0x150 frame; the deepest callee HitProbe 0x40 + 0x150 (0x136458's 0xC0 + 0xC0 less).
        constexpr uint32_t kPolygon = 0x12F750u, kPolygonWindow = 0x150u + kHitProbeWindow;
        template <class Env>
        bool polygonNative(Env &env, R5900Context *ctx)
        {
            uint32_t low;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, kPolygonWindow, low))
                return false;
            GridMem<Env> m(env, low, kPolygonWindow);
            polygonTest(m, e::vf(ctx, 0), ctx->vu0_status, e::u32(ctx, e::a0), e::u32(ctx, e::a1));
            if (!m.ok)
                return false;
            returnFrom(ctx);
            return true;
        }

        // ---- func_00136458 (start a0, end a1, tri a2: three quadwords, out a3; asm): v0 = the segment hits the triangle -
        // A 0xC0 frame, its deepest callee 0x136030's 0xC0. Inputs by lqc2 (& ~0xF), out by swc1 x, z, y.
        constexpr uint32_t kTriProbe = 0x136458u, kTriProbeWindow = 0xC0u + 0xC0u;
        template <class Env>
        bool triProbeNative(Env &env, R5900Context *ctx)
        {
            uint32_t low, s, en, tri, out = 0;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, kTriProbeWindow, low) ||
                !plain16(e::u32(ctx, e::a0), s) || !plain16(e::u32(ctx, e::a1), en) ||
                !plainRam(e::u32(ctx, e::a2) & ~0xFu, 48u, tri) || !outWords(e::u32(ctx, e::a3), low, kTriProbeWindow, out) ||
                e::overlaps(tri, 48u, low, kTriProbeWindow))
                return false;
            for (uint32_t o : {s, en})
                if (e::overlaps(o, 16u, low, kTriProbeWindow))
                    return false;
            Vec4 v[3];
            for (uint32_t k = 0; k < 3u; ++k)
                v[k] = e::read128(env, tri + 16u * k);
            const TriProbe t = triangleProbe(e::vf(ctx, 0), e::read128(env, s), e::read128(env, en), v, ctx->vu0_status);
            if (!t.ok)
                return false;
            for (int k = 0; k < t.calls; ++k)
                env.call();
            if (t.hit && e::u32(ctx, e::a3) != 0u)
                writeXzy(env, out, t.point);
            e::setS32(ctx, e::v0, static_cast<uint32_t>(t.hit));
            returnFrom(ctx);
            return true;
        }

        // ---- func_00136030 (tri a0: three quadwords, p a1; asm): v0 = p inside the triangle ---------------------------
        // A 0xC0 frame (f20 saved); its callees are leaves.
        constexpr uint32_t kTriInside = 0x136030u, kTriInsideFrame = 0xC0u;
        template <class Env>
        bool triInsideNative(Env &env, R5900Context *ctx)
        {
            uint32_t low, tri, pt;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, kTriInsideFrame, low) ||
                !plainRam(e::u32(ctx, e::a0) & ~0xFu, 48u, tri) || !plain16(e::u32(ctx, e::a1), pt) ||
                e::overlaps(tri, 48u, low, kTriInsideFrame) || e::overlaps(pt, 16u, low, kTriInsideFrame))
                return false;
            Vec4 v[3];
            for (uint32_t k = 0; k < 3u; ++k)
                v[k] = e::read128(env, tri + 16u * k);
            const TriInside t = triangleInside(e::vf(ctx, 0), v, e::read128(env, pt), ctx->vu0_status);
            if (!t.ok)
                return false;
            for (int k = 0; k < t.calls; ++k)
                env.call();
            e::setS32(ctx, e::v0, static_cast<uint32_t>(t.inside));
            returnFrom(ctx);
            return true;
        }

        // ==== C3: the solids and the query (claude/rung4-collision-map.md "C3") =========================================
        // caller_scan (ELF + 81 DLLs): 0x130700 1, 0x12ED60 5 sites; none reads a scratch register after the call, no j,
        // no code pointer. Both run collision_core.h's bodies on GridMem with their callees inline (each step as its
        // native checks it), so a step reads what the earlier ones wrote and a decline puts every write back.

        // ---- func_00130700 (scroll a0, the solids' outputs: list a1, capacity a2, count a3; asm): nothing returned -----
        // A 0x160 frame; its deepest callee HitProbe 0x40 + 0x150.
        constexpr uint32_t kSolids = 0x130700u, kSolidsWindow = 0x160u + kHitProbeWindow;
        template <class Env>
        bool solidsNative(Env &env, R5900Context *ctx)
        {
            uint32_t low;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, kSolidsWindow, low))
                return false;
            GridMem<Env> m(env, low, kSolidsWindow);
            solidsTest(m, e::vf(ctx, 0), ctx->vu0_status, e::u32(ctx, e::a0), e::u32(ctx, e::a1), e::u32(ctx, e::a2),
                       e::u32(ctx, e::a3));
            if (!m.ok)
                return false;
            returnFrom(ctx);
            return true;
        }

        // ---- func_0012ED60 (scroll a0, start a1, end a2, outPoint a3, outNormal t0, mask t1, exclude t2, hits t3, the
        // stack: capacity, outCount, the solids' outputs, byte stepped; asm): v0 = the hit byte ------------------------------
        // A 0xE0 frame; its deepest callee func_00130700 (0x160 + HitProbe's 0x190; 0x12F750's 0x150 + 0x190, the thunk's 0x10
        // less).
        constexpr uint32_t kQuery = 0x12ED60u, kQueryWindow = 0xE0u + kSolidsWindow;
        template <class Env>
        bool queryNative(Env &env, R5900Context *ctx)
        {
            uint32_t low;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, kQueryWindow, low))
                return false;
            GridMem<Env> m(env, low, kQueryWindow);
            const uint32_t r = queryTest(m, e::vf(ctx, 0), ctx->vu0_status, e::u32(ctx, e::a0), e::u64(ctx, e::a1),
                                         e::u64(ctx, e::a2), e::u32(ctx, e::a3), e::u32(ctx, e::t0), e::u32(ctx, e::t1),
                                         e::u32(ctx, e::t2), e::u32(ctx, e::t3), e::u32(ctx, e::sp));
            if (!m.ok)
                return false;
            e::setS32(ctx, e::v0, r);
            returnFrom(ctx);
            return true;
        }

        // ==== C4: ChkLine (claude/rung4-collision-map.md "C4") ==========================================================
        // caller_scan (ELF + 81 DLLs): 129 + 5 sites; none reads a scratch register after the call, no j, no code pointer.

        // ---- ChkLine 0x131E10 (start a0, end a1, outPoint a2, outNormal a3, mask t0, exclude t1, hits t2, capacity t3, the
        // stack: outCount, the solids' outputs, byte stepped; asm): v0 -----------------------------------------------------
        // A 0x180 frame, then func_0012ED60 (its 0xE0 and its callees' 0x2F0); the thunk and capVu0Length less. Not stepped
        // one query; stepped capVu0Length, the thunk and a query per segment (chkLineTest), all on one GridMem.
        // (its frame write, chkLineWriteFrame, and chkLineRun: collision_mem.h, shared with IK fused in motion.cpp)
        static_assert(kChkLineWindow == kChkLineFrame + kQueryWindow);
        template <class Env>
        bool chkLineNative(Env &env, R5900Context *ctx)
        {
            uint32_t low;
            ChkFrame frame;
            if (!chkLineRun(env, ctx, frame, low))
                return false;
            if constexpr (std::is_same_v<Env, RealEnv>)
                chkLineWriteFrame(env.ram + low + (kChkLineWindow - kChkLineFrame), ctx, frame);
            returnFrom(ctx);
            return true;
        }

        // ==== C5: the floor (claude/rung4-collision-map.md "C5", grilled Nov 30: the floor first) =======================
        // caller_scan (ELF + 81 DLLs, Nov 30): 10 ELF sites, none reads a scratch register after the call, no j, no code
        // pointer.

        // ---- func_001329C0 (obj a0, hit a1, outNormal a2, list a3, range f12; asm): v0 0 / 1 -------------------------------
        // A 0x170 frame F; its deepest callee ChkLine (0x550 below F; 0x12ED60's 0x3D0 less). The ground move d = (*(obj +0xF0)
        // - obj +0x490).xyz, its length in the ground plane (capVu0LengthSq, sqrt.s; the sqrtf after it never runs: sqrt.s
        // gives no NaN), dir by the thunk; 1.5 <= length: a 0x12ED60 query (stepped byte 1) every 1.5 m from posA, the ray's
        // top following the floor; then ChkLine (stepped) from 1 m over the position to range below it. One GridMem over the
        // callees' window [F - 0x550, F): the floor's own frame is written in place through it, every load and store in the
        // asm's order (a callee handed a pointer into it reads what the original's would; a decline puts it back), its
        // callees run as their natives' bodies (queryTest, chkLineTest). After the commit (RealEnv), as in play: the thunk's
        // saved ra (its native: F - 0x10), then ChkLine's frame (its native's chkLineWriteFrame), with the registers the
        // floor gives ChkLine (upper halves the entry's).
        constexpr uint32_t kFloor = 0x1329C0u, kFloorFrame = 0x170u, kFloorWindow = kFloorFrame + kChkLineWindow;
        // the floor's inputs from the context (its saves whole: the prologue's sq)
        FloorIn floorIn(const R5900Context *ctx)
        {
            FloorIn in;
            in.vf0 = e::vf(ctx, 0), in.status = ctx->vu0_status;
            in.a[0] = e::u32(ctx, e::a0), in.a[1] = e::u32(ctx, e::a1), in.a[2] = e::u32(ctx, e::a2), in.a[3] = e::u32(ctx, e::a3);
            in.f12 = e::fBits(ctx, 12), in.ra = e::u64(ctx, e::ra);
            const int saved[9] = {16, 17, 18, 19, 20, 21, 22, 23, 30};
            for (int k = 0; k < 9; ++k)
                std::memcpy(in.saved[k], &ctx->r[saved[k]], 16);
            for (int k = 0; k < 6; ++k)
                in.f[k] = e::fBits(ctx, 20 + k);
            return in;
        }
        template <class Env>
        bool floorNative(Env &env, R5900Context *ctx)
        {
            uint32_t low;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, kFloorWindow, low))
                return false;
            const uint32_t F = e::u32(ctx, e::sp) - kFloorFrame;
            FloorEnd end;
            uint32_t r;
            {
                GridMem<Env> m(env, low, kChkLineWindow);
                r = floorBody(m, floorIn(ctx), F, end);
                if (!m.ok)
                    return false;
            }
            if constexpr (std::is_same_v<Env, RealEnv>)
            {
                // the thunk's native: its saved ra (0x132AA8) at F - 0x10; then ChkLine's native: its frame, from the
                // registers the floor gives it (s0 1, s1 F + 0x40, s2 F + 0x80 / F + 0x30, s3 F + 0x60 or the entry's, s4
                // obj, s5 obj + 0x490 or the entry's, s6 F + 0x70, s7 1 or the entry's, fp 0x5D0000 or the entry's; ra
                // 0x132D4C; f20 / f21 / f24 the loop's or the entry's, f22 the length, f23 range; a2 / a3 / t0 / t1 / t2)
                uint8_t *f = env.ram + low + (kFloorWindow - kFloorFrame);
                const uint64_t thunkRa = 0x132AA8u;
                std::memcpy(f - 0x10, &thunkRa, 8);
                R5900Context c = *ctx;
                e::setS32(&c, 16, 1u), e::setS32(&c, 17, F + 0x40u), e::setS32(&c, 18, end.loop ? F + 0x80u : F + 0x30u);
                e::setLow64(&c, 20, e::u64(ctx, e::a0)), e::setS32(&c, 22, F + 0x70u), e::setS32(&c, 31, 0x132D4Cu);
                if (end.loop)
                {
                    e::setS32(&c, 19, F + 0x60u), e::setS32(&c, 21, e::u32(ctx, e::a0) + 0x490u), e::setS32(&c, 23, 1u);
                    e::setS32(&c, 30, 0x5D0000u);
                    std::memcpy(&c.f[20], &end.f20, 4), std::memcpy(&c.f[21], &end.f21, 4), c.f[24] = motion::one();
                }
                std::memcpy(&c.f[22], &end.f22, 4), c.f[23] = c.f[12];
                e::setS32(&c, 6, end.outPoint), e::setS32(&c, 7, end.outNormal), e::setS32(&c, 8, 2u);
                e::setS32(&c, 9, 0x400u), e::setS32(&c, 10, end.hits);
                chkLineWriteFrame(f - kChkLineFrame, &c, end.frame);
            }
            e::setS32(ctx, e::v0, r);
            returnFrom(ctx);
            return true;
        }

        // ---- W1 (C5, Nov 30, the wall chat): the sphere leaves (collision_core.h closestBody / sphereTriangleBody /
        // sphereSquareBody). Every frame byte written in the asm's order through GridMem (window 0: nothing deferred);
        // InnerProduct / OuterProduct inline with their natives' checks. Checked (Dec 1).
        constexpr uint32_t kClosest = 0x135348u, kSphereTriangle = 0x135B18u, kSphereSquare = 0x135D50u;
        SphereRegs sphereRegs(const R5900Context *ctx)
        {
            SphereRegs r;
            for (int k = 0; k < 8; ++k)
                std::memcpy(r.s[k], &ctx->r[16 + k], 16);
            std::memcpy(r.fp, &ctx->r[30], 16);
            r.ra = e::u64(ctx, e::ra);
            for (int k = 0; k < 7; ++k)
                r.f[k] = e::fBits(ctx, 20 + k);
            return r;
        }
        // which: 0 func_00135348, 1 SphereTriangle, 2 SphereSquare
        template <class Env, int which>
        bool sphereNative(Env &env, R5900Context *ctx)
        {
            constexpr uint32_t frame = which == 0 ? kClosestFrame : which == 1 ? kSphereTriangleFrame : kSphereSquareFrame;
            constexpr uint32_t window = which == 0 ? frame : frame + kClosestFrame;
            uint32_t low;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, window, low))
                return false;
            const uint32_t F = e::u32(ctx, e::sp) - frame;
            const uint64_t a[4] = {e::u64(ctx, e::a0), e::u64(ctx, e::a1), e::u64(ctx, e::a2), e::u64(ctx, e::a3)};
            const uint64_t t0 = e::u64(ctx, e::t0), t1 = e::u64(ctx, 9);
            Exact x;
            SphereVu vu{e::vf(ctx, 0), laneBits<3>(e::vf(ctx, 6))};
            SphereRegs regs = sphereRegs(ctx);
            uint32_t r = 0;
            {
                GridMem<Env> m(env, low, 0u);
                if constexpr (which == 0)
                    closestBody(m, x, vu, regs, F, a[0], a[1], a[2], a[3], t0);
                else if constexpr (which == 1)
                    r = sphereTriangleBody(m, x, vu, regs, F, a, t0, ctx->f[12]);
                else
                    r = sphereSquareBody(m, x, vu, regs, F, a, t0, t1, ctx->f[12]);
                if (!x.ok)
                    m.ok = false;
                if (regs.ra != e::u64(ctx, e::ra)) // its saved ra overwritten (an out in its frame): a return elsewhere
                    m.ok = false;
                if (!m.ok)
                    return false;
            }
            // the saved registers as the epilogues reload them (the entry's unless an out wrote over a save), then jr ra
            for (int k = 0; k < 8; ++k)
                std::memcpy(&ctx->r[16 + k], regs.s[k], 16);
            std::memcpy(&ctx->r[30], regs.fp, 16);
            std::memcpy(&ctx->r[e::ra], &regs.ra, 8);
            for (int k = 0; k < 7; ++k)
                std::memcpy(&ctx->f[20 + k], &regs.f[k], 4);
            if constexpr (which != 0)
                e::setS32(ctx, e::v0, r);
            returnFrom(ctx);
            return true;
        }

        // ---- W2 (C5, Dec 1, the wall chat): func_0012FC20 (one polygon against the sphere, the push), func_001311A0 (the
        // solids), func_001321D8 (the wall query: both per cell inline) -- collision_core.h pushPolygonBody / solidsBody /
        // wallQueryBody. As W1's: every frame byte in the asm's order through GridMem (window 0), the callees' frames
        // included (the thunk's ra, SphereTriangle / SphereSquare and 0x135348's); the saved registers as the epilogues
        // reload them. Windows: each frame plus its deepest callee chain (SphereSquare's 0x240). Checked (Dec 1).
        constexpr uint32_t kPushPolygon = 0x12FC20u, kSolidsWall = 0x1311A0u, kWallQuery = 0x1321D8u;
        constexpr uint32_t kSphereDeepest = kSphereSquareFrame + kClosestFrame;
        constexpr uint32_t kPushPolygonWindow = kPushPolygonFrame + kSphereDeepest;
        constexpr uint32_t kSolidsWallWindow = kSolidsFrame + kSphereDeepest;
        constexpr uint32_t kWallQueryWindow = kWallQueryFrame + kPushPolygonWindow;
        // which: 0 func_0012FC20, 1 func_001311A0, 2 func_001321D8
        template <class Env, int which>
        bool wallNative(Env &env, R5900Context *ctx)
        {
            constexpr uint32_t frame = which == 0 ? kPushPolygonFrame : which == 1 ? kSolidsFrame : kWallQueryFrame;
            constexpr uint32_t window =
                which == 0 ? kPushPolygonWindow : which == 1 ? kSolidsWallWindow : kWallQueryWindow;
            uint32_t low;
            if (!env.atEnd || !e::vf0Constant(ctx) || !frameWindow(ctx, window, low))
                return false;
            const uint32_t F = e::u32(ctx, e::sp) - frame;
            Exact x;
            WallVu vu;
            vu.vf0 = e::vf(ctx, 0), vu.vf6w = laneBits<3>(e::vf(ctx, 6)), vu.status = ctx->vu0_status;
            SphereRegs regs = sphereRegs(ctx);
            uint32_t r = 0;
            {
                GridMem<Env> m(env, low, 0u);
                if constexpr (which == 0)
                    pushPolygonBody(m, x, vu, regs, F, e::u64(ctx, e::a0), e::u64(ctx, e::a1));
                else if constexpr (which == 1)
                    solidsBody(m, x, vu, regs, F, e::u64(ctx, e::a0), e::u64(ctx, e::a1));
                else
                {
                    WallArgs a;
                    a.a0 = e::u64(ctx, e::a0), a.a1 = e::u64(ctx, e::a1), a.a2 = e::u64(ctx, e::a2);
                    a.a3 = e::u64(ctx, e::a3), a.t0 = e::u64(ctx, e::t0), a.t1 = e::u64(ctx, 9);
                    a.t2 = e::u64(ctx, 10), a.t3 = e::u64(ctx, 11), a.f12 = ctx->f[12];
                    r = wallQueryBody(m, x, vu, regs, F, a);
                }
                if (!x.ok)
                    m.ok = false;
                if (regs.ra != e::u64(ctx, e::ra))
                    m.ok = false;
                if (!m.ok)
                    return false;
            }
            for (int k = 0; k < 8; ++k)
                std::memcpy(&ctx->r[16 + k], regs.s[k], 16);
            std::memcpy(&ctx->r[30], regs.fp, 16);
            std::memcpy(&ctx->r[e::ra], &regs.ra, 8);
            for (int k = 0; k < 7; ++k)
                std::memcpy(&ctx->f[20 + k], &regs.f[k], 4);
            if constexpr (which == 2)
                e::setS32(ctx, e::v0, r);
            returnFrom(ctx);
            return true;
        }
    }

    void registerFunctions()
    {
        // C1 (Nov 27): the probes' leaves; checked since K's 21:48 Build and Replay of 3151fdc shadowed them (0x133408
        // 15.22M, 0x133948 10.96M, 0x135EC8 2.56M, HitProbe 2.29M, 0x1361A0 1.61M calls compared, 0 mismatches). The
        // 564 0x135EC8 / HitProbe declines (the roulette cases) are the normalize's own: a quad with a zero normal (not a
        // stage polygon, whose facing test skips it: most likely a hit box's face, func_001F92C0's HitProbe call).
        auto add = [](const char *name, uint32_t address, bool (*real)(RealEnv &, R5900Context *),
                      bool (*shadow)(ShadowEnv &, R5900Context *), bool checked, uint32_t returns, uint32_t maxRanges = 0u,
                      uint32_t maxBytes = 0u) {
            NativeFunction fn{name, address, "collision", checked, real, shadow, nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = returns;
            fn.maxRanges = maxRanges;
            fn.maxBytes = maxBytes;
            registerFunction(fn);
        };
        add("func_00133948", kBoxSort, &boxSortNative<RealEnv>, &boxSortNative<ShadowEnv>, true, 0u);
        add("func_00133408", kOverlap, &overlapNative<RealEnv>, &overlapNative<ShadowEnv>, true, NativeFunction::kReturnsV0);
        add("func_00135EC8", kPlaneHit, &planeHitNative<RealEnv>, &planeHitNative<ShadowEnv>, true,
            NativeFunction::kReturnsV0);
        add("func_001361A0", kQuadInside, &quadInsideNative<RealEnv>, &quadInsideNative<ShadowEnv>, true,
            NativeFunction::kReturnsV0);
        add("HitProbe_probeHitPoint", kHitProbe, &hitProbeNative<RealEnv>, &hitProbeNative<ShadowEnv>, true,
            NativeFunction::kReturnsV0);
        // C2 (Nov 28): the grid; checked (K's plain Build and Replay of 87a7f9f, the 06:56 build: 25.96M calls compared,
        // 0 mismatches, 0 declines).
        add("func_00136030", kTriInside, &triInsideNative<RealEnv>, &triInsideNative<ShadowEnv>, true,
            NativeFunction::kReturnsV0);
        add("func_00136458", kTriProbe, &triProbeNative<RealEnv>, &triProbeNative<ShadowEnv>, true,
            NativeFunction::kReturnsV0);
        add("func_0012F288", kGridRange, &gridRangeNative<RealEnv>, &gridRangeNative<ShadowEnv>, true,
            NativeFunction::kReturnsV0);
        // their recorded footprints: a polygon's flags word per range (a cell lists up to 3 x 255; a room's whole grid
        // ~14,000 ids in limit_break_test_room_loads), so the shadow harness keeps more than the default 256 ranges
        add("func_0012F600", kGridSeen, &gridSeenNative<RealEnv>, &gridSeenNative<ShadowEnv>, true, 0u, 1024u);
        add("func_0012F4C8", kGridClear, &gridClearNative<RealEnv>, &gridClearNative<ShadowEnv>, true, 0u, 65536u,
            1024u * 1024u);
        add("func_0012F750", kPolygon, &polygonNative<RealEnv>, &polygonNative<ShadowEnv>, true, 0u, 1024u);
        // C3 (Nov 28): the solids and the query; checked (K's call). His plain Build and Replay of ab99e29 (the 11:45 build):
        // 3.80M calls compared, 0 mismatches, 0 declines, but 7 case lines' chains moved while they were shadowed, the same
        // in two runs, cause not found (claude/rung4-collision-map.md "C3: shadowed"); this live run decides. 0x12ED60's
        // footprint: a whole room's seen bits (as 0x12F4C8's) and the polygons, vertices and solids it reads.
        add("func_00130700", kSolids, &solidsNative<RealEnv>, &solidsNative<ShadowEnv>, true, 0u, 1024u);
        add("func_0012ED60", kQuery, &queryNative<RealEnv>, &queryNative<ShadowEnv>, true, NativeFunction::kReturnsV0,
            65536u, 1024u * 1024u);
        // C4 (Nov 28): ChkLine fused, stepped and not; checked (K's plain Build and Replay of 66f0a7a shadowed it: 1.81M
        // calls compared, 0 mismatches, 0 declines; every .ram.bin the reference's). Its footprint: 0x12ED60's per segment.
        add("ChkLine", kChkLine, &chkLineNative<RealEnv>, &chkLineNative<ShadowEnv>, true, NativeFunction::kReturnsV0,
            65536u, 1024u * 1024u);
        // C5 (Nov 30, the wall chat): the floor func_001329C0 fused (ChkLine, the stepped 0x12ED60 queries inline); checked
        // (K's plain Build and Replay of 71348df shadowed it: 180,011 calls, 179,989 compared, 0 mismatches, 0 declines; the
        // rest interrupted; every .ram.bin the reference's). Its footprint: ChkLine's and a query per step.
        add("func_001329C0", kFloor, &floorNative<RealEnv>, &floorNative<ShadowEnv>, true, NativeFunction::kReturnsV0,
            65536u, 1024u * 1024u);
        // W1 (C5, Nov 30, the wall chat): the sphere leaves, each with its callees inline and every frame byte as the
        // original writes it; checked (K's plain Build and Replay of 5d8f5c3 shadowed them: 0x135348 39,308 calls,
        // SphereTriangle 3,446, SphereSquare 18,911 (1 interrupted), every one matched, 0 declines; every .ram.bin the
        // reference's).
        add("func_00135348", kClosest, &sphereNative<RealEnv, 0>, &sphereNative<ShadowEnv, 0>, true, 0u);
        add("SphereTriangle", kSphereTriangle, &sphereNative<RealEnv, 1>, &sphereNative<ShadowEnv, 1>, true,
            NativeFunction::kReturnsV0);
        add("SphereSquare", kSphereSquare, &sphereNative<RealEnv, 2>, &sphereNative<ShadowEnv, 2>, true,
            NativeFunction::kReturnsV0);
        // W2 (C5, Dec 1, the wall chat): 0x12FC20 / 0x1311A0 / 0x1321D8, each with its callees inline and every frame byte
        // as the original writes it; checked (K's plain Build and Replay of 5ed536b shadowed them: 0x12FC20 1,236,325
        // calls, 0x1311A0 154,753, 0x1321D8 154,753 (25 / 0 / 40 interrupted), every one matched, 0 declines; every .ram.bin
        // the reference's). Footprints: a query's (the grid, its polygons and the solids) and a whole room's seen bits (the
        // clears).
        add("func_0012FC20", kPushPolygon, &wallNative<RealEnv, 0>, &wallNative<ShadowEnv, 0>, true, 0u, 65536u,
            1024u * 1024u);
        add("func_001311A0", kSolidsWall, &wallNative<RealEnv, 1>, &wallNative<ShadowEnv, 1>, true, 0u, 1024u);
        add("func_001321D8", kWallQuery, &wallNative<RealEnv, 2>, &wallNative<ShadowEnv, 2>, true,
            NativeFunction::kReturnsV0, 65536u, 1024u * 1024u);
    }
}
