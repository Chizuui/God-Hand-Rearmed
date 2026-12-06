// The effects rung (rung 6, the tech deck's claude/effects-map.md): the billboard writer func_002FEC38 (every textured
// particle's draw: vtable slot 16 of esp00 and the classes built on it), from the disassembly; names, boundaries and
// fields as the decomp has them (EspAnim / cNode / espEmitter: src/kamite/game/view). Included by packet.cpp inside its
// namespace: the whole call (its projection, the node's matrices, the texture lookup, the queue) inline on a Journal.
//
// void func_002FEC38(EspAnim *self): nothing for a hidden (flags 0x800000) or faded particle (alpha < 0.001); its emitter
// link scales it for this draw (bit 0) and fades it (bit 1); the projection (0x2FE0D8 in the world, 0x2FE8A0 on the
// screen) writes the four corners to D_0061B760 and their Q to D_0061B7A8 and gives the sort depth (-1: off screen); then
// the near / far / lifetime fade, the texture, the frame's UVs, the colour, a 0x180-byte packet from PostInc and its
// queue slot (func_002FF748). Beside the packet it makes the native draw's record (effect_draws.h).

constexpr uint32_t kBillboard = 0x2FEC38u;
constexpr uint32_t kFxCorners = 0x61B760u;  // int[4][4]: the projected corners, 12.4
constexpr uint32_t kFxCornerQ = 0x61B7A8u;  // float[4]
constexpr uint32_t kFxOpenTag = 0x61B7A0u;  // the packet builder's open GIF tag (0: none)
constexpr uint32_t kFxScreenWidth = 0x3C1180u, kFxScreenHeight = 0x3C118Cu, kFxScreenTop = 0x586B80u;
constexpr uint32_t kFxCamera = 0x5CAFF0u;   // the view's matrices: +0 world to GS, +0x100 view to GS, +0x140 world to view
constexpr uint32_t kFxParentDepth = 8u;     // cNode parents followed (a particle has none or one); deeper declines
// Its frame + the deepest callee's: 0x2FE0D8 -> cNode_getWorldPos -> updateWorld (+ 0x60 a parent) -> the local matrix,
// or the texture lookup's
constexpr uint32_t kBillboardWindow =
    0x100u + std::max<uint32_t>(0x1F0u + 0x40u + 0x40u + 0x60u * kFxParentDepth + 0x20u + 0x20u + 0x120u,
                                kTextureLookupFrame + kBuilderWindow);

// EspAnim's fields used here (decomp include/EspAnim.h; the view: game/view/EspAnim.h)
namespace fx
{
    constexpr uint32_t kParent = 0x4u, kChild = 0x8u, kRotOrder = 0x15u, kLocalValid = 0x16u, kScale = 0x20u, kRot = 0x30u,
                       kTrans = 0x40u, kLocal = 0x50u, kWorldValid = 0x90u, kWorld = 0xB0u; // cNode
    constexpr uint32_t kClass = 0x101u, kData = 0x110u, kOwner = 0x114u, kTexture = 0x118u, kFlags = 0x11Cu, kLink = 0x120u,
                       kColour = 0x188u, kAlpha = 0x194u, kAspect = 0x210u, kPivot = 0x214u, kFrame = 0x244u,
                       kCols = 0x245u, kRows = 0x246u, kBlend = 0x247u, kNear = 0x24Au, kFadeRange = 0x24Bu,
                       kLife = 0x24Cu, kAge = 0x24Du, kPush = 0x254u, kFar = 0x276u;
    // flags
    constexpr uint32_t kHidden = 0x800000u, kWorldSpace = 0x1000000u, kFlipU = 0x10000000u, kFlipV = 0x8000000u,
                       kFacing = 0x40000000u, kFacingYaw = 0x20000000u, kScreenSize = 0x200u, kOwnerFree = 0x80u,
                       kZAlways = 0x1000u, kZWrite = 0x80000u;
}

// 1.0 as the game has it in a register or memory: never folded (x * 1.0 flushes a denormal)
inline uint32_t fxOneBits()
{
    volatile uint32_t v = kOneBits;
    return v;
}
inline float fxOne() { return bitsFloat(fxOneBits()); }

template <class T>
motion::Mat4 fxMat(T &t, uint32_t address)
{
    motion::Mat4 m;
    for (uint32_t k = 0; k < 4u; ++k)
        m.r[k] = txnQuad(t, address + 0x10u * k);
    return m;
}
template <class T>
void fxStoreMat(T &t, uint32_t address, const motion::Mat4 &m)
{
    for (uint32_t k = 0; k < 4u; ++k)
        txnStoreQuad(t, address + 0x10u * k, m.r[k]);
}
template <class Env>
void fxChargeCopy(Env &env) { env.call(), env.call(); } // jal MtxCopy, its jal sceVu0CopyMatrix
template <class Env>
void fxChargeMultiply(Env &env) // jal MtxMultiply, its jal sceVu0MulMatrix, the loop's back-edges
{
    env.call(), env.call();
    for (int k = 0; k < 3; ++k)
        env.checkpoint(32u);
}
// MtxMultiply(out, a, b); false = outside the host-exact range
inline bool fxMultiply(motion::Mat4 &out, const motion::Mat4 &a, const motion::Mat4 &b)
{
    if (!motion::productInputs(a, b))
        return false;
    out = motion::product(a, b);
    return true;
}
// sceVu0ApplyMatrix: m's rows weighted by v's lanes
inline bool fxApply(Vec4 &out, const motion::Mat4 &m, Vec4 v)
{
    if (!libvu0::finiteInputs(m.r[0]) || !libvu0::finiteInputs(m.r[1]) || !libvu0::finiteInputs(m.r[2]) ||
        !libvu0::finiteInputs(m.r[3]) || !libvu0::finiteInputs(v))
        return false;
    out = libvu0::mulRow(m.r[0], m.r[1], m.r[2], m.r[3], v).r;
    return true;
}
// MtxInitRotVec(m, angles, order) (motion.cpp's rotInputs: the switch table and the sine coefficients as they are in RAM)
template <class T>
bool fxRotation(T &t, motion::Mat4 &m, uint32_t order, const float angles[3])
{
    constexpr uint32_t kCases[6] = {0x147788u, 0x1477B0u, 0x1477D8u, 0x147810u, 0x147848u, 0x147880u};
    if (order > 5u || t.u32(0x41EA00u + 4u * order) != kCases[order])
        return false;
    const Vec4 c = txnQuad(t, 0x3C3C90u);
    if (!t.ok || !libvu0::finiteInputs(c))
        return false;
    if (order == 5u)
        t.env.call(); // jal sceVu0RotMatrix
    for (int i = 0; i < 3; ++i)
    {
        t.env.call(), t.env.call(); // jal sceVu0RotMatrixX / Y / Z, its jal _sceVu0ecossin
        for (int k = 0; k < 3; ++k)
            t.env.checkpoint(32u);
    }
    m = motion::unit();
    return motion::rotationByOrder(m, order, angles, motion::vf0Constant(), c);
}
// MtxMulRotVec(out, a, angles, order)
template <class T>
bool fxMulRot(T &t, motion::Mat4 &out, const motion::Mat4 &a, const float angles[3], uint32_t order)
{
    t.env.call(), t.env.call(); // jal MtxMulRotVec, its jal MtxInitRotVec
    motion::Mat4 r;
    if (!fxRotation(t, r, order, angles))
        return false;
    fxChargeMultiply(t.env);
    return fxMultiply(out, a, r);
}

// cNode_getLocalMtx 0x2B6328 (the node's +0x50, rebuilt from its translation, angles and scale when +0x16 is 0)
template <class T>
bool fxLocal(T &t, uint32_t node, motion::Mat4 &m)
{
    auto &env = t.env;
    env.call(), env.call(); // jal 0x2B6328, its jal 0x2B64C0
    if (t.u8(node + fx::kLocalValid) == 0u)
    {
        env.call(); // jal MtxInitCoord
        const uint32_t order = t.u8(node + fx::kRotOrder);
        float angles[3];
        t.read(node + fx::kRot, 12u, angles);
        env.call(); // jal MtxInitTransVec
        m = motion::translation(t.u32(node + fx::kTrans), t.u32(node + fx::kTrans + 4u), t.u32(node + fx::kTrans + 8u));
        if (!t.ok || !fxMulRot(t, m, m, angles, order))
            return false;
        env.call(), env.call(); // jal MtxMulScaleVec, its jal MtxInitScaleVec
        fxChargeMultiply(env);
        if (!fxMultiply(m, m, motion::scaling(t.u32(node + fx::kScale), t.u32(node + fx::kScale + 4u), t.u32(node + fx::kScale + 8u))))
            return false;
        fxStoreMat(t, node + fx::kLocal, m);
        t.w8(node + fx::kLocalValid, 1u);
    }
    else
        m = fxMat(t, node + fx::kLocal);
    return t.ok;
}

// cNode_updateWorldMtx 0x2B6420 (the caller charges its jal): +0xB0 = the parent's world * the local matrix
template <class T>
bool fxUpdateWorld(T &t, uint32_t node, uint32_t depth)
{
    auto &env = t.env;
    if ((node & 0xFu) != 0u || depth > kFxParentDepth)
        return false;
    env.call(); // jal 0x2B6510 (the valid word)
    if (t.u32(node + fx::kWorldValid) != 0u)
        return t.ok;
    env.call(); // jal 0x2B5E50 (the parent)
    const uint32_t parent = t.u32(node + fx::kParent);
    motion::Mat4 m;
    if (parent != 0u)
    {
        env.call(), env.call(); // jal cNode_getWorldMtx, its jal 0x2B6420
        if (!fxUpdateWorld(t, parent, depth + 1u) || !fxLocal(t, node, m))
            return false;
        fxChargeMultiply(env);
        if (!fxMultiply(m, fxMat(t, parent + fx::kWorld), m))
            return false;
    }
    else
    {
        if (!fxLocal(t, node, m))
            return false;
        fxChargeCopy(env);
    }
    fxStoreMat(t, node + fx::kWorld, m);
    t.w32(node + fx::kWorldValid, t.u32(node + fx::kWorldValid) | 1u);
    return t.ok;
}
// cNode_getWorldPos 0x2B6160: the world matrix's translation, w = 1
template <class T>
bool fxWorldPos(T &t, uint32_t node, uint32_t (&xyz)[3])
{
    t.env.call(), t.env.call(); // jal 0x2B6160, its jal 0x2B6420
    if (!fxUpdateWorld(t, node, 0u))
        return false;
    t.env.call(), t.env.call(); // jal 0x147C60, its jal 0x150710
    t.read(node + fx::kWorld + 0x30u, 12u, xyz);
    return t.ok;
}
// cNode_setLocalScale 0x2B61D8: the local and world matrices go stale (a node with children declines)
template <class T>
bool fxSetScale(T &t, uint32_t node, const uint32_t (&scale)[3])
{
    auto &env = t.env;
    env.call(), env.call(), env.call(), env.call(); // jal 0x2B61D8, 0x2B6400, 0x2B6370, 0x2B6510
    t.w8(node + fx::kLocalValid, 0u);
    const uint32_t valid = t.u32(node + fx::kWorldValid);
    if (valid != 0u)
    {
        env.call(); // jal 0x2B5E58 (the children)
        if (t.u32(node + fx::kChild) != 0u)
            return false;
        t.w32(node + fx::kWorldValid, valid & ~1u);
    }
    t.write(node + fx::kScale, 12u, scale);
    return t.ok;
}

// sceVu0DivVector(v, v, w) and sceVu0FTOI4: the host's only well inside the float range
inline bool fxDivide(ExactOps &x, Vec4 &v, float w)
{
    const uint32_t ew = (floatBits(w) >> 23) & 0xFFu;
    if (ew - 1u >= 254u)
        return false;
    uint16_t status = 0;
    const float q = x.fpu(libvu0::vuDiv(status, 1.0f, w));
    v = mul(v, splat(q));
    return x.ok && magnitudesBelow(v, 0x7B800000u); // 2^120: * 16 stays finite (FTOI4 saturates from 2^27 on)
}
inline void fxToInts(Vec4 v, int32_t (&p)[4]) { store(p, ftoi4(v)); }
// sltu 0xFEC0 < v - 0xA0: x / y outside [0xA0, 0xFF60]
inline bool fxOutside(int32_t v) { return static_cast<uint32_t>(v) - 0xA0u > 0xFEC0u; }

// The screen's edges as the projections compare them (12.4, all four corners past one: off screen)
struct FxEdges
{
    int32_t left, right, top, bottom;
    int n[4] = {};
    template <class T>
    explicit FxEdges(T &t)
    {
        const uint32_t w = t.u32(kFxScreenWidth), y = t.u32(kFxScreenTop), h = t.u32(kFxScreenHeight);
        const uint32_t half = static_cast<uint32_t>(static_cast<int32_t>(w + (w >> 31)) >> 1);
        left = static_cast<int32_t>((0x800u - half) << 4), right = static_cast<int32_t>((w + 0x800u - half) << 4);
        top = static_cast<int32_t>(y << 4), bottom = static_cast<int32_t>((y + h) << 4);
    }
    void count(int32_t x, int32_t y) { n[0] += x < left, n[1] += right < x, n[2] += y < top, n[3] += bottom < y; }
    bool off() const { return n[0] == 4 || n[1] == 4 || n[2] == 4 || n[3] == 4; }
};

// func_002FDDA8 (src/cod/002fdda8.c): the particle's own depth, w * 10 + 50; -1 (off) when its centre leaves the range
template <class T>
bool fxDepth(T &t, ExactOps &x, const motion::Mat4 &m, int32_t &depth, bool &off)
{
    auto &env = t.env;
    env.call(), env.call(), env.call(), env.call(); // jal 0x2FDDA8; ApplyMatrix, DivVector, FTOI4
    Vec4 v;
    if (!fxApply(v, m, bitsOf(0u, 0u, 0u, fxOneBits())))
        return false;
    const float w = lane<3>(v);
    depth = static_cast<int32_t>(static_cast<uint32_t>(fpuToWord(x.mul(w, bitsFloat(0x41200000u)))) + 0x32u);
    int32_t p[4];
    if (!fxDivide(x, v, w))
        return false;
    fxToInts(v, p);
    off = p[2] < 0 || fxOutside(p[0]) || fxOutside(p[1]);
    return true;
}

// A point pushed `dist` along the line from the eye to it (xyz; w = the point's): at + normalised (at - eye) * dist
template <class T>
bool fxPush(T &t, ExactOps &x, Vec4 at, Vec4 eye, float dist, Vec4 &np)
{
    const Vec4 d = blend<7>(at, sub(at, eye));
    t.env.call(), t.env.call(); // jal 0x101E28, its jal capVu0Length
    const float len = x.root(d);
    Vec4 dir = bitsOf(0u, 0u, 0u, kOneBits);
    if (!x.ok)
        return false;
    if (motion::fpuLess(bitsFloat(0u), len))
    {
        const float k = x.div(1.0f, len);
        dir = bitsOf(floatBits(x.mul(lane<0>(d), k)), floatBits(x.mul(lane<1>(d), k)), floatBits(x.mul(lane<2>(d), k)), kOneBits);
    }
    if (!libvu0::finiteInputs(splat(dist)))
        return false;
    const Vec4 step = x.template vu<7>(mul(dir, splat(dist)));
    np = x.template vu<7>(blend<7>(at, add(at, step)));
    return x.ok;
}

// func_002FDE60: the particle pushed `dist` along the line from the eye to it: the pushed point's depth, and how far its Z
// is from the particle's own (zoff, added to the corners' Z)
template <class T>
bool fxPushedDepth(T &t, ExactOps &x, const motion::Mat4 &m, const uint32_t (&pos)[3], float dist, int32_t &depth, float &zoff,
                   bool &off)
{
    auto &env = t.env;
    env.call(), env.call(), env.call(), env.call(); // jal 0x2FDE60; ApplyMatrix, DivVector, FTOI4
    Vec4 v;
    int32_t p[4];
    if (!fxApply(v, m, bitsOf(0u, 0u, 0u, fxOneBits())) || !fxDivide(x, v, lane<3>(v)))
        return false;
    fxToInts(v, p);
    off = p[2] < 0 || fxOutside(p[0]) || fxOutside(p[1]);
    if (off)
        return true;
    const float z0 = static_cast<float>(p[2]); // cvt.s.w (chopped, as the game thread rounds)
    const uint32_t cam = t.u32(kFxCamera);
    const Vec4 at = bitsOf(pos[0], pos[1], pos[2], kOneBits), eye = txnQuad(t, cam + 0x210u);
    if (!t.ok || !libvu0::finiteInputs(at) || !libvu0::finiteXyz(eye))
        return false;
    Vec4 np;
    if (!fxPush(t, x, at, eye, dist, np))
        return false;
    const motion::Mat4 toGs = fxMat(t, cam + 0x100u), toView = fxMat(t, cam + 0x140u);
    motion::Mat4 m2;
    fxChargeMultiply(env);
    if (!t.ok || !x.ok || !fxMultiply(m2, toGs, toView))
        return false;
    env.call(), env.call(), env.call(); // ApplyMatrix, DivVector, FTOI4
    const Vec4 n1 = bitsOf(laneBits<0>(np), laneBits<1>(np), laneBits<2>(np), fxOneBits());
    if (!fxApply(v, m2, n1))
        return false;
    const float w = lane<3>(v);
    if (!fxDivide(x, v, w))
        return false;
    fxToInts(v, p);
    if (p[2] < 0)
    {
        depth = 0x32;
        p[2] = t.s32(0x3C3BBCu);
    }
    else
        depth = static_cast<int32_t>(static_cast<uint32_t>(fpuToWord(x.mul(w, bitsFloat(0x41200000u)))) + 0x32u);
    zoff = x.sub(static_cast<float>(p[2]), z0);
    return t.ok && x.ok;
}

// func_002FE0D8: a particle in the world. corners and Q to D_0061B760 / D_0061B7A8; order = its depth, -1 off screen
template <class T>
bool fxProjectWorld(T &t, ExactOps &x, uint32_t self, int32_t &order)
{
    auto &env = t.env;
    const uint32_t cam = t.u32(kFxCamera), flags = t.u32(self + fx::kFlags);
    if ((cam & 0xFu) != 0u || (self & 0xFu) != 0u)
        return false;
    env.call(); // jal 0x2FE0D8
    fxChargeCopy(env);
    motion::Mat4 m;
    uint32_t pos[3];
    if (flags & fx::kFacing)
    {
        // facing the camera: the view's matrix with the particle's own turn (and, unless 0xE0000000 are all set, the
        // camera's roll and pitch) at the particle's place in view space
        fxChargeCopy(env);
        const motion::Mat4 toView = fxMat(t, cam + 0x140u);
        if (!fxWorldPos(t, self, pos))
            return false;
        env.call(); // ApplyMatrix
        Vec4 view;
        motion::Mat4 l;
        if (!fxApply(view, toView, bitsOf(pos[0], pos[1], pos[2], fxOneBits())) || !fxLocal(t, self, l))
            return false;
        fxChargeCopy(env);
        if (!(flags & 0x80000000u) || !(flags & fx::kFacingYaw))
        {
            float angles[3];
            t.read(cam + 0x220u, 12u, angles);
            angles[1] = 0.0f;
            if (!fxMulRot(t, l, l, angles, 4u))
                return false;
        }
        env.call(); // jal 0x147C40 (the translation's xyz)
        l.r[3] = blend<7>(l.r[3], view);
        fxChargeMultiply(env);
        if (!fxMultiply(m, fxMat(t, cam + 0x100u), l))
            return false;
    }
    else
    {
        env.call(), env.call(); // jal cNode_getWorldMtx, its jal 0x2B6420
        if (!fxUpdateWorld(t, self, 0u))
            return false;
        fxChargeCopy(env), fxChargeCopy(env), fxChargeMultiply(env);
        if (!fxMultiply(m, fxMat(t, cam), fxMat(t, self + fx::kWorld)))
            return false;
    }

    const float push = txnFloat(t, self + fx::kPush);
    const bool pushed = (floatBits(push) & 0x7F800000u) != 0u; // c.eq.s against 0
    float zoff = 0.0f;
    bool off = false;
    if (pushed)
    {
        if (!fxWorldPos(t, self, pos) || !fxPushedDepth(t, x, m, pos, push, order, zoff, off))
            return false;
    }
    else if (!fxDepth(t, x, m, order, off))
        return false;
    if (off)
    {
        order = -1;
        return t.ok && x.ok;
    }
    const uint32_t zadd = pushed ? static_cast<uint32_t>(fpuToWord(zoff)) : 0u;

    const float one = fxOne();
    float pu = txnFloat(t, self + fx::kPivot), pv = txnFloat(t, self + fx::kPivot + 4u);
    if (flags & fx::kFlipU)
        pu = x.sub(one, pu);
    if (flags & fx::kFlipV)
        pv = x.sub(one, pv);
    const float ru = x.sub(one, pu), rv = x.sub(one, pv);
    int32_t p[4][4];
    FxEdges edges(t);
    if (flags & fx::kScreenSize)
    {
        // a fixed size on screen: the centre projected, the corners (scale x pivot, turned by the node's angles) around it
        Vec4 centre;
        if (!fxApply(centre, m, bitsOf(0u, 0u, 0u, fxOneBits())))
            return false;
        const float w = lane<3>(centre), q = x.div(1.0f, w);
        if (!fxDivide(x, centre, w))
            return false;
        env.call(), env.call(), env.call(), env.call(); // ApplyMatrix, DivVector, cNode_getLocalScale, getLocalRot
        txnStoreQuad(t, 0x61B710u, bitsOf(0u, 0u, 0u, kOneBits));
        txnStoreQuad(t, 0x61B700u, centre);
        for (uint32_t i = 0; i < 4u; ++i)
            t.w32(kFxCornerQ + 4u * i, floatBits(q));
        const float sx = txnFloat(t, self + fx::kScale), sy = txnFloat(t, self + fx::kScale + 4u);
        const float a = motion::negBits(x.mul(sx, pu)), b = motion::negBits(x.mul(motion::negBits(sx), ru));
        const float c = motion::negBits(x.mul(sy, pv)), d = motion::negBits(x.mul(motion::negBits(sy), rv));
        const float cx[4] = {a, b, a, b}, cy[4] = {c, c, d, d};
        float angles[3];
        t.read(self + fx::kRot, 12u, angles);
        env.call(); // jal MtxInitRotVec
        motion::Mat4 turn;
        if (!t.ok || !x.ok || !fxRotation(t, turn, 0u, angles))
            return false;
        for (uint32_t i = 0; i < 4u; ++i)
        {
            env.call(), env.call(), env.call(); // ApplyMatrix, AddVector, FTOI4
            Vec4 v;
            if (!fxApply(v, turn, bitsOf(floatBits(cx[i]), floatBits(cy[i]), 0u, fxOneBits())))
                return false;
            v = add(v, centre);
            if (!magnitudesBelow(v, 0x7B800000u))
                return false;
            txnStoreQuad(t, 0x61B720u + 0x10u * i, v);
            fxToInts(v, p[i]);
            p[i][2] = static_cast<int32_t>(static_cast<uint32_t>(p[i][2]) + zadd);
            t.write(kFxCorners + 0x10u * i, 16u, p[i]);
        }
        for (uint32_t i = 0; i < 4u; ++i)
        {
            if (p[i][2] < 0 || fxOutside(p[i][0]) || fxOutside(p[i][1]))
            {
                order = -1;
                return t.ok && x.ok;
            }
            edges.count(p[i][0], p[i][1]);
            if (i != 3u)
                env.checkpoint(32u);
        }
    }
    else
    {
        // a quad in the particle's own space (aspect x 1, around the pivot), each corner projected
        const float sx = txnFloat(t, self + fx::kAspect);
        const float a = x.mul(sx, pu), b = x.mul(motion::negBits(sx), ru);
        const float c = x.mul(one, pv), d = x.mul(motion::negBits(one), rv);
        const float cx[4] = {a, b, a, b}, cy[4] = {c, c, d, d};
        for (uint32_t i = 0; i < 4u; ++i)
        {
            env.call(), env.call(), env.call(); // ApplyMatrix, ScaleVector, FTOI4
            Vec4 v;
            if (!x.ok || !fxApply(v, m, bitsOf(floatBits(cx[i]), floatBits(cy[i]), 0u, fxOneBits())))
                return false;
            const float q = x.div(1.0f, lane<3>(v));
            v = mul(v, splat(q));
            if (!x.ok || !magnitudesBelow(v, 0x7B800000u))
                return false;
            t.w32(kFxCornerQ + 4u * i, floatBits(q));
            fxToInts(v, p[i]);
            p[i][2] = static_cast<int32_t>(static_cast<uint32_t>(p[i][2]) + zadd);
            t.write(kFxCorners + 0x10u * i, 16u, p[i]);
            if (p[i][2] < 0 || fxOutside(p[i][0]) || fxOutside(p[i][1]))
            {
                order = -1;
                return t.ok;
            }
            edges.count(p[i][0], p[i][1]);
            if (i != 3u)
                env.checkpoint(32u);
        }
    }
    if (edges.off())
        order = -1;
    return t.ok && x.ok;
}

// func_002FE8A0: a particle on the screen (the local matrix in pixels, from the screen's top left), the last corner first
template <class T>
bool fxProjectScreen(T &t, ExactOps &x, uint32_t self, int32_t &order)
{
    auto &env = t.env;
    if ((self & 0xFu) != 0u)
        return false;
    env.call(); // jal 0x2FE8A0
    const float one = fxOne(), u = txnFloat(t, self + fx::kPivot), v = txnFloat(t, self + fx::kPivot + 4u),
                s = txnFloat(t, self + fx::kAspect);
    const float a = x.mul(motion::negBits(u), s), b = x.mul(x.sub(one, u), s), c = motion::negBits(v), d = x.sub(one, v);
    const float cx[4] = {a, b, a, b}, cy[4] = {c, c, d, d};
    motion::Mat4 l;
    if (!t.ok || !x.ok || !fxLocal(t, self, l))
        return false;
    fxChargeCopy(env);
    FxEdges edges(t);
    const float k16 = bitsFloat(0x41800000u);
    for (uint32_t i = 4u; i-- > 0u;)
    {
        env.call(); // ApplyMatrix
        Vec4 q;
        if (!fxApply(q, l, bitsOf(floatBits(cx[i]), floatBits(cy[i]), 0u, fxOneBits())))
            return false;
        const int32_t px = static_cast<int32_t>(static_cast<uint32_t>(fpuToWord(x.mul(lane<0>(q), k16))) + static_cast<uint32_t>(edges.left));
        const int32_t py = static_cast<int32_t>(static_cast<uint32_t>(fpuToWord(x.mul(lane<1>(q), k16))) + static_cast<uint32_t>(edges.top));
        const uint32_t at = kFxCorners + 0x10u * i;
        t.w32(at, static_cast<uint32_t>(px)), t.w32(at + 4u, static_cast<uint32_t>(py));
        if (fxOutside(px) || fxOutside(py))
        {
            order = -1;
            return t.ok && x.ok;
        }
        t.w32(at + 8u, 0xFFF00u), t.w32(at + 0xCu, 1u);
        edges.count(px, py);
        if (i != 0u)
            env.checkpoint(32u);
    }
    if (edges.off())
    {
        order = -1;
        return t.ok && x.ok;
    }
    for (uint32_t i = 0; i < 4u; ++i)
        t.w32(kFxCornerQ + 4u * i, kOneBits);
    order = 1;
    return t.ok && x.ok;
}

// func_002FF748 (src/cod/002ff748.c): the packet's bucket and order by the particle's space, class and flags
template <class T>
void fxQueue(T &t, uint32_t self, int32_t order, uint32_t packet)
{
    t.env.call(); // jal 0x2FF748
    const uint32_t flags = t.u32(self + fx::kFlags);
    const uint8_t cls = t.u8(self + fx::kClass);
    int32_t bucket = 2;
    if (flags & fx::kWorldSpace)
        order = std::clamp(order, 0, 0x3FC);
    else
    {
        bucket = 4;
        constexpr int32_t kByClass[7][2] = {{4, 0xC}, {4, 0xB}, {4, 0xA}, {4, 9}, {4, 8}, {6, 7}, {6, 3}};
        const uint8_t k = static_cast<uint8_t>(cls + 2u);
        if (k < 7u)
            bucket = kByClass[k][0], order = kByClass[k][1];
    }
    if (flags & 0x2000u)
        bucket = 3, order = (flags & 0x4000u) ? 1 : 2;
    else if (flags & 0x4000u)
        bucket = 3, order = 5;
    if (cls == 3u)
        bucket = 6, order = 7;
    else if (cls == 4u)
        bucket = 6, order = 3;
    txnQueue(t, static_cast<uint64_t>(bucket), static_cast<uint64_t>(static_cast<int64_t>(order)), packet, 0u);
}

// The link to an emitter (+0x120): dropped when its owner is gone (+0x250 negative), used while its magic stands
template <class T>
uint32_t fxLink(T &t, uint32_t self)
{
    const uint32_t link = t.u32(self + fx::kLink);
    if (link == 0u)
        return 0u;
    if (t.s32(t.u32(link + 0xCu) + 0x250u) < 0)
    {
        t.w32(self + fx::kLink, 0u);
        return 0u;
    }
    t.env.call(); // jal 0x307118
    return t.u32(link) == 0xCDCDCDCDu ? link : 0u;
}

// A particle's colour: * 128, clamped to 0..255; the alpha by the fade, or by the owner's model (its fades) unless free of it
template <class T>
uint32_t fxColour(T &t, ExactOps &x, uint32_t self, uint32_t flags, float fade)
{
    float c[4];
    const float top = bitsFloat(0x437F0000u), zero = bitsFloat(0u);
    for (uint32_t i = 0; i < 4u; ++i)
    {
        c[i] = x.mul(txnFloat(t, self + fx::kColour + 4u * i), bitsFloat(0x43000000u));
        if (motion::fpuLess(c[i], zero))
            c[i] = zero;
        if (motion::fpuLess(top, c[i]))
            c[i] = top;
    }
    const uint32_t owner = t.u32(self + fx::kOwner);
    if (owner == 0u || (flags & fx::kOwnerFree))
        c[3] = x.mul(c[3], fade);
    else if (t.u32(owner + 0x250u) & 2u)
        c[3] = zero;
    else
    {
        float f = x.mul(txnFloat(t, owner + 0x24Cu), x.div(fpuFromSmallWord(t.u8(owner + 0x2B6u)), top));
        f = x.mul(f, x.div(fpuFromSmallWord(t.u8(owner + 0x2B7u)), top));
        f = x.mul(f, x.div(fpuFromSmallWord(t.u8(owner + 0x2BCu)), top));
        c[3] = x.mul(c[3], f);
    }
    uint32_t rgba = 0u;
    for (uint32_t i = 0; i < 4u; ++i)
        rgba |= (static_cast<uint32_t>(fpuToWord(c[i])) & 0xFFu) << (8u * i);
    return rgba;
}

// The GS state: FRAME (the stored alpha kept unless the definition says otherwise), Z always / by depth, Z written or not,
// the blend by id (0x3002B0's table; false: an id the game prints an error for); what the packet restores
template <class T>
bool fxState(T &t, uint32_t self, uint32_t flags, bool zAlways, uint64_t zbuf, uint64_t tex0, effect_draws::Draw &draw)
{
    constexpr uint8_t kBlends[11] = {0x44, 0x48, 0xA1, 0x41, 0x49, 0x68, 0x09, 0x46, 0xA4, 0x42, 0x06};
    const uint32_t blend = t.u8(self + fx::kBlend);
    if (blend > 10u)
        return false;
    const int32_t screen = t.s32(kFxScreenWidth);
    const int32_t up = screen > -1 ? screen : static_cast<int32_t>(static_cast<uint32_t>(screen) + 0x3Fu);
    draw.frameAfter = (static_cast<uint64_t>(static_cast<int64_t>(up >> 6)) << 16) | 0x70u;
    draw.frame = draw.frameAfter | ((t.u32(t.u32(self + fx::kData) + 4u) & 0x1000u) ? 0ull : 0xFF00000000000000ull);
    draw.clamp = 0u;
    draw.test = zAlways ? 0x3000Du : 0x5000Du;
    draw.zbuf = zbuf | (static_cast<uint64_t>((flags & fx::kZWrite) ? 0u : 1u) << 32);
    draw.zbufAfter = zbuf;
    draw.alpha = 0x8000000000ull | kBlends[blend];
    draw.tex0 = tex0;
    return true;
}

// The particle's share of its life left, times its emitter's fade
template <class T>
float fxLifeFade(T &t, ExactOps &x, uint32_t self, float fade)
{
    if (const int32_t life = t.u8(self + fx::kLife); life != 0)
        fade = x.mul(fade, x.div(fpuFromSmallWord(life - t.u8(self + fx::kAge)), fpuFromSmallWord(life)));
    if (const uint32_t link = fxLink(t, self); link != 0u && (t.u32(link + 0x10u) & 2u))
        fade = x.mul(fade, txnFloat(t, link + 8u));
    return fade;
}

// The body: false = decline. draw.packet stays 0 when nothing is drawn.
template <class T>
bool billboardBody(T &t, uint32_t self, effect_draws::Draw &draw, NativeDrawVertex *vertices)
{
    auto &env = t.env;
    ExactOps x;
    const uint32_t flags = t.u32(self + fx::kFlags);
    if ((flags & fx::kHidden) || motion::fpuLess(txnFloat(t, self + fx::kAlpha), bitsFloat(0x3A83126Fu)))
        return t.ok;

    // the emitter's scale for this draw
    uint32_t saved[3];
    const uint32_t scaleLink = fxLink(t, self);
    const bool scaled = scaleLink != 0u && (t.u32(scaleLink + 0x10u) & 1u);
    if (scaled)
    {
        env.call(); // jal cNode_getLocalScale
        t.read(self + fx::kScale, 12u, saved);
        const Vec4 s = bitsOf(saved[0], saved[1], saved[2], kOneBits), k = splat(txnFloat(t, scaleLink + 4u));
        if (!t.ok || !libvu0::finiteInputs(s) || !libvu0::finiteInputs(k))
            return false;
        const Vec4 r = mul(s, k);
        if (!fxSetScale(t, self, {laneBits<0>(r), laneBits<1>(r), laneBits<2>(r)}))
            return false;
    }
    int32_t order = -1;
    if (!((flags & fx::kWorldSpace) ? fxProjectWorld(t, x, self, order) : fxProjectScreen(t, x, self, order)))
        return false;
    if (scaled && !fxSetScale(t, self, saved))
        return false;
    if (order < 0)
        return t.ok;

    // near / far fade, the lifetime's
    const int32_t range = t.u8(self + fx::kFadeRange), nearBy = t.u8(self + fx::kNear), farBy = t.u16(self + fx::kFar);
    float fade = fxOne();
    if (nearBy != 0)
    {
        if (order < nearBy * 2)
            return t.ok;
        if (order < (nearBy + range) * 2)
            fade = x.div(fpuFromSmallWord(order - nearBy * 2), fpuFromSmallWord(range * 2));
    }
    if (farBy != 0)
    {
        if (farBy * 2 < order)
            return t.ok;
        if ((farBy - range) * 2 < order)
            fade = x.div(motion::absBits(fpuFromSmallWord(order - farBy * 2)), fpuFromSmallWord(range * 2));
    }
    fade = fxLifeFade(t, x, self, fade);

    // the texture and the animation frame's UVs
    const int8_t cls = t.s8(self + fx::kClass);
    int32_t texture;
    if (!t.ok || !txnLookup(t, sx32(t.u32(self + fx::kTexture)), cls < 3 ? 1u : 2u, texture))
        return false;
    const uint32_t half = t.u32(kFrameHalf) & 1u;
    const uint64_t tex0 = t.u64(kTextureManager + 0x3DC88u + (half << 3) + (static_cast<uint32_t>(texture) << 4));
    env.call(); // jal 0x2D5080 (the texture's size)
    const int32_t width = 1 << ((tex0 >> 26) & 0xFu), height = 1 << ((tex0 >> 30) & 0xFu);
    const int32_t cols = t.u8(self + fx::kCols), rows = t.u8(self + fx::kRows), frame = t.s8(self + fx::kFrame);
    if (cols == 0 || rows == 0) // break 7 / an undefined quotient
        return false;
    float du = x.div(fpuFromSmallWord(width / cols), fpuFromSmallWord(width));
    float dv = x.div(fpuFromSmallWord(height / rows), fpuFromSmallWord(height));
    float u = x.mul(fpuFromSmallWord(frame % cols), du), v = x.mul(fpuFromSmallWord(frame / cols), dv);
    if (flags & fx::kFlipU)
        u = x.add(u, du), du = motion::negBits(du);
    if (flags & fx::kFlipV)
        v = x.add(v, dv), dv = motion::negBits(dv);

    const uint32_t rgba = fxColour(t, x, self, flags, fade);

    env.call(); // jal PostInc
    const uint32_t packet = postIncBody(t, 0x180u);
    if (!t.ok || !x.ok)
        return false;
    if (packet == 0u)
        return true;
    t.w32(kFxOpenTag, 0u);

    env.call(); // jal 0x151368 (the row again)
    constexpr uint64_t kZbuf = 0x3A0000F8ull;
    if (!fxState(t, self, flags, (flags & fx::kZAlways) || cls == 4, kZbuf, tex0, draw))
        return false;

    int32_t p[4][4];
    float q[4];
    t.read(kFxCorners, 64u, p);
    t.read(kFxCornerQ, 16u, q);
    const float u1 = x.add(u, du), v1 = x.add(v, dv);
    const float us[4] = {u, u1, u, u1}, vs[4] = {v, v, v1, v1};
    uint64_t w[48] = {0x10000017u, 0x5000001700000000ull, // the DMA tag (linked below), NOP, DIRECT 0x17
                      (0x8152ull << 45) | 6u, 0xEu, draw.frame, 0x4Cu, draw.clamp, 8u, draw.test, 0x47u, draw.zbuf, 0x4Eu,
                      draw.alpha, 0x42u, draw.tex0, 6u, (0x8000ull << 45) | 0x800Cu, 0xEu};
    for (uint32_t i = 0; i < 4u; ++i)
    {
        const float s = x.mul(us[i], q[i]), r = x.mul(vs[i], q[i]);
        const uint32_t z = static_cast<uint32_t>(p[i][2] >> 4);
        uint64_t *o = w + 18u + 6u * i;
        o[0] = floatBits(s) | static_cast<uint64_t>(floatBits(r)) << 32, o[1] = 2u;
        o[2] = rgba | static_cast<uint64_t>(floatBits(q[i])) << 32, o[3] = 1u;
        o[4] = static_cast<uint32_t>(p[i][0]) | static_cast<uint64_t>(static_cast<uint32_t>(p[i][1])) << 16 | static_cast<uint64_t>(z) << 32, o[5] = 5u;
        vertices[i] = NativeDrawVertex{s, r, q[i], rgba, static_cast<uint16_t>(p[i][0]), static_cast<uint16_t>(p[i][1]), z, 0u, 0u, 0u};
    }
    const uint64_t tail[6] = {(0x8000ull << 45) | 0x8002u, 0xEu, kZbuf, 0x4Eu, draw.frameAfter, 0x4Cu};
    std::memcpy(w + 42, tail, sizeof(tail));
    t.write(packet, 0x180u, w);
    fxQueue(t, self, order, packet);
    draw.packet = packet;
    draw.count = 4u;
    return t.ok && x.ok;
}

// An effect writer, void f(EspAnim *self): its body on a Journal, then its record (effect_draws.h)
template <class Env, class Body>
bool fxWriter(Env &env, R5900Context *ctx, uint32_t window, Body body)
{
    if (!env.atEnd || !e::vf0Constant(ctx))
        return false;
    const uint32_t sp = e::u32(ctx, e::sp);
    uint32_t stackLow;
    if ((sp & 0xFu) != 0u || !plainRam(sp - window, window, stackLow))
        return false;
    Journal<Env> t(env, stackLow, stackLow + window);
    if (!t.ok)
        return false;
    const bool listing = std::is_same_v<Env, RealEnv> && draw_list::g_on;
    ListCollect uploads;
    CollectScope uploadScope(listing ? &uploads : nullptr);
    static NativeDrawVertex vertices[effect_draws::kMaxVertices]; // the game thread's
    effect_draws::Draw draw;
    draw.v = vertices;
    if (!body(t, e::u32(ctx, e::a0), draw, vertices) || !t.ok)
        return false;
    t.commit();
    if constexpr (std::is_same_v<Env, RealEnv>)
    {
        if (listing && uploads.count != 0u)
        {
            uint64_t headTag[ListCollect::kMax];
            for (uint32_t i = 0; i < uploads.count; ++i)
                headTag[i] = t.u64(uploads.head[i]);
            if (t.ok)
                draw_list::listPackets(t.u32(kFrameHalf), uploads.head, uploads.tail, headTag, uploads.count);
        }
        if (listing && draw.packet != 0u)
            effect_draws::queued(draw, t.u32(kFrameHalf), t.u64(draw.packet));
    }
    returnToCaller(ctx);
    return true;
}

template <class Env>
bool billboard(Env &env, R5900Context *ctx)
{
    return fxWriter(env, ctx, kBillboardWindow,
                    [](auto &t, uint32_t self, effect_draws::Draw &draw, NativeDrawVertex *v) { return billboardBody(t, self, draw, v); });
}
