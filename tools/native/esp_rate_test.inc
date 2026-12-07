    // ---- The effects' 60 FPS rules the patches lack (kRateFix: EspAnim.cpp, espEmitter.cpp, esp_steps.cpp) --------------
    // Included by shadow_test.cpp after esp_emitter_test.inc. The recompiled originals at 30 (no patch) against the natives at 60,
    // both from one state over several 30 FPS frames: a particle's speed (drag) and colour (the clock's fade) at the end; an
    // emitter's births, each on the first update of the frame the 30 FPS one has it in, and how far a ring has turned. At the rates
    // the game slows to (the roulette 0.029, its moves 0.1 / 0.05; more that divide 1), with the world-slow flag or without
    // (then only what follows the clock by its own flag is slowed, at both rates).
    constexpr float kRateSlows[] = {0.029f, 0.05f, 0.1f, 0.2f, 0.5f};
    // MoveEffect's start (frame_patches.cpp effectRateForFlag): `rate` = what cEmManage_SetSpeedRate was given
    void rateRegime(uint8_t *ram, bool fps60, uint32_t counter, float rate)
    {
        kamite::game::rate::setFps60(fps60);
        ps2xSetPatchFlag("fps60", fps60);
        std::memcpy(ram + 0x7474A0u + 0x210u, &counter, 4);
        if (fps60)
        {
            uint32_t flags;
            std::memcpy(&flags, ram + 0x747A84u, 4);
            rate *= 0.5f;
            kamite::game::rate::setEffectSlowRate(rate);
            rate = flags & 0x20000u ? rate : 0.5f;
        }
        std::memcpy(ram + 0x741DC0u, &rate, 4);
    }
    bool rateNative(const NativeFunction &fn, const Call &call)
    {
        bool accepted = false;
        runFrom(call, [&](R5900Context *ctx) {
            kamite::native::RealEnv env{g_ramB, g_rt};
            accepted = kamite::native::runNative(fn, fn.runReal, env, ctx);
        });
        return accepted;
    }
    void checkParticleRate(const NativeFunction &fn, Recompiled recompiled, int calls)
    {
        int compared = 0, dragged = 0, faded = 0;
        for (int i = 0; i < calls; ++i)
        {
            Call call;
            setupCall(fn, call, false);
            call.dueAt = 0;
            auto roll = [](uint32_t n) { return static_cast<uint32_t>(g_rng() % n); };
            auto f = [](const uint8_t *ram, uint32_t at) { float v; std::memcpy(&v, ram + at, 4); return v; };
            auto put16 = [](uint32_t at, uint32_t v) { const uint16_t h = static_cast<uint16_t>(v); std::memcpy(g_ramA + at, &h, 2); };
            auto putF = [](uint32_t at, float v) { std::memcpy(g_ramA + at, &v, 4); };
            auto putU = [](uint32_t at, uint32_t v) { std::memcpy(g_ramA + at, &v, 4); };
            auto u = [](uint32_t at) { uint32_t v; std::memcpy(&v, g_ramA + at, 4); return v; };
            const uint32_t self = gpr32(&call.ctx, 4) & PS2_RAM_MASK;
            const bool slow = roll(2u) != 0u, follows = roll(2u) != 0u;
            // well into its fade, no end in sight, on a whole frame
            const uint32_t start = roll(4u), hold = roll(4u), frame = start + hold + 2u;
            putU(kEspData + 4u, u(kEspData + 4u) & ~0x302000u);
            putU(self + 0x11Cu, follows ? u(self + 0x11Cu) | 0x100u : u(self + 0x11Cu) & ~0x100u);
            putU(kEspData + 0x2C0u, start), putU(kEspData + 0x2C4u, hold);
            g_ramA[self + 0x187u] = 1u, g_ramA[self + 0x103u] = 0xFFu, g_ramA[self + 0x24Cu] = 0u;
            put16(self + 0x22Cu, 0u), put16(self + 0x238u, 0u), put16(self + 0x22Eu, frame), put16(self + 0x230u, frame);
            putF(self + 0x228u, static_cast<float>(frame)), putF(self + 0x234u, static_cast<float>(frame));
            for (uint32_t c = 0; c < 4u; ++c)
            {
                const float colour = 0.5f + 0.005f * static_cast<float>(roll(100u)), factor = 0.6f + 0.004f * static_cast<float>(roll(100u));
                putF(self + 0x188u + 4u * c, colour), putF(self + 0x1A8u + 4u * c, factor), putF(self + 0x1C8u + 4u * c, colour - colour * factor);
            }
            for (uint32_t c = 0; c < 3u; ++c)
                putF(self + 0x124u + 4u * c, static_cast<float>(roll(2001u)) * 0.001f - 1.0f), putF(self + 0x134u + 4u * c, roll(2u) ? 0.0f : static_cast<float>(roll(201u)) * 0.0005f - 0.05f);
            putF(self + 0x130u, 0.8f + 0.002f * static_cast<float>(roll(101u)));
            putF(0x747A14u, 1.0f);
            putU(0x747A84u, slow ? u(0x747A84u) | 0x20000u : u(0x747A84u) & ~0x20000u);
            const float rate = roll(3u) ? kRateSlows[roll(5u)] : 1.0f;
            const uint32_t counter = 0x1000u + 2u * roll(1000u);
            std::vector<uint8_t> input;
            saveRam(input, g_ramA);
            restoreRam(g_ramB, input);
            kamite::game::rate::setFps60(true);
            const uint32_t before = counter - 1u;
            std::memcpy(g_ramB + 0x7474A0u + 0x210u, &before, 4);
            kamite::game::rate::restartGrid(g_ramB); // `counter` is a first half
            constexpr int kFrames = 5;
            for (int n = 0; n < kFrames; ++n)
            {
                rateRegime(g_ramA, false, counter, rate);
                runFrom(call, [&](R5900Context *ctx) { recompiled(g_ramA, ctx, g_rt); });
            }
            bool accepted = true;
            for (int n = 0; n < 2 * kFrames && accepted; ++n)
            {
                rateRegime(g_ramB, true, counter + static_cast<uint32_t>(n), rate);
                accepted = rateNative(fn, call);
            }
            rateRegime(g_ramA, false, counter, rate);
            if (!accepted)
                continue;
            ++compared;
            for (uint32_t c = 0; c < 3u; ++c)
            {
                const float a = f(g_ramA, self + 0x124u + 4u * c), b = f(g_ramB, self + 0x124u + 4u * c);
                dragged += c == 0u;
                if (!(std::fabs(a - b) <= 1e-5f))
                {
                    char text[200];
                    std::snprintf(text, sizeof(text), "%s call %d: speed %u after %d frames %.6f at 30, %.6f at 60 (slow %d, follows %d, rate %.2f)", fn.name, i, c, kFrames, a, b, slow, follows, rate);
                    fail(text);
                }
            }
            for (uint32_t c = 0; c < 4u; ++c)
            {
                const float a = f(g_ramA, self + 0x188u + 4u * c), b = f(g_ramB, self + 0x188u + 4u * c);
                faded += c == 0u;
                if (!(std::fabs(a - b) <= 1e-5f))
                {
                    char text[200];
                    std::snprintf(text, sizeof(text), "%s call %d: colour %u after %d frames %.6f at 30, %.6f at 60 (slow %d, follows %d, rate %.2f)", fn.name, i, c, kFrames, a, b, slow, follows, rate);
                    fail(text);
                }
            }
        }
        resetRam();
        std::printf("%-26s rate fix: %d particles, 5 frames at 30 = 10 updates at 60 (%d speeds, %d colours)\n", fn.name, compared, dragged, faded);
    }
    void checkEmitterRate(const NativeFunction &fn, Recompiled recompiled, int calls)
    {
        const bool ring = fn.address == kEmRing;
        int compared = 0, births = 0, slowed = 0, lives = 0, turns = 0;
        for (int i = 0; i < calls; ++i)
        {
            Call call;
            setupCall(fn, call, false);
            call.dueAt = 0;
            auto roll = [](uint32_t n) { return static_cast<uint32_t>(g_rng() % n); };
            auto put16 = [](uint32_t at, uint32_t v) { const uint16_t h = static_cast<uint16_t>(v); std::memcpy(g_ramA + at, &h, 2); };
            auto putF = [](uint32_t at, float v) { std::memcpy(g_ramA + at, &v, 4); };
            auto putU = [](uint32_t at, uint32_t v) { std::memcpy(g_ramA + at, &v, 4); };
            const uint32_t self = gpr32(&call.ctx, 4) & PS2_RAM_MASK;
            const bool world = roll(3u) == 0u, follows = roll(3u) != 0u; // flags2 0x40: it doesn't follow the clock
            const float rate = roll(2u) ? kRateSlows[roll(5u)] : 1.0f;
            const bool slow = rate != 1.0f && (world || follows);
            const uint32_t delay = roll(slow ? 2u : 4u), life = roll(4u) ? 0u : 1u + roll(slow ? 2u : 8u);
            // a new emitter (func_00302790's counters), on nothing, without particles
            putF(self + 0x180u, 0.0f), putF(self + 0x228u, 0.0f), putF(self + 0x22Cu, 1.0f), putF(self + 0x17Cu, 0.0f);
            put16(self + 0x186u, delay), put16(self + 0x188u, roll(2u) ? delay + 1u + roll(6u) : 0u), put16(self + 0x224u, life);
            putU(self + 0x114u, 0u), putU(self + 0x118u, follows ? 0u : 0x40u), putU(self + 0x104u, 0u), putU(self + 0x108u, 0u), putU(self + 8u, 0u);
            putU(kEmRec, 0u), putU(kEmRec + 4u, 0u);
            g_ramA[kEmRec + 0xBCu] = static_cast<uint8_t>(1u + roll(3u)), g_ramA[kEmRec + 0xBDu] = static_cast<uint8_t>(roll(4u));
            g_ramA[kEmRec + 0x137u] = 0u;
            const float spin = static_cast<float>(roll(201u)) * 0.001f - 0.1f;
            putF(self + 0x128u, spin), putF(self + 0x12Cu, 0.0f), putF(self + 0x130u, 0.0f);
            putF(0x747A14u, 1.0f);
            uint32_t flags;
            std::memcpy(&flags, g_ramA + 0x747A84u, 4);
            putU(0x747A84u, world ? flags | 0x20000u : flags & ~0x20000u);
            std::vector<uint8_t> input;
            saveRam(input, g_ramA);
            restoreRam(g_ramB, input);
            g_emitterTurns = true;
            const int frames = slow ? static_cast<int>(static_cast<float>(delay + 1u) / rate) + 12 : 12;
            auto born = [] { return static_cast<int>(std::count_if(g_guestLog.begin(), g_guestLog.end(), [](const GuestCallLog &l) { return l.target == 0x2FAA88u; })); };
            std::vector<int> at30, at60; // the update of each birth (a burst counts once)
            g_emitterTurn = 0.0f;
            for (int n = 0; n < frames; ++n)
            {
                g_guestLog.clear();
                rateRegime(g_ramA, false, 0x1000u, rate);
                runFrom(call, [&](R5900Context *ctx) {
                    recompiled(g_ramA, ctx, g_rt);
                    if (!ring)
                        resumeUnwound(g_ramA, ctx);
                });
                if (born())
                    at30.push_back(n);
            }
            const float turn30 = g_emitterTurn;
            g_emitterTurn = 0.0f;
            bool accepted = true;
            for (int n = 0; n < 2 * frames && accepted; ++n)
            {
                g_guestLog.clear();
                rateRegime(g_ramB, true, 0x1000u, rate);
                accepted = rateNative(fn, call);
                if (born())
                    at60.push_back(n);
            }
            const float turn60 = g_emitterTurn;
            g_emitterTurns = false;
            rateRegime(g_ramA, false, 0x1000u, rate);
            if (!accepted)
                continue;
            ++compared;
            lives += life != 0u;
            bool same = at30.size() == at60.size();
            for (size_t n = 0; n < std::min(at30.size(), at60.size()); ++n)
                same &= at60[n] == 2 * at30[n], ++births; // the frame's first update
            slowed += slow && !at30.empty();
            if (ring)
                same &= std::fabs(turn30 - turn60) < 1e-4f * static_cast<float>(frames), turns += turn30 != 0.0f;
            if (!same)
            {
                std::string text = std::string(fn.name) + " call " + std::to_string(i) + " (rate " + std::to_string(rate) + (world ? ", world slow" : "") + (follows ? ", follows)" : ")") + ": births at 30 in frames";
                for (int n : at30)
                    text += " " + std::to_string(n);
                text += "; at 60 in updates";
                for (int n : at60)
                    text += " " + std::to_string(n);
                text += "; turned " + std::to_string(turn30) + " / " + std::to_string(turn60);
                fail(text.c_str());
            }
        }
        resetRam();
        std::printf("%-26s rate fix: %d emitters, %d births on their 30 FPS frame's first update (%d emitters in slow motion), %d with a life limit, %d turning rings\n",
                    fn.name, compared, births, slowed, lives, turns);
    }
    // esp31's chain: every point's place and speed, the phase and the scroll after each 30 FPS frame; on its first update point 0 on
    // the particle and (no link cut that frame) the others half of the way
    void checkChainRate(const NativeFunction &fn, Recompiled recompiled, int calls)
    {
        int compared = 0, places = 0, slowed = 0, cuts = 0, gusts = 0, halves = 0;
        for (int i = 0; i < calls; ++i)
        {
            Call call;
            setupCall(fn, call, false);
            call.dueAt = 0;
            auto roll = [](uint32_t n) { return static_cast<uint32_t>(g_rng() % n); };
            auto f = [](const uint8_t *ram, uint32_t at) { float v; std::memcpy(&v, ram + at, 4); return v; };
            auto putF = [](uint32_t at, float v) { std::memcpy(g_ramA + at, &v, 4); };
            auto putU = [](uint32_t at, uint32_t v) { std::memcpy(g_ramA + at, &v, 4); };
            const uint32_t self = gpr32(&call.ctx, 4) & PS2_RAM_MASK, points = g_ramA[self + 0x249u];
            const bool world = roll(3u) == 0u;
            const float rate = roll(2u) ? kRateSlows[roll(5u)] : 1.0f;
            uint32_t flags;
            std::memcpy(&flags, g_ramA + 0x747A84u, 4);
            putU(0x747A84u, world ? flags | 0x20000u : flags & ~0x20000u);
            putF(0x747A14u, roll(4u) ? 1.0f : 0.5f);
            putF(self + 0x314u, 0.05f + 0.002f * static_cast<float>(roll(101u))); // springs that don't blow up
            if (roll(2u))
                putF(self + 0x310u, 0.0f);
            std::memset(g_ramA + self + 4u, 0, 4); // on no emitter
            const float move[3] = {0.01f * static_cast<float>(roll(41u)) - 0.2f, 0.01f * static_cast<float>(roll(41u)) - 0.2f, 0.01f * static_cast<float>(roll(41u)) - 0.2f};
            const uint32_t counter = 0x1000u + 2u * roll(1000u), before = counter - 1u;
            std::vector<uint8_t> input;
            saveRam(input, g_ramA);
            restoreRam(g_ramB, input);
            kamite::game::rate::setFps60(true);
            std::memcpy(g_ramB + 0x7474A0u + 0x210u, &before, 4);
            kamite::game::rate::restartGrid(g_ramB); // `counter` is a first half
            g_stepMoves = true;
            bool accepted = true, same = true;
            std::string what;
            auto near = [&](const char *name, int frame, uint32_t n, float a, float b, float by) {
                if (same && !(std::fabs(a - b) <= by))
                {
                    char text[160];
                    std::snprintf(text, sizeof(text), "frame %d %s %u: %.6f at 30, %.6f at 60", frame, name, n, a, b);
                    same = false, what = text;
                }
            };
            const bool cut = f(g_ramA, self + 0x310u) != 0.0f;
            constexpr int kFrames = 5;
            std::vector<float> start(4u * points), middle(4u * points);
            for (int n = 0; n < kFrames && accepted; ++n)
            {
                std::memcpy(start.data(), g_ramA + kStepPlaces, 16u * points);
                std::copy(move, move + 3, g_stepMove);
                rateRegime(g_ramA, false, counter, rate);
                runFrom(call, [&](R5900Context *ctx) { recompiled(g_ramA, ctx, g_rt); });
                for (float &m : g_stepMove)
                    m *= 0.5f;
                for (uint32_t half = 0; half < 2u && accepted; ++half)
                {
                    rateRegime(g_ramB, true, counter + 2u * static_cast<uint32_t>(n) + half, rate);
                    std::memset(g_ramB + 0x61B6E0u, 0x3F, 12); // another chain's wind
                    accepted = rateNative(fn, call);
                    if (half == 0u)
                        std::memcpy(middle.data(), g_ramB + kStepPlaces, 16u * points);
                }
                if (!accepted)
                    break;
                for (uint32_t p = 0; p < points; ++p)
                    for (uint32_t c = 0; c < 4u; ++c)
                    {
                        const float end = f(g_ramA, kStepPlaces + 16u * p + 4u * c);
                        near("place", n, 4u * p + c, end, f(g_ramB, kStepPlaces + 16u * p + 4u * c), 2e-4f);
                        near("speed", n, 4u * p + c, f(g_ramA, kStepSpeeds + 16u * p + 4u * c), f(g_ramB, kStepSpeeds + 16u * p + 4u * c), 1e-4f);
                        if (!cut && (p != 0u || n != 0)) // (point 0's first place isn't the particle's)
                            near("halfway place", n, 4u * p + c, 0.5f * (start[4u * p + c] + end), middle[4u * p + c], 2e-4f), ++halves;
                        ++places;
                    }
                near("phase", n, 0u, f(g_ramA, self + 0x330u), f(g_ramB, self + 0x330u), 1e-5f);
                near("scroll", n, 0u, f(g_ramA, self + 0x2D8u), f(g_ramB, self + 0x2D8u), 1e-5f);
            }
            g_stepMoves = false;
            rateRegime(g_ramA, false, counter, rate);
            if (!accepted)
                continue;
            ++compared, slowed += rate != 1.0f, cuts += cut, gusts += g_ramA[kEmRec + 0x197u] != 0u;
            if (!same)
                fail((std::string(fn.name) + " call " + std::to_string(i) + " (rate " + std::to_string(rate) + (world ? ", world slow): " : "): ") + what).c_str());
        }
        resetRam();
        std::printf("%-26s rate fix: %d chains, each of 5 frames at 30 = its 2 updates at 60 (%d places, %d halfway; %d chains slowed, %d with a longest link, %d with wind)\n",
                    fn.name, compared, places, halves, slowed, cuts, gusts);
    }
    bool checkEffectRate(const NativeFunction &fn, Recompiled recompiled, int calls)
    {
        if (fn.address == kEspStep)
            return checkParticleRate(fn, recompiled, calls), true;
        if (fn.address == kEmUpdate || fn.address == kEmRing)
            return checkEmitterRate(fn, recompiled, calls), true;
        if (fn.address == kStepChain)
            return checkChainRate(fn, recompiled, calls), true;
        return false;
    }
