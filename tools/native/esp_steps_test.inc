    // ---- Native 60 FPS, the effects' move pass batch 3: the classes' own steps (game/effects/esp_steps.cpp) -------------
    // Included by shadow_test.cpp after esp_emitter_test.inc. The math and node helpers (and the trails' scroll under esp31) run as the
    // recompiled code; the base step func_002FBED0 and the world lights are stubs: each logs its target, return site and arguments
    // and folds the particle, its points, their speeds and esp31's static wind into the marker.
    constexpr uint32_t kStepLight = 0x2E7E10u, kStepUv = 0x2EA9F0u, kStepScroll = 0x2EC310u, kStepChain = 0x2F5BF8u;
    constexpr uint32_t kStepPlaces = 0x56000u, kStepSpeeds = 0x57000u, kStepLightData = 0x58000u;
    uint32_t g_stepUnder = 0u; // the particle under test (0: the base step is the recompiled function)
    float g_stepMove[3];       // esp_rate_test.inc: the base step moves the particle by this (g_stepMoves)
    bool g_stepMoves = false;
    void stepLog(uint8_t *rdram, R5900Context *ctx, int ints)
    {
        GuestCallLog l{};
        l.target = ctx->pc;
        for (int i = 0; i < ints; ++i)
            l.a[i] = gpr32(ctx, 4 + i);
        l.ra = kamite::game::guest::siteOf(gpr32(ctx, 31));
        g_guestLog.push_back(l);
        uint32_t m;
        std::memcpy(&m, rdram + kGuestMarker, 4);
        m = m * 31u + l.target;
        for (const auto &[at, size] : {std::pair<uint32_t, uint32_t>{g_stepUnder, 0x400u}, {kStepPlaces, 0x200u}, {kStepSpeeds, 0x200u}, {0x61B6E0u, 0x14u}})
            for (uint32_t o = 0; o < size; o += 4u)
            {
                uint32_t w;
                std::memcpy(&w, rdram + at + o, 4);
                m = (m ^ w) * 16777619u;
            }
        std::memcpy(rdram + kGuestMarker, &m, 4);
    }
    void stubBaseStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (g_stepUnder == 0u)
        {
            func_002FBED0_0x2fbed0(rdram, ctx, runtime);
            return;
        }
        if (g_stepMoves)
        {
            for (uint32_t i = 0; i < 3u; ++i)
            {
                float v;
                std::memcpy(&v, rdram + g_stepUnder + 0x40u + 4u * i, 4);
                v += g_stepMove[i];
                std::memcpy(rdram + g_stepUnder + 0x40u + 4u * i, &v, 4);
            }
            rdram[g_stepUnder + 0x16u] = 0u; // cNode flagC: its matrices are built anew
            std::memset(rdram + g_stepUnder + 0x90u, 0, 4);
            stubFinish(ctx);
            return;
        }
        stepLog(rdram, ctx, 1);
        const float x = static_cast<float>(emMarker(rdram) % 2000u) * 0.01f - 10.0f; // it moves the particle
        std::memcpy(rdram + g_stepUnder + 0x40u, &x, 4);
        stubFinish(ctx);
    }
    template <int Ints>
    void stubWorldLight(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        stepLog(rdram, ctx, Ints);
        setGpr(*ctx, 2, emMarker(rdram) % 5u ? kStepLightData : 0u);
        stubFinish(ctx);
    }
    void stepLightSpin(uint8_t *, R5900Context *ctx, PS2Runtime *) { ctx->f[12] = ctx->f[12] * ctx->f[1] * 0.5f; } // frame_patches.cpp
    template <int Dst, int A, int B>
    void stepScrollHalf(uint8_t *, R5900Context *ctx, PS2Runtime *) { ctx->f[Dst] = ctx->f[A] + ctx->f[B] * 0.5f; }
    void addStepStubs()
    {
        g_callees.push_back({0x2FBED0u, &stubBaseStep});
        g_callees.push_back({0x2D9038u, &stubWorldLight<3>});
        g_callees.push_back({0x2D9158u, &stubWorldLight<3>});
        g_callees.push_back({0x2D90B0u, &stubWorldLight<2>});
        ps2xRegisterHostHook("km_fps60_effect_light_spin", &stepLightSpin);
        ps2xRegisterHostHook("km_fps60_uvscroll_u", &stepScrollHalf<3, 3, 2>);
        ps2xRegisterHostHook("km_fps60_uvscroll_v", &stepScrollHalf<1, 1, 0>);
        ps2xRegisterHostHook("km_fps60_scrollobj", &stepScrollHalf<0, 0, 1>);
    }
    void setupStep(const NativeFunction &fn, Call &call, bool wild, uint32_t)
    {
        g_stepUnder = 0u;
        if (fn.address != kStepLight && fn.address != kStepUv && fn.address != kStepScroll && fn.address != kStepChain)
            return;
        auto roll = [](uint32_t n) { return static_cast<uint32_t>(g_rng() % n); };
        auto span = [&](float lo, float hi) { return lo + (hi - lo) * static_cast<float>(roll(1000001u)) / 1000000.0f; };
        auto put8 = [](uint32_t at, uint32_t v) { g_ramA[at] = g_ramB[at] = static_cast<uint8_t>(v); };
        auto zero = [](uint32_t at, uint32_t size) { std::memset(g_ramA + at, 0, size), std::memset(g_ramB + at, 0, size); };
        auto vec = [&](uint32_t at, float size, float w) {
            for (uint32_t i = 0; i < 3u; ++i)
                setF32(at + 4u * i, span(-size, size));
            setF32(at + 12u, w);
        };
        const uint32_t self = kEmEsp + 0x400u * roll(4u);
        g_stepUnder = self;
        zero(self, 0x400u), zero(kEmRec, 0x2F0u);
        Mat4f m;
        for (uint32_t at : {self + 0x50u, self + 0xB0u, kEmAnchor + 0x80u})
            randomTrs(m), setMat4f(at, m);
        vec(self + 0x20u, 2.0f, 1.0f), vec(self + 0x30u, 3.0f, 1.0f), vec(self + 0x40u, 20.0f, 1.0f);
        setU32(self + 0x90u, roll(2u)); // its world matrix built or not
        setU32(self + 0x110u, kEmRec);
        setU32(kEmRec + 4u, roll(4u) ? 0u : 0x2000u);
        put8(self + 0x11Du, roll(2u));
        put8(kEmRec + 0x197u, roll(3u) != 0u);
        // the light
        put8(self + 0x2CAu, roll(2u)), put8(self + 0x2CBu, roll(256u)), put8(self + 0x2CCu, roll(256u)), put8(self + 0x2CDu, roll(3u) != 0u);
        setU32(self + 0x2B0u, static_cast<uint32_t>(g_rng())), setU32(self + 0x2B4u, static_cast<uint32_t>(g_rng()));
        if (fn.address == kStepLight)
        {
            vec(self + 0x2F0u, 5.0f, roll(2u) ? 1.0f : 0.0f), vec(self + 0x300u, 3.1f, 1.0f), vec(self + 0x360u, 5.0f, 1.0f), vec(self + 0x370u, 5.0f, 1.0f);
            setU32(self + 0x350u, kEmAnchor);
            randomBytes(kStepLightData, 0x40u);
        }
        // the scrolls
        if (fn.address == kStepUv)
            for (uint32_t i = 0; i < 2u; ++i)
                setF32(self + 0x2B8u + 4u * i, span(-2.1f, 2.1f)), setF32(self + 0x2C0u + 4u * i, roll(4u) ? span(-0.6f, 0.6f) : 0.0f);
        if (fn.address == kStepScroll || fn.address == kStepChain)
            setF32(self + 0x2D8u, span(0.0f, 1.0f)), setF32(self + 0x2DCu, roll(4u) ? span(-0.4f, 0.4f) : 0.0f);
        // the chain
        if (fn.address == kStepChain)
        {
            const uint32_t points = 1u + roll(roll(4u) ? 12u : 30u);
            put8(self + 0x249u, wild && roll(16u) == 0u ? 0u : points);
            setU32(self + 0x2BCu, kStepPlaces), setU32(self + 0x2F0u, kStepSpeeds);
            float at[3] = {span(-20.0f, 20.0f), span(-5.0f, 5.0f), span(-20.0f, 20.0f)};
            for (uint32_t i = 0; i < 32u; ++i)
            {
                for (uint32_t c = 0; c < 3u; ++c)
                    at[c] += span(-0.4f, 0.4f), setF32(kStepPlaces + 16u * i + 4u * c, at[c]);
                setF32(kStepPlaces + 16u * i + 12u, 1.0f);
                vec(kStepSpeeds + 16u * i, 0.2f, roll(2u) ? 1.0f : 0.0f);
            }
            vec(self + 0x300u, 0.05f, 1.0f);
            setF32(self + 0x310u, roll(3u) ? span(0.1f, 0.8f) : 0.0f), setF32(self + 0x314u, span(0.0f, 0.5f)), setF32(self + 0x318u, span(0.5f, 1.0f));
            setF32(self + 0x31Cu, span(0.0f, 0.1f)), setF32(self + 0x320u, span(-0.5f, 0.5f)), setF32(self + 0x324u, span(-3.0f, 3.0f));
            setF32(self + 0x328u, span(-3.0f, 3.0f)), put8(self + 0x32Cu, roll(20u)), setF32(self + 0x330u, span(-3.1f, 3.1f));
            const bool built = roll(4u) != 0u; // the static wind: all 0 before its first use
            vec(0x61B6E0u, 0.1f, built ? 1.0f : 0.0f), setU32(0x61B6F0u, built);
        }
        static constexpr uint32_t kRotCases[6] = {0x147788u, 0x1477B0u, 0x1477D8u, 0x147810u, 0x147848u, 0x147880u};
        for (uint32_t k = 0; k < 6u; ++k)
            setU32(0x41EA00u + 4u * k, kRotCases[k]);
        for (uint32_t k = 0; k < 4u; ++k)
            setU32(0x3C3C90u + 4u * k, kSinPolynomial[k]);
        setBlendTables(false);
        setU32(kGuestMarker, static_cast<uint32_t>(g_rng()));
        static const float rates[] = {1.0f, 0.5f, 0.5f, 0.05f, 0.1f};
        setF32(0x741DC0u, rates[roll(5u)]), setF32(0x747A14u, roll(8u) ? 1.0f : span(0.2f, 2.0f));
        setU32(0x747A84u, (static_cast<uint32_t>(g_rng()) & ~0x20000u) | (roll(4u) ? 0u : 0x20000u));
        const bool fps60 = roll(2u) != 0u && (fn.flags & NativeFunction::kRateFix) == 0u; // (the chain's 60 rule: esp_rate_test.inc)
        kamite::game::rate::setFps60(fps60);
        ps2xSetPatchFlag("fps60", fps60);
        setGpr(call.ctx, 4, self);
        setGpr(call.ctx, 29, 0xF0000u + 0x20u * roll(64u));
        setGpr(call.ctx, 31, 0x00123450u);
    }
