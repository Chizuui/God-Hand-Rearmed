    // The effects rung's fx mode: shadow_test fx <rounds> <case>.<rate>.snap.bin ... (the replays' whole-RAM snapshots, one a
    // second; K's machine only). Every snapshot: each live particle (the trails by func_002EC398, the others whose vtable has
    // it by the billboard writer func_002FEC38), drawn in pool order by the
    // recompiled function on RAM A and by the native on RAM B (ShadowEnv and RealEnv in turn). Round 0 = the game's own
    // particles; the other rounds change their fields at random (spaces, flips, push, pivots, stale matrices, parents,
    // emitter links, fades, blends, sheets, specials). Every accepted call: the context that lasts and the cycles; after each
    // round all 32 MB but the dead stack (a declined call must have changed nothing). Each drawn particle's record goes
    // through effect_draws.cpp's two ends and what it sends must be the packet's own GS writes.
    struct FxStrip // a GIF stream's one strip: the GS state before it, its vertices, the two registers it leaves
    {
        struct Vertex
        {
            uint64_t xyz, st, rgbaq;
            bool adc;
        };
        uint64_t before[7] = {}, after[2] = {};
        uint32_t prim = 0xFFFu, drawn = 0xFFFu; // the PRIM it leaves; its own (a triangle list counts as a strip drawing each third vertex)
        std::vector<Vertex> v;
        uint64_t reg[0x64] = {};
        bool ok = true;
        void vertex(uint64_t xyz, bool adc)
        {
            if ((prim & 7u) == 3u)
                adc = adc || v.size() % 3u != 2u;
            if (v.empty())
                drawn = (prim & 7u) == 3u ? prim + 1u : prim;
            if (v.empty())
                for (uint32_t i = 0; i < 7u; ++i)
                    before[i] = reg[std::array<uint32_t, 7>{0x4Cu, 8u, 0x47u, 0x4Eu, 0x42u, 6u, 0x14u}[i]];
            v.push_back({xyz, reg[2], reg[1], adc});
        }
        // PACKED tags: A+D (the packets), or ST / RGBAQ / XYZF2 (a record's vertices)
        void read(const uint8_t *p, size_t size)
        {
            const uint8_t *end = p + size;
            while (p + 16 <= end)
            {
                uint64_t tag[2];
                std::memcpy(tag, p, 16), p += 16;
                const uint32_t loops = tag[0] & 0x7FFFu, regs = (tag[0] >> 60) & 0xFu ? (tag[0] >> 60) & 0xFu : 16u;
                if ((tag[0] >> 46) & 1u)
                    prim = (tag[0] >> 47) & 0x7FFu;
                uint64_t q = 0u;
                for (uint32_t i = 0; i < loops * regs && p + 16 <= end; ++i, p += 16)
                {
                    uint64_t d[2];
                    std::memcpy(d, p, 16);
                    switch ((tag[1] >> (4u * (i % regs))) & 0xFu)
                    {
                    case 0xEu:
                        if (d[1] >= 0x64u)
                            ok = false;
                        else if (d[1] == 0u)
                            prim = d[0] & 0x7FFu;
                        else if ((reg[d[1]] = d[0], d[1] == 5u || d[1] == 0xDu))
                            vertex(d[0], d[1] == 0xDu);
                        break;
                    case 2u: q = d[1] & 0xFFFFFFFFu, reg[2] = d[0]; break;
                    case 1u:
                        reg[1] = (d[0] & 0xFFu) | ((d[0] >> 32) & 0xFFu) << 8 | (d[1] & 0xFFu) << 16 | ((d[1] >> 32) & 0xFFu) << 24 | q << 32;
                        break;
                    case 4u: vertex((d[0] & 0xFFFFu) | ((d[0] >> 32) & 0xFFFFu) << 16 | ((d[1] >> 4) & 0xFFFFFFu) << 32, (d[1] >> 47) & 1u); break;
                    default: ok = false;
                    }
                }
            }
            after[0] = reg[0x4E], after[1] = reg[0x4C];
        }
        // the same draw: a vertex counts when a drawn triangle has it
        bool same(const FxStrip &o) const
        {
            if (!ok || !o.ok || prim != o.prim || drawn != o.drawn || v.size() != o.v.size() || std::memcmp(before, o.before, sizeof(before)) != 0 ||
                std::memcmp(after, o.after, sizeof(after)) != 0)
                return false;
            for (size_t i = 0; i < v.size(); ++i)
            {
                if (v[i].adc != o.v[i].adc)
                    return false;
                for (size_t k = i; !v[i].adc && i >= 2u && k + 2u >= i + 0u && k <= i; --k)
                    if (v[k].xyz != o.v[k].xyz || v[k].st != o.v[k].st || v[k].rgbaq != o.v[k].rgbaq)
                        return false;
            }
            return true;
        }
    };
    struct FxStats
    {
        long calls = 0, accepted = 0, declined = 0, drawn = 0, records = 0, taken = 0, deepZ = 0, badRecords = 0, mismatches = 0, trailsDeclined = 0;
        std::map<std::string, long> kinds;
    };
    int checkEffects(int argc, char **argv)
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;
        const NativeFunction *billboard = nullptr, *trail = nullptr;
        for (const NativeFunction &fn : g_natives)
            if (fn.address == 0x2FEC38u)
                billboard = &fn;
            else if (fn.address == 0x2EC398u)
                trail = &fn;
        if (argc < 2 || !billboard || !trail)
        {
            std::printf("fx <rounds> <snap.bin> ...\n");
            return 2;
        }
        const int rounds = std::atoi(argv[0]);
        const bool each = std::getenv("KM_FX_EACH") != nullptr; // all 32 MB after every call (slow: which call it was)
        constexpr uint32_t kRam = 32u * 1024u * 1024u, kPool = 0x61B7C0u, kUsed = 0x71B7C0u, kSize = 0x400u;
        namespace dl = kamite::native::draw_list;
        dl::g_on = true;
        kamite::native::effect_draws::enable(true, true, true);
        const ps2x::listed::Replace replace = ps2x::listed::g_replace.load();
        alignas(64) static unsigned char memoryStorage[64]; // submitGifPacket's stub reads nothing of it
        std::vector<uint8_t> pristine(kRam);
        FxStats st[2];
        int snapshots = 0;
        double nsNative = 0, nsRecompiled = 0;
        auto rd = [](uint32_t at) { uint32_t v; std::memcpy(&v, g_ramA + (at & 0x1FFFFFFu), 4); return v; };
        auto odds = [](uint32_t n) { return g_rng() % n == 0u; };
        for (int a = 1; a < argc; ++a)
        {
            std::FILE *f = std::fopen(argv[a], "rb");
            uint32_t head[2] = {};
            if (!f || std::fread(head, 4, 1, f) != 1 || head[0] != 0x504E534Bu)
            {
                std::printf("%s: not a snap.bin\n", argv[a]);
                return 2;
            }
            std::fill(pristine.begin(), pristine.end(), 0);
            std::vector<uint32_t> delta;
            while (std::fread(head, 4, 2, f) == 2)
            {
                delta.resize(2u * static_cast<size_t>(head[1]));
                if (std::fread(delta.data(), 8, head[1], f) != head[1])
                    break;
                for (uint32_t i = 0; i < head[1]; ++i)
                    if (delta[2u * i] < kRam / 4u)
                        std::memcpy(pristine.data() + 4u * static_cast<size_t>(delta[2u * i]), &delta[2u * i + 1u], 4);
                ++snapshots;
                for (int round = 0; round < rounds; ++round)
                {
                    const bool wild = round != 0;
                    FxStats &s = st[wild];
                    std::memcpy(g_ramA, pristine.data(), kRam);
                    std::memcpy(g_ramB, pristine.data(), kRam);
                    if (wild && odds(2u)) // the other half (its order table and texture rows)
                        setU32(0x7476B0u, rd(0x7476B0u) ^ 1u);
                    // the frame's packet area from its start (round 2: almost full, PostInc's 0)
                    const uint32_t area = 0x4A6E10u + (rd(0x7476B0u) & 1u) * 0x60000u;
                    setU32(0x566E10u, area + (round == 2 ? 0x60000u - 0x180u * 40u : 0u));
                    std::vector<uint32_t> particles;
                    for (uint32_t i = 0; i < 0x400u; ++i)
                    {
                        const uint32_t at = kPool + i * kSize;
                        if ((rd(kUsed + 4u * (i >> 5)) & (0x80000000u >> (i & 31u))) && rd(rd(at + 0xF0u) + 0x84u) == 0x2FEC38u)
                            particles.push_back(at);
                    }
                    const uint32_t link = 0xE0000u; // free RAM below the program
                    const auto isTrail = [&](uint32_t at) { return rd(rd(at + 0xF0u) + 0x2Cu) == 0x2EC398u; };
                    uint32_t trails = 0u;
                    for (size_t k = 0; wild && k < particles.size(); ++k)
                    {
                        const uint32_t at = particles[k];
                        auto f32 = [&](uint32_t off, float scale) {
                            float v;
                            const uint32_t b = rd(at + off);
                            std::memcpy(&v, &b, 4);
                            const uint32_t pick = static_cast<uint32_t>(g_rng() % 100u);
                            if (pick < 80)
                                setF32(at + off, v + (static_cast<float>(g_rng() % 2001u) / 1000.0f - 1.0f) * scale);
                            else if (pick < 90)
                                setU32(at + off, static_cast<uint32_t>(g_rng()) & 0x807FFFFFu); // a denormal, +-0
                            else if (pick < 97)
                                setU32(at + off, 0u);
                            else
                                setU32(at + off, gameFloat());
                        };
                        if (odds(2u))
                            setU32(at + 0x11Cu, rd(at + 0x11Cu) ^ (static_cast<uint32_t>(g_rng()) & static_cast<uint32_t>(g_rng()) & 0xF9087280u));
                        if (odds(8u))
                            setU32(at + 0x11Cu, rd(at + 0x11Cu) ^ (static_cast<uint32_t>(g_rng()) & 0x1800000u));
                        if (odds(3u))
                            f32(0x254u, 40.0f);
                        for (uint32_t off : {0x210u, 0x214u, 0x218u, 0x20u, 0x24u, 0x28u, 0x30u, 0x34u, 0x38u})
                            if (odds(6u))
                                f32(off, 2.0f);
                        for (uint32_t off : {0x40u, 0x44u, 0x48u})
                            if (odds(6u))
                                f32(off, 200.0f);
                        for (uint32_t off : {0x188u, 0x18Cu, 0x190u, 0x194u})
                            if (odds(6u))
                                f32(off, 2.0f);
                        if (odds(3u))
                            setByte(at + 0x16u, 0u), setU32(at + 0x90u, 0u);
                        if (odds(12u))
                            setByte(at + 0x15u, static_cast<uint8_t>(g_rng() % 7u));
                        if (odds(6u)) // a parent (a later slot: no loop), both stale
                            setU32(at + 4u, k + 1u < particles.size() ? particles[k + 1u + g_rng() % std::min<size_t>(4u, particles.size() - k - 1u)] : 0u),
                                setU32(at + 0x90u, 0u);
                        if (odds(4u)) // an emitter's link: its magic (or not), scale, fade, owner (gone or not), bits
                        {
                            const uint32_t l = link + 0x20u * static_cast<uint32_t>(k);
                            setU32(l, odds(5u) ? 0u : 0xCDCDCDCDu), setF32(l + 4u, static_cast<float>(g_rng() % 300u) / 100.0f),
                                setF32(l + 8u, static_cast<float>(g_rng() % 150u) / 100.0f), setU32(l + 0x10u, static_cast<uint32_t>(g_rng() % 4u)),
                                setU32(l + 0xCu, 0xEC000u + (odds(6u) ? 0x400u : 0u)), setU32(0xEC250u, 1u), setU32(0xEC650u, 0x80000000u);
                            setU32(at + 0x120u, l);
                        }
                        if (odds(5u))
                            setByte(at + 0x24Au, static_cast<uint8_t>(g_rng())), setByte(at + 0x24Bu, static_cast<uint8_t>(g_rng()));
                        if (odds(5u))
                            setByte(at + 0x276u, static_cast<uint8_t>(g_rng())), setByte(at + 0x277u, static_cast<uint8_t>(g_rng() % 4u));
                        if (odds(5u))
                            setByte(at + 0x24Cu, static_cast<uint8_t>(g_rng())), setByte(at + 0x24Du, static_cast<uint8_t>(g_rng()));
                        if (odds(4u))
                            setByte(at + 0x247u, static_cast<uint8_t>(g_rng() % 12u));
                        if (odds(6u))
                            setByte(at + 0x101u, static_cast<uint8_t>(g_rng() % 9u - 3u));
                        if (odds(6u))
                            setByte(at + 0x244u, static_cast<uint8_t>(g_rng())), setByte(at + 0x245u, static_cast<uint8_t>(g_rng() % 9u)),
                                setByte(at + 0x246u, static_cast<uint8_t>(g_rng() % 9u));
                        if (odds(16u))
                            setU32(at + 0x114u, odds(2u) ? 0u : 0xEC000u + 0x800u), setU32(0xEC800u + 0x250u, static_cast<uint32_t>(g_rng() % 4u)),
                                setF32(0xEC800u + 0x24Cu, 0.7f), setU32(0xEC800u + 0x2B4u, static_cast<uint32_t>(g_rng())), setU32(0xEC800u + 0x2BCu, static_cast<uint32_t>(g_rng()));
                        if (isTrail(at) && trails < 16u && !odds(4u)) // (16 places)
                        {
                            // a trail of another kind: its mode, steps and count, packets of its own (ST and colours in
                            // place, as the setup leaves them), now and then points of its own
                            const uint32_t own = 0x20000u + 0x8000u * trails++, count = 1u + static_cast<uint32_t>(g_rng() % (odds(6u) ? 127u : 24u));
                            setU32(at + 0x2E0u, static_cast<uint32_t>(g_rng() % 16u)), setU32(at + 0x2E4u, 1u + static_cast<uint32_t>(g_rng() % 4u));
                            setByte(at + 0x249u, static_cast<uint8_t>(count));
                            for (uint32_t b = 0; b < 2u; ++b)
                            {
                                const uint32_t packet = own + 0x3400u * b;
                                setU32(at + 0x2C4u + 4u * b, packet), setU32(at + 0x2CCu + 4u * b, packet);
                                const bool gouraud = rd(at + 0x2E0u) & 8u;
                                for (uint32_t i = 0; i < 2u * count; ++i)
                                {
                                    const uint32_t v = packet + 0xA0u + (gouraud ? 0x30u : 0x20u) * i;
                                    setF32(v, static_cast<float>(i & 1u)), setF32(v + 4u, static_cast<float>(i) / 64.0f), setU32(v + 8u, 2u), setU32(v + 12u, 0u);
                                    if (gouraud)
                                        setU32(v + 16u, static_cast<uint32_t>(g_rng())), setU32(v + 20u, 0x3F800000u), setU32(v + 24u, 1u), setU32(v + 28u, 0u);
                                }
                            }
                            f32(0x2D4u, 2.0f), f32(0x2D8u, 1.0f);
                            if (!odds(3u))
                            {
                                const uint32_t list = own + 0x6800u;
                                float w[3], step[3];
                                const uint32_t from = rd(at + 0x2BCu);
                                for (uint32_t k = 0; k < 3u; ++k)
                                {
                                    const uint32_t b = rd(from + 4u * k);
                                    std::memcpy(&w[k], &b, 4), step[k] = (static_cast<float>(g_rng() % 2001u) / 1000.0f - 1.0f) * 12.0f;
                                }
                                const bool still = odds(6u);
                                for (uint32_t i = 0; i < 130u; ++i)
                                    for (uint32_t k = 0; k < 4u; ++k)
                                    {
                                        const float v = k == 3u ? 1.0f : w[k] + (still ? 0.0f : step[k] * static_cast<float>(i) + static_cast<float>(g_rng() % 1000u) / 500.0f);
                                        setF32(list + 16u * i + 4u * k, v), setF32(list + 0x820u + 16u * i + 4u * k, v + 6.0f);
                                    }
                                setU32(at + 0x2BCu, list), setU32(at + 0x2C0u, list + 0x820u);
                            }
                        }
                    }
                    uint32_t lowest = 0x000DF000u;
                    auto ramSame = [&]() {
                        return std::memcmp(g_ramA, g_ramB, lowest - 0x1000u) == 0 && std::memcmp(g_ramA + 0xE0000u, g_ramB + 0xE0000u, kRam - 0xE0000u) == 0;
                    };
                    auto differ = [&](const char *what, uint32_t at) {
                        if (++s.mismatches <= 4)
                        {
                            std::printf("  MISMATCH %s: snapshot %d round %d particle %08X flags %08X\n", what, snapshots, round, at, rd(at + 0x11Cu));
                            int shown = 0;
                            for (uint32_t w = 0; w < kRam && shown < 12; w += 4)
                                if ((w < lowest - 0x1000u || w >= 0xE0000u) && std::memcmp(g_ramA + w, g_ramB + w, 4) != 0)
                                {
                                    uint32_t u, v;
                                    std::memcpy(&u, g_ramA + w, 4), std::memcpy(&v, g_ramB + w, 4);
                                    std::printf("    ram %08X: recompiled %08X native %08X\n", w, u, v), ++shown;
                                }
                        }
                        fail(what);
                    };
                    const auto checkRecord = [&](uint32_t at, uint32_t where, const std::string &kind, bool read) {
                    FxStrip want, got;
                    want.read(g_ramA + where + 16u, (rd(where) & 0xFFFFu) * 16u);
                    if (dl::g_listedRecord == 0u)
                    {
                        bool deep = false;
                        for (size_t i = 2; i < want.v.size(); ++i)
                            deep = deep || (!want.v[i].adc && ((want.v[i].xyz | want.v[i - 1].xyz | want.v[i - 2].xyz) >> 32) > 0xFFFFFFu);
                        s.deepZ += deep;
                        if (!deep)
                        {
                            ++s.badRecords, fail("fx: no record for a drawn particle");
                            std::printf("    snapshot %d round %d particle %08X (%s, %s): packet %08X, %zu vertices\n", snapshots, round, at, kind.c_str(),
                                        read ? "read from the packet" : "live", where, want.v.size());
                        }
                        return;
                    }
                    ++s.records, s.taken += read;
                    g_gifSent.clear();
                    if (dl::g_listedHead == where && replace(*reinterpret_cast<PS2Memory *>(memoryStorage), dl::g_listedRecord))
                        for (const std::vector<uint8_t> &sent : g_gifSent)
                        {
                            NativeDraw draw;
                            std::vector<NativeDrawVertex> vertices;
                            std::vector<uint8_t> rebuilt;
                            if (nativeDrawPacketSize(sent.data(), static_cast<uint32_t>(sent.size()), &draw, &vertices) == sent.size())
                            {
                                if (draw.program != kNativeDrawEffects || !draw.packetOmitted || !draw.hasPrim || draw.prim != want.drawn)
                                    got.ok = false;
                                appendNativeDrawRebuiltPacket(rebuilt, draw);
                                got.read(rebuilt.data(), rebuilt.size());
                            }
                            else
                                got.read(sent.data(), sent.size());
                        }
                    if (!want.same(got))
                    {
                        ++s.badRecords;
                        fail("fx: the record's GS writes differ from the packet's");
                    }
                    };
                    for (const uint32_t at : particles)
                    {
                        const bool trailing = isTrail(at);
                        const NativeFunction *fx = trailing ? trail : billboard;
                        Call call;
                        randomContext(call.ctx);
                        call.dueAt = 0;
                        const uint32_t sp = 0xDFF00u - 0x10u * static_cast<uint32_t>(g_rng() % 16u);
                        setGpr(call.ctx, 4, at), setGpr(call.ctx, 29, sp), setGpr(call.ctx, 31, 0x002FEB74u);
                        call.ctx.pc = fx->address;
                        call.ctx.in_delay_slot = false;
                        const uint32_t allocator = rd(0x566E10u);
                        ++s.calls;
                        const bool real = odds(2u);
                        Outcome nat;
                        std::memcpy(static_cast<void *>(&nat.ctx), &call.ctx, sizeof(R5900Context));
                        g_checkpointCalls = 0, g_charged = 0, g_dueAt = 0;
                        dl::g_listedRecord = 0u;
                        uint64_t charged;
                        bool accepted;
                        const auto t0 = std::chrono::steady_clock::now();
                        if (real)
                        {
                            RealEnv env{g_ramB, g_rt};
                            accepted = kamite::native::runNative(*fx, fx->runReal, env, &nat.ctx);
                            charged = g_charged;
                        }
                        else
                        {
                            ShadowEnv env{g_ramB};
                            accepted = kamite::native::runNative(*fx, fx->runShadow, env, &nat.ctx);
                            charged = env.charged;
                        }
                        const auto t1 = std::chrono::steady_clock::now();
                        if (!accepted)
                        {
                            ++s.declined, s.trailsDeclined += trailing;
                            if (each && !ramSame())
                                differ("fx: a declined call changed RAM", at);
                            continue;
                        }
                        ++s.accepted;
                        // the original's queue call through its live native: a shadowed writer's record is read from its packet
                        g_nativeCallees = !real, g_nativeCalleeOnly = 0x31A650u;
                        const Outcome ref = runFrom(call, [&](R5900Context *ctx) { (trailing ? &func_002EC398_0x2ec398 : &func_002FEC38_0x2fec38)(g_ramA, ctx, g_rt); });
                        g_nativeCallees = false, g_nativeCalleeOnly = 0u;
                        const auto t2 = std::chrono::steady_clock::now();
                        if (real)
                            nsNative += std::chrono::duration<double, std::nano>(t1 - t0).count(), nsRecompiled += std::chrono::duration<double, std::nano>(t2 - t1).count();
                        bool same = ref.charged == charged;
                        const auto *x = reinterpret_cast<const uint8_t *>(&ref.ctx), *y = reinterpret_cast<const uint8_t *>(&nat.ctx);
                        for (size_t b = 0; b < sizeof(R5900Context) && same; ++b)
                            same = x[b] == y[b] || !kamite::native::lastingContextByte(*fx, b);
                        if (!same)
                        {
                            std::printf("  cycles %llu / %llu\n", static_cast<unsigned long long>(ref.charged), static_cast<unsigned long long>(charged));
                            differ("fx: the context or the cycles", at);
                        }
                        if (each && !ramSame())
                        {
                            differ("fx: RAM after the call", at);
                            std::memcpy(g_ramB, g_ramA, kRam);
                        }
                        const uint32_t flags = rd(at + 0x11Cu), owner = rd(at + 0x114u);
                        if (trailing ? (flags & 0x800000u) != 0u || (owner != 0u && (rd(owner + 0x250u) & 2u) && !(flags & 0x80u)) : rd(0x566E10u) == allocator)
                            continue;
                        ++s.drawn;
                        std::string kind = !(flags & 0x1000000u) ? "screen" : !(flags & 0x40000000u) ? "world" : (flags >> 29) == 7u ? "facing" : "facing + camera roll";
                        if ((flags & 0x1000000u) && (flags & 0x200u))
                            kind += ", fixed size";
                        if ((flags & 0x1000000u) && (rd(at + 0x254u) & 0x7F800000u))
                            kind += ", pushed";
                        const uint32_t mode = rd(at + 0x2E0u);
                        if (trailing)
                            kind = std::string("trail") + ((flags & 0x1000000u) ? "" : ", screen") + (rd(at + 0x2E4u) == 1u ? "" : ", curved") + ((mode & 8u) ? ", gouraud" : "") +
                                   ((mode & 4u) ? ", two edges" : "") + ((mode & 1u) ? ", scrolling" : "");
                        ++s.kinds[kind];
                        // its record: what the VU thread would send = the packet's GS writes
                        const uint32_t where = !trailing ? allocator : rd(at + ((mode & 8u) ? 0x2CCu : 0x2C4u) + ((rd(0x7476B0u) & 1u) ? 0u : 4u)) & 0x1FFFFFFu;
                        checkRecord(at, where, kind, !real);
                    }
                    if (!ramSame())
                        differ("fx: RAM after the round", particles.empty() ? kPool : particles[0]);
                    // the blob shadows' packets as they lie in RAM (cObjBase_KageDraw's, 0x750 bytes, one a half an object)
                    for (uint32_t at = 0x100000u; round == 0 && at + 0x750u <= kRam; at += 16u)
                        if (rd(at + 8u) == 0x11000000u && rd(at + 12u) == 0x50000074u && rd(at + 0x10u) == 0x8073u && rd(at + 0x58u) == 0x4Eu && rd(at + 0x748u) == 0x4Eu) // (not a freed one, written over)
                        {
                            dl::g_listedRecord = 0u;
                            kamite::native::effect_draws::queuedPacket(at, g_ramA + at, 0x750u, 0u);
                            ++s.drawn, ++s.kinds["blob shadows"], checkRecord(at, at, "blob shadows", true);
                        }
                    // the writers that stay recompiled (RAM A alone): the record read from the packet at the queue call. Each
                    // class's own particles; esp01's and esp22's writers on a few billboards too (no case here draws one)
                    struct Other
                    {
                        uint32_t vtable;
                        Recompiled f;
                        const char *name;
                    };
                    static const Other kOthers[] = {{0x44E090u, &func_002E1A08_0x2e1a08, "esp01"}, {0x44EFA0u, &func_002F34B0_0x2f34b0, "esp22"},
                                                    {0x44E300u, &func_002E4E70_0x2e4e70, "esp03, the aura"}, {0x44E820u, &func_002EAF70_0x2eaf70, "esp08"},
                                                    {0x44F7D0u, &func_002F8F30_0x2f8f30, "esp37"}};
                    for (uint32_t i = 0; i < 0x400u; ++i)
                    {
                        const uint32_t at = kPool + i * kSize, vtable = rd(at + 0xF0u);
                        if (!(rd(kUsed + 4u * (i >> 5)) & (0x80000000u >> (i & 31u))))
                            continue;
                        const Other *other = nullptr;
                        for (const Other &o : kOthers)
                            other = o.vtable == vtable ? &o : other;
                        if (!other && vtable == 0x44FAD0u && odds(8u))
                            other = &kOthers[g_rng() % 2u];
                        if (!other)
                            continue;
                        Call call;
                        randomContext(call.ctx);
                        call.dueAt = 0;
                        setGpr(call.ctx, 4, at), setGpr(call.ctx, 29, 0xDFF00u), setGpr(call.ctx, 31, 0x002FEB74u);
                        const uint32_t allocator = rd(0x566E10u);
                        dl::g_queueCaller = 0u, dl::g_listedRecord = 0u;
                        g_nativeCallees = true, g_nativeCalleeOnly = 0x31A650u;
                        runFrom(call, [&](R5900Context *ctx) { other->f(g_ramA, ctx, g_rt); });
                        g_nativeCallees = false, g_nativeCalleeOnly = 0u;
                        const uint32_t own = vtable == 0x44F7D0u ? 0x364u : 0x330u, // the aura's and esp37's own buffers, one a half
                                       where = rd(0x566E10u) != allocator ? allocator : rd(at + own + ((rd(0x7476B0u) & 1u) ? 0u : 4u)) & 0x1FFFFFFu;
                        if (dl::g_queueCaller == 0x2FF894u)
                            ++s.drawn, ++s.kinds[other->name], checkRecord(at, where, other->name, true);
                    }
                }
            }
            std::fclose(f);
        }
        for (int w = 0; w < 2; ++w)
        {
            const FxStats &s = st[w];
            std::printf("fx %s: %ld calls, %ld accepted, %ld declined, %ld drawn (%ld records, %ld read from packets, %ld past 24 bits of Z), "
                        "%ld mismatches, %ld bad records; trails declined %ld\n", w ? "changed" : "as in the game", s.calls, s.accepted, s.declined, s.drawn, s.records,
                        s.taken, s.deepZ, s.mismatches, s.badRecords, s.trailsDeclined);
            for (const auto &[kind, n] : s.kinds)
                std::printf("    %-40s %ld\n", kind.c_str(), n);
        }
        const long n = (st[0].accepted + st[1].accepted) / 2;
        std::printf("%d snapshots; native %.0f ns, recompiled %.0f ns a call (g++)\n", snapshots, n ? nsNative / n : 0.0, n ? nsRecompiled / n : 0.0);
        std::printf(g_failures ? "%d FAILURES\n" : "all passed\n", g_failures);
        return g_failures ? 1 : 0;
    }
