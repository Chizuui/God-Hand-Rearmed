// The effects rung's step 2: the trails' writer func_002EC398 (esp09 / 31 / 32 / 36: the streak behind a fist, a kick, a
// thrown thing) and func_002EDF70, the same with the points' curve cut finer. Included by packet.cpp after
// effects_billboard.inc (its helpers). From the disassembly; the fields as the decomp's TrailObj has them.
//
// void func_002EC398(TrailObj *self): `count` points, the newest first, each widened to two vertices: across the trail's
// direction and the line of sight (width from scale.y to scale.x along it, or there and back: mode 2), or to a second list
// of points (mode 4). steps > 1: the points are cut from a curve through the list (the cubic whose matrix is D_003C3560).
// A vertex behind the camera or far off screen kicks nothing, and neither do the two after it. The packet is the trail's
// own (a buffer a half): its ST are written here only for a scrolling texture (mode 1), its colours never (mode 8: a
// colour a vertex, Gouraud); the setup and the class's step put them there.

constexpr uint32_t kTrail = 0x2EC398u;
constexpr uint32_t kTrailCurve = 0x6046C0u; // the curve's coefficients, the last piece's
constexpr uint32_t kTrailWindow = 0x1F0u + 0x1F0u + std::max<uint32_t>(0x40u + 0x50u, kTextureLookupFrame + kBuilderWindow);
namespace fx
{
    constexpr uint32_t kTrailCount = 0x249u, kTrailPoints = 0x2BCu, kTrailEdge = 0x2C0u, kTrailPacket = 0x2C4u,
                       kTrailPacketGouraud = 0x2CCu, kTrailLength = 0x2D4u, kTrailScroll = 0x2D8u, kTrailMode = 0x2E0u,
                       kTrailSteps = 0x2E4u;
}

// func_002EDEA0: point i of the curve through the list (steps a list point)
template <class T>
struct FxCurve
{
    T &t;
    ExactOps &x;
    int32_t steps;
    motion::Mat4 basis;
    Vec4 c[3] = {}; // the last piece's coefficients: lane j = the t^(3 - j) one, per axis
    bool used = false;
    void charge(int32_t points)
    {
        for (int32_t k = 0; k < 12 * points; ++k) // jal 0x2EDEA0, 0x2D4DC8 (3 ApplyMatrix), 0x2D4EF8 (3 x 0x30ABA0, AddVector)
            t.env.call();
    }
    bool point(uint32_t list, int32_t i, Vec4 &out)
    {
        const int32_t piece = i / steps;
        float at = x.div(fpuFromSmallWord(i % steps), fpuFromSmallWord(steps));
        if (piece != 0)
            list += 16u * static_cast<uint32_t>(piece) - 16u, at = x.add(at, 1.0f);
        Vec4 p[4];
        for (uint32_t k = 0; k < 4u; ++k)
            p[k] = txnQuad(t, list + 16u * k);
        if (!t.ok || !x.ok || !fxApply(c[0], basis, bitsOf(laneBits<0>(p[0]), laneBits<0>(p[1]), laneBits<0>(p[2]), laneBits<0>(p[3]))) ||
            !fxApply(c[1], basis, bitsOf(laneBits<1>(p[0]), laneBits<1>(p[1]), laneBits<1>(p[2]), laneBits<1>(p[3]))) ||
            !fxApply(c[2], basis, bitsOf(laneBits<2>(p[0]), laneBits<2>(p[1]), laneBits<2>(p[2]), laneBits<2>(p[3]))))
            return false;
        used = true;
        // ((c3 t + c2) t + c1) t + c0
        const Vec4 rows[4] = {bitsOf(laneBits<0>(c[0]), laneBits<0>(c[1]), laneBits<0>(c[2]), 0u),
                              bitsOf(laneBits<1>(c[0]), laneBits<1>(c[1]), laneBits<1>(c[2]), 0u),
                              bitsOf(laneBits<2>(c[0]), laneBits<2>(c[1]), laneBits<2>(c[2]), 0u),
                              bitsOf(laneBits<3>(c[0]), laneBits<3>(c[1]), laneBits<3>(c[2]), 0u)};
        Vec4 v = rows[3];
        for (int k = 2; k >= 0; --k)
            v = x.template vu<7>(add(x.template vu<7>(mul(v, splat(at))), rows[k]));
        out = bitsOf(laneBits<0>(v), laneBits<1>(v), laneBits<2>(v), kOneBits);
        return x.ok;
    }
    void store() // 0x2D4DC8's: the rows' xyz
    {
        if (!used)
            return;
        alignas(16) uint32_t w[3][4];
        for (uint32_t k = 0; k < 3u; ++k)
            std::memcpy(w[k], &c[k], 16);
        for (uint32_t j = 0; j < 4u; ++j)
        {
            const uint32_t row[3] = {w[0][j], w[1][j], w[2][j]};
            t.write(kTrailCurve + 16u * j, 12u, row);
        }
    }
};

template <class T>
bool trailBody(T &t, uint32_t self, effect_draws::Draw &draw, NativeDrawVertex *vertices)
{
    auto &env = t.env;
    ExactOps x;
    const uint32_t flags = t.u32(self + fx::kFlags), owner = t.u32(self + fx::kOwner);
    if ((flags & fx::kHidden) || (owner != 0u && (t.u32(owner + 0x250u) & 2u) && !(flags & fx::kOwnerFree)))
        return t.ok;
    const int32_t steps = t.s32(self + fx::kTrailSteps), count = t.s8(self + fx::kTrailCount);
    const uint32_t mode = t.u32(self + fx::kTrailMode), points = t.u32(self + fx::kTrailPoints), edge = t.u32(self + fx::kTrailEdge),
                   cam = t.u32(kFxCamera);
    // (steps 0 stops the PS2; a count of 0 divides by it)
    if (!t.ok || steps < 1 || steps > 0x7FFF || count < 1 || ((points | cam | ((mode & 4u) ? edge : 0u)) & 0xFu) != 0u)
        return false;
    const bool curved = steps != 1, gouraud = (mode & 8u) != 0u, world = (flags & fx::kWorldSpace) != 0u;
    if (curved)
        env.call(); // jal 0x2EDF70
    const float fade = fxLifeFade(t, x, self, fxOne());

    const uint32_t half = t.u32(kFrameHalf) & 1u;
    const uint32_t packet = t.u32(self + (gouraud ? fx::kTrailPacketGouraud : fx::kTrailPacket) + (half ? 0u : 4u));
    const uint32_t stride = gouraud ? 0x60u : 0x40u, span = stride * static_cast<uint32_t>(count);
    if (!t.ok || (packet & 0xFu) != 0u)
        return false;

    // the GS state, the trail's one colour
    env.call(); // jal 0x3002B0 (the blend)
    int32_t texture;
    if (!txnLookup(t, sx32(t.u32(self + fx::kTexture)), t.s8(self + fx::kClass) < 3 ? 1u : 2u, texture))
        return false;
    env.call(); // jal 0x151368
    const uint64_t tex0 = t.u64(kTextureManager + 0x3DC88u + (half << 3) + (static_cast<uint32_t>(texture) << 4));
    constexpr uint64_t kZbuf = 0xA0000F8ull;
    if (!fxState(t, self, flags, (flags & fx::kZAlways) != 0u, kZbuf, tex0, draw))
        return false;
    const uint32_t rgba = fxColour(t, x, self, flags, fade);
    draw.prim = gouraud ? 0x5Cu : 0x54u;
    const uint64_t pre = (gouraud ? 0x8172ull : 0x8152ull) << 45, one = static_cast<uint64_t>(kOneBits) << 32;
    const uint32_t qwc = (span + 0xC0u) / 16u - 1u;
    const uint64_t head[20] = {qwc | 0x10000000u, (0x50000000ull | qwc) << 32, pre | 0x8007u, 0xEu, draw.test, 0x47u, draw.alpha, 0x42u,
                               draw.clamp, 8u, draw.tex0, 6u, rgba | one, 1u, draw.zbuf, 0x4Eu, draw.frame, 0x4Cu,
                               pre | 0x8000u | ((span + 0x30u) / 16u - 1u), 0xEu};
    t.write(packet, sizeof(head), head);

    // the matrix: the camera's, or the screen's centre
    motion::Mat4 m;
    if (world)
    {
        fxChargeCopy(env);
        m = fxMat(t, cam);
    }
    else
    {
        const auto centre = [&](uint32_t size) {
            const uint32_t v = t.u32(size);
            return static_cast<float>(static_cast<int32_t>(0x800u - static_cast<uint32_t>(static_cast<int32_t>(v + (v >> 31)) >> 1)));
        };
        m = motion::unit();
        m.r[3] = bitsOf(floatBits(centre(kFxScreenWidth)), floatBits(centre(kFxScreenHeight)), 0u, fxOneBits());
    }
    env.call(); // jal cNode_getLocalScale
    const Vec4 eye = txnQuad(t, cam + 0x210u);
    const float from = txnFloat(t, self + fx::kScale + 4u);
    float grow = x.div(x.sub(txnFloat(t, self + fx::kScale), from), fpuFromSmallWord(count)), width = from;
    if (mode & 2u)
        grow = x.add(grow, grow);

    // its depth: the newest point's (pushed as the billboards are)
    Vec4 p = txnQuad(t, points), v;
    const float push = txnFloat(t, self + fx::kPush);
    if (!t.ok || !x.ok || !libvu0::finiteInputs(p) || !libvu0::finiteXyz(eye))
        return false;
    if ((floatBits(push) & 0x7F800000u) != 0u && !fxPush(t, x, p, eye, push, p))
        return false;
    env.call(); // ApplyMatrix
    if (!fxApply(v, m, p))
        return false;
    const float near1 = motion::fpuLess(lane<3>(v), bitsFloat(kOneBits)) ? bitsFloat(kOneBits) : lane<3>(v);
    const int32_t order = static_cast<int32_t>(static_cast<uint32_t>(fpuToWord(near1)) + 0x32u);

    const int32_t screen = t.s32(kFxScreenWidth), high = t.s32(kFxScreenHeight), top = t.s32(kFxScreenTop);
    const int32_t halfScreen = static_cast<int32_t>(static_cast<uint32_t>(screen) + (static_cast<uint32_t>(screen) >> 31)) >> 1;
    uint32_t skip = 6u; // bit 0 = this vertex can't be drawn; bits 1, 2: the two before it
    const auto vertex = [&](Vec4 at, uint32_t to, NativeDrawVertex &out) {
        env.call(), env.call(), env.call(); // ApplyMatrix, DivVector, FTOI4
        Vec4 r;
        if (!fxApply(r, m, at) || !fxDivide(x, r, lane<3>(r)))
            return false;
        int32_t q[4];
        fxToInts(r, q);
        const int32_t px = q[0] >> 4, py = q[1] >> 4;
        if (q[2] < 0 || px < 0x400 - halfScreen || screen - halfScreen + 0xC00 < px || py < top - 0x400 || top + high + 0x400 < py)
            skip |= 1u;
        const bool none = (skip & 7u) != 0u;
        skip = (skip << 1) & 0xFFu;
        const uint64_t xyz[2] = {static_cast<uint64_t>(static_cast<int64_t>(q[0])) | static_cast<uint64_t>(static_cast<int64_t>(q[1])) << 16 |
                                     static_cast<uint64_t>(static_cast<int64_t>(q[2] >> 4)) << 32,
                                 none ? 0xDu : 5u};
        t.write(to, 16u, xyz);
        out.x = static_cast<uint16_t>(xyz[0]), out.y = static_cast<uint16_t>(xyz[0] >> 16), out.z = static_cast<uint32_t>(xyz[0] >> 32);
        out.fog = 0u, out.adc = none, out.pad = 0u;
        return true;
    };

    FxCurve<T> curve{t, x, steps, curved ? fxMat(t, 0x3C3560u) : motion::unit()};
    Vec4 last = p;
    const int32_t middle = count >> 1;
    const uint32_t first = packet + 0x90u + (gouraud ? 0x30u : 0x20u);
    for (int32_t i = 0; i < count; ++i)
    {
        Vec4 at = txnQuad(t, points + 16u * static_cast<uint32_t>(i)), side = at, next = at;
        if (curved)
        {
            // the original cuts this point, the two its direction is from (the one before and itself; the first: itself
            // and the next), and it again; the curve's coefficients it leaves are this point's
            curve.charge((mode & 4u) ? 1 : 4);
            if ((i == 0 && !(mode & 4u) && !curve.point(points, 1, next)) || !curve.point(points, i, at))
                return false;
        }
        else if (i == 0)
            next = txnQuad(t, points + 16u);
        if (!(mode & 4u))
        {
            // across: (the line of sight, or the screen's z) x the direction along the trail, at the width here
            const Vec4 a = i == 0 ? next : at, b = i == 0 ? at : last;
            if (!t.ok || !libvu0::finiteInputs(a) || !libvu0::finiteInputs(b) || !libvu0::finiteInputs(at))
                return false;
            const Vec4 along = x.template vu<7>(sub(a, b)), sight = world ? x.template vu<7>(sub(at, eye)) : bitsOf(0u, 0u, kOneBits, 0u);
            last = at;
            if (i != 0)
            {
                if (!(mode & 2u) || i < middle)
                    width = x.add(width, grow);
                else
                {
                    width = x.sub(width, grow);
                    if (motion::fpuLess(width, bitsFloat(0u)))
                        width = bitsFloat(0u);
                }
            }
            env.call(), env.call(), env.call(); // OuterProduct, Normalize, ScaleVector
            if (!x.ok || !libvu0::finiteXyz(along) || !libvu0::finiteXyz(sight))
                return false;
            const Vec4 cross = x.template vu<7>(libvu0::outerProduct(sight, along).r);
            const float len = x.root(cross);
            float q = bitsFloat(0x7F7FFFFFu); // VDIV by 0: the largest float; a trail that hasn't moved has no direction
            if ((floatBits(len) & 0x7F800000u) != 0u)
                q = x.div(fxOne(), len);
            else if (((laneBits<0>(cross) | laneBits<1>(cross) | laneBits<2>(cross)) & 0x7FFFFFFFu) != 0u)
                return false;
            const Vec4 n = x.template vu<7>(mul(cross, splat(q)));
            if (!x.ok || !libvu0::finiteInputs(splat(width)))
                return false;
            const Vec4 o = x.template vu<7>(mul(n, splat(width)));
            const float ox = lane<0>(o), oy = lane<1>(o), oz = lane<2>(o), ax = lane<0>(at), ay = lane<1>(at), az = lane<2>(at);
            side = bitsOf(floatBits(x.add(ax, ox)), floatBits(x.add(ay, oy)), floatBits(x.add(az, oz)), laneBits<3>(at));
            at = bitsOf(floatBits(x.sub(ax, ox)), floatBits(x.sub(ay, oy)), floatBits(x.sub(az, oz)), laneBits<3>(at));
        }
        else if (curved)
        {
            curve.charge(1);
            if (!curve.point(edge, i, side))
                return false;
        }
        else
            side = blend<7>(at, txnQuad(t, edge + 16u * static_cast<uint32_t>(i)));
        const uint32_t to = first + stride * static_cast<uint32_t>(i);
        if (!x.ok || !vertex(at, to, vertices[2 * i]) || !vertex(side, to + stride / 2u, vertices[2 * i + 1]))
            return false;
        if (i + 1 < count)
            env.checkpoint(32u);
    }
    curve.store();

    // a scrolling texture: the ST along the trail
    if (mode & 1u)
    {
        env.call(); // jal 0x2D5080 (the texture's size)
        const int32_t w = 1 << ((tex0 >> 26) & 0xFu), h = 1 << ((tex0 >> 30) & 0xFu);
        const int32_t cols = t.u8(self + fx::kCols), rows = t.u8(self + fx::kRows), frame = t.s8(self + fx::kFrame);
        if (cols == 0 || rows == 0 || count == 1)
            return false;
        float du = x.div(fpuFromSmallWord(w / cols), fpuFromSmallWord(w)), dv = x.div(fpuFromSmallWord(h / rows), fpuFromSmallWord(h));
        const float scroll = x.mul(txnFloat(t, self + fx::kTrailScroll), dv), length = txnFloat(t, self + fx::kTrailLength);
        float u = x.mul(fpuFromSmallWord(frame % cols), du), v0 = x.mul(fpuFromSmallWord(frame / cols), dv);
        if (flags & fx::kFlipU)
            u = x.add(u, du), du = motion::negBits(du);
        if (flags & fx::kFlipV)
            v0 = x.add(v0, dv), dv = motion::negBits(dv);
        v0 = x.add(scroll, v0);
        const float u1 = x.add(u, du);
        for (int32_t i = 0; i < count; ++i)
        {
            const float at = x.add(v0, x.mul(x.div(x.mul(dv, fpuFromSmallWord(i)), fpuFromSmallWord(count - 1)), length));
            const uint32_t to = packet + 0xA0u + stride * static_cast<uint32_t>(i);
            const uint64_t v64 = static_cast<uint64_t>(floatBits(at)) << 32;
            const uint64_t st[2][2] = {{floatBits(u) | v64, 2u}, {floatBits(u1) | v64, 2u}};
            t.write(to, 16u, st[0]);
            t.write(to + stride / 2u, 16u, st[1]);
            if (i + 1 < count)
                env.checkpoint(32u);
        }
    }
    const uint64_t tail[4] = {kZbuf, 0x4Eu, draw.frameAfter, 0x4Cu};
    t.write(packet + span + 0xA0u, sizeof(tail), tail);

    // the record: each vertex's ST (and colour) as the packet holds them
    bool whole = true;
    for (uint32_t i = 0; i < 2u * static_cast<uint32_t>(count); ++i)
    {
        uint64_t w[4] = {0u, 0u, rgba | one, 1u};
        t.read(packet + 0xA0u + stride / 2u * i, gouraud ? 32u : 16u, w);
        whole = whole && w[1] == 2u && w[3] == 1u;
        NativeDrawVertex &o = vertices[i];
        o.s = bitsFloat(static_cast<uint32_t>(w[0])), o.t = bitsFloat(static_cast<uint32_t>(w[0] >> 32));
        o.q = bitsFloat(static_cast<uint32_t>(w[2] >> 32)), o.rgba = static_cast<uint32_t>(w[2]);
    }
    fxQueue(t, self, order, packet);
    draw.packet = packet;
    draw.count = whole ? 2u * static_cast<uint32_t>(count) : 0u;
    return t.ok && x.ok;
}

template <class Env>
bool trail(Env &env, R5900Context *ctx)
{
    return fxWriter(env, ctx, kTrailWindow,
                    [](auto &t, uint32_t self, effect_draws::Draw &draw, NativeDrawVertex *v) { return trailBody(t, self, draw, v); });
}
