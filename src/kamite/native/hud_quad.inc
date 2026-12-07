// The 2D / HUD rung's step 3 (the tech deck's claude/hud-map.md): Gp_draw_polyFT4, the writer of 91% of the game's 2D packets
// (every HUD and menu picture, the gauges over the enemies' heads). Included by packet.cpp after effects_trail.inc (its
// helpers). From the disassembly (the decomp hasn't matched it), its texture upload builders from the decomp's C.
//
// void *Gp_draw_polyFT4(float (*v)[4], u32 colour, int screen, void *texture, int tbp, int cbp, QuadAttr *attr, int list, int
// pos): one textured quad as a 0x290-byte packet in the frame's area: the texture's two uploads (image to tbp, CLUT to cbp),
// the GS state, four vertices. Returned to the caller (which may still change it: hud_draws.h), 0 when the area is full.
// screen: the points are screen coordinates; 0: world points, projected by the view's matrix (then list 2's place is the
// depth's). The packet is written whole, after every read: nothing to undo when the native declines.

constexpr uint32_t kHudQuad = 0x15BCF0u, kHudQuadSize = 0x290u;
constexpr uint32_t kHudQuadWindow = 0x140u + 0xA0u + 0x50u; // its frame, 0x15E0A0's, 0x15E510's
constexpr uint32_t kHudFrameArea = 0x4A6E10u, kHudFrameAreaEnd = 0x566E10u;

// GsLoadImagePacket (decomp include/godhand/gsLoadImage.h, 0xB0 bytes): CNT with the transfer's registers, a REF to the texels,
// CNT with a TEXFLUSH.
inline void hudUpload(uint64_t *p, uint64_t bitbltbuf, uint64_t trxreg, uint32_t qwc, uint32_t texels)
{
    p[0] = 0x10000006u, p[1] = 0x5000000611000000ull;
    p[2] = 0x1000000000008004ull, p[3] = 0xEu;
    p[4] = bitbltbuf, p[5] = 0x50u;
    p[6] = 0u, p[7] = 0x51u;
    p[8] = trxreg, p[9] = 0x52u;
    p[10] = 0u, p[11] = 0x53u;
    p[12] = (qwc | 0x8000u) | 0x8000ull << 44, p[13] = 0u;
    p[14] = (qwc | 0x30000000u) | static_cast<uint64_t>(texels & 0x0FFFFFFFu) << 32, p[15] = static_cast<uint64_t>(qwc | 0x50000000u) << 32;
    p[16] = 0x10000002u, p[17] = 0x5000000211000000ull;
    p[18] = 0x1000000000008001ull, p[19] = 0xEu;
    p[20] = 0xFFu, p[21] = 0x3Fu;
}

// func_0015E0A0 / func_0015E2E0 (src/cod/0015e0a0.c): a TIM2 / TIM3 file's first picture; TEX0, and the picture's own with its
// format put in (written back: headerAt, header).
template <class R>
bool hudTim(R &rd, uint32_t tim, bool tim3, uint32_t tbp, uint32_t cbp, uint64_t *p, uint64_t &tex0, uint32_t &headerAt, uint64_t &header)
{
    const uint32_t pic = tim3 || rd.u8(tim + 5u) == 0u ? tim + 0x10u : tim + 0x80u;
    const uint32_t type = rd.u8(pic + 0x13u), psm = rd.u32((tim3 ? 0x41EE88u : 0x41EE70u) + ((type - 1u) << 2));
    header = (rd.u64(pic + 0x18u) & 0xFFFFFFFFFC0FFFFFull) | static_cast<uint64_t>(psm & 0x3Fu) << 20;
    headerAt = pic + 0x18u;
    const uint32_t width = rd.u16(pic + 0x14u), height = rd.u16(pic + 0x16u), image = pic + rd.u16(pic + 0xCu);
    uint32_t tbw;
    if (!rd.ok || !txnBufferWidth(rd, sx32(psm), width, tbw)) // Tim2CalcBufWidth
        return false;
    tex0 = timTex0(header, tbp, tbw, cbp);
    if (tim3) // func_0015E708: as a 32-bit image, half as wide, a quarter (4-bit) or half of the rows
    {
        const uint32_t w = width / 2u, h = psm == 0x14u ? height / 4u : psm == 0x13u ? height / 2u : height;
        const uint32_t qwc = static_cast<uint32_t>(static_cast<int32_t>(w * h) >> 2);
        hudUpload(p, static_cast<uint64_t>(tbp) << 32 | static_cast<uint64_t>(w / 64u) << 48, w | static_cast<uint64_t>(h) << 32, qwc, image);
    }
    else // func_0015E510: no more than 512 KB, whole rows
    {
        uint32_t row;
        switch (psm)
        {
        case 0u: case 1u: row = width * 4u; break;
        case 2u: row = width * 2u; break;
        case 0x13u: row = width; break;
        case 0x14u: row = width / 2u; break;
        default: return false; // (no other format in the table)
        }
        if (row == 0u)
            return false; // its break 7
        const uint32_t most = (0x80000u - row) / row * row, size = std::min(row * height, most);
        hudUpload(p, static_cast<uint64_t>(tbp) << 32 | static_cast<uint64_t>(tbw & 0xFFFFu) << 48 | static_cast<uint64_t>(psm) << 56,
                  width | static_cast<uint64_t>(height) << 32, (size + 15u) >> 4, image);
    }
    // func_0015E8B8: the CLUT, 16 x 16 for an 8-bit picture, else 8 x 2
    const bool big = type == 5u;
    hudUpload(p + 22, static_cast<uint64_t>(cbp) << 32 | 1ull << 48, big ? 0x1000000010ull : 0x200000008ull, big ? 64u : 4u,
              image + rd.u32(pic + 8u));
    rd.env.call(), rd.env.call(), rd.env.call();
    return rd.ok;
}

// func_0015DDF8 (src/cod/0015ddf8.c): a texture upload file, its transfers' registers ready made, its TEX0 relative to where it
// goes. The first use of a file relocates its pointers: the recompiled code's.
template <class Env>
bool hudPack(Reader<Env> &rd, uint32_t file, uint32_t tbp, uint32_t cbp, uint64_t *p, uint64_t &tex0)
{
    if (rd.s32(file) >= 0)
        return false;
    const uint32_t ready[2] = {rd.u32(file + rd.u32(file + 8u) + 4u), rd.u32(file + rd.u32(file + 0xCu) + 4u)};
    for (uint32_t k = 0; k < 2u; ++k, p += 22)
    {
        uint32_t at;
        if (!rd.ok || (ready[k] & 0xFu) != 0u || !rd.span(ready[k], 0x60u, at))
            return false;
        uint64_t regs[12];
        std::memcpy(regs, rd.env.at(at, 0x60u), 0x60u);
        const uint32_t qwc = static_cast<uint32_t>(regs[10]) & 0x7FFFu;
        hudUpload(p, 0u, 0u, qwc, ready[k] + 0x60u);
        std::memcpy(p + 2, regs, 0x60u);
        p[2] = 0x1000000000000004ull | (k ? 0x8000u : 0u);
        const uint32_t dbp = k ? cbp : static_cast<uint32_t>(p[4] >> 32) + tbp;
        p[4] = static_cast<uint32_t>(p[4]) | static_cast<uint64_t>(dbp) << 32;
        p[17] = 0x50000002ull << 32; // no FLUSH here
    }
    tex0 = rd.u64(file + 0x20u);
    tex0 = (tex0 & ~0x3FFFull) | ((tex0 + tbp) & 0x3FFFu);
    tex0 = (tex0 & 0xFFF8001FFFFFFFFFull) | static_cast<uint64_t>(cbp & 0x3FFFu) << 37 | 0x400000000ull;
    return rd.ok;
}

template <class Env>
bool hudQuad(Env &env, R5900Context *ctx)
{
    if (!env.atEnd || !e::vf0Constant(ctx))
        return false;
    const uint32_t sp = e::u32(ctx, e::sp);
    uint32_t stackLow;
    if ((sp & 0xFu) != 0u || !plainRam(sp - kHudQuadWindow, kHudQuadWindow, stackLow))
        return false;
    Reader<Env> rd{env, stackLow, stackLow + kHudQuadWindow};
    const auto done = [ctx](uint32_t result) {
        e::setS32(ctx, e::v0, result);
        returnToCaller(ctx);
        return true;
    };

    // PostInc: the packet's place (the area: nothing else lies there)
    env.call();
    const uint32_t packet = rd.u32(kFrameAllocator);
    if (!rd.ok)
        return false;
    if ((rd.u32(model::kFrameParity) & 1u) * 0x60000u + 0x506E10u < packet + kHudQuadSize)
        return done(0u);
    if (packet < kHudFrameArea || packet + kHudQuadSize > kHudFrameAreaEnd || (packet & 0xFu) != 0u ||
        e::overlaps(packet, kHudQuadSize, stackLow, kHudQuadWindow))
        return false;

    // the texture: its uploads and TEX0
    uint64_t p[kHudQuadSize / 8u], tex0, header = 0u;
    const uint32_t texture = e::u32(ctx, e::a3), tbp = e::u32(ctx, e::t0), cbp = e::u32(ctx, e::t1);
    uint32_t headerAt = 0u, headerOff = 0u;
    env.call(), env.call(); // jal 0x151630, the builder
    const int kind = textureClass(rd, texture);
    if (kind == 3 || !(kind == 2 ? hudPack(rd, texture, tbp, cbp, p, tex0) : hudTim(rd, texture, kind == 1, tbp, cbp, p, tex0, headerAt, header)) ||
        (headerAt != 0u && !rd.span(headerAt, 8u, headerOff)))
        return false;

    // the points, in the GS's 12.4
    const uint32_t points = e::u32(ctx, e::a0);
    const bool screen = e::u32(ctx, e::a2) != 0u;
    if ((points & 0xFu) != 0u)
        return false;
    const auto quad = [&rd](uint32_t address) {
        uint32_t at;
        return rd.span(address, 16u, at) ? load(rd.env.at(at, 16u)) : splat(0.0f);
    };
    ExactOps x;
    motion::Mat4 m;
    if (!screen)
    {
        const uint32_t view = rd.u32(kFxCamera);
        if ((view & 0xFu) != 0u)
            return false;
        env.call(); // sceVu0CopyMatrix
        for (uint32_t k = 0; k < 4u; ++k)
            m.r[k] = quad(view + 16u * k);
    }
    int32_t v[4][4];
    for (uint32_t i = 0; i < 4u; ++i)
    {
        env.call(); // sceVu0RotTransPers / sceVu0FTOI4Vector
        Vec4 at = quad(points + 16u * i);
        if (!rd.ok || (!screen && (!fxApply(at, m, at) || !fxDivide(x, at, lane<3>(at)))))
            return false;
        at = bitsOf(laneBits<0>(at), laneBits<1>(at), laneBits<2>(at), 0u); // (w: converted too, read by nothing)
        if (!magnitudesBelow(at, 0x7B800000u))
            return false;
        fxToInts(at, v[i]);
        if (i != 0u)
            env.checkpoint(32u);
    }
    const uint32_t caller = e::u32(ctx, e::ra);
    if (screen)
    {
        const uint32_t w = rd.u32(kFxScreenWidth), top = rd.u32(kFxScreenTop);
        const uint32_t left = (0x800u - static_cast<uint32_t>(static_cast<int32_t>(w + (w >> 31)) >> 1)) << 4;
        for (int32_t(&c)[4] : v)
            c[0] = static_cast<int32_t>(static_cast<uint32_t>(c[0]) + left), c[1] = static_cast<int32_t>(static_cast<uint32_t>(c[1]) + (top << 4));
    }

    // the queue's plan: from here on nothing but odd attribute numbers declines
    const int32_t behind = (0x400 - (v[0][2] >> 8)) & 0xFFF, order = std::min(behind + 0x32, 0x3FF); // (never below 1)
    const uint64_t list = sx32(e::u32(ctx, e::t3));
    uint32_t posAt;
    if (!plainRam(sp, 4u, posAt))
        return false;
    const uint64_t pos = !screen && list == 2u ? static_cast<uint64_t>(order) : sx32(e::read32(env, posAt));
    QueuePlan q;
    if (!rd.ok || !queuePlan(env, sp - 0x140u, kOrderTable, list, pos, packet, packet + 0x280u, q) ||
        (q.inRange && (e::overlaps(q.plan.slot, 8u, stackLow, kHudQuadWindow) || e::overlaps(q.plan.slot, 8u, packet, kHudQuadSize))))
        return false;

    // the widescreen HUD moves the screen's points (km_hud_polyft4 in the recompiled function)
    if (screen)
    {
        if constexpr (std::is_same_v<Env, RealEnv>)
            hud::quadVertices(env.ram, v, caller);
        else
            hud::quadVertices(env.record && env.record->real ? env.record->real : env.ram, v, caller);
    }

    // the GS state and the vertices
    const auto word = [](int32_t a) { return static_cast<uint64_t>(static_cast<int64_t>(a)); };
    const auto xyz = [&word](int32_t px, int32_t py, int32_t pz) { return word(px) | word(py) << 16 | word(pz >> 4) << 32; };
    uint64_t *const s = p + 0x160u / 8u;
    s[0] = 0x10000011u, s[1] = 0x5000001111000000ull;
    s[2] = 0x1000000000000006ull, s[3] = 0xEu;
    s[4] = 0xFFu, s[5] = 0x3Fu;       // TEXFLUSH
    s[6] = 0x8000000044ull, s[7] = 0x42u; // ALPHA
    s[8] = 0x50000u, s[9] = 0x47u;    // TEST
    s[10] = 0u, s[11] = 8u;           // CLAMP
    s[12] = tex0, s[13] = 6u;
    s[14] = 0x60u, s[15] = 0x14u;     // TEX1
    s[16] = 0x8152ull << 45 | 0x8009u, s[17] = 0xEu;
    s[18] = e::u32(ctx, e::a1) | static_cast<uint64_t>(kOneBits) << 32, s[19] = 1u;
    uint32_t st[4][2] = {{0u, 0u}, {kOneBits, 0u}, {0u, kOneBits}, {kOneBits, kOneBits}};
    uint64_t corner[4];
    for (uint32_t i = 0; i < 4u; ++i)
        corner[i] = xyz(v[i][0], v[i][1], v[i][2]);

    // QuadAttr: +0 what it holds: 1 a texture rectangle (+4), 0x10 a texture point a corner (+4), 4 / 8 the second / first
    // corner pulled toward the other (+0x24, +0x28: how far it stays, across and down), 0x20 TEST (+0x30), 0x80 CLAMP (+0x40)
    if (e::u64(ctx, e::t2) != 0u)
    {
        const uint32_t attr = e::u32(ctx, e::t2), has = rd.u32(attr);
        if (has & 1u)
        {
            const uint32_t u0 = rd.u32(attr + 4u), v0 = rd.u32(attr + 8u), u1 = rd.u32(attr + 0xCu), v1 = rd.u32(attr + 0x10u);
            st[0][0] = st[2][0] = u0, st[1][0] = st[3][0] = u1, st[0][1] = st[1][1] = v0, st[2][1] = st[3][1] = v1;
        }
        if (has & 0x10u)
            for (uint32_t i = 0; i < 8u; ++i)
                st[i >> 1][i & 1u] = rd.u32(attr + 4u + 4u * i);
        if (has & 0xCu)
        {
            const float part[2] = {bitsFloat(rd.u32(attr + 0x24u)), bitsFloat(rd.u32(attr + 0x28u))};
            const auto pulled = [&](uint32_t from, uint32_t to, uint32_t k) {
                const int32_t span = static_cast<int32_t>(static_cast<uint32_t>(v[to][k]) - static_cast<uint32_t>(v[from][k]));
                if (static_cast<uint32_t>(span + 0xFFFFFF) > 0x1FFFFFEu) // cvt.s.w: exact below 2^24
                    x.ok = false;
                return static_cast<int32_t>(static_cast<uint32_t>(v[from][k]) + static_cast<uint32_t>(fpuToWord(x.mul(fpuFromSmallWord(span), part[k]))));
            };
            if (has & 4u)
            {
                corner[1] = xyz(pulled(0u, 1u, 0u), pulled(0u, 1u, 1u), v[1][2]);
                for (uint32_t k = 0; k < 2u; ++k)
                    st[1][k] = floatBits(x.add(bitsFloat(st[0][k]), x.mul(x.sub(bitsFloat(st[1][k]), bitsFloat(st[0][k])), part[k])));
            }
            if (has & 8u)
                corner[0] = xyz(pulled(1u, 0u, 0u), pulled(1u, 0u, 1u), v[0][2]);
        }
        if (has & 0x20u)
            s[8] = rd.u64(attr + 0x30u);
        if (has & 0x80u)
            s[10] = rd.u64(attr + 0x40u);
        if (!rd.ok || !x.ok)
            return false;
    }
    for (uint32_t i = 0; i < 4u; ++i)
    {
        s[20u + 4u * i] = st[i][0] | static_cast<uint64_t>(st[i][1]) << 32, s[21u + 4u * i] = 2u;
        s[22u + 4u * i] = corner[i], s[23u + 4u * i] = i == 0u ? 0xDu : 5u; // the first an XYZ3
    }
    s[36] = 0x70000000u, s[37] = 0x11000000u;

    // the writes
    if constexpr (std::is_same_v<Env, RealEnv>)
        hud::quadDone();
    uint32_t allocatorOff = 0u;
    plainRam(kFrameAllocator, 4u, allocatorOff);
    e::write32(env, allocatorOff, packet + kHudQuadSize);
    if (headerAt != 0u)
        e::write64(env, headerOff, header);
    std::memcpy(env.at(packet, kHudQuadSize), p, kHudQuadSize);
    env.call(); // jal 0x31A650
    if (q.inRange)
    {
        env.call(); // jal 0x14FF00
        const bool record = std::is_same_v<Env, RealEnv> && hud_draws::g_enabled;
        if constexpr (std::is_same_v<Env, RealEnv>)
            draw_list::g_queueCaller = screen ? 0x15C3D8u : 0x15C3B8u;
        linkPacket(env, q.plan, packet, !record);
        if (record) // as the queue native does for the other 2D writers
            hud_draws::queued(packet, packet + 0x280u, p[0], e::read32(env, q.half));
    }
    return done(packet);
}
