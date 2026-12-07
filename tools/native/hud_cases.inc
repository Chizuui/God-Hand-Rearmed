    // The 2D / HUD rung's hud mode: shadow_test hud <calls> <case>.<rate>.snap.bin ... (the replays' whole-RAM snapshots; K's
    // machine only). Every snapshot: Gp_draw_polyFT4 called `calls` times with the textures the game had loaded (TIM2, TIM3,
    // upload files: found by their headers), screen or world points, attributes and list at random, by the recompiled function on RAM A
    // and by the native on RAM B (ShadowEnv and RealEnv in turn). Every accepted call: the context that lasts, the cycles and
    // the packet; after each snapshot all 32 MB but the dead stack. hud_layout.cpp isn't linked: both sides move the points by
    // hudMove below, the original through its hook.
    void hudMove(int32_t &px, int32_t &py, int i, uint32_t caller)
    {
        if (caller & 8u)
            px = px * 3 / 4 + 1234 + i, py += 128;
    }
    void hudHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        uint32_t sp, s0, caller;
        std::memcpy(&sp, &ctx->r[29], 4), std::memcpy(&s0, &ctx->r[16], 4);
        if (s0 != sp + 0x30u)
            return; // world points
        std::memcpy(&caller, rdram + sp + 0xA0u, 4);
        for (int i = 0; i < 4; ++i)
        {
            int32_t v[2];
            std::memcpy(v, rdram + s0 + 0x10u + 16u * static_cast<uint32_t>(i), 8);
            hudMove(v[0], v[1], i, caller);
            std::memcpy(rdram + s0 + 0x10u + 16u * static_cast<uint32_t>(i), v, 8);
        }
    }
    int checkHud(int argc, char **argv)
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;
        const NativeFunction *quad = nullptr;
        for (const NativeFunction &fn : g_natives)
            if (fn.address == 0x15BCF0u)
                quad = &fn;
        if (argc < 2 || !quad)
        {
            std::printf("hud <calls> <snap.bin> ...\n");
            return 2;
        }
        g_hudQuad = [](int32_t(&v)[4][4], uint32_t caller) {
            for (int i = 0; i < 4; ++i)
                hudMove(v[i][0], v[i][1], i, caller);
        };
        ps2xRegisterHostHook("km_hud_polyft4", &hudHook);
        ps2xSetPatchFlag("hud2d", true);
        const int calls = std::atoi(argv[0]);
        constexpr uint32_t kRam = 32u * 1024u * 1024u, kArea = 0x4A6E10u, kArgs = 0xE0000u;
        std::vector<uint8_t> pristine(kRam);
        auto rd = [](uint32_t at) { uint32_t v; std::memcpy(&v, g_ramA + (at & 0x1FFFFFFu), 4); return v; };
        auto odds = [](uint32_t n) { return g_rng() % n == 0u; };
        auto real = [](float low, float high) { return low + (high - low) * static_cast<float>(g_rng() % 100001u) / 100000.0f; };
        long accepted = 0, full = 0, mismatches = 0, world = 0, records = 0, snapshots = 0;
        std::map<std::string, long> kinds, declined;
        double nsNative = 0, nsRecompiled = 0;
        long timed = 0;
        kamite::native::draw_list::g_on = true;
        kamite::native::effect_draws::enable(true, true);
        kamite::native::hud_draws::enable(true);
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
                std::memcpy(g_ramA, pristine.data(), kRam);
                std::memcpy(g_ramB, pristine.data(), kRam);
                std::vector<uint32_t> files[3]; // TIM2, TIM3, upload files
                for (uint32_t at = 0x600000u; at < kRam - 0x1000u; at += 16u)
                {
                    const uint32_t w = rd(at), pic = g_ramA[at + 5u] == 0u || w == 0x334D4954u ? at + 0x10u : at + 0x80u;
                    if (w == 0x324D4954u || w == 0x334D4954u)
                    {
                        if (g_ramA[pic + 0x13u] - 1u < 5u && (rd(pic + 0x14u) & 0xFFFFu) - 1u < 1024u && (rd(pic + 0x14u) >> 16) - 1u < 1024u)
                            files[w == 0x334D4954u].push_back(at);
                    }
                    else if ((w >> 31) && rd(at + 8u) - 0x18u < 0x1000u && rd(at + 0xCu) - 0x18u < 0x100000u && at + rd(at + 0xCu) < kRam - 0x1000u && (rd(at + 0x10u) & 0xFFFFu) - 1u < 16u &&
                             (rd(at + 0x10u) >> 16) - 1u < 64u)
                    {
                        const uint32_t image = rd(at + rd(at + 8u) + 4u), clut = rd(at + rd(at + 0xCu) + 4u);
                        if (image - at < 0x400000u && clut - at < 0x400000u && clut < kRam - 0x1000u && image < kRam - 0x1000u && rd(image + 0x18u) == 0x50u && rd(clut + 0x18u) == 0x50u)
                            files[2].push_back(at);
                    }
                }
                setU32(0x7476B0u, rd(0x7476B0u) ^ (odds(2u) ? 1u : 0u));
                const uint32_t area = kArea + (rd(0x7476B0u) & 1u) * 0x60000u;
                setU32(0x566E10u, area);
                const uint32_t view = rd(0x5CAFF0u);
                for (int n = 0; n < calls; ++n)
                {
                    if (rd(0x566E10u) + 0x290u > area + 0x60000u && odds(3u))
                        setU32(0x566E10u, area);
                    const uint32_t kind = static_cast<uint32_t>(g_rng() % 3u);
                    if (files[kind].empty())
                        continue;
                    const uint32_t texture = files[kind][g_rng() % files[kind].size()];
                    const bool fresh = kind == 2u && odds(40u);
                    const uint32_t mark = rd(texture);
                    Call call;
                    randomContext(call.ctx);
                    call.dueAt = 0;
                    const uint32_t sp = 0xDFF00u - 0x10u * static_cast<uint32_t>(g_rng() % 16u);
                    const bool screen = !odds(3u) || view < 0x100000u || view > kRam - 0x400u;
                    float eye[3], look[3];
                    for (uint32_t k = 0; k < 3u && !screen; ++k)
                    {
                        const uint32_t b[2] = {rd(view + 0x210u + 4u * k), rd(view + 0x200u + 4u * k)};
                        std::memcpy(&eye[k], &b[0], 4), std::memcpy(&look[k], &b[1], 4);
                    }
                    const float along = odds(8u) ? real(-1.0f, 0.1f) : real(0.1f, 4.0f), x0 = real(-40.0f, 520.0f), y0 = real(-40.0f, 450.0f), wide = real(0.0f, 300.0f),
                                high = real(0.0f, 300.0f), z = odds(2u) ? 0.0f : real(0.0f, 66000.0f);
                    for (uint32_t i = 0; i < 4u; ++i)
                    {
                        const uint32_t at = kArgs + 16u * i;
                        if (screen)
                            setF32(at, x0 + ((i & 1u) ? wide : 0.0f)), setF32(at + 4u, y0 + ((i & 2u) ? high : 0.0f)), setF32(at + 8u, z), setU32(at + 12u, static_cast<uint32_t>(g_rng()));
                        else
                            for (uint32_t k = 0; k < 4u; ++k)
                                setF32(at + 4u * k, k == 3u ? 1.0f : eye[k] + (look[k] - eye[k]) * along + real(-50.0f, 50.0f));
                        if (odds(40u))
                            setU32(at + 4u * static_cast<uint32_t>(g_rng() % 3u), odds(2u) ? gameFloat() : static_cast<uint32_t>(g_rng()));
                    }
                    const uint32_t attr = kArgs + 0x80u;
                    setU32(attr, odds(3u) ? 1u : static_cast<uint32_t>(g_rng()) & 0xBFu);
                    for (uint32_t k = 0; k < 10u; ++k)
                        odds(60u) ? setU32(attr + 4u + 4u * k, gameFloat()) : setF32(attr + 4u + 4u * k, odds(8u) ? 0.0f : real(-0.2f, 1.2f));
                    for (uint32_t k = 0; k < 8u; ++k)
                        setU32(attr + 0x30u + 4u * k, static_cast<uint32_t>(g_rng()));
                    if (kind < 2u && odds(4u)) // a picture whose TEX0 has not had its format put in yet
                    {
                        const uint32_t own = texture + (kind == 1u || g_ramA[texture + 5u] == 0u ? 0x28u : 0x98u);
                        setU32(own, rd(own) ^ (static_cast<uint32_t>(g_rng()) & 0x3F00000u));
                    }
                    if (fresh) // an upload file the game has not used yet
                    {
                        setU32(texture, mark & 0x7FFFFFFFu);
                        for (uint32_t k = 0; k < 2u; ++k)
                            for (uint32_t i = 0, top = texture + rd(texture + 8u + 4u * k); i < ((rd(texture + 0x10u) >> (16u * k)) & 0xFFFFu); ++i)
                                setU32(top + 16u * i + 4u, rd(top + 16u * i + 4u) - top);
                    }
                    static constexpr uint32_t kLists[] = {2u, 4u, 4u, 6u, 6u, 7u, 1u, 0xAu, 0x40u};
                    const uint32_t list = kLists[g_rng() % 9u];
                    setU32(sp, static_cast<uint32_t>(g_rng() % 12u));
                    setGpr(call.ctx, 4, kArgs), setGpr(call.ctx, 5, static_cast<uint32_t>(g_rng())), setGpr(call.ctx, 6, screen ? 1u : 0u), setGpr(call.ctx, 7, texture);
                    setGpr(call.ctx, 8, odds(8u) ? static_cast<uint32_t>(g_rng()) : 0x3800u), setGpr(call.ctx, 9, odds(8u) ? static_cast<uint32_t>(g_rng()) : 0x1CF0u);
                    setGpr64(call.ctx, 10, odds(6u) ? 0u : attr), setGpr(call.ctx, 11, list), setGpr(call.ctx, 29, sp), setGpr(call.ctx, 31, odds(2u) ? 0x2C64F4u : 0x2C64F8u);
                    call.ctx.pc = quad->address;
                    call.ctx.in_delay_slot = false;
                    const uint32_t allocator = rd(0x566E10u);
                    const bool live = odds(2u);
                    Outcome nat;
                    std::memcpy(static_cast<void *>(&nat.ctx), &call.ctx, sizeof(R5900Context));
                    g_checkpointCalls = 0, g_charged = 0, g_dueAt = 0;
                    kamite::native::draw_list::g_listedRecord = 0u;
                    uint64_t charged;
                    bool ran;
                    g_hudAsked = g_hudDone = 0;
                    const auto t0 = std::chrono::steady_clock::now();
                    if (live)
                    {
                        RealEnv env{g_ramB, g_rt};
                        ran = kamite::native::runNative(*quad, quad->runReal, env, &nat.ctx);
                        charged = g_charged;
                    }
                    else
                    {
                        ShadowEnv env{g_ramB};
                        ran = kamite::native::runNative(*quad, quad->runShadow, env, &nat.ctx);
                        charged = env.charged;
                    }
                    const auto t1 = std::chrono::steady_clock::now();
                    const Outcome ref = runFrom(call, [&](R5900Context *ctx) { Gp_draw_polyFT4_0x15bcf0(g_ramA, ctx, g_rt); });
                    const auto t2 = std::chrono::steady_clock::now();
                    const std::string what = std::string(kind == 0u ? "TIM2" : kind == 1u ? "TIM3" : "upload file") + (fresh ? ", first use" : "") + (screen ? ", screen" : ", world");
                    const bool drew = rd(0x566E10u) != allocator;
                    if (!ran)
                    {
                        // it must have changed nothing: B catches up with A through the recompiled function
                        ++declined[what];
                        Call again = call;
                        R5900Context c;
                        std::memcpy(static_cast<void *>(&c), &again.ctx, sizeof(c));
                        Gp_draw_polyFT4_0x15bcf0(g_ramB, &c, g_rt);
                    }
                    else
                    {
                        ++accepted, full += !drew, world += !screen;
                        if (live && drew)
                            nsNative += std::chrono::duration<double, std::nano>(t1 - t0).count(), nsRecompiled += std::chrono::duration<double, std::nano>(t2 - t1).count(), ++timed;
                        ++kinds[what];
                        bool same = ref.charged == charged;
                        const auto *x = reinterpret_cast<const uint8_t *>(&ref.ctx), *y = reinterpret_cast<const uint8_t *>(&nat.ctx);
                        for (size_t b = 0; b < sizeof(R5900Context) && same; ++b)
                            same = x[b] == y[b] || !kamite::native::lastingContextByte(*quad, b);
                        same = same && std::memcmp(g_ramA + allocator, g_ramB + allocator, 0x290u) == 0;
                        const bool listed = live && drew && static_cast<int32_t>(list) < 10;
                        if (listed)
                            same = same && kamite::native::draw_list::g_listedRecord != 0u && kamite::native::draw_list::g_listedHead == allocator, ++records;
                        same = same && (g_hudAsked == 1) == (drew && screen) && g_hudDone == (live && drew);
                        if (!same && ++mismatches <= 6)
                        {
                            std::printf("  MISMATCH snapshot %ld call %d %s attr %08X list %u: cycles %llu / %llu\n", snapshots, n, what.c_str(), rd(attr), list,
                                        static_cast<unsigned long long>(ref.charged), static_cast<unsigned long long>(charged));
                            for (uint32_t k = 0; k < 0x290u; k += 4u)
                                if (std::memcmp(g_ramA + allocator + k, g_ramB + allocator + k, 4) != 0)
                                {
                                    uint32_t u, v;
                                    std::memcpy(&u, g_ramA + allocator + k, 4), std::memcpy(&v, g_ramB + allocator + k, 4);
                                    std::printf("    +%03X recompiled %08X native %08X\n", k, u, v);
                                }
                        }
                        if (!same)
                            fail("hud: the call");
                    }
                }
                if (std::memcmp(g_ramA, g_ramB, 0xD0000u) != 0 ||
                    std::memcmp(g_ramA + kArgs, g_ramB + kArgs, kRam - kArgs) != 0)
                {
                    ++mismatches, fail("hud: RAM after the snapshot");
                    int shown = 0;
                    for (uint32_t w = kArgs; w < kRam && shown < 8; w += 4)
                        if (std::memcmp(g_ramA + w, g_ramB + w, 4) != 0)
                            std::printf("    ram %08X differs\n", w), ++shown;
                }
            }
            std::fclose(f);
        }
        std::printf("hud: %ld snapshots, %ld accepted (%ld world, %ld with the area full, %ld records), %ld mismatches\n", snapshots, accepted, world, full, records, mismatches);
        for (const auto &[kind, n] : kinds)
            std::printf("    %-40s %ld, declined %ld\n", kind.c_str(), n, declined[kind]);
        for (const auto &[kind, n] : declined)
            if (!kinds.count(kind))
                std::printf("    %-40s 0, declined %ld\n", kind.c_str(), n);
        std::printf("native %.0f ns, recompiled %.0f ns a call (g++)\n", timed ? nsNative / timed : 0.0, timed ? nsRecompiled / timed : 0.0);
        std::printf(g_failures ? "%d FAILURES\n" : "all passed\n", g_failures);
        return g_failures ? 1 : 0;
    }
