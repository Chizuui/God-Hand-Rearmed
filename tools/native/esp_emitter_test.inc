    // ---- Native 60 FPS, the effects' move pass batch 2: the emitters (game/effects/espEmitter.cpp) --------------------
    // Included by shadow_test.cpp after esp_move_test.inc. func_003029C0 and the ring func_003041B8 on fibers. The recompiled
    // helpers run as they are; creating a particle (PullEsp, the emitter's slot 6, the particle's slots 3 and 10,
    // func_002FCD60) and the emitter's movement methods (slots 7-10) are stubs behind test vtables: each logs its target, its return
    // site and the arguments it takes, and folds the emitter's 0x260 bytes and the stack vectors it is given into a marker in
    // RAM, so every write before a call shows; they answer and touch the emitter by that marker (the same in every run).
    // KM_EMIT=<em.pool> (the kit's scripts/em_pool.py): real emitters, 7 of 8 calls.
    constexpr uint32_t kEmUpdate = 0x3029C0u, kEmRing = 0x3041B8u;
    constexpr uint32_t kEmSelf = 0x71B940u, kEmRec = 0x52000u, kEmOwner = 0x53000u, kEmAnchor = 0x54000u, kEmKids = 0x55000u,
                       kEmVt = 0x5A000u, kEmEspVt = 0x5A100u, kEmEsp = 0x69AFC0u, kEmStub = 0x00FFE000u; // + 0x10 x slot; + 0x100: the particle's
    uint32_t g_emitterUnder = 0u; // the emitter the stubs fold
    bool g_emitterTurns = false;  // esp_rate_test.inc: the methods leave the emitter alone, the 7th adds its speed here
    float g_emitterTurn = 0.0f;
    void emLog(uint8_t *rdram, R5900Context *ctx, int ints)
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
        for (uint32_t o = 0; o < 0x260u; o += 4u)
        {
            uint32_t w;
            std::memcpy(&w, rdram + g_emitterUnder + o, 4);
            m = (m ^ w) * 16777619u;
        }
        std::memcpy(rdram + kGuestMarker, &m, 4);
    }
    uint32_t emMarker(const uint8_t *rdram)
    {
        uint32_t m;
        std::memcpy(&m, rdram + kGuestMarker, 4);
        return m >> 8;
    }
    void stubPullEsp(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        emLog(rdram, ctx, 1);
        const uint32_t pick = emMarker(rdram), esp = pick % 5u == 0u ? 0u : kEmEsp + 0x400u * (pick % 4u);
        if (esp != 0u)
        {
            std::memset(rdram + esp, 0, 0x400);
            const uint32_t vt = kEmEspVt;
            std::memcpy(rdram + esp + 0xF0u, &vt, 4);
            rdram[esp + 0x103u] = static_cast<uint8_t>(pick % 3u == 0u ? 0u : pick % 3u == 1u ? 0xFFu : 4u);
        }
        setGpr(*ctx, 2, esp);
        stubFinish(ctx);
    }
    template <int Ints>
    void stubEmMethod(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
    {
        emLog(rdram, ctx, Ints);
        const uint32_t pick = emMarker(rdram), target = ctx->pc;
        if (g_emitterTurns)
        {
            float spin;
            std::memcpy(&spin, rdram + g_emitterUnder + 0x128u, 4);
            g_emitterTurn += target == kEmStub + 0x70u ? spin : 0.0f;
        }
        else if (target >= kEmStub && target < kEmStub + 0x100u) // the emitter's own: it turns, and may let go of its anchor
        {
            const float turn = static_cast<float>(pick % 600u) * 0.01f - 3.0f;
            std::memcpy(rdram + g_emitterUnder + 0x30u, &turn, 4);
            if (target == kEmStub + 0xA0u && pick % 4u == 0u)
                std::memset(rdram + g_emitterUnder + 0x104u, 0, 4);
        }
        setGpr(*ctx, 2, pick % 3u != 0u);
        stubFinish(ctx);
    }
    struct PoolEmitter
    {
        uint32_t magic, links, children;
        uint8_t em[0x260], rec[0x2F0], anchor[0xC0], owner[0xC0];
    };
    const std::vector<PoolEmitter> &emitterPool()
    {
        static const std::vector<PoolEmitter> pool = [] {
            std::vector<PoolEmitter> out;
            const char *path = std::getenv("KM_EMIT");
            if (std::FILE *f = path ? std::fopen(path, "rb") : nullptr)
            {
                PoolEmitter p;
                while (std::fread(&p, sizeof(p), 1, f) == 1 && p.magic == 0x544D454Bu)
                    out.push_back(p);
                std::fclose(f);
                std::printf("KM_EMIT: %zu real emitters\n", out.size());
            }
            return out;
        }();
        return pool;
    }
    void setupEmitter(const NativeFunction &fn, Call &call, bool wild, uint32_t)
    {
        if (fn.address != kEmUpdate && fn.address != kEmRing)
            return;
        const bool ring = fn.address == kEmRing;
        static const bool pure = std::getenv("KM_ESP_PURE") != nullptr;
        auto roll = [](uint32_t n) { return static_cast<uint32_t>(g_rng() % n); };
        auto rare = [&](uint32_t n) { return !pure && roll(n) == 0u; };
        auto span = [&](float lo, float hi) { return lo + (hi - lo) * static_cast<float>(roll(1000001u)) / 1000000.0f; };
        auto put8 = [](uint32_t at, uint32_t v) { g_ramA[at] = g_ramB[at] = static_cast<uint8_t>(v); };
        auto put16 = [&](uint32_t at, uint32_t v) { put8(at, v), put8(at + 1u, v >> 8); };
        auto block = [](uint32_t at, const uint8_t *from, uint32_t size) { std::memcpy(g_ramA + at, from, size), std::memcpy(g_ramB + at, from, size); };
        auto u32At = [](uint32_t at) { uint32_t v; std::memcpy(&v, g_ramA + at, 4); return v; };
        const uint32_t self = kEmSelf + 0x260u * roll(4u);
        g_emitterUnder = self;
        Mat4f m;
        for (uint32_t at : {kEmOwner, kEmAnchor})
        {
            randomBytes(at, 0x300u);
            randomTrs(m);
            setMat4f(at + 0x80u, m);
        }
        const auto &pool = emitterPool();
        bool anchor = roll(3u) != 0u, owner = roll(3u) != 0u;
        uint32_t kids = roll(2u) ? 0u : roll(6u);
        static const uint8_t zeros[0x300] = {};
        if (!pool.empty() && (pure || roll(8u) != 0u))
        {
            const PoolEmitter &p = pool[roll(static_cast<uint32_t>(pool.size()))];
            block(self, p.em, 0x260u);
            block(kEmRec, p.rec, 0x2F0u);
            anchor = p.links & 1u, owner = p.links & 2u, kids = std::min(p.children, 12u);
            if (anchor)
                block(kEmAnchor, p.anchor, 0xC0u);
            if (owner)
                block(kEmOwner, p.owner, 0xC0u);
        }
        else
        {
            block(self, zeros, 0x260u);
            block(kEmRec, zeros, 0x2F0u);
            for (uint32_t i = 0; i < 3u; ++i)
            {
                setF32(self + 0x20u + 4u * i, span(0.2f, 2.0f));
                for (uint32_t o : {0x30u, 0x1B0u})
                    setF32(self + o + 4u * i, span(-3.1f, 3.1f));
                for (uint32_t o : {0x40u, 0x1C0u})
                    setF32(self + o + 4u * i, span(-20.0f, 20.0f));
            }
            randomTrs(m);
            setMat4f(self + 0x50u, m);
            randomTrs(m);
            setMat4f(self + 0xB0u, m);
            put8(kEmRec + 0xBCu, roll(4u)), put8(kEmRec + 0xBDu, roll(2u) ? 0u : roll(8u)), put8(kEmRec + 0x133u, roll(38u));
            setF32(self + 0x180u, 0.5f * static_cast<float>(roll(40u)));
            setF32(self + 0x228u, 0.5f * static_cast<float>(roll(40u)));
            setF32(self + 0x22Cu, 0.5f * static_cast<float>(roll(3u)));
            setF32(self + 0x17Cu, 0.5f * static_cast<float>(roll(5u)));
        }
        float time;
        std::memcpy(&time, g_ramA + self + 0x180u, 4);
        const uint32_t frame = time >= 0.0f && time < 30000.0f ? static_cast<uint32_t>(time) : 0u;
        if (rare(3u)) // the window round its time
            put16(self + 0x186u, frame - roll(3u) + 1u), put16(self + 0x188u, roll(3u) ? frame + roll(4u) : 0u);
        if (rare(4u))
            setU32(self + 0x114u, u32At(self + 0x114u) ^ (1u << (22u + roll(9u))));
        if (rare(4u))
            setU32(self + 0x118u, static_cast<uint32_t>(g_rng()));
        if (rare(4u))
        {
            static const uint32_t bits[] = {0x2000u, 0x40000u, 0x8000u, 0x400000u};
            setU32(kEmRec + 4u, u32At(kEmRec + 4u) ^ bits[roll(4u)]);
        }
        if (rare(8u))
            setU32(kEmRec, u32At(kEmRec) ^ 0x10000u), setU32(self + 0x220u, static_cast<uint32_t>(g_rng()));
        if (rare(12u))
            put8(kEmRec, g_ramA[kEmRec] ^ 0x80u); // moves by itself
        if (rare(8u))
            put8(kEmRec + 0x137u, roll(40u) - 20u); // the interval's ramp
        if (rare(4u))
            put8(kEmRec + 0xBCu, roll(6u) - 1u);
        if (rare(6u))
            put8(kEmRec + 0xBDu, roll(5u)), setF32(self + 0x17Cu, 0.5f * static_cast<float>(roll(5u)));
        if (rare(6u))
            setF32(self + 0x22Cu, span(0.0f, 1.2f));
        if (rare(12u))
            put16(self + 0x224u, frame + roll(4u)), setF32(self + 0x228u, time); // a life limit
        if (rare(2u))
            setU32(self + 0x90u, roll(4u) ? roll(2u) : roll(8u)), put8(self + 0x16u, roll(2u));
        if (ring || rare(8u))
        {
            for (uint32_t o : {0x240u, 0x244u, 0x248u, 0x24Cu, 0x1E0u})
                setF32(self + o, span(-2.0f, 2.0f));
            put8(self + 0x254u, roll(4u));
            setF32(kEmRec + 0x258u, roll(2u) ? span(0.0f, 2.0f) : 0.0f);
            put8(kEmRec + 0xBEu, roll(2u) ? 0xFFu : 3u);
        }
        // links
        setU32(self + 4u, 0u), setU32(self + 0xCu, 0u), setU32(self + 0x10u, 0u), setU32(self + 0xF0u, kEmVt);
        setU32(self + 0x100u, kEmRec), setU32(self + 0x104u, anchor ? kEmAnchor : 0u), setU32(self + 0x108u, owner ? kEmOwner : 0u);
        put8(self + 0x15u, 0u);
        put8(kEmOwner + 0x2F4u, roll(3u));
        setU32(kEmOwner + 0x250u, roll(8u) ? static_cast<uint32_t>(g_rng()) & 0x7FFFFFFFu : 0x80000000u);
        setU32(self + 8u, kids ? kEmKids : 0u);
        for (uint32_t i = 0; i < kids; ++i)
        {
            const uint32_t at = kEmKids + 0x100u * i;
            block(at, zeros, 0x100u);
            setU32(at + 4u, self), setU32(at + 0xCu, i ? at - 0x100u : 0u), setU32(at + 0x10u, i + 1u < kids ? at + 0x100u : 0u);
            setU32(at + 0x90u, roll(4u) ? roll(2u) : roll(8u));
        }
        for (uint32_t k = 0; k < 11u; ++k) // the vtables: {adjust, function}; now and then an adjust that isn't 0
        {
            setU32(kEmVt + 8u * k, roll(16u) ? 0u : 0xFFF0u), setU32(kEmVt + 8u * k + 4u, kEmStub + 0x10u * k);
            setU32(kEmEspVt + 8u * k, roll(16u) ? 0u : 0x10u), setU32(kEmEspVt + 8u * k + 4u, kEmStub + 0x100u + 0x10u * k);
        }
        // globals and the ELF's tables
        static const float rates[] = {1.0f, 0.5f, 0.5f, 0.05f, 0.025f, 0.1f};
        setF32(0x741DC0u, rates[roll(6u)]);
        setF32(0x747A14u, pure || roll(8u) ? 1.0f : span(0.2f, 2.0f));
        setU32(0x747A84u, (static_cast<uint32_t>(g_rng()) & ~0x20000u) | (roll(6u) ? 0u : 0x20000u));
        static constexpr uint32_t kRotCases[6] = {0x147788u, 0x1477B0u, 0x1477D8u, 0x147810u, 0x147848u, 0x147880u};
        static constexpr uint32_t kEulerCases[6] = {0x147CF8u, 0x147DA0u, 0x147E5Cu, 0x147F14u, 0x147FB4u, 0x148070u};
        for (uint32_t k = 0; k < 6u; ++k)
            setU32(0x41EA00u + 4u * k, kRotCases[k]), setU32(0x41EA20u + 4u * k, kEulerCases[k]);
        for (uint32_t k = 0; k < 4u; ++k)
            setU32(0x3C3C90u + 4u * k, kSinPolynomial[k]);
        setBlendTables(false);
        setU32(0x45F024u, 1u);
        if (rare(6u))
            put16(self + 0x18Au, roll(40u)); // the release counter
        if (rare(24u)) // a step past the whole delay (fast motion): placed by the emission test, not before
        {
            setF32(self + 0x180u, static_cast<float>(frame) + 0.5f), put16(self + 0x186u, frame + 1u), put16(self + 0x188u, 0u);
            setU32(self + 0x114u, u32At(self + 0x114u) & ~0x44800000u), setU32(self + 0x118u, 0u), put16(self + 0x224u, 0u);
            setU32(kEmRec + 4u, u32At(kEmRec + 4u) & ~0x2000u);
            setF32(0x741DC0u, 1.0f), setF32(0x747A14u, 1.9f);
        }
        for (uint32_t w = 0; w < 8u; ++w)
            setU32(0x741960u + 4u * w, static_cast<uint32_t>(g_rng()) & static_cast<uint32_t>(g_rng()));
        setU32(kGuestMarker, static_cast<uint32_t>(g_rng()));
        if (wild && !pure)
            switch (roll(6u))
            {
            case 0: put8(self + 0x15u, 1u + roll(5u)), setU32(self + 0x90u, 0u), put8(self + 0x16u, 0u); break; // a rotation order
            case 1: setF32(self + 0x1B0u + 4u * roll(3u), 1.0e30f); break; // an angle past the host's range
            case 2: setU32(kEmKids + 8u, kids ? kEmKids + 0x900u : 0u); block(kEmKids + 0x900u, zeros, 0x100u); break; // a grandchild
            case 3: setU32(kEmAnchor + 0x80u + 4u * roll(16u), gameFloat()); break;
            default: setU32((self + 0x180u + 4u * roll(0x30u)) & ~3u, gameFloat()), setU32(self + 0x100u, kEmRec); break;
            }
        if (pure) // setupBatch1's broken vf0 (a decline) out: a decline is the real emitter's
        {
            const float vf0[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            std::memcpy(&call.ctx.vu0_vf[0], vf0, 16);
        }
        setGpr(call.ctx, 4, self);
        setGpr(call.ctx, 29, 0xF0000u + 0x10u * roll(64u));
        const bool fps60 = roll(2u) != 0u && (fn.flags & NativeFunction::kRateFix) == 0u; // (the 60 rules: esp_rate_test.inc)
        kamite::game::rate::setFps60(fps60);
        ps2xSetPatchFlag("fps60", fps60);
    }
    void addEmitterStubs()
    {
        g_callees.push_back({0x2FAA88u, &stubPullEsp});
        g_callees.push_back({0x2FCD60u, &stubEmMethod<1>});
        for (uint32_t k = 0; k < 11u; ++k)
        {
            g_callees.push_back({kEmStub + 0x10u * k, k == 6u ? &stubEmMethod<2> : &stubEmMethod<1>});
            g_callees.push_back({kEmStub + 0x100u + 0x10u * k, k == 3u ? &stubEmMethod<2> : &stubEmMethod<1>});
        }
    }
    // cNode_clearActiveRecursive's jal to itself is a goto in the recompiled code: its inner `jr ra` leaves pc = 0x2B63C4 and
    // every host frame unwinds; in the game the scheduler goes on from there, one dispatch (8 cycles) a frame. Here the
    // original is resumed the same way, charged as the PS2's code would be: 8 for each of those jals, nothing for a return.
    // Returns how often it was resumed. (The lockstep counts such a call as interrupted.)
    int resumeUnwound(uint8_t *ram, R5900Context *ctx)
    {
        int resumed = 0;
        for (; ctx->pc != 0x00123450u && resumed < 100000; ++resumed)
        {
            uint32_t best = 0u;
            SlotFunction f = nullptr;
            for (const auto &[address, slot] : g_callees)
                if (address <= ctx->pc && ctx->pc - address < 0x2000u && address >= best)
                    best = address, f = slot;
            for (const auto &[address, slot] : {std::pair<uint32_t, SlotFunction>{kEmUpdate, &func_003029C0_0x3029c0}})
                if (address <= ctx->pc && ctx->pc - address < 0x488u)
                    f = slot;
            if (!f)
                break;
            if (ctx->pc == 0x2B63C4u)
                g_rt->eeCheckpointDue(8u);
            f(ram, ctx, g_rt);
        }
        return resumed;
    }
