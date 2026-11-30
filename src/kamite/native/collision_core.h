#pragma once

// Rung 4's collision maths (claude/rung4-collision-map.md) on plain Vec4s, portable (SSE, NEON, plain C++), shared by the
// natives (collision.cpp, which adds the guest context) and the offline checks (tools/native). Each op is the recompiled
// code's op in its order under the default float rules (libvu0_core.h, motion_core.h's Exact): exact for the inputs the
// natives' entry checks let in.

#include "kamite/native/motion_core.h"

#include <initializer_list>

namespace kamite::native::collision
{
    using motion::Exact;

    // c.lt.s / c.le.s / c.eq.s: the runtime's compare key (motion_core fpuKey: sign-magnitude, exponent-0 values as 0)
    inline bool lessThan(float a, float b) { return motion::fpuKey(floatBits(a)) < motion::fpuKey(floatBits(b)); }
    inline bool lessEqual(float a, float b) { return motion::fpuKey(floatBits(a)) <= motion::fpuKey(floatBits(b)); }
    inline bool equal(float a, float b) { return motion::fpuKey(floatBits(a)) == motion::fpuKey(floatBits(b)); }

    // ---- sceVu0InnerProduct 0x30A348 as a step (libvu0_core innerSummed): f0 = lane x --------------------------------
    inline float inner(Vec4 a, Vec4 b) { return lane<0>(libvu0::innerSummed(a, b)); }

    // ---- func_00133408 (src/cod/00133408.c): do the boxes amin..amax and bmin..bmax overlap? x, then z, then y ---------
    // The x tests fall through to the shared `return 0`; the z / y tests branch back to it (a taken backward branch: one
    // checkpoint, `loops`).
    inline bool boxesOverlap(const float amin[3], const float amax[3], const float bmin[3], const float bmax[3], int &loops)
    {
        loops = 0;
        if (lessThan(amax[0], bmin[0]) || lessThan(bmax[0], amin[0]))
            return false;
        for (int k : {2, 1})
            if (lessThan(amax[k], bmin[k]) || lessThan(bmax[k], amin[k]))
            {
                loops = 1;
                return false;
            }
        return true;
    }

    // ---- sceVu0Normalize as a step (libvu0_core normalize: vf6 = (v.xyz / |v|, 0)) -----------------------------------
    // The libvu0 native's own checks: v.xyz below 2^62, a sum of squares with exponent 1-254 (else a decline).
    inline bool normalizeStep(Vec4 vf0, Vec4 v, uint16_t &status, Vec4 &out)
    {
        if (!libvu0::finiteXyz(v) || !libvu0::ordinaryLength(libvu0::squaresSummed(v, v))) // libvu0.cpp normalizeInput
            return false;
        const libvu0::NormalizeResult n = libvu0::normalize(vf0, v, v, status);
        status = n.status;
        out = n.vf6;
        return true;
    }
    // vsub.xyz vf4, vf4 (a), vf5 (b): w = a's
    inline Vec4 subXyz(Vec4 a, Vec4 b) { return blend<7>(a, sub(a, b)); }

    // ---- func_00135EC8 (src/cod/00135ec8.c): the segment start..end against the plane (normal, a point of it) ------------
    // d = (end - start).xyz (w = end's); n = sceVu0Normalize(normal); t = (n.p - n.start) / n.d (three InnerProducts, in
    // that order); n.d == 0 (c.eq.s) -> 0; t outside [0, 1] (c.le.s 0, t; c.le.s t, 1) -> 0; else hit = start + d t
    // (vmulx.xyz, vadd.xyz: w = start's) and 1. Four guest calls, always. `ok` false: declined (a normalize of a zero /
    // huge normal, a quotient past FLT_MAX, a divisor with exponent 255).
    struct PlaneHit
    {
        int hit = 0;
        bool ok = true;
        Vec4 point;
        uint16_t status;
    };
    inline PlaneHit planeHit(Vec4 vf0, Vec4 start, Vec4 end, Vec4 normal, Vec4 p, uint16_t status)
    {
        PlaneHit r;
        r.status = status;
        Vec4 n;
        if (!libvu0::finiteXyz(start) || !libvu0::finiteXyz(end) || !libvu0::finiteXyz(p) ||
            !normalizeStep(vf0, normal, r.status, n))
        {
            r.ok = false;
            return r;
        }
        const Vec4 d = subXyz(end, start);
        Exact x;
        float t = inner(n, p);
        t = x.sub(t, inner(n, start));
        const float den = inner(n, d);
        if (equal(den, 0.0f))
            return r;
        t = x.div(t, den);
        if (!x.ok)
        {
            r.ok = false;
            return r;
        }
        if (!lessEqual(0.0f, t) || !lessEqual(t, motion::one()))
            return r;
        r.point = x.xyz(blend<7>(start, add(start, blend<7>(d, mul(d, splat(t))))));
        if (!x.ok)
        {
            r.ok = false;
            return r;
        }
        r.hit = 1;
        return r;
    }

    // ---- func_001361A0 (asm): is the point p inside the quad v[0..3]? -------------------------------------------------
    // e1 = normalize(v1 - v0), e3 = normalize(v3 - v0), N = e1 x e3; u_k = normalize(v_k - p) (k = 0..3); per edge
    // (u0 u1, u1 u2, u2 u3, u3 u0): s = N . (u_k x u_k+1) (OuterProduct, InnerProduct); the first s < 0 (c.lt.s s, 0)
    // returns |s| < 1e-6 (0x358637BD); all four >= 0 return 1. Guest calls: Normalize x6, OuterProduct, then 2 per edge
    // tested (`calls`); one backward branch (the vf0 clear loop). `ok` false: a normalize declined.
    struct QuadInside
    {
        int inside = 0;
        bool ok = true;
        int calls = 0;
        uint16_t status;
    };
    inline QuadInside quadInside(Vec4 vf0, const Vec4 v[4], Vec4 p, uint16_t status)
    {
        QuadInside r;
        r.status = status;
        Vec4 e1, e3, u[4];
        if (!normalizeStep(vf0, subXyz(v[1], v[0]), r.status, e1) || !normalizeStep(vf0, subXyz(v[3], v[0]), r.status, e3))
        {
            r.ok = false;
            return r;
        }
        const Vec4 n = libvu0::outerProduct(e1, e3).r;
        for (int k = 0; k < 4; ++k)
            if (!normalizeStep(vf0, subXyz(v[k], p), r.status, u[k]))
            {
                r.ok = false;
                return r;
            }
        r.calls = 7;
        for (int k = 0; k < 4; ++k)
        {
            r.calls += 2;
            const float s = inner(n, libvu0::outerProduct(u[k], u[(k + 1) & 3]).r);
            if (lessThan(s, 0.0f))
            {
                r.inside = lessThan(motion::absBits(s), bitsFloat(0x358637BDu)) ? 1 : 0;
                return r;
            }
        }
        r.inside = 1;
        return r;
    }

    // ==== C2: the grid (claude/rung4-collision-map.md "C2") ==========================================================

    // ---- func_00136030 (asm): is the point p inside the triangle v[0..2]? --------------------------------------------
    // n_k = normalize(v_k - p) (k = 0..2); A = n1 x n2, B = n2 x n0, s = A.B; s < 0 (c.lt.s s, 0) -> |s| < 1e-6
    // (0x358637BD); else C = n0 x n1, s = A.C, s < 0 -> |s| < 1e-6; else 1. Guest calls: Normalize x3, OuterProduct x2,
    // InnerProduct, then OuterProduct + InnerProduct when the first s >= 0 (`calls`); no loop. `ok` false: a normalize
    // declined (p on a vertex, or a difference past 2^62).
    struct TriInside
    {
        int inside = 0;
        bool ok = true;
        int calls = 0;
        uint16_t status;
    };
    inline TriInside triangleInside(Vec4 vf0, const Vec4 v[3], Vec4 p, uint16_t status)
    {
        TriInside r;
        r.status = status;
        Vec4 n[3];
        for (int k = 0; k < 3; ++k)
            if (!normalizeStep(vf0, subXyz(v[k], p), r.status, n[k]))
            {
                r.ok = false;
                return r;
            }
        const Vec4 a = libvu0::outerProduct(n[1], n[2]).r;
        float s = inner(a, libvu0::outerProduct(n[2], n[0]).r);
        r.calls = 6;
        if (!lessThan(s, 0.0f))
        {
            r.calls = 8;
            s = inner(a, libvu0::outerProduct(n[0], n[1]).r);
            if (!lessThan(s, 0.0f))
            {
                r.inside = 1;
                return r;
            }
        }
        r.inside = lessThan(motion::absBits(s), bitsFloat(0x358637BDu)) ? 1 : 0;
        return r;
    }

    // ---- func_00136458 (asm): the segment start..end against the triangle v[0..2] -----------------------------------
    // N = (v1 - v0) x (v2 - v0) (OuterProduct; N.w reaches only the frame), d = (end - start).xyz; 0 <= N.d (c.le.s:
    // facing away, parallel or degenerate) -> 0; func_00135EC8(start, end, N, v0, hit = vf0) (planeHit) 0 -> 0;
    // func_00136030(v, hit) 0 -> 0; else 1 and `point` = the hit buffer (vf0 with xyz from 0x135EC8). Guest calls in
    // `calls` (OuterProduct, InnerProduct, then 1 + 4 and 1 + 0x136030's); no loop. `ok` false: a step declined (the
    // OuterProduct / InnerProduct inputs past 2^62, planeHit's or triangleInside's).
    struct TriProbe
    {
        int hit = 0;
        bool ok = true;
        int calls = 0;
        Vec4 point;
        uint16_t status;
    };
    inline TriProbe triangleProbe(Vec4 vf0, Vec4 start, Vec4 end, const Vec4 v[3], uint16_t status)
    {
        TriProbe r;
        r.status = status;
        const Vec4 e1 = subXyz(v[1], v[0]), e2 = subXyz(v[2], v[0]);
        if (!libvu0::finiteXyz(e1) || !libvu0::finiteXyz(e2)) // sceVu0OuterProduct's own check
        {
            r.ok = false;
            return r;
        }
        const Vec4 n = blend<8>(libvu0::outerProduct(e1, e2).r, splat(0.0f));
        const Vec4 d = subXyz(end, start);
        if (!libvu0::finiteXyz(n) || !libvu0::finiteXyz(d)) // sceVu0InnerProduct's
        {
            r.ok = false;
            return r;
        }
        r.calls = 2;
        if (lessEqual(0.0f, inner(n, d)))
            return r;
        const PlaneHit h = planeHit(vf0, start, end, n, v[0], r.status);
        r.calls += 5;
        if (!h.ok)
        {
            r.ok = false;
            return r;
        }
        r.status = h.status;
        if (!h.hit)
            return r;
        const Vec4 hit = blend<7>(vf0, h.point);
        const TriInside t = triangleInside(vf0, v, hit, r.status);
        r.calls += 1 + t.calls;
        if (!t.ok)
        {
            r.ok = false;
            return r;
        }
        r.status = t.status;
        r.hit = t.inside;
        r.point = hit;
        return r;
    }

    // ---- The grid functions on guest memory ---------------------------------------------------------------------------
    // M: the guest memory of one call, in the asm's order of accesses (collision.cpp: a journal over the env, declining
    // an access outside plain RAM, misaligned or in the frames' window; libvu0_check: a record's image):
    //   bool ok; uint32_t lw(a), lhu(a), lbu(a); Vec4 lq(a) (a & ~0xF); void sw(a, v), sb(a, v), sq(a, v) (a & ~0xF);
    //   void call() (a jal: 8 cycles), loop() (a taken backward branch: 32).
    // A function stops at the first access that fails (m.ok false): the native declines, its writes put back.
    inline uint64_t signExtend(uint32_t v) { return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v))); }
    template <class M>
    inline float lwc1(M &m, uint32_t a) { return bitsFloat(m.lw(a)); }

    // func_00133948 as a step: a = vmini(a, b), b = vmax(a, b) (xyzw; b written last)
    template <class M>
    inline void boxSortStep(M &m, uint32_t a, uint32_t b)
    {
        const Vec4 va = m.lq(a), vb = m.lq(b);
        m.sq(a, vuMin(va, vb));
        m.sq(b, vuMax(va, vb));
    }
    // func_00133408 as a step on four word-aligned 12-byte vectors (lwc1)
    template <class M>
    inline bool overlapStep(M &m, const float amin[3], const float amax[3], uint32_t bmin, uint32_t bmax)
    {
        float lo[3], hi[3];
        for (uint32_t i = 0; i < 3u; ++i)
            lo[i] = lwc1(m, bmin + 4u * i), hi[i] = lwc1(m, bmax + 4u * i);
        int loops = 0;
        const bool hit = boxesOverlap(amin, amax, lo, hi, loops);
        if (loops)
            m.loop();
        return hit;
    }
    // three words copied word by word (lwc1 / swc1: x, y, z)
    template <class M>
    inline void copyXyz(M &m, uint32_t to, uint32_t from)
    {
        for (uint32_t i = 0; i < 12u; i += 4u)
            m.sw(to + i, m.lw(from + i));
    }

    // ---- func_0012F288 (src/cod/0012f288.c, the asm's order): the query box and the cells it covers; v0 ---------------
    // a1 / a2: the argument registers (64 bits: the beq guards compare them with scroll + 0x90 / + 0xA0). Calls
    // 0x133948 and 0x133408 (its z / y exit: a loop). `x` declines a division (ExactOps).
    template <class M>
    inline uint32_t gridRange(M &m, uint32_t s, uint64_t a1, uint64_t a2)
    {
        if (a1 != signExtend(s + 0x90u))
            copyXyz(m, s + 0x90u, static_cast<uint32_t>(a1));
        if (a2 != signExtend(s + 0xA0u))
            copyXyz(m, s + 0xA0u, static_cast<uint32_t>(a2));
        m.call();
        boxSortStep(m, s + 0x90u, s + 0xA0u);
        m.call();
        float gmin[3], gmax[3];
        for (uint32_t i = 0; i < 3u; ++i)
            gmin[i] = lwc1(m, s + 0x30u + 4u * i), gmax[i] = lwc1(m, s + 0x40u + 4u * i);
        if (!m.ok || !overlapStep(m, gmin, gmax, s + 0x90u, s + 0xA0u) || !m.ok)
            return 0u;
        // (box - min) / cell per axis, the runtime's cvt.w.s; the stores, then each re-read
        auto cells = [&](uint32_t box, uint32_t at) {
            Exact x;
            int32_t q[3];
            for (uint32_t i = 0; i < 3u; ++i)
            {
                const float d = x.sub(lwc1(m, box + 4u * i), lwc1(m, s + 0x30u + 4u * i));
                q[i] = fpuToWord(x.div(d, lwc1(m, s + 0x50u + 4u * i)));
            }
            if (!x.ok)
                m.ok = false;
            for (uint32_t i = 0; i < 3u; ++i)
                m.sw(at + 4u * i, static_cast<uint32_t>(q[i]));
        };
        cells(s + 0x90u, s + 0x6Cu);
        for (uint32_t i = 0; i < 3u; ++i)
            if (static_cast<int32_t>(m.lw(s + 0x6Cu + 4u * i)) < 0)
                m.sw(s + 0x6Cu + 4u * i, 0u);
        uint32_t last[3];
        for (uint32_t i = 0; i < 3u; ++i)
        {
            const uint32_t lo = m.lw(s + 0x6Cu + 4u * i), num = m.lw(s + 0x60u + 4u * i);
            if (i == 0u)
                last[0] = num - 1u; // a0 = num x - 1, from this read
            if (!m.ok || !(lo < num))
                return 0u;
        }
        cells(s + 0xA0u, s + 0x78u);
        const uint32_t hi0 = m.lw(s + 0x78u);
        if (last[0] < hi0)
            m.sw(s + 0x78u, last[0]);
        for (uint32_t i = 1; i < 3u; ++i)
        {
            last[i] = m.lw(s + 0x60u + 4u * i) - 1u;
            if (last[i] < m.lw(s + 0x78u + 4u * i))
                m.sw(s + 0x78u + 4u * i, last[i]);
        }
        for (uint32_t i = 0; i < 2u; ++i)
            if (static_cast<int32_t>(m.lw(s + 0x78u + 4u * i)) < 0)
                return 0u;
        return static_cast<int32_t>(m.lw(s + 0x80u)) >= 0 ? 1u : 0u;
    }

    // ---- func_0012F600 (src/cod/0012f600.c): clear the seen bit (flags &= ~4) of every polygon a cell lists ------------
    // per class bit of the mask (its count byte re-read per class, +0x14 per polygon); n - 1 loops per class.
    template <class M>
    inline void clearClass(M &m, uint32_t s, uint32_t q, uint32_t n)
    {
        for (uint32_t k = 0; k < n && m.ok; ++k)
        {
            const uint32_t id = m.lhu(q);
            const uint32_t at = m.lw(s + 0x14u) + id * 0x14u + 0x10u;
            q += 2u;
            m.sw(at, m.lw(at) & ~4u);
            if (k + 1u < n)
                m.loop();
        }
    }
    template <class M>
    inline void clearSeen(M &m, uint32_t s, uint32_t cell, uint32_t mask)
    {
        const uint32_t start = m.lw(cell);
        const uint32_t base = m.lw(s + 0x1Cu) + start * 2u;
        if (mask & 1u)
            clearClass(m, s, base, m.lbu(cell + 4u));
        if (mask & 2u)
        {
            const uint32_t n0 = m.lbu(cell + 4u);
            clearClass(m, s, base + n0 * 2u, m.lbu(cell + 5u));
        }
        if (mask & 4u)
        {
            const uint32_t n0 = m.lbu(cell + 4u), n1 = m.lbu(cell + 5u);
            clearClass(m, s, base + n0 * 2u + n1 * 2u, m.lbu(cell + 6u));
        }
    }

    // ---- func_0012F4C8 (src/cod/0012f4c8.c, the asm's axes): clearSeen over the cells x0..x1, y0..y1, z0..z1 ----------
    // (unsigned ranges, inclusive; cell ((x ny + y) nz + z) * 8 from +0x18, a start of -1 empty); a call per listed cell,
    // a loop per taken back-edge of the three loops. kMaxGridCells bounds the cells (and rows) a native walks: past it the
    // native declines (the caller passes a clamped range; an unbounded one would never end in the original either).
    constexpr uint64_t kMaxGridCells = 65536u; // the rooms seen: 68 x 1 x 68 = 4,624 cells at most
    inline bool gridWalkBounded(uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1, uint32_t z0, uint32_t z1)
    {
        if (x1 < x0)
            return true;
        // an end of 0xFFFFFFFF never ends (i + 1 wraps to 0, never past it)
        if (x1 == 0xFFFFFFFFu || (y0 <= y1 && y1 == 0xFFFFFFFFu) || (z0 <= z1 && z1 == 0xFFFFFFFFu))
            return false;
        const uint64_t nx = uint64_t{x1 - x0} + 1u, ny = y1 < y0 ? 0u : uint64_t{y1 - y0} + 1u,
                       nz = z1 < z0 ? 0u : uint64_t{z1 - z0} + 1u;
        return nx <= kMaxGridCells && nx * ny <= kMaxGridCells && nx * ny * nz <= kMaxGridCells;
    }
    template <class M>
    inline void clearRange(M &m, uint32_t s, uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1, uint32_t z0, uint32_t z1,
                           uint32_t mask)
    {
        if (x1 < x0)
            return;
        for (uint32_t x = x0;; ++x)
        {
            const uint32_t ny = m.lw(s + 0x64u);
            const uint32_t b0 = x * ny * m.lw(s + 0x68u);
            if (!(y1 < y0))
                for (uint32_t y = y0;; ++y)
                {
                    const uint32_t b1 = y * m.lw(s + 0x68u) + b0;
                    if (!(z1 < z0))
                        for (uint32_t z = z0;; ++z)
                        {
                            const uint32_t cell = m.lw(s + 0x18u) + (b1 + z) * 8u;
                            const uint32_t start = m.lw(cell);
                            if (!m.ok)
                                return;
                            if (start != 0xFFFFFFFFu)
                            {
                                m.call();
                                clearSeen(m, s, cell, mask);
                                if (!m.ok)
                                    return;
                            }
                            if (z1 < z + 1u)
                                break;
                            m.loop();
                        }
                    if (y1 < y + 1u)
                        break;
                    m.loop();
                }
            if (!m.ok || x1 < x + 1u)
                return;
            m.loop();
        }
    }

    // ---- func_0012F750 (asm): one polygon of the query (claude/rung4-collision-map.md "C2", steps 1-5) ----------------
    // The scroll s holds the query (+0xD0 dir, +0xE0 start, +0xF0 end, +0x174 / +0x178 masks, +0x18C list, +0x181
    // stepped, +0x184 / +0x188 the distances); `status` VU0's (threaded through the probes' normalizes).
    template <class M>
    inline void polygonTest(M &m, Vec4 vf0, uint16_t status, uint32_t s, uint32_t id)
    {
        const uint32_t polys = m.lw(s + 0x14u), groups = m.lw(s + 0x8u);
        const uint32_t p = polys + id * 0x14u;
        const uint32_t g = groups + (m.lhu(p + 0xCu) << 4);
        const uint32_t flags = m.lw(p + 0x10u);
        if (!m.ok || (flags & 6u) != 0u)
            return;
        m.sw(p + 0x10u, flags | 4u);
        if ((m.lw(g + 4u) & m.lw(s + 0x178u)) != 0u || !m.ok)
            return;
        // 2. the normal (w 1.0: the buffer was vf0) and the facing test
        const uint32_t nb = m.lhu(p + 8u) * 12u + m.lw(s + 0x10u);
        const uint32_t nx = m.lw(nb), ny = m.lw(nb + 4u), nz = m.lw(nb + 8u);
        const Vec4 n = bitsOf(nx, ny, nz, laneBits<3>(vf0));
        m.call();
        const Vec4 dir = m.lq(s + 0xD0u);
        if (!m.ok)
            return;
        if (!libvu0::finiteXyz(dir) || !libvu0::finiteXyz(n)) // sceVu0InnerProduct's own check
        {
            m.ok = false;
            return;
        }
        if (lessEqual(0.0f, inner(dir, n)))
            return;
        // 3. the clear loop, the polygon's box, the segment's box, the overlap
        m.loop(), m.loop(), m.loop();
        uint32_t ids[4];
        ids[1] = m.lhu(p + 2u), ids[0] = m.lhu(p), ids[2] = m.lhu(p + 4u), ids[3] = m.lhu(p + 6u);
        const uint32_t sel = m.lhu(p + 0xAu);
        const uint32_t verts = m.lw(s + 0xCu);
        float bmin[3], bmax[3];
        for (uint32_t i = 0; i < 3u; ++i)
        {
            bmin[i] = lwc1(m, ids[(sel >> (4u * i)) & 3u] * 12u + verts + 4u * i);
            bmax[i] = lwc1(m, ids[(sel >> (4u * i + 2u)) & 3u] * 12u + verts + 4u * i);
        }
        copyXyz(m, s + 0x90u, s + 0xE0u);
        copyXyz(m, s + 0xA0u, s + 0xF0u);
        m.call();
        boxSortStep(m, s + 0x90u, s + 0xA0u);
        m.call();
        if (!m.ok || !overlapStep(m, bmin, bmax, s + 0x90u, s + 0xA0u) || !m.ok)
            return;
        // 4. the vertices (w 1.0) and the probe
        const uint32_t verts2 = m.lw(s + 0xCu);
        Vec4 v[4];
        auto vertex = [&](uint32_t vid) {
            const uint32_t at = vid * 12u + verts2;
            const uint32_t x = m.lw(at), y = m.lw(at + 4u), z = m.lw(at + 8u);
            return bitsOf(x, y, z, laneBits<3>(vf0));
        };
        for (int k = 0; k < 3; ++k)
            v[k] = vertex(ids[k]);
        const bool quad = (m.lbu(p + 0x10u) & 1u) != 0u;
        Vec4 hit = vf0;
        int inside = 0;
        if (!quad)
        {
            m.call();
            const Vec4 start = m.lq(s + 0xE0u), end = m.lq(s + 0xF0u);
            if (!m.ok)
                return;
            const TriProbe t = triangleProbe(vf0, start, end, v, status);
            if (!t.ok)
            {
                m.ok = false;
                return;
            }
            for (int k = 0; k < t.calls; ++k)
                m.call();
            inside = t.hit;
            if (inside)
                hit = t.point;
        }
        else
        {
            v[3] = vertex(ids[3]);
            m.call();
            const Vec4 start = m.lq(s + 0xE0u), end = m.lq(s + 0xF0u);
            if (!m.ok)
                return;
            // HitProbe_probeHitPoint inline (collision.cpp hitProbeNative's body)
            const PlaneHit h = planeHit(vf0, start, end, n, v[0], status);
            if (!h.ok)
            {
                m.ok = false;
                return;
            }
            int calls = 1 + 4;
            if (h.hit)
            {
                const QuadInside q = quadInside(vf0, v, blend<7>(vf0, h.point), h.status);
                if (!q.ok)
                {
                    m.ok = false;
                    return;
                }
                m.loop();
                calls += 1 + q.calls;
                inside = q.inside;
                if (inside)
                    hit = blend<7>(vf0, h.point);
            }
            for (int k = 0; k < calls; ++k)
                m.call();
        }
        if (!inside)
            return;
        // 5. the hit
        const uint32_t list = m.lw(s + 0x18Cu);
        if (list != 0u)
        {
            if (m.lbu(s + 0x181u) != 0u)
            {
                m.sw(list, g);
                m.sw(s + 0x17Cu, 1u);
            }
            else if (m.lw(s + 0x140u) != 0u)
            {
                m.sw(m.lw(s + 0x17Cu) * 4u + list, g);
                const uint32_t count = m.lw(s + 0x17Cu), capacity = m.lw(s + 0x140u);
                m.sw(s + 0x17Cu, count + 1u);
                m.sw(s + 0x140u, capacity - 1u);
            }
        }
        Exact x;
        const float dy = x.sub(lwc1(m, s + 0xE4u), lane<1>(hit)), dx = x.sub(lwc1(m, s + 0xE0u), lane<0>(hit));
        const float dz = x.sub(lwc1(m, s + 0xE8u), lane<2>(hit));
        const float best = lwc1(m, s + 0x188u);
        const float d2 = x.add(x.add(x.mul(dx, dx), x.mul(dy, dy)), x.mul(dz, dz));
        if (!x.ok)
            m.ok = false;
        m.sw(s + 0x184u, floatBits(d2));
        if (lessEqual(d2, best))
        {
            m.sw(s + 0x130u, nx), m.sw(s + 0x134u, ny), m.sw(s + 0x138u, nz);
            m.sw(s + 0x188u, m.lw(s + 0x184u));
            m.sw(s + 0x120u, laneBits<0>(hit)), m.sw(s + 0x124u, laneBits<1>(hit)), m.sw(s + 0x128u, laneBits<2>(hit));
            if (m.lbu(s + 0x181u) != 0u)
                copyXyz(m, s + 0xF0u, s + 0x120u);
        }
        m.sb(s + 0x180u, 1u);
    }

    // ==== C3: the solids and the query (claude/rung4-collision-map.md "C3") =========================================

    // The corner index tables (the ELF's .data, read in place): a board's four (0x41D630: 0, 3, 2, 1), a box's six faces
    // of four (0x41D640 + 16 face).
    constexpr uint32_t kBoardCorners = 0x41D630u, kBoxCorners = 0x41D640u;
    // A walk of the solids list past this declines (the rooms seen list 0-3; a cycle would never end in the original).
    constexpr uint64_t kMaxSolids = 65536u;

    // ---- One face of a solid in func_00130700 (asm 0x1307A8.. for a board, 0x130C34.. per box face) -----------------
    // face: its record (u16 +2 the class bits, +4 the attribute bits); corners: the solid's corner array (16 bytes each);
    // table: its four corner indices. The outputs list / capacity / count (0x130700's a1 / a2 / a3) and `box` (the dedup
    // of the solid's id +0x30 in the list: a box can hit with several faces).
    template <class M>
    inline void solidFace(M &m, Vec4 vf0, uint16_t status, uint32_t s, uint32_t solid, uint32_t face, uint32_t corners,
                          uint32_t table, bool box, uint32_t outList, uint32_t outCap, uint32_t outCount)
    {
        // 1. the class mask (+0x174 read first), the exclude mask
        const uint32_t classes = m.lw(s + 0x174u);
        if ((m.lhu(face + 2u) & classes) == 0u || !m.ok)
            return;
        const uint32_t attr = m.lw(face + 4u);
        if ((attr & m.lw(s + 0x178u)) != 0u || !m.ok)
            return;
        // 2. the vf0 clear of sp+0x10..+0x4F (3 loops), the corners copied word by word (w 1.0), sp+0x60 / +0x70 (1 loop)
        m.loop(), m.loop(), m.loop();
        Vec4 c[4];
        for (uint32_t k = 0; k < 4u; ++k)
        {
            const uint32_t at = (m.lw(table + 4u * k) << 4) + corners;
            const uint32_t x = m.lw(at), y = m.lw(at + 4u), z = m.lw(at + 8u);
            c[k] = bitsOf(x, y, z, laneBits<3>(vf0));
        }
        m.loop();
        if (!m.ok)
            return;
        // 3. the facing test: N = normalize(c1 - c0) x normalize(c3 - c0); on only for dir . N < 0 (c.lt.s)
        uint16_t st = status;
        Vec4 e1, e3;
        if (!normalizeStep(vf0, subXyz(c[1], c[0]), st, e1) || !normalizeStep(vf0, subXyz(c[3], c[0]), st, e3))
        {
            m.ok = false;
            return;
        }
        m.call(), m.call(), m.call(); // Normalize x2, OuterProduct (its inputs: unit vectors)
        const Vec4 n = blend<8>(libvu0::outerProduct(e1, e3).r, splat(0.0f)); // N.w reaches only the frame
        m.call();
        const Vec4 dir = m.lq(s + 0xD0u);
        if (!m.ok)
            return;
        if (!libvu0::finiteXyz(dir) || !libvu0::finiteXyz(n)) // sceVu0InnerProduct's own check
        {
            m.ok = false;
            return;
        }
        if (!lessThan(inner(dir, n), 0.0f))
            return;
        // 4. HitProbe_probeHitPoint(+0xE0, +0xF0, the corners, N, out = the buffer at sp: vf0, xyz written on a hit)
        m.call();
        const Vec4 start = m.lq(s + 0xE0u), end = m.lq(s + 0xF0u);
        if (!m.ok)
            return;
        const PlaneHit h = planeHit(vf0, start, end, n, c[0], st);
        if (!h.ok)
        {
            m.ok = false;
            return;
        }
        int calls = 1 + 4, inside = 0;
        if (h.hit)
        {
            const QuadInside q = quadInside(vf0, c, blend<7>(vf0, h.point), h.status);
            if (!q.ok)
            {
                m.ok = false;
                return;
            }
            m.loop();
            calls += 1 + q.calls;
            inside = q.inside;
            st = q.status;
        }
        for (int k = 0; k < calls; ++k)
            m.call();
        if (!inside)
            return;
        const Vec4 hit = blend<7>(vf0, h.point);
        // 5. the hit list (as 0x12F750's, with the face record for the group)
        const uint32_t list = m.lw(s + 0x18Cu);
        if (list != 0u)
        {
            if (m.lbu(s + 0x181u) != 0u)
            {
                m.sw(list, face);
                m.sw(s + 0x17Cu, 1u);
            }
            else if (m.lw(s + 0x140u) != 0u)
            {
                m.sw(m.lw(s + 0x17Cu) * 4u + list, face);
                const uint32_t count = m.lw(s + 0x17Cu), capacity = m.lw(s + 0x140u);
                m.sw(s + 0x17Cu, count + 1u);
                m.sw(s + 0x140u, capacity - 1u);
            }
        }
        // 6. the solids' outputs: the solid's id +0x30 (0: none); stepped: entry 0 and count 1; else appended while the
        //    count is below the capacity (a box: once per solid, the list searched first, a loop per entry past the first)
        if (outList != 0u && outCount != 0u && outCap != 0u)
        {
            if (m.lbu(s + 0x181u) != 0u)
            {
                const uint32_t id = m.lw(solid + 0x30u);
                if (id != 0u)
                {
                    m.sw(outList, id);
                    m.sw(outCount, 1u);
                }
            }
            else
            {
                const uint32_t count = m.lw(outCount);
                if (count < outCap)
                {
                    bool add = true;
                    if (box && count != 0u)
                    {
                        const uint32_t id = m.lw(solid + 0x30u);
                        for (uint32_t i = 0; i < count && m.ok; ++i)
                        {
                            if (m.lw(i * 4u + outList) == id)
                            {
                                add = false;
                                break;
                            }
                            if (i != 0u)
                                m.loop();
                        }
                    }
                    if (add)
                    {
                        const uint32_t id = m.lw(solid + 0x30u);
                        if (id != 0u)
                        {
                            m.sw(count * 4u + outList, id);
                            m.sw(outCount, m.lw(outCount) + 1u);
                        }
                    }
                }
            }
        }
        // 7. the distance (0x12F750's order); strictly closer (c.lt.s): +0x130 = normalize((c1 - c0) x (c3 - c0)) from
        //    the solid's own corners (lqc2: & ~0xF; OuterProduct's quadword, then Normalize's in place), +0x188, +0x120 =
        //    the hit, stepped: +0xF0 = +0x120; +0x180 = 1 on every hit
        Exact x;
        const float dy = x.sub(lwc1(m, s + 0xE4u), lane<1>(hit)), dx = x.sub(lwc1(m, s + 0xE0u), lane<0>(hit));
        const float dz = x.sub(lwc1(m, s + 0xE8u), lane<2>(hit));
        const float best = lwc1(m, s + 0x188u);
        const float d2 = x.add(x.add(x.mul(dx, dx), x.mul(dy, dy)), x.mul(dz, dz));
        if (!x.ok)
            m.ok = false;
        m.sw(s + 0x184u, floatBits(d2));
        if (m.ok && lessThan(d2, best))
        {
            m.loop();
            const uint32_t i1 = m.lw(table + 4u), i0 = m.lw(table);
            const uint32_t c0 = (i0 << 4) + corners;
            const Vec4 d1 = subXyz(m.lq((i1 << 4) + corners), m.lq(c0));
            const uint32_t i3 = m.lw(table + 12u);
            const Vec4 d3 = subXyz(m.lq((i3 << 4) + corners), m.lq(c0));
            const Vec4 a = blend<7>(vf0, d1), b = blend<7>(vf0, d3); // sp+0x60 / +0x70: xyz copied, w 1.0
            if (!m.ok)
                return;
            if (!libvu0::finiteXyz(a) || !libvu0::finiteXyz(b)) // sceVu0OuterProduct's own check
            {
                m.ok = false;
                return;
            }
            m.call();
            m.sq(s + 0x130u, blend<8>(libvu0::outerProduct(a, b).r, splat(0.0f)));
            m.call();
            Vec4 nn;
            if (!normalizeStep(vf0, m.lq(s + 0x130u), st, nn) || !m.ok)
            {
                m.ok = false;
                return;
            }
            m.sq(s + 0x130u, nn);
            m.sw(s + 0x188u, m.lw(s + 0x184u));
            m.sw(s + 0x120u, laneBits<0>(hit)), m.sw(s + 0x124u, laneBits<1>(hit)), m.sw(s + 0x128u, laneBits<2>(hit));
            if (m.lbu(s + 0x181u) != 0u)
                copyXyz(m, s + 0xF0u, s + 0x120u);
        }
        m.sb(s + 0x180u, 1u);
    }

    // ---- func_00130700 (asm): the solids of the query (scroll s, the solids' outputs list / capacity / count) -----------
    // *count = 0 when count != 0; per solid of the list +0x190 (next +0): active (+0x8 bit 0), its bounds +0x10 / +0x20
    // against the query box +0x90 / +0xA0 (0x133408: a call, its z / y exit a loop); type (+4) 1 = a board (face +0xA8,
    // corners +0xC0 by 0x41D630), 2 = a box (faces +0xB0 + 16 k, corners +0x110 by 0x41D640 + 16 k; a loop per face past
    // the first), anything else nothing; a loop per solid that has a next.
    template <class M>
    inline void solidsTest(M &m, Vec4 vf0, uint16_t status, uint32_t s, uint32_t outList, uint32_t outCap, uint32_t outCount)
    {
        if (outCount != 0u)
            m.sw(outCount, 0u);
        uint32_t solid = m.lw(s + 0x190u);
        for (uint64_t walked = 0; solid != 0u && m.ok; ++walked)
        {
            if (walked >= kMaxSolids)
            {
                m.ok = false;
                return;
            }
            if ((m.lw(solid + 8u) & 1u) != 0u)
            {
                float qmin[3], qmax[3];
                for (uint32_t i = 0; i < 3u; ++i)
                    qmin[i] = lwc1(m, s + 0x90u + 4u * i), qmax[i] = lwc1(m, s + 0xA0u + 4u * i);
                m.call();
                if (m.ok && overlapStep(m, qmin, qmax, solid + 0x10u, solid + 0x20u) && m.ok)
                {
                    const uint32_t type = m.lw(solid + 4u);
                    if (type == 1u)
                        solidFace(m, vf0, status, s, solid, solid + 0xA8u, solid + 0xC0u, kBoardCorners, false, outList,
                                  outCap, outCount);
                    else if (type == 2u)
                        for (uint32_t k = 0; k < 6u && m.ok; ++k)
                        {
                            solidFace(m, vf0, status, s, solid, solid + 0xB0u + 16u * k, solid + 0x110u, kBoxCorners + 16u * k,
                                      true, outList, outCap, outCount);
                            if (k + 1u < 6u)
                                m.loop();
                        }
                }
            }
            const uint32_t next = m.lw(solid);
            if (next != 0u)
                m.loop();
            solid = next;
        }
    }

    // ---- func_0012ED60 (asm): a line query on the scroll s (ChkLine's body; claude/rung4-collision-map.md "C3") --------
    // a1 / a2: start / end (the argument registers: the beq guards compare them with s + 0xE0 / + 0xF0); outPoint,
    // outNormal (0: none), mask, exclude, the hit list; sp: the entry sp (the caller's stack arguments: +0 the list's
    // capacity, +8 outCount, +0x10 / +0x18 / +0x20 the solids' outputs, byte +0x28 stepped). v0 = the hit byte +0x180.
    // The callees run inline: the thunk 0x101E28 + capVu0Length (two calls), gridRange, clearRange, polygonTest per
    // listed polygon, solidsTest.
    // Where func_0012ED60's own arguments come from: its caller's frame read through m (its own native: the start / end
    // words at a1 / a2, the stack words at sp, in the asm's order), or values ChkLine put in its own frame (held: a read
    // there would be in the fused native's window).
    struct QueryArgs
    {
        uint32_t sp;              // 0x12ED60's entry sp (its frame buffer for the outNormal guard: sp - 0xD0)
        bool stackHeld = false;   // the stack words are stack[]: +0 capacity, +8 outCount, +0x10 / +0x18 / +0x20 the
        uint32_t stack[6] = {};   //   solids' outputs, [5] the stepped byte (+0x28)
        bool vectorsHeld = false; // start / end are the words start[] / end[] (ChkLine's segment)
        uint32_t start[3] = {}, end[3] = {};
    };
    template <class M>
    inline uint32_t queryBody(M &m, Vec4 vf0, uint16_t status, uint32_t s, uint64_t a1, uint64_t a2, uint32_t outPoint,
                              uint32_t outNormal, uint32_t mask, uint32_t exclude, uint32_t hits, const QueryArgs &q)
    {
        const uint32_t sp = q.sp;
        auto stackWord = [&](uint32_t off) { return q.stackHeld ? q.stack[off / 8u] : m.lw(sp + off); };
        auto startWord = [&](uint32_t i) { return q.vectorsHeld ? q.start[i] : m.lw(static_cast<uint32_t>(a1) + 4u * i); };
        auto endWord = [&](uint32_t i) { return q.vectorsHeld ? q.end[i] : m.lw(static_cast<uint32_t>(a2) + 4u * i); };
        const uint32_t stepped = q.stackHeld ? q.stack[5] : m.lbu(sp + 0x28u);
        if (m.lw(s) == 0u || !m.ok)
            return 0u;
        // 1. start into +0xE0 and +0xB0, end into +0xF0 and +0xC0 (word by word: lwc1, swc1 per word, as copyXyz)
        if (a1 != signExtend(s + 0xE0u))
            for (uint32_t i = 0; i < 3u; ++i)
                m.sw(s + 0xE0u + 4u * i, startWord(i));
        copyXyz(m, s + 0xB0u, s + 0xE0u);
        if (a2 != signExtend(s + 0xF0u))
            for (uint32_t i = 0; i < 3u; ++i)
                m.sw(s + 0xF0u + 4u * i, endWord(i));
        copyXyz(m, s + 0xC0u, s + 0xF0u);
        // 2. dir +0xD0 = (+0xC0 - +0xB0) * (1 / |..|) (the thunk and capVu0Length: 0 < length, else (0, 0, 0))
        {
            const Vec4 d = subXyz(m.lq(s + 0xC0u), m.lq(s + 0xB0u));
            m.call(), m.call();
            if (!m.ok)
                return 0u;
            Exact x;
            Vec4 dir;
            if (!motion::ikNormalize(x, d, dir) || !x.ok)
            {
                m.ok = false;
                return 0u;
            }
            m.sw(s + 0xD0u, laneBits<0>(dir)), m.sw(s + 0xD4u, laneBits<1>(dir)), m.sw(s + 0xD8u, laneBits<2>(dir));
        }
        // 3. the query state; |start - end|^2 from the argument pointers (read after the copies)
        m.sw(s + 0x174u, mask);
        {
            const float ex = bitsFloat(endWord(0u)), sx = bitsFloat(startWord(0u)), sy = bitsFloat(startWord(1u));
            const float ey = bitsFloat(endWord(1u)), sz = bitsFloat(startWord(2u)), ez = bitsFloat(endWord(2u));
            Exact x;
            const float dx = x.sub(sx, ex), dy = x.sub(sy, ey), dz = x.sub(sz, ez);
            const float d2 = x.add(x.add(x.mul(dx, dx), x.mul(dy, dy)), x.mul(dz, dz));
            if (!x.ok || !m.ok)
            {
                m.ok = false;
                return 0u;
            }
            m.sw(s + 0x18Cu, hits);
            m.sb(s + 0x181u, stepped);
            m.sw(s + 0x178u, exclude);
            m.sw(s + 0x17Cu, 0u);
            m.sb(s + 0x180u, 0u);
            m.sw(s + 0x140u, stackWord(0u));
            m.sw(s + 0x188u, floatBits(d2));
            m.sw(s + 0x184u, floatBits(d2));
        }
        // 4. func_0012F288(s, +0xB0, +0xC0): 0 -> 0
        m.call();
        if (gridRange(m, s, signExtend(s + 0xB0u), signExtend(s + 0xC0u)) == 0u || !m.ok)
            return 0u;
        // 5. func_0012F4C8 over the cell range (the words as lw leaves them: sign-extended)
        {
            const uint32_t x0 = m.lw(s + 0x6Cu), x1 = m.lw(s + 0x78u), y0 = m.lw(s + 0x70u), y1 = m.lw(s + 0x7Cu);
            const uint32_t z0 = m.lw(s + 0x74u), z1 = m.lw(s + 0x80u), cls = m.lw(s + 0x174u);
            if (!m.ok || !gridWalkBounded(x0, x1, y0, y1, z0, z1))
            {
                m.ok = false;
                return 0u;
            }
            m.call();
            clearRange(m, s, x0, x1, y0, y1, z0, z1, cls);
            if (!m.ok)
                return 0u;
        }
        // 6. the cells x / y / z (each bound re-read per turn, u32 compares; a loop per taken back-edge), per class bit of
        //    +0x174 (re-read per class) the cell's ids: func_0012F750 each (a loop per id past the first)
        uint64_t walked = 0;
        auto bounded = [&]() {
            if (++walked > kMaxGridCells)
                m.ok = false;
            return m.ok;
        };
        uint32_t x = m.lw(s + 0x6Cu);
        if (!(m.lw(s + 0x78u) < x))
            for (;;)
            {
                if (!bounded())
                    return 0u;
                const uint32_t ny = m.lw(s + 0x64u), xn = x + 1u;
                const uint32_t y1 = m.lw(s + 0x7Cu), nz = m.lw(s + 0x68u);
                uint32_t y = m.lw(s + 0x70u);
                const uint32_t b0 = x * ny * nz;
                if (!(y1 < y))
                    for (;;)
                    {
                        if (!bounded())
                            return 0u;
                        const uint32_t nz2 = m.lw(s + 0x68u), yn = y + 1u;
                        uint32_t z = m.lw(s + 0x74u);
                        const uint32_t b1 = y * nz2;
                        const uint32_t z1 = m.lw(s + 0x80u);
                        if (!(z1 < z))
                            for (;;)
                            {
                                if (!bounded())
                                    return 0u;
                                const uint32_t cell = m.lw(s + 0x18u) + ((b0 + b1) + z) * 8u;
                                const uint32_t start = m.lw(cell), zn = z + 1u;
                                if (!m.ok)
                                    return 0u;
                                if (start != 0xFFFFFFFFu)
                                {
                                    const uint32_t base = m.lw(s + 0x1Cu) + start * 2u;
                                    auto polygons = [&](uint32_t q, uint32_t n) {
                                        for (uint32_t k = 0; k < n && m.ok; ++k)
                                        {
                                            const uint32_t id = m.lhu(q);
                                            q += 2u;
                                            if (!m.ok)
                                                return;
                                            m.call();
                                            polygonTest(m, vf0, status, s, id);
                                            if (k + 1u < n)
                                                m.loop();
                                        }
                                    };
                                    if ((m.lw(s + 0x174u) & 1u) != 0u)
                                        polygons(base, m.lbu(cell + 4u));
                                    if ((m.lw(s + 0x174u) & 2u) != 0u)
                                    {
                                        const uint32_t n0 = m.lbu(cell + 4u);
                                        polygons(base + n0 * 2u, m.lbu(cell + 5u));
                                    }
                                    if ((m.lw(s + 0x174u) & 4u) != 0u)
                                    {
                                        const uint32_t n0 = m.lbu(cell + 4u), n1 = m.lbu(cell + 5u);
                                        polygons(base + n0 * 2u + n1 * 2u, m.lbu(cell + 6u));
                                    }
                                    if (!m.ok)
                                        return 0u;
                                }
                                if (m.lw(s + 0x80u) < zn)
                                    break;
                                m.loop();
                                z = zn;
                            }
                        if (m.lw(s + 0x7Cu) < yn)
                            break;
                        m.loop();
                        y = yn;
                    }
                if (!m.ok)
                    return 0u;
                if (m.lw(s + 0x78u) < xn)
                    break;
                m.loop();
                x = xn;
            }
        if (!m.ok)
            return 0u;
        // 7. func_00130700(s, the solids' outputs)
        {
            const uint32_t l = stackWord(0x10u), c = stackWord(0x18u), n = stackWord(0x20u);
            m.call();
            solidsTest(m, vf0, status, s, l, c, n);
            if (!m.ok)
                return 0u;
        }
        // 8. a hit: *outPoint = +0x120 (unless it is +0x120), *outNormal = +0x130 normalized (the thunk: the length from
        //    the quadword, xyz from the words; written x, z, y; not when it is the frame's buffer), *outCount = +0x17C
        if (m.lbu(s + 0x180u) == 0u || !m.ok)
            return 0u;
        if (outPoint != 0u && outPoint != s + 0x120u)
            copyXyz(m, outPoint, s + 0x120u);
        if (outNormal != 0u)
        {
            m.call(), m.call();
            const Vec4 v = m.lq(s + 0x130u);
            if (!m.ok)
                return 0u;
            if (!libvu0::finiteXyz(v)) // capVu0Length's check
            {
                m.ok = false;
                return 0u;
            }
            const float len = lane<0>(libvu0::length(vf0, v, status).vf4);
            uint32_t nx = 0u, ny = 0u, nz = 0u;
            if (lessThan(0.0f, len))
            {
                Exact x;
                const float r = x.div(motion::one(), len);
                nx = floatBits(x.mul(lwc1(m, s + 0x130u), r));
                ny = floatBits(x.mul(lwc1(m, s + 0x134u), r));
                nz = floatBits(x.mul(lwc1(m, s + 0x138u), r));
                (void)m.lw(s + 0x13Cu);
                if (!x.ok || !m.ok)
                {
                    m.ok = false;
                    return 0u;
                }
            }
            if (outNormal != sp - 0xE0u + 0x10u)
            {
                m.sw(outNormal, nx);
                m.sw(outNormal + 8u, nz);
                m.sw(outNormal + 4u, ny);
            }
        }
        const uint32_t outCount = stackWord(8u);
        if (outCount != 0u)
            m.sw(outCount, m.lw(s + 0x17Cu));
        return m.lbu(s + 0x180u);
    }
    template <class M>
    inline uint32_t queryTest(M &m, Vec4 vf0, uint16_t status, uint32_t s, uint64_t a1, uint64_t a2, uint32_t outPoint,
                              uint32_t outNormal, uint32_t mask, uint32_t exclude, uint32_t hits, uint32_t sp)
    {
        QueryArgs q;
        q.sp = sp;
        return queryBody(m, vf0, status, s, a1, a2, outPoint, outNormal, mask, exclude, hits, q);
    }

    // ---- ChkLine 0x131E10 (asm): a line query on D_005CAE50, whole or in steps (claude/rung4-collision-map.md "C4") -----
    // Stepped (the caller's byte +0x20): segments of 8 / len of the line (step clamped to 1), each overlapping the last by
    // 1% of a step, until a hit or the segment that ends at 1. The schedule's FPU ops in the asm's order:
    //   chkLineStep: step = 8 / len (div.s); 1 < step -> 1.0; step <= 0 -> none (false)
    //   chkLineNext: after a miss of [f22, f20]: 1 <= f20 -> the end (false); else f22 = (f22 + step) - step / 100,
    //                f20 = f22 + step, 1 < f20 -> 1.0
    constexpr uint32_t kChkLineScroll = 0x5CAE50u;
    // the segments a native walks: 4,096 (a 32 km line; the rooms need 43 at most, a line past ~1e8 never ends in the
    // original: f22 stalls); past it a decline. Near 4,096 each count is reachable (near 65,536 the count jumps by ~60 a
    // length ulp: no exact bound test there).
    constexpr uint64_t kMaxSegments = 4096u;
    inline bool chkLineStep(Exact &x, float len, float &step)
    {
        step = x.div(bitsFloat(0x41000000u), len);
        if (lessThan(motion::one(), step))
            step = motion::one();
        else if (lessEqual(step, 0.0f))
            return false;
        return true;
    }
    inline bool chkLineNext(Exact &x, float step, float &f22, float &f20)
    {
        if (lessEqual(motion::one(), f20))
            return false;
        const float q = x.div(step, bitsFloat(0x42C80000u));
        f22 = x.sub(x.add(f22, step), q);
        f20 = x.add(f22, step);
        if (lessThan(motion::one(), f20))
            f20 = motion::one();
        return true;
    }
    // a point of the line: start.xyz + dir.xyz * (len * f) (mul.s, then vmulx.xyz and vadd.xyz)
    inline Vec4 chkLinePoint(Exact &x, Vec4 start, Vec4 dir, float len, float f)
    {
        const float k = x.mul(len, f);
        return x.xyz(blend<7>(start, add(start, blend<7>(dir, mul(dir, splat(k))))));
    }
    // What the original leaves in its frame F = sp - 0x180 (dead once it returns; Nov 29: the native
    // writes it as the original does, chkLineNative): not stepped, +0 the capacity, +8..+0x20 the caller's words, +0x28
    // 0 (args). Stepped: +0x30 / +0x40 vf0 (the clear), +0x60 d (end - start, w end's), +0x50 / +0x70 dir, F - 0x10
    // the thunk's saved ra (prefix); then per segment (the last stays): +0x30 / +0x40 S / E.xyz (w the clear's 1.0),
    // +0x60 / +0x80 E with start's w, +0x70 dir.xyz * (len * f20) with dir's w, +0..+0x28 as not stepped (+0x28 the
    // stepped byte as a word). The prologue's saves come from the context (chkLineNative).
    struct ChkFrame
    {
        bool args = false, prefix = false, segment = false;
        uint32_t stack[6] = {};
        Vec4 d{}, dir{}, s{}, e{}, scaled{};
    };
    // a0 / a1: start / end (the argument registers, 64 bits: not stepped they reach 0x12ED60's beq guards as they are);
    // outPoint, outNormal, mask, exclude, hits, capacity (t3's low word); sp: the entry sp (the caller's words +0 outCount,
    // +8 / +0x10 / +0x18 the solids' outputs, byte +0x20 stepped). ChkLine's own frame (0x180 below sp) holds 0x12ED60's
    // arguments: they go to queryBody as values. v0.
    template <class M>
    inline uint32_t chkLineTest(M &m, Vec4 vf0, uint16_t status, uint64_t a0, uint64_t a1, uint32_t outPoint,
                                uint32_t outNormal, uint32_t mask, uint32_t exclude, uint32_t hits, uint32_t capacity, uint32_t sp,
                                ChkFrame *frame = nullptr)
    {
        const uint32_t stepped = m.lbu(sp + 0x20u);
        QueryArgs q;
        q.sp = sp - 0x180u;
        q.stackHeld = true;
        q.stack[0] = capacity;
        auto callerWords = [&]() {
            for (uint32_t k = 0; k < 4u; ++k)
                q.stack[1u + k] = m.lw(sp + 8u * k);
        };
        if (!m.ok)
            return 0u;
        if (stepped == 0u)
        {
            callerWords();
            q.stack[5] = 0u;
            if (!m.ok)
                return 0u;
            if (frame)
            {
                frame->args = true;
                for (uint32_t k = 0; k < 6u; ++k)
                    frame->stack[k] = q.stack[k];
            }
            m.call();
            return queryBody(m, vf0, status, kChkLineScroll, a0, a1, outPoint, outNormal, mask, exclude, hits, q);
        }
        const uint32_t ps = static_cast<uint32_t>(a0), pe = static_cast<uint32_t>(a1);
        // 1. len = capVu0Length(end - start) (its check: xyz below 2^62); the vf0 clear loop
        const Vec4 end0 = m.lq(pe), start0 = m.lq(ps); // lqc2 [s0], then [s1]
        Vec4 d = subXyz(end0, start0);
        if (!m.ok || !libvu0::finiteXyz(d))
        {
            m.ok = false;
            return 0u;
        }
        const libvu0::LengthResult l = libvu0::length(vf0, d, status);
        const float len = lane<0>(l.vf4);
        status = l.status;
        m.call();
        m.loop();
        // 2. dir: the thunk + capVu0Length on d again, 0 < length -> d.xyz / length (w d's), else vf0
        Vec4 dir;
        {
            const Vec4 end1 = m.lq(pe), start1 = m.lq(ps);
            d = subXyz(end1, start1);
            m.call(), m.call();
            Exact x;
            if (!m.ok || !motion::ikNormalize(x, d, dir) || !x.ok)
            {
                m.ok = false;
                return 0u;
            }
            if (frame)
                frame->prefix = true, frame->d = d, frame->dir = dir;
        }
        // 3. the schedule
        if (equal(len, 0.0f))
            return 0u;
        Exact x;
        float step = 0.0f;
        const bool any = chkLineStep(x, len, step);
        if (!x.ok)
        {
            m.ok = false;
            return 0u;
        }
        if (!any)
            return 0u;
        float f22 = 0.0f, f20 = step;
        q.stack[5] = stepped;
        q.vectorsHeld = true;
        const uint64_t frameS = signExtend(sp - 0x180u + 0x30u), frameE = signExtend(sp - 0x180u + 0x40u);
        for (uint64_t segments = 0;; ++segments)
        {
            if (segments >= kMaxSegments)
            {
                m.ok = false;
                return 0u;
            }
            // 4. the segment [f22, f20] from start (re-read for each point), the caller's words re-read, the query
            const Vec4 sPoint = chkLinePoint(x, m.lq(ps), dir, len, f22);
            const Vec4 ePoint = chkLinePoint(x, m.lq(ps), dir, len, f20); // start read again
            callerWords();
            if (!x.ok || !m.ok)
            {
                m.ok = false;
                return 0u;
            }
            q.start[0] = laneBits<0>(sPoint), q.start[1] = laneBits<1>(sPoint), q.start[2] = laneBits<2>(sPoint);
            q.end[0] = laneBits<0>(ePoint), q.end[1] = laneBits<1>(ePoint), q.end[2] = laneBits<2>(ePoint);
            if (frame)
            {
                Exact xs; // the same product chkLinePoint's E took (its own x already passed)
                frame->args = frame->segment = true;
                for (uint32_t k = 0; k < 6u; ++k)
                    frame->stack[k] = q.stack[k];
                frame->s = sPoint, frame->e = ePoint;
                frame->scaled = blend<7>(dir, mul(dir, splat(xs.mul(len, f20))));
            }
            m.call();
            const uint32_t r = queryBody(m, vf0, status, kChkLineScroll, frameS, frameE, outPoint, outNormal, mask, exclude,
                                         hits, q);
            if (!m.ok)
                return 0u;
            // 5. a hit -> 1; the segment that ended at 1 -> 0; else the next (a loop)
            if (r != 0u)
                return 1u;
            if (!chkLineNext(x, step, f22, f20))
                return 0u;
            if (!x.ok)
            {
                m.ok = false;
                return 0u;
            }
            m.loop();
        }
    }

    // ---- func_001329C0, the floor (asm; claude/rung4-collision-map.md "C5"): collision.cpp's floorNative runs it on GridMem,
    // libvu0_check on an image (<vectors>.flr) ---------------------------------------------------------------------------
    constexpr uint32_t kFloorStepsMax = 4096u; // 0x12ED60 steps (6 km; past ~2^25 m the original never ends); past it a decline
    // sqrt.s (the R5900's, ps2EeSqrt): an exponent-0 input gives +0, exponent 255 declines, else the host's root of |a|
    inline float floorSqrt(motion::Exact &x, float a)
    {
        const uint32_t ex = (floatBits(a) >> 23) & 0xFFu;
        if (ex == 0u)
            return bitsFloat(0u);
        if (ex == 255u)
            x.ok = false;
        return sqrtScalar(bitsFloat(floatBits(a) & 0x7FFFFFFFu));
    }
    struct FloorEnd // what the floor leaves for its after-commit frame writes
    {
        ChkFrame frame;
        bool loop = false;
        uint32_t f20 = 0, f21 = 0, f22 = 0;
        uint32_t outPoint = 0, outNormal = 0, hits = 0; // ChkLine's a2 / a3 / t2 as the floor re-reads them
    };
    // the floor's inputs: vf0, VU0's status, a0-a3, f12, ra, the saved registers whole (s0-s7, fp), f20-f25
    struct FloorIn
    {
        Vec4 vf0{};
        uint16_t status = 0;
        uint32_t a[4] = {}, f12 = 0, f[6] = {};
        uint64_t ra = 0;
        uint8_t saved[9][16] = {}; // s0..s7, fp
    };
    template <class M>
    uint32_t floorBody(M &m, const FloorIn &in, uint32_t F, FloorEnd &end)
    {
        motion::Exact x;
        const Vec4 vf0 = in.vf0;
        const uint16_t status = in.status;
        const uint32_t obj = in.a[0];
        const float range = bitsFloat(in.f12);
        auto lwf = [&](uint32_t a) { return bitsFloat(m.lw(a)); };
        auto swf = [&](uint32_t a, float f) { m.sw(a, floatBits(f)); };
        auto quad = [&](int reg) { return in.saved[reg == 30 ? 8 : reg - 16]; };
        // the prologue, in the asm's order: s2, s4, f23 (= f12 after), s0, s1, s3, s5, s6, s7, fp, ra, f25, f24, f22, f21,
        // f20, then a1 / a2 / a3 and the three clears
        m.sqBytes(F + 0x110u, quad(18)), m.sqBytes(F + 0xF0u, quad(20)), m.sw(F + 0x158u, in.f[3]);
        m.sqBytes(F + 0x130u, quad(16)), m.sqBytes(F + 0x120u, quad(17)), m.sqBytes(F + 0x100u, quad(19));
        m.sqBytes(F + 0xE0u, quad(21)), m.sqBytes(F + 0xD0u, quad(22)), m.sqBytes(F + 0xC0u, quad(23));
        m.sqBytes(F + 0xB0u, quad(30)), m.sd(F + 0xA0u, in.ra);
        m.sw(F + 0x168u, in.f[5]), m.sw(F + 0x160u, in.f[4]), m.sw(F + 0x150u, in.f[2]);
        m.sw(F + 0x148u, in.f[1]), m.sw(F + 0x140u, in.f[0]);
        m.sw(F + 0x90u, in.a[1]), m.sw(F + 0x94u, in.a[2]), m.sw(F + 0x98u, in.a[3]);
        m.sq(F + 0x30u, vf0), m.sq(F + 0x40u, vf0), m.sq(F + 0x50u, vf0);
        // d = (*(obj +0xF0) - obj +0x490).xyz (vsub.xyz: xyz below 2^62 keep it the host's), +0x60 = it, +0x50 = (d.x, 0,
        // d.z) (swc1 x, swc1 z, then sw zero y in capVu0LengthSq's delay slot)
        const uint32_t pos = m.lw(obj + 0xF0u);
        m.sq(F + 0x70u, vf0);
        const Vec4 p = m.lq(pos), pa = m.lq(obj + 0x490u);
        if (!m.ok || !libvu0::finiteXyz(p) || !libvu0::finiteXyz(pa))
            return m.ok = false, 0u;
        m.sq(F + 0x70u, x.xyz(subXyz(p, pa)));
        m.sq(F + 0x60u, m.lq(F + 0x70u));
        {
            const uint32_t dx = m.lw(F + 0x60u), dz = m.lw(F + 0x68u);
            m.sw(F + 0x50u, dx), m.sw(F + 0x58u, dz), m.sw(F + 0x54u, 0u);
        }
        // capVu0LengthSq(+0x50) (vmul.xyz, vaddy.x, vaddz.x); f22 = sqrt.s
        m.call();
        const Vec4 h = m.lq(F + 0x50u);
        if (!m.ok || !libvu0::finiteXyz(h))
            return m.ok = false, 0u;
        const float f22 = floorSqrt(x, motion::lengthSq(x, h));
        // the thunk(+0x50) and capVu0Length: 0 < length -> +0x70 = +0x50 / length (the words +0x7C, +0x78, +0x70, +0x74)
        m.sq(F + 0x70u, vf0);
        m.call(), m.call();
        {
            Vec4 dir;
            const Vec4 v = m.lq(F + 0x50u);
            if (!m.ok || !motion::ikNormalize(x, v, dir))
                return m.ok = false, 0u;
            if (motion::fpuLess(bitsFloat(0u), lane<0>(libvu0::length(vf0, v, 0).vf4)))
            {
                m.sw(F + 0x7Cu, m.lw(F + 0x5Cu)), m.sw(F + 0x78u, laneBits<2>(dir));
                m.sw(F + 0x70u, laneBits<0>(dir)), m.sw(F + 0x74u, laneBits<1>(dir));
            }
        }
        m.sq(F + 0x60u, m.lq(F + 0x70u));
        {
            const uint32_t w0 = m.lw(F + 0x60u), w1 = m.lw(F + 0x64u), w2 = m.lw(F + 0x68u);
            m.sw(F + 0x50u, w0), m.sw(F + 0x54u, w1), m.sw(F + 0x58u, w2);
        }
        if (!m.ok || !x.ok)
            return m.ok = false, 0u;
        end.f22 = floatBits(f22);
        const float one = motion::one();
        float f21 = 0.0f;
        if (lessEqual(bitsFloat(0x3FC00000u), f22)) // 1.5 <= f22: the stepped floor
        {
            end.loop = true;
            const float step = bitsFloat(0x3FC00000u);
            float f20 = step;
            f21 = x.add(lwf(obj + 0x494u), one);
            for (uint32_t steps = 0;; ++steps)
            {
                if (steps >= kFloorStepsMax)
                    return m.ok = false, 0u;
                // P = posA + dir * f20 (vmulx.xyz, vadd.xyz: posA re-read by lqc2), through +0x80 / +0x70 / +0x60
                m.sq(F + 0x80u, m.lq(F + 0x50u));
                {
                    const Vec4 v = m.lq(F + 0x80u);
                    m.sq(F + 0x80u, x.xyz(blend<7>(v, mul(v, splat(f20)))));
                }
                m.sq(F + 0x70u, m.lq(F + 0x80u));
                m.sq(F + 0x80u, m.lq(obj + 0x490u));
                {
                    const Vec4 a = m.lq(F + 0x80u), b = m.lq(F + 0x70u);
                    if (!m.ok || !libvu0::finiteXyz(a))
                        return m.ok = false, 0u;
                    m.sq(F + 0x80u, x.xyz(blend<7>(a, add(a, b))));
                }
                m.sq(F + 0x60u, m.lq(F + 0x80u));
                // S (+0x30) = P's words, S.y = f21; E (+0x40) = S's words; E.y -= range; +0x60 = vf0; the stack words
                {
                    const uint32_t w0 = m.lw(F + 0x60u), w1 = m.lw(F + 0x64u), w2 = m.lw(F + 0x68u);
                    m.sw(F + 0x30u, w0), m.sw(F + 0x34u, w1), m.sw(F + 0x38u, w2);
                }
                swf(F + 0x34u, f21);
                {
                    const uint32_t w1 = m.lw(F + 0x34u), w2 = m.lw(F + 0x38u), w0 = m.lw(F + 0x30u);
                    m.sw(F + 0x44u, w1), m.sw(F + 0x40u, w0), m.sw(F + 0x48u, w2);
                }
                swf(F + 0x44u, x.sub(lwf(F + 0x44u), range));
                m.sq(F + 0x60u, vf0);
                m.sw(F + 0x0u, 0u), m.sw(F + 0x8u, 0u), m.sw(F + 0x10u, 0u), m.sw(F + 0x18u, 0u), m.sw(F + 0x20u, 0u);
                m.sw(F + 0x28u, 1u);
                if (!m.ok || !x.ok)
                    return m.ok = false, 0u;
                // func_0012ED60(D_005CAE50, S, E, outPoint +0x60, 0, mask 2, exclude 0x400, hits 0; its stack at F)
                m.call();
                const uint32_t r = queryTest(m, vf0, status, kChkLineScroll, signExtend(F + 0x30u), signExtend(F + 0x40u),
                                             F + 0x60u, 0u, 2u, 0x400u, 0u, F);
                if (!m.ok)
                    return 0u;
                const float hy = lwf(F + 0x64u); // the delay slot's lwc1, either way
                if (r != 0u)
                    f21 = x.add(hy, one);
                f20 = x.add(f20, step);
                if (!x.ok)
                    return m.ok = false, 0u;
                if (lessEqual(f22, f20))
                    break;
                m.loop();
            }
            end.f20 = floatBits(f20), end.f21 = floatBits(f21);
            // E = *(obj +0xF0) (re-read; word by word, unless it is +0x40), S = E's words, S.y = f21, E.y -= range
            const uint32_t q = m.lw(obj + 0xF0u);
            if (q != F + 0x40u)
                for (uint32_t k = 0; k < 12u; k += 4u)
                    m.sw(F + 0x40u + k, m.lw(q + k));
            for (uint32_t k = 0; k < 12u; k += 4u)
                m.sw(F + 0x30u + k, m.lw(F + 0x40u + k));
            const float ey = lwf(F + 0x44u);
            swf(F + 0x34u, f21);
            swf(F + 0x44u, x.sub(ey, range));
        }
        else
        {
            // E = *(obj +0xF0) (re-read; unless it is +0x40), S = E's words, S.y += 1.0, E.y -= range (stored E.y first)
            const uint32_t q = m.lw(obj + 0xF0u);
            if (q != F + 0x40u)
                for (uint32_t k = 0; k < 12u; k += 4u)
                    m.sw(F + 0x40u + k, m.lw(q + k));
            for (uint32_t k = 0; k < 12u; k += 4u)
                m.sw(F + 0x30u + k, m.lw(F + 0x40u + k));
            const float sy = lwf(F + 0x34u), ey = lwf(F + 0x44u);
            const float e1 = x.sub(ey, range), s1 = x.add(sy, one);
            swf(F + 0x44u, e1), swf(F + 0x34u, s1);
        }
        if (!m.ok || !x.ok)
            return m.ok = false, 0u;
        // ChkLine(S, E, outPoint = a1, outNormal = a2, mask 2, exclude 0x400, hits = a3, capacity = a3 != 0; the stack: +0x20
        // = 1 (stepped), +0 / +8 / +0x10 / +0x18 = 0), the saved words re-read
        const uint32_t hits = m.lw(F + 0x98u), outPoint = m.lw(F + 0x90u), outNormal = m.lw(F + 0x94u);
        end.outPoint = outPoint, end.outNormal = outNormal, end.hits = hits;
        m.sw(F + 0x20u, 1u), m.sw(F + 0x0u, 0u), m.sw(F + 0x8u, 0u), m.sw(F + 0x10u, 0u), m.sw(F + 0x18u, 0u);
        if (!m.ok)
            return 0u;
        m.call();
        const uint32_t r = chkLineTest(m, vf0, status, signExtend(F + 0x30u), signExtend(F + 0x40u), outPoint, outNormal, 2u,
                                       0x400u, hits, hits != 0u ? 1u : 0u, F, &end.frame);
        if (!m.ok)
            return 0u;
        return r != 0u ? 1u : 0u;
    }

    // ---- W1 (C5): func_00135348, SphereTriangle 0x135B18, SphereSquare 0x135D50 (asm; claude/rung4-collision-map.md "C5")
    // collision.cpp runs them on GridMem (window 0: every frame byte written in the asm's order, the callees' too),
    // libvu0_check on an image (<vectors>.sph). Every memory access in the asm's order, frame temporaries re-read as the
    // asm does; InnerProduct / OuterProduct inline with their natives' checks (xyz below 2^62; OuterProduct's vf6.w not
    // exponent 255: the w it stores is vf6.w - vf6.w, +0); the FPU ops by Exact; a past-max VU lane or FPU result, a DIV
    // by 0 or a non-ordinary divisor, a bad address: m.ok false (a decline).
    struct SphereRegs // the saved registers as they are when a sphere leaf runs; its epilogue reloads them from its frame
    {
        uint8_t s[8][16] = {}; // s0..s7 whole
        uint8_t fp[16] = {};
        uint64_t ra = 0;
        uint32_t f[7] = {}; // f20..f26
    };
    inline void setLow64(uint8_t q[16], uint64_t v) { std::memcpy(q, &v, 8); } // daddu: the upper half kept
    inline uint64_t low64(const uint8_t q[16])
    {
        uint64_t v;
        std::memcpy(&v, q, 8);
        return v;
    }
    // lq into a saved register (its 16 bytes as they are in the frame)
    template <class M>
    void lqBytes(M &m, uint32_t at, uint8_t q[16])
    {
        store(q, m.lq(at));
    }
    struct SphereVu
    {
        Vec4 vf0{};
        uint32_t vf6w = 0; // vf6.w as the next OuterProduct finds it
    };
    // s0early: a vertex's region reloads s0 in its branch's delay slot, before out is written (else the epilogue does)
    // func_00135348 up to its epilogue (closestBody below adds the reloads)
    template <class M>
    void closestRun(M &m, Exact &x, SphereVu &vu, const SphereRegs &r, uint32_t F, uint64_t out64, uint64_t p64,
                    uint64_t a64, uint64_t b64, uint64_t c64, uint8_t s0early[16], bool &early)
    {
        const Vec4 vf0 = vu.vf0;
        const uint32_t out = static_cast<uint32_t>(out64), p = static_cast<uint32_t>(p64), a = static_cast<uint32_t>(a64),
                       b = static_cast<uint32_t>(b64), c = static_cast<uint32_t>(c64);
        // the prologue: sq s4, s5, s6, s7, fp, s0, s1, s2, s3 (each before it is moved); sd ra; swc1 f26 .. f20
        m.sqBytes(F + 0x110u, r.s[4]), m.sqBytes(F + 0x100u, r.s[5]), m.sqBytes(F + 0xF0u, r.s[6]);
        m.sqBytes(F + 0xE0u, r.s[7]), m.sqBytes(F + 0xD0u, r.fp);
        m.sqBytes(F + 0x150u, r.s[0]), m.sqBytes(F + 0x140u, r.s[1]), m.sqBytes(F + 0x130u, r.s[2]);
        m.sqBytes(F + 0x120u, r.s[3]), m.sd(F + 0xC0u, r.ra);
        for (int k = 6; k >= 0; --k)
            m.sw(F + 0x160u + 8u * static_cast<uint32_t>(k), r.f[k]);
        // sqc2 vf0, to; lqc2 vf4, u; lqc2 vf5, v; vsub.xyz; sqc2 vf4, to
        auto vsub = [&](uint32_t to, uint32_t u, uint32_t v) {
            m.sq(to, vf0);
            const Vec4 vu4 = m.lq(u), vu5 = m.lq(v);
            m.sq(to, x.xyz(subXyz(vu4, vu5)));
        };
        auto mov = [&](uint32_t to, uint32_t from) { m.sq(to, m.lq(from)); };
        auto innerCall = [&](uint32_t u, uint32_t v) {
            m.call();
            const Vec4 va = m.lq(u), vb = m.lq(v);
            if (!libvu0::innerInputs(va, vb))
                m.ok = false;
            return inner(va, vb);
        };
        auto outerCall = [&](uint32_t to, uint32_t u, uint32_t v) {
            m.call();
            const Vec4 va = m.lq(u), vb = m.lq(v);
            if (!libvu0::finiteXyz(va) || !libvu0::finiteXyz(vb) || libvu0::exponent255(vu.vf6w))
                m.ok = false;
            m.sq(to, blend<8>(libvu0::outerProduct(va, vb).r, splat(0.0f)));
            vu.vf6w = 0u;
        };
        // +0x(to) = +0x(from) * t (lqc2, lqc2 back, mfc1 / qmtc2.ni, vmulx.xyz, sqc2)
        auto scale = [&](uint32_t to, uint32_t from, float t) {
            mov(to, from);
            const Vec4 v = m.lq(to);
            m.sq(to, x.xyz(blend<7>(v, mul(v, splat(t)))));
        };
        // +0x(to) = lq(u) + lq(v) (vadd.xyz)
        auto vadd = [&](uint32_t to, uint32_t u, uint32_t v) {
            const Vec4 vu4 = m.lq(u), vu5 = m.lq(v);
            m.sq(to, x.xyz(blend<7>(vu4, add(vu4, vu5))));
        };
        // out = a vertex (lwc1 / swc1 x, y, z) unless out is it; lq s0 first (the beq's delay slot)
        auto vertexOut = [&](uint64_t v64) {
            lqBytes(m, F + 0x150u, s0early), early = true;
            if (out64 == v64)
                return;
            const uint32_t v = static_cast<uint32_t>(v64);
            m.sw(out, m.lw(v)), m.sw(out + 4u, m.lw(v + 4u)), m.sw(out + 8u, m.lw(v + 8u));
        };
        const float zero = bitsFloat(0u);
        // ab (+0x00), ac (+0x10), bc (+0x20) through +0x10 / +0x20 / +0x30; the words +0xB0 / +0xB4
        vsub(F + 0x10u, b, a), mov(F + 0x00u, F + 0x10u);
        vsub(F + 0x20u, c, a), m.sw(F + 0xB0u, F + 0x20u), mov(F + 0x10u, F + 0x20u);
        vsub(F + 0x30u, c, b), m.sw(F + 0xB4u, F + 0x30u), mov(F + 0x20u, F + 0x30u);
        m.sq(F + 0x30u, vf0);
        // f20 = ap.ab, f23 = bp.ba, f24 = ap.ac, f25 = cp.ca
        vsub(F + 0x50u, p, a), mov(F + 0x40u, F + 0x50u);
        float f20 = innerCall(F + 0x40u, F + 0x00u);
        vsub(F + 0x50u, p, b), mov(F + 0x40u, F + 0x50u), vsub(F + 0x60u, a, b), mov(F + 0x50u, F + 0x60u);
        const float f23 = innerCall(F + 0x40u, F + 0x50u);
        vsub(F + 0x50u, p, a), mov(F + 0x40u, F + 0x50u);
        const float f24 = innerCall(F + 0x40u, F + 0x10u);
        vsub(F + 0x50u, p, c), mov(F + 0x40u, F + 0x50u), vsub(F + 0x60u, a, c), mov(F + 0x50u, F + 0x60u);
        const float f25 = innerCall(F + 0x40u, F + 0x50u);
        if (lessEqual(f20, zero) && lessEqual(f24, zero)) // a's region
            return vertexOut(a64);
        // f21 = bp.bc, f22 = cp.cb
        vsub(F + 0x50u, p, b), mov(F + 0x40u, F + 0x50u);
        const float f21 = innerCall(F + 0x40u, F + 0x20u);
        vsub(F + 0x50u, p, c), mov(F + 0x40u, F + 0x50u), vsub(F + 0x60u, b, c), mov(F + 0x50u, F + 0x60u);
        const float f22 = innerCall(F + 0x40u, F + 0x50u);
        if (lessEqual(f23, zero) && lessEqual(f21, zero)) // b's
            return vertexOut(b64);
        if (lessEqual(f25, zero) && lessEqual(f22, zero)) // c's
            return vertexOut(c64);
        // n (+0x40) = ab x ac; f26 = n.(pa x pb)
        m.sq(F + 0x40u, vf0);
        vsub(F + 0x60u, b, a), mov(F + 0x50u, F + 0x60u), vsub(F + 0x70u, c, a), mov(F + 0x60u, F + 0x70u);
        outerCall(F + 0x40u, F + 0x50u, F + 0x60u);
        vsub(F + 0x60u, a, p), mov(F + 0x50u, F + 0x60u), vsub(F + 0x70u, b, p), mov(F + 0x60u, F + 0x70u);
        outerCall(F + 0x30u, F + 0x50u, F + 0x60u);
        const float f26 = innerCall(F + 0x40u, F + 0x30u);
        // P (+0x50) = from + d t: +0x60 = d * t, +0x50 = it, +0x30.xyz = its words, +0x60 = from + +0x30, +0x50 = it
        auto edge = [&](uint32_t d, uint32_t from, float t) {
            scale(F + 0x60u, d, t);
            mov(F + 0x50u, F + 0x60u);
            const uint32_t w0 = m.lw(F + 0x50u), w1 = m.lw(F + 0x54u), w2 = m.lw(F + 0x58u);
            m.sw(F + 0x30u, w0), m.sw(F + 0x34u, w1), m.sw(F + 0x38u, w2);
            mov(F + 0x60u, from);
            vadd(F + 0x60u, F + 0x60u, F + 0x30u);
            mov(F + 0x50u, F + 0x60u);
        };
        if (lessEqual(f26, zero) && lessEqual(zero, f20) && lessEqual(zero, f23)) // ab's: t = f20 / (f20 + f23)
            edge(F + 0x00u, a, x.div(f20, x.add(f20, f23)));
        else
        {
            // f20 = n.(pb x pc)
            vsub(F + 0x60u, b, p), mov(F + 0x50u, F + 0x60u), vsub(F + 0x70u, c, p), mov(F + 0x60u, F + 0x70u);
            outerCall(F + 0x30u, F + 0x50u, F + 0x60u);
            f20 = innerCall(F + 0x40u, F + 0x30u);
            if (lessEqual(f20, zero) && lessEqual(zero, f21) && lessEqual(zero, f22)) // bc's: t = f21 / (f21 + f22)
                edge(F + 0x20u, b, x.div(f21, x.add(f21, f22)));
            else
            {
                // f3 = n.(pc x pa)
                vsub(F + 0x60u, c, p), mov(F + 0x50u, F + 0x60u), vsub(F + 0x70u, a, p), mov(F + 0x60u, F + 0x70u);
                outerCall(F + 0x30u, F + 0x50u, F + 0x60u);
                const float f3 = innerCall(F + 0x40u, F + 0x30u);
                if (lessEqual(f3, zero) && lessEqual(zero, f24) && lessEqual(zero, f25)) // ca's: t = f24 / (f24 + f25)
                    edge(F + 0x10u, a, x.div(f24, x.add(f24, f25)));
                else
                {
                    // the face: s = (f20 + f3) + f26; P = (a (f20 / s) + b (f3 / s)) + c ((1 - f20 / s) - f3 / s)
                    const float s = x.add(x.add(f20, f3), f26);
                    const float u = x.div(f20, s), v = x.div(f3, s);
                    const float w = x.sub(x.sub(motion::registerConstant(motion::one()), u), v);
                    scale(F + 0x80u, a, u), mov(F + 0x70u, F + 0x80u);
                    scale(F + 0x90u, b, v), mov(F + 0x80u, F + 0x90u);
                    mov(F + 0x90u, F + 0x70u), vadd(F + 0x90u, F + 0x90u, F + 0x80u), mov(F + 0x60u, F + 0x90u);
                    scale(F + 0xA0u, c, w), mov(F + 0x90u, F + 0xA0u);
                    mov(F + 0xA0u, F + 0x60u), vadd(F + 0xA0u, F + 0xA0u, F + 0x90u), mov(F + 0x50u, F + 0xA0u);
                }
            }
        }
        // out = +0x50 (lwc1 x in the delay slot; swc1 x, z, y) unless out is +0x50
        const uint32_t px = m.lw(F + 0x50u);
        if (out64 == signExtend(F + 0x50u))
            return;
        const uint32_t py = m.lw(F + 0x54u), pz = m.lw(F + 0x58u);
        m.sw(out, px), m.sw(out + 8u, pz), m.sw(out + 4u, py);
    }

    // func_00135348 (out a0, p a1, a a2, b a3, c t0; 64-bit register values, for the beq tests): the closest point of the
    // triangle abc to p, written to out (x, y, z) unless out is the point's own frame slot. F = its sp. 4-13 calls. r: the
    // registers it saves, then as its epilogue reloads them (an out in its frame changes them, as in the original).
    template <class M>
    void closestBody(M &m, Exact &x, SphereVu &vu, SphereRegs &r, uint32_t F, uint64_t out64, uint64_t p64, uint64_t a64,
                     uint64_t b64, uint64_t c64)
    {
        uint8_t s0early[16];
        bool early = false;
        closestRun(m, x, vu, r, F, out64, p64, a64, b64, c64, s0early, early);
        // the epilogue: lq s0 (unless a vertex's branch did) .. s3, s4 .. s7, fp; ld ra; lwc1 f26 .. f20
        if (early)
            std::memcpy(r.s[0], s0early, 16);
        else
            lqBytes(m, F + 0x150u, r.s[0]);
        lqBytes(m, F + 0x140u, r.s[1]), lqBytes(m, F + 0x130u, r.s[2]);
        lqBytes(m, F + 0x120u, r.s[3]), lqBytes(m, F + 0x110u, r.s[4]), lqBytes(m, F + 0x100u, r.s[5]);
        lqBytes(m, F + 0xF0u, r.s[6]), lqBytes(m, F + 0xE0u, r.s[7]), lqBytes(m, F + 0xD0u, r.fp);
        r.ra = static_cast<uint64_t>(m.lw(F + 0xC0u)) | static_cast<uint64_t>(m.lw(F + 0xC4u)) << 32;
        for (int k = 6; k >= 0; --k)
            r.f[k] = m.lw(F + 0x160u + 8u * static_cast<uint32_t>(k));
    }
    constexpr uint32_t kClosestFrame = 0x1A0u, kSphereTriangleFrame = 0x90u, kSphereSquareFrame = 0xA0u;
    // SphereTriangle up to its epilogue (sphereTriangleBody below adds the reloads)
    template <class M>
    uint32_t sphereTriangleRun(M &m, Exact &x, SphereVu &vu, SphereRegs &r, uint32_t F, const uint64_t a[4], uint64_t t0,
                               float radius)
    {
        const Vec4 vf0 = vu.vf0;
        const uint64_t c64 = a[0], v0p = a[1], v1p = a[2], v2p = a[3], out64 = t0;
        const uint32_t C = static_cast<uint32_t>(c64), V0 = static_cast<uint32_t>(v0p), V1 = static_cast<uint32_t>(v1p),
                       V2 = static_cast<uint32_t>(v2p);
        auto lwf = [&](uint32_t at) { return bitsFloat(m.lw(at)); };
        // sq s0 +0x70, sq s1 +0x60, sd ra +0x50, swc1 f20 +0x80, sqc2 vf0 +0x00 (the moves between: t1 = a2, t2 = a3,
        // s0 = a0, s1 = t0)
        m.sqBytes(F + 0x70u, r.s[0]), m.sqBytes(F + 0x60u, r.s[1]), m.sd(F + 0x50u, r.ra), m.sw(F + 0x80u, r.f[0]);
        m.sq(F + 0x00u, vf0);
        // G (+0x10) = ((v0 + v1) + v2) * 0x3EAAAAAB through +0x40 / +0x30 / +0x20 (vadd.xyz twice, vmulx.xyz; w v0's)
        m.sq(F + 0x40u, m.lq(V0));
        {
            const Vec4 u = m.lq(F + 0x40u), v = m.lq(V1);
            m.sq(F + 0x40u, x.xyz(blend<7>(u, add(u, v))));
        }
        m.sq(F + 0x30u, m.lq(F + 0x40u));
        m.sq(F + 0x40u, m.lq(F + 0x30u));
        {
            const Vec4 u = m.lq(F + 0x40u), v = m.lq(V2);
            m.sq(F + 0x40u, x.xyz(blend<7>(u, add(u, v))));
        }
        m.sq(F + 0x20u, m.lq(F + 0x40u));
        m.sq(F + 0x40u, m.lq(F + 0x20u));
        {
            const Vec4 u = m.lq(F + 0x40u);
            m.sq(F + 0x40u, x.xyz(blend<7>(u, mul(u, splat(bitsFloat(0x3EAAAAABu))))));
        }
        m.sq(F + 0x10u, m.lq(F + 0x40u));
        // m = the largest |G - v_k|^2 (((dx dx + dy dy) + dz dz); c.lt.s twice); the loads in the asm's order
        const float gx = lwf(F + 0x10u), gy = lwf(F + 0x14u);
        float v0x = lwf(V0), v0y = lwf(V0 + 4u), v1x = lwf(V1);
        const float d0x = x.sub(gx, v0x);
        float v1y = lwf(V1 + 4u);
        const float d0y = x.sub(gy, v0y), d1x = x.sub(gx, v1x);
        const float gz = lwf(F + 0x18u);
        const float d1y = x.sub(gy, v1y);
        const float v0z = lwf(V0 + 8u), v1z = lwf(V1 + 8u);
        const float s0x = x.mul(d0x, d0x);
        const float v2x = lwf(V2);
        const float s0y = x.mul(d0y, d0y), s1y = x.mul(d1y, d1y);
        const float v2y = lwf(V2 + 4u);
        const float d0z = x.sub(gz, v0z);
        const float v2z = lwf(V2 + 8u);
        const float s1x = x.mul(d1x, d1x), d1z = x.sub(gz, v1z), d2x = x.sub(gx, v2x), d2y = x.sub(gy, v2y);
        const float q1 = x.add(s1x, s1y), q0 = x.add(s0x, s0y);
        const float s0z = x.mul(d0z, d0z), s1z = x.mul(d1z, d1z), s2x = x.mul(d2x, d2x), s2y = x.mul(d2y, d2y);
        const float d2z = x.sub(gz, v2z);
        const float m0 = x.add(q0, s0z), m1 = x.add(q1, s1z), q2 = x.add(s2x, s2y), s2z = x.mul(d2z, d2z);
        const float m2 = x.add(q2, s2z);
        float big = lessThan(m1, m0) ? m0 : m1;
        big = lessThan(big, m2) ? m2 : big;
        // |C - G|^2 > m + r^2 (c.lt.s) -> 0
        const float cx = lwf(C);
        const float r2 = x.mul(radius, radius);
        const float cy = lwf(C + 4u);
        const float ex = x.sub(cx, gx);
        const float cz = lwf(C + 8u);
        const float ey = x.sub(cy, gy), ez = x.sub(cz, gz);
        const float exx = x.mul(ex, ex), eyy = x.mul(ey, ey), ezz = x.mul(ez, ez);
        const float lim = x.add(big, r2);
        const float dist = x.add(x.add(exx, eyy), ezz);
        if (lessThan(lim, dist))
            return 0u;
        // 0x135348(+0x00, C, v0, v1, v2): its frame below; s0 = C, s1 = out (the upper halves kept), f20 = r^2, ra 0x135CD0;
        // back: s0, s1, f20 as its epilogue reloads them (an out in its frame changes them), its return to ra
        m.call();
        setLow64(r.s[0], c64), setLow64(r.s[1], out64);
        r.ra = 0x135CD0u, r.f[0] = floatBits(r2);
        closestBody(m, x, vu, r, F - kClosestFrame, signExtend(F), c64, v0p, v1p, v2p);
        if (r.ra != 0x135CD0u) // a return elsewhere (its saved ra overwritten): not followed
            m.ok = false;
        const uint32_t Cb = static_cast<uint32_t>(low64(r.s[0]));
        const uint64_t outb = low64(r.s[1]);
        const float r2b = bitsFloat(r.f[0]);
        // |C - P|^2 <= r^2 (c.le.s) -> out (not 0, not +0x00) = P (swc1 z, x, y), 1
        const float px = lwf(F + 0x00u), py = lwf(F + 0x04u);
        const float qx = lwf(Cb), qy = lwf(Cb + 4u);
        const float hx = x.sub(qx, px);
        const float pz = lwf(F + 0x08u);
        const float hy = x.sub(qy, py);
        const float qz = lwf(Cb + 8u);
        const float hxx = x.mul(hx, hx), hz = x.sub(qz, pz), hyy = x.mul(hy, hy), hzz = x.mul(hz, hz);
        const float d = x.add(x.add(hxx, hyy), hzz);
        if (!lessEqual(d, r2b))
            return 0u;
        if (outb == 0u || outb == signExtend(F))
            return 1u;
        const uint32_t ob = static_cast<uint32_t>(outb);
        m.sw(ob + 8u, floatBits(pz)), m.sw(ob, floatBits(px)), m.sw(ob + 4u, floatBits(py));
        return 1u;
    }
    // SphereTriangle 0x135B18 (centre a0, v0 a1, v1 a2, v2 a3, out t0, radius f12): v0 0 / 1. r: the registers at its
    // entry, then as it returns (its own reloads; 0x135348's for the rest); a / t: a0-a3 and t0 (64-bit). F = its sp.
    template <class M>
    uint32_t sphereTriangleBody(M &m, Exact &x, SphereVu &vu, SphereRegs &r, uint32_t F, const uint64_t a[4], uint64_t t0,
                                float radius)
    {
        const uint32_t ret = sphereTriangleRun(m, x, vu, r, F, a, t0, radius);
        // lq s0 +0x70, lq s1 +0x60, ld ra +0x50, lwc1 f20 +0x80 (s0 in a delay slot on one path: the same load)
        lqBytes(m, F + 0x70u, r.s[0]), lqBytes(m, F + 0x60u, r.s[1]);
        r.ra = static_cast<uint64_t>(m.lw(F + 0x50u)) | static_cast<uint64_t>(m.lw(F + 0x54u)) << 32;
        r.f[0] = m.lw(F + 0x80u);
        return ret;
    }
    // SphereSquare up to its epilogue (sphereSquareBody below adds the reloads)
    template <class M>
    uint32_t sphereSquareRun(M &m, Exact &x, SphereVu &vu, SphereRegs &r, uint32_t F, const uint64_t a[4], uint64_t t0,
                             uint64_t t1, float radius)
    {
        const Vec4 vf0 = vu.vf0;
        const uint64_t c64 = a[0], pa = a[1], pb = a[2], pc = a[3], pd = t0, out64 = t1;
        auto lwf = [&](uint32_t at) { return bitsFloat(m.lw(at)); };
        // sq s0 +0x80, s1 +0x70, s2 +0x60, s3 +0x50, s4 +0x40; swc1 f20 +0x90; sd ra +0x30; sqc2 vf0 +0x00 / +0x10 / +0x20
        m.sqBytes(F + 0x80u, r.s[0]), m.sqBytes(F + 0x70u, r.s[1]), m.sqBytes(F + 0x60u, r.s[2]);
        m.sqBytes(F + 0x50u, r.s[3]), m.sqBytes(F + 0x40u, r.s[4]), m.sw(F + 0x90u, r.f[0]), m.sd(F + 0x30u, r.ra);
        m.sq(F + 0x00u, vf0), m.sq(F + 0x10u, vf0), m.sq(F + 0x20u, vf0);
        // 0x135348(+0x00, C, a, b, d), 0x135348(+0x10, C, b, c, d): s0 = C, s1 = b, s2 = d, s3 = c, s4 = out, f20 = radius;
        // the second call's arguments and what follows from the registers as the first's epilogue reloads them
        setLow64(r.s[0], c64), setLow64(r.s[1], pb), setLow64(r.s[2], pd), setLow64(r.s[3], pc), setLow64(r.s[4], out64);
        r.f[0] = floatBits(radius);
        m.call();
        r.ra = 0x135DACu;
        closestBody(m, x, vu, r, F - kClosestFrame, signExtend(F), c64, pa, pb, pd);
        if (r.ra != 0x135DACu)
            m.ok = false;
        m.call();
        r.ra = 0x135DC4u;
        closestBody(m, x, vu, r, F - kClosestFrame, signExtend(F + 0x10u), low64(r.s[0]), low64(r.s[1]), low64(r.s[3]),
                    low64(r.s[2]));
        if (r.ra != 0x135DC4u)
            m.ok = false;
        const uint32_t C = static_cast<uint32_t>(low64(r.s[0]));
        const uint64_t out64b = low64(r.s[4]);
        const uint32_t out = static_cast<uint32_t>(out64b);
        radius = bitsFloat(r.f[0]);
        // d1 = |C - P0|^2, d2 = |C - P1|^2 (the loads and ops in the asm's order)
        const float cx = lwf(C), cy = lwf(C + 4u);
        const float p1x = lwf(F + 0x10u), p1y = lwf(F + 0x14u), p0x = lwf(F + 0x00u);
        const float e1x = x.sub(cx, p1x);
        const float p0y = lwf(F + 0x04u);
        const float e1y = x.sub(cy, p1y);
        const float cz = lwf(C + 8u);
        const float e0x = x.sub(cx, p0x);
        const float p1z = lwf(F + 0x18u);
        const float e0y = x.sub(cy, p0y);
        const float p0z = lwf(F + 0x08u);
        const float s1x = x.mul(e1x, e1x), e1z = x.sub(cz, p1z), s0x = x.mul(e0x, e0x), s0y = x.mul(e0y, e0y);
        const float s1y = x.mul(e1y, e1y), e0z = x.sub(cz, p0z);
        const float q0 = x.add(s0x, s0y), q1 = x.add(s1x, s1y), s0z = x.mul(e0z, e0z), s1z = x.mul(e1z, e1z);
        float d = x.add(q0, s0z);
        const float d2 = x.add(q1, s1z);
        // d1 <= d2 (c.le.s) -> +0x20 = P0's words, else P1's (and d = d2)
        if (lessEqual(d, d2))
            m.sw(F + 0x20u, floatBits(p0x)), m.sw(F + 0x24u, floatBits(p0y)), m.sw(F + 0x28u, floatBits(p0z));
        else
        {
            m.sw(F + 0x20u, floatBits(p1x)), d = d2;
            m.sw(F + 0x24u, floatBits(p1y)), m.sw(F + 0x28u, floatBits(p1z));
        }
        // <= r^2 (c.le.s) -> out (not 0, not +0x20) = +0x20's words (swc1 x, z, y), 1
        const float r2 = x.mul(radius, radius);
        if (!lessEqual(d, r2))
            return 0u;
        if (out64b == 0u)
            return 1u;
        const uint32_t wx = m.lw(F + 0x20u); // the delay slot's lwc1
        if (out64b == signExtend(F + 0x20u))
            return 1u;
        const uint32_t wy = m.lw(F + 0x24u), wz = m.lw(F + 0x28u);
        m.sw(out, wx), m.sw(out + 8u, wz), m.sw(out + 4u, wy);
        return 1u;
    }
    // SphereSquare 0x135D50 (centre a0, radius f12, a a1, b a2, c a3, d t0, out t1; src/cod/00135d50.c): v0 0 / 1. r as
    // SphereTriangle's.
    template <class M>
    uint32_t sphereSquareBody(M &m, Exact &x, SphereVu &vu, SphereRegs &r, uint32_t F, const uint64_t a[4], uint64_t t0,
                              uint64_t t1, float radius)
    {
        const uint32_t ret = sphereSquareRun(m, x, vu, r, F, a, t0, t1, radius);
        // lq s0 .. s4, ld ra, lwc1 f20
        lqBytes(m, F + 0x80u, r.s[0]), lqBytes(m, F + 0x70u, r.s[1]), lqBytes(m, F + 0x60u, r.s[2]);
        lqBytes(m, F + 0x50u, r.s[3]), lqBytes(m, F + 0x40u, r.s[4]);
        r.ra = static_cast<uint64_t>(m.lw(F + 0x30u)) | static_cast<uint64_t>(m.lw(F + 0x34u)) << 32;
        r.f[0] = m.lw(F + 0x90u);
        return ret;
    }
}
