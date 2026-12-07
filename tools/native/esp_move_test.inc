    // ---- Native 60 FPS, the effects' move pass: the particle step func_002FBED0 (game/effects/EspAnim.cpp) -----------
    // Included by shadow_test.cpp (its namespace). The whole tree under the original is recompiled code; only the debug
    // print 0x2D9F68 is a stub. KM_ESP=<esp.pool> (the kit's scripts/esp_pool.py: the cases' live particles by branch
    // signature, each with its definition and emitter): 7 of 8 calls start from a real one, then a few fields move so the
    // rare branches run too (modes, flags, curve keys, limits and the release around the frame, the matrices' dirty flags,
    // links, the rates, slow motion). Regime per call: 30 FPS or 60 FPS (the original's 13 hooks: copies below).
    void espWorldSlow(uint8_t *, R5900Context *ctx, PS2Runtime *) // km_fps60_effect_world_slow
    {
        uint32_t v1, a0;
        std::memcpy(&v1, &ctx->r[3], 4), std::memcpy(&a0, &ctx->r[4], 4);
        const int64_t v = static_cast<int32_t>((v1 | 0x20000u) & a0);
        std::memcpy(&ctx->r[3], &v, 8);
    }
    float espFadeRoot(float factor) { return factor > 0.0f ? std::sqrt(factor) : factor; }
    void espFadeRgb(uint8_t *, R5900Context *ctx, PS2Runtime *) // km_fps60_effect_fade_rgb
    {
        ctx->f[4] = espFadeRoot(ctx->f[4]);
        ctx->f[6] = espFadeRoot(ctx->f[6]);
        ctx->f[7] = espFadeRoot(ctx->f[7]);
        ctx->f[0] = ctx->f[0] * ctx->f[4];
    }
    void espFadeA(uint8_t *, R5900Context *ctx, PS2Runtime *) { ctx->f[3] = ctx->f[3] * espFadeRoot(ctx->f[5]); } // _fade_a

    struct PoolParticle
    {
        uint32_t magic, onEmitter;
        uint8_t esp[0x400], data[0x2F0], emitter[0x100];
    };
    const std::vector<PoolParticle> &espPool()
    {
        static const std::vector<PoolParticle> pool = [] {
            std::vector<PoolParticle> out;
            const char *path = std::getenv("KM_ESP");
            if (std::FILE *f = path ? std::fopen(path, "rb") : nullptr)
            {
                PoolParticle p;
                while (std::fread(&p, sizeof(p), 1, f) == 1 && p.magic == 0x5053454Bu)
                    out.push_back(p);
                std::fclose(f);
                std::printf("KM_ESP: %zu real particles\n", out.size());
            }
            return out;
        }();
        return pool;
    }
    constexpr uint32_t kEspStep = 0x2FBED0u, kEspFirst = 510u, kEspSlots = 0x61B7C0u + kEspFirst * 0x400u; // 4 slots, two mark words
    constexpr uint32_t kEspData = 0x40000u, kEspOwner = 0x44000u, kEspEmitter = 0x48000u, kEspPrev = 0x49000u, kEspNext = 0x4A000u,
                       kEspChild = 0x4B000u, kEspVtable = 0x44FAD0u;
    void setupEsp(const NativeFunction &fn, Call &call, bool wild, uint32_t)
    {
        if (fn.address != kEspStep)
            return;
        auto roll = [](uint32_t n) { return static_cast<uint32_t>(g_rng() % n); };
        auto unit = [&] { return static_cast<float>(roll(1000001u)) / 1000000.0f; };
        auto span = [&](float lo, float hi) { return lo + (hi - lo) * unit(); };
        const uint32_t self = kEspSlots + 0x400u * roll(4u);
        auto put8 = [](uint32_t at, uint32_t v) { g_ramA[at] = g_ramB[at] = static_cast<uint8_t>(v); };
        auto put16 = [&](uint32_t at, uint32_t v) { put8(at, v), put8(at + 1u, v >> 8); };
        auto block = [](uint32_t at, const uint8_t *from, uint32_t size) {
            std::memcpy(g_ramA + at, from, size), std::memcpy(g_ramB + at, from, size);
        };
        auto u32At = [](uint32_t at) { uint32_t v; std::memcpy(&v, g_ramA + at, 4); return v; };
        auto f32At = [](uint32_t at) { float v; std::memcpy(&v, g_ramA + at, 4); return v; };
        auto node = [&](uint32_t at) { // a cNode with an ordinary TRS
            static const uint8_t zeros[0x100] = {};
            block(at, zeros, 0x100u);
            for (uint32_t i = 0; i < 3u; ++i)
            {
                setF32(at + 0x20u + 4u * i, roll(8u) ? span(0.1f, 3.0f) : 1.0f);
                setF32(at + 0x30u + 4u * i, roll(4u) ? span(-3.1f, 3.1f) : 0.0f);
                setF32(at + 0x40u + 4u * i, span(-50.0f, 50.0f));
            }
            Mat4f m;
            randomTrs(m);
            setMat4f(at + 0x50u, m);
            randomTrs(m);
            setMat4f(at + 0xB0u, m);
        };
        // the particle, its definition and its emitter
        const auto &pool = espPool();
        bool onEmitter = roll(3u) == 0u;
        node(kEspEmitter);
        randomBytes(self, 0x400u);
        if (!pool.empty() && (roll(8u) != 0u || std::getenv("KM_ESP_PURE")))
        {
            const PoolParticle &p = pool[roll(static_cast<uint32_t>(pool.size()))];
            block(self, p.esp, 0x400u);
            block(kEspData, p.data, 0x2F0u);
            if (p.onEmitter)
                block(kEspEmitter, p.emitter, 0x100u), onEmitter = true;
        }
        else
        {
            node(self);
            for (uint32_t o = 0xF4u; o < 0x2C0u; o += 4u)
                setF32(self + o, roll(3u) ? span(-2.0f, 2.0f) : 0.0f);
            for (uint32_t o = 0; o < 0x2F0u; o += 4u)
                setF32(kEspData + o, roll(3u) ? span(-2.0f, 2.0f) : 0.0f);
            setU32(kEspData + 4u, 0u);
            setU32(self + 0x11Cu, static_cast<uint32_t>(g_rng()));
            put8(self + 0x15u, 0u);
            put16(self + 0x22Cu, 0u), put8(self + 0x24Cu, 0u), put16(self + 0x238u, roll(40u));
            setF32(self + 0x228u, 0.5f * static_cast<float>(roll(80u)));
            setF32(self + 0x234u, 0.5f * static_cast<float>(roll(80u)));
            setF32(self + 0x240u, 0.5f * static_cast<float>(roll(10u)));
            setF32(self + 0x130u, span(0.8f, 1.0f));
            put8(self + 0x140u, roll(3u)), put8(self + 0x187u, roll(2u));
            put8(self + 0x103u, roll(2u) ? 0xFFu : roll(8u));
        }
        const float time = f32At(self + 0x234u);
        const uint32_t frame = time >= 0.0f && time < 30000.0f ? static_cast<uint32_t>(time) : 0u;
        // the rare branches (KM_ESP_PURE=1: none, the real particles as they are)
        static const bool pure = std::getenv("KM_ESP_PURE") != nullptr;
        auto rare = [&](uint32_t n) { return !pure && roll(n) == 0u; };
        if (rare(4u))
            put8(self + 0x140u, roll(4u)); // the scale mode
        if (rare(4u))
            put8(self + 0x187u, roll(2u)); // the colour mode
        if (rare(4u))
            setU32(self + 0x11Cu, u32At(self + 0x11Cu) ^ (1u << roll(32u)));
        if (rare(4u))
        {
            static const uint32_t bits[] = {0x2000u, 0x800u, 0x400u, 0x200000u, 0x100000u, 0x200000u, 0x300000u, 0x202000u};
            setU32(kEspData + 4u, u32At(kEspData + 4u) ^ bits[roll(8u)]);
        }
        if (rare(4u))
            put8(kEspData + 1u, g_ramA[kEspData + 1u] ^ 0x80u); // uniform
        if (rare(3u)) // curves: ordered keys
        {
            auto keys = [&](uint32_t at, uint32_t stride, uint32_t values, bool unitFirst) {
                float t = unitFirst ? 1.0f : 0.0f;
                for (uint32_t k = 0; k < 4u; ++k)
                {
                    setF32(at + stride * k, t);
                    t = roll(3u) == 0u ? 1.0f : t + span(0.05f, 0.5f);
                    for (uint32_t v = 0; v < values; ++v)
                        setF32(at + stride * k + 4u + 4u * v, span(0.0f, 1.5f));
                }
            };
            keys(self + 0x198u, 8u, 1u, roll(4u) == 0u);
            keys(self + 0x1B8u, 16u, 3u, roll(4u) == 0u);
            setF32(self + 0x208u, roll(8u) ? 0.0f : span(-1.0f, 1.0f));
            put8(self + 0x185u, roll(4u) ? 0u : roll(60u));
            put8(self + 0x186u, roll(256u));
            setU32(self + 0x20Cu, static_cast<uint32_t>(g_rng()));
            if (g_ramA[self + 0x140u] == 1u || (u32At(self + 0x11Cu) & 0x400000u))
                keys(self + 0x14Cu, 8u, 1u, false);
            put16(self + 0x238u, roll(8u) ? frame + roll(60u) : roll(2u) ? 0xFFFFu : frame);
        }
        if (g_ramA[self + 0x140u] == 0u && rare(2u)) // scale mode 0's limits, around the scale
            for (uint32_t i = 0; i < 2u; ++i)
            {
                setF32(self + 0x144u + 8u * i, roll(4u) ? span(-0.3f, 0.3f) : 0.0f);
                setF32(self + 0x148u + 8u * i, roll(4u) ? f32At(self + 0x20u + 4u * i) + span(-0.2f, 0.2f) : 0.0f);
            }
        if (rare(8u))
            for (uint32_t o = 0x15Cu; o < 0x168u; o += 2u)
                put16(self + o, o < 0x160u ? roll(300u) : o < 0x164u ? roll(0x200u) - 0x100u : roll(0x900u) - 0x480u);
        if (rare(16u))
            put16(self + 0x22Cu, roll(40u)); // the end frame
        if (rare(16u))
            put8(self + 0x24Cu, 1u + roll(30u)), setF32(self + 0x250u, 0.5f * static_cast<float>(roll(60u)));
        if (rare(16u))
            put16(self + 0x238u, frame + roll(3u)); // at its limit
        if (rare(6u))
            setF32(self + 0x194u, span(0.0f, 0.012f)), setF32(self + 0x1D4u, span(0.0f, 0.01f)); // about to die
        if (rare(6u))
            setU32(kEspData + 0x2C0u, roll(8u) ? frame + roll(4u) - 1u : static_cast<uint32_t>(g_rng())), setU32(kEspData + 0x2C4u, roll(3u));
        if (rare(8u))
            setF32(self + 0x1A8u + 4u * roll(4u), roll(4u) ? span(0.0f, 1.3f) : -0.5f);
        if (rare(6u))
            put16(self + 0x230u, roll(2u) ? u32At(self + 0x22Eu & ~3u) >> 16 : frame); // keyPrev
        if (rare(8u))
            setF32(self + 0x20u + 4u * roll(3u), 0.0f);
        // links, the release
        setU32(self + 0x110u, kEspData);
        setU32(self + 0xF0u, kEspVtable);
        setU32(self + 0x114u, roll(3u) ? kEspOwner : 0u);
        setU32(kEspOwner + 0x250u, roll(16u) ? static_cast<uint32_t>(g_rng()) & 0x7FFFFFFFu : 0x80000000u);
        setU32(self + 4u, onEmitter ? kEspEmitter : 0u);
        setU32(self + 8u, 0u);
        const bool prev = onEmitter && roll(2u), next = onEmitter && roll(2u);
        setU32(self + 0xCu, prev ? kEspPrev : 0u), setU32(self + 0x10u, next ? kEspNext : 0u);
        randomBytes(kEspPrev, 0x20u), randomBytes(kEspNext, 0x20u);
        setU32(kEspEmitter + 4u, 0u), setU32(kEspEmitter + 8u, prev ? kEspPrev : self);
        if (onEmitter && roll(2u))
        {
            put8(self + 0x103u, roll(2u) ? frame : frame + roll(3u));
            if (roll(8u))
                setU32(self + 0x11Cu, u32At(self + 0x11Cu) & ~0x108000u);
        }
        for (uint32_t at : {self, kEspEmitter}) // the matrices' flags
            if (rare(2u))
                setU32(at + 0x90u, roll(4u) ? roll(2u) : roll(8u)), put8(at + 0x16u, roll(2u));
        // globals
        static const float rates[] = {1.0f, 0.5f, 0.5f, 0.05f, 0.025f, 0.1f};
        setF32(0x741DC0u, pure || roll(8u) ? rates[roll(6u)] : span(0.0f, 2.0f));
        setF32(0x747A14u, pure || roll(8u) ? 1.0f : span(0.2f, 2.0f));
        setU32(0x747A84u, (static_cast<uint32_t>(g_rng()) & ~0x20000u) | (roll(6u) ? 0u : 0x20000u));
        setU32(0x741DB8u, roll(2u));
        setU32(0x71B840u, static_cast<uint32_t>(g_rng()) & static_cast<uint32_t>(g_rng()));
        for (uint32_t w = 15u; w < 17u; ++w)
            setU32(0x71B840u + 4u * w, static_cast<uint32_t>(g_rng()) & static_cast<uint32_t>(g_rng()));
        static constexpr uint32_t kMethods[7] = {0x2FC9A8u, 0x2FCB88u, 0x2FCF88u, 0x2FD078u, 0x2FD530u, 0x2FD610u, 0x2FDD10u};
        for (uint32_t k = 0; k < 7u; ++k)
            setU32(kEspVtable + 0x48u + 8u * k, 0u), setU32(kEspVtable + 0x4Cu + 8u * k, kMethods[k]);
        static constexpr uint32_t kRotCases[6] = {0x147788u, 0x1477B0u, 0x1477D8u, 0x147810u, 0x147848u, 0x147880u};
        static constexpr uint32_t kEulerCases[6] = {0x147CF8u, 0x147DA0u, 0x147E5Cu, 0x147F14u, 0x147FB4u, 0x148070u};
        for (uint32_t k = 0; k < 6u; ++k)
            setU32(0x41EA00u + 4u * k, kRotCases[k]), setU32(0x41EA20u + 4u * k, kEulerCases[k]);
        for (uint32_t k = 0; k < 12u; ++k)
            setU32(0x3BF110u + 4u * k, kThetaTable[k]);
        for (uint32_t k = 0; k < 4u; ++k)
            setU32(0x3BF140u + 4u * k, kSinPolynomial[k]), setU32(0x3C3C90u + 4u * k, kSinPolynomial[k]);
        setBlendTables(false);
        setU32(0x45F024u, 1u);
        if (wild && !pure) // garbage where the native must decline or still agree
            switch (roll(8u))
            {
            case 0: put8(self + 0x187u, 2u + roll(3u)); break;
            case 1: // a child (the original detaches it when the particle dies: a particle on no emitter)
                setU32(self + 4u, 0u), setU32(self + 0xCu, 0u), setU32(self + 0x10u, 0u);
                node(kEspChild);
                setU32(kEspChild + 4u, self), setU32(self + 8u, kEspChild);
                break;
            case 2: put8(self + 0x15u, 1u + roll(6u)), setU32(self + 0x90u, 0u), put8(self + 0x16u, 0u); break; // a rotation order
            case 3: setU32(kEspEmitter + 4u, kEspPrev), node(kEspPrev), setU32(kEspEmitter + 0x90u, 0u); break; // an emitter on a node
            default:
                for (uint32_t k = 0; k < 4u; ++k)
                    setU32((roll(4u) ? self + 0x20u + 4u * roll(0xA0u) : kEspData + 0x2A4u + 4u * roll(8u)) & ~3u, gameFloat());
                setU32(self + 0x110u, kEspData), setU32(self + 0xF0u, kEspVtable), setU32(self + 0x114u, 0u);
                break;
            }
        setGpr(call.ctx, 4, self);
        setGpr(call.ctx, 29, 0xF0000u + 0x10u * roll(64u));
        if (roll(8u))
            call.dueAt = 0;
        const bool fps60 = roll(2u) != 0u;
        if (fps60 && (fn.flags & NativeFunction::kRateFix)) // what the natives fix at 60 out (esp_rate_test.inc): no drag, no clock's
        {                                                   // fade, rates whose halves are whole hundredths, one rate for all
            static const float halves[] = {0.5f, 0.5f, 0.05f, 0.1f};
            const float now = halves[roll(4u)];
            setF32(0x741DC0u, now), setF32(0x747A14u, 1.0f);
            kamite::game::rate::setEffectSlowRate(now);
            for (uint32_t o : {0x228u, 0x234u, 0x240u, 0x250u}) // counters on the clock's hundredths
            {
                const float t = f32At(self + o);
                setF32(self + o, t >= 0.0f && t < 30000.0f ? std::floor(2.0f * t) * 0.5f : 0.0f);
            }
            setF32(self + 0x130u, 1.0f);
            for (uint32_t o = 0x1C8u; o < 0x1D8u; o += 4u)
                setU32(self + o, 0u);
        }
        kamite::game::rate::setFps60(fps60);
        ps2xSetPatchFlag("fps60", fps60);
    }
