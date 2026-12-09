// The particle classes' own steps with a frame-rate rule (Native 60 FPS, the effects' move pass batch 3; claude/native-60-map.md
// "Effects' move pass, batch 3"): the effect light's, the scrolling textures', the trails' and esp31's chain. Each runs the base step
// (func_002FBED0, EspAnim.cpp) and adds its own. From the decomp's C, func_002F5BF8 from the disassembly
// (tools/native/sources.csv), the decomp's names. They run on fibers (guest_call.h): every callee is a guest call at the
// original's place.
//
// Frame-rate lines are marked [fr]: at k = 1 they do nothing; at k > 1 the spin and the scrolls are the fps60 patches of the
// recompiled functions (recomp/kamite.toml): a k-th an update (at 30 none of them knows slow motion). esp31's chain is fixed here
// (kRateFix: the shadow compares at 30): its springs, damp, wind and beat had no rate and ran twice as fast at 60. Now the 30 FPS
// frame's first update does the frame's work (the turn and the pull at the whole frame's rate, slowed as at 30) and every
// update moves the points a k-th of the frame's move; point 0 stays on the particle.

#include "kamite/game/effects/esp_node.h"
#include "kamite/game/guest_call.h"
#include "ps2_runtime_macros.h"

#include <cstring>

namespace kamite::game::effects
{
    namespace
    {
        using kamite::native::bitsFloat;
        using kamite::native::floatBits;
        using kamite::native::NativeFunction;
        using kamite::native::Ra;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;
        using kamite::native::Vec4;

        constexpr uint32_t kBaseStep = 0x2FBED0u, kAdvanceScroll = 0x2EC310u, kChainStep = 0x2F5BF8u;
        constexpr uint32_t kAdjustTheta = 0x1F7D48u, kSin = 0x1F7EF0u, kCos = 0x1F7FB8u, kLength = 0x1F7DF8u;
        constexpr uint32_t kMtxInitRotVec = 0x147728u, kApplyMatrix = 0x30A2B0u, kScaleVector = 0x30A4E8u;
        constexpr uint32_t kSetTranslation = 0x2B6288u, kWorldPos = 0x2B6160u; // cNode_setLocalTranslation, StoreVecFromFieldB0_2B6160
        constexpr uint32_t kGetLight = 0x2D9038u, kDelLight = 0x2D9158u, kSetLight = 0x2D90B0u, kWorldLight = 0x604700u; // cWorldLight_*
        constexpr uint32_t kEffectRate = 0x741DC0u, kGameRate = 0x747A14u, kFlags5E4 = 0x747A84u, kSlowmo = 0x20000u;
        constexpr uint32_t kRec = 0x110u, kRecPause = 0x2000u;

        template <class Env>
        struct Step
        {
            Env &env;
            R5900Context *ctx;
            uint32_t self, at;  // the particle: guest address, RAM offset
            uint32_t sp, spRam; // the frame

            float f(uint32_t o) const { return bitsFloat(ee::read32(env, at + o)); }
            void setF(uint32_t o, float v) { ee::write32(env, at + o, floatBits(v)); }
            uint32_t word(uint32_t o) const { return ee::read32(env, at + o); }
            uint8_t byte(uint32_t o) const { return env.at(at + o, 1u)[0]; }
            float at_(uint32_t o) const { return bitsFloat(ee::read32(env, o)); }
            uint32_t guest(uint32_t target, Ra ra, std::initializer_list<uint32_t> args, int floats = 0)
            {
                call(env, ctx, target, ra, args, floats);
                return ee::u32(ctx, ee::v0);
            }
            float guestF(uint32_t target, Ra ra, std::initializer_list<uint32_t> args, float f12)
            {
                ctx->f[12] = f12;
                call(env, ctx, target, ra, args, 1);
                return ctx->f[0];
            }
            // VU0: a quad of RAM; xyz of a + b / a - b / a x s (w of a)
            Vec4 q(uint32_t o) const { return ee::read128(env, o); }
            void setQ(uint32_t o, Vec4 v) { ee::write128(env, o, v); }
            static Vec4 add(Vec4 a, Vec4 b) { return kamite::native::blend<7>(a, Vec4{PS2_VADD(a.v, b.v)}); }
            static Vec4 sub(Vec4 a, Vec4 b) { return kamite::native::blend<7>(a, Vec4{PS2_VSUB(a.v, b.v)}); }
            static Vec4 scale(Vec4 a, float s) { return kamite::native::blend<7>(a, Vec4{PS2_VMUL(a.v, kamite::native::splat(s).v)}); }
            void copyXyz(uint32_t to, uint32_t from) // lwc1 / swc1 x 3, unless it is the same vector
            {
                if (to != from)
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        ee::write32(env, to + i, ee::read32(env, from + i));
            }

            // ---- func_002E7E10: the effect light (esp05) ----
            void func_002E7E10()
            {
                guest(kBaseStep, Ra{0x2E7E2Cu}, {self});
                if (byte(0x2CAu) != 0u) // it turns about its owner's world place
                {
                    setQ(spRam, q(at + 0x2F0u));
                    const uint32_t light = guest(kGetLight, Ra{0x2E7E54u}, {kWorldLight, half(0x2B2u), word(0x2B4u)});
                    if (light == 0u)
                        return;
                    float turn = FPU_MUL_S(FPU_CVT_S_W(static_cast<int32_t>(byte(0x2CCu))), bitsFloat(0x3C8EFA35u)); // degrees
                    if (rate::k() > 1u)
                        turn = FPU_MUL_S(turn, share()); // [fr] km_fps60_effect_light_spin
                    setF(0x304u, guestF(kAdjustTheta, Ra{0x2E7E8Cu}, {}, FPU_ADD_S(f(0x304u), turn)));
                    guest(kMtxInitRotVec, Ra{0x2E7EA0u}, {self + 0x310u, self + 0x300u, 0u});
                    guest(kApplyMatrix, Ra{0x2E7EB0u}, {sp, self + 0x310u, sp});
                    const uint32_t owner = word(0x350u) & PS2_RAM_MASK;
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        ee::write32(env, spRam + 0x20u + i, ee::read32(env, owner + 0xB0u + i));
                    ee::write32(env, spRam + 0x2Cu, 0x3F800000u);
                    const Vec4 place = add(q(spRam + 0x20u), q(spRam));
                    setQ(spRam + 0x30u, place);
                    setQ(spRam + 0x10u, place);
                    copyXyz((light & PS2_RAM_MASK) + 0x10u, spRam + 0x10u);
                    guest(kSetTranslation, Ra{0x2E7F30u}, {self, sp});
                }
                else if (byte(0x2CDu) != 0u) // it goes with the particle
                {
                    guest(kWorldPos, Ra{0x2E7F4Cu}, {sp, self});
                    copyXyz(at + 0x370u, spRam);
                    guest(kDelLight, Ra{0x2E7F84u}, {kWorldLight, half(0x2B2u), word(0x2B4u)});
                    guest(kSetLight, Ra{0x2E7F90u}, {kWorldLight, self + 0x360u});
                }
            }

            // ---- UvScroll_step 0x2EA9F0 (esp08): u and v + their speeds, each folded back into -2 .. 2, then the base step ----
            void UvScroll_step()
            {
                constexpr uint32_t u = 0x2B8u, v = 0x2BCu, du = 0x2C0u, dv = 0x2C4u;
                const float wrap = 2.0f, minusWrap = -2.0f; // UV_WRAP
                setF(u, FPU_ADD_S(f(u), part(f(du)))); // [fr] km_fps60_uvscroll_u / _v
                setF(v, FPU_ADD_S(f(v), part(f(dv))));
                for (uint32_t o : {u, v})
                    if (less(wrap, f(o)))
                        setF(o, FPU_SUB_S(f(o), wrap));
                for (uint32_t o : {u, v})
                    if (less(f(o), minusWrap))
                        setF(o, FPU_ADD_S(f(o), wrap));
                guest(kBaseStep, Ra{0x2EAA98u}, {self});
            }

            // ---- ScrollObj_advanceScroll 0x2EC310 (the trails): the base step, then the scroll + its speed, wrapped into 0 .. 1 ----
            void ScrollObj_advanceScroll()
            {
                constexpr uint32_t scroll = 0x2D8u;
                const float one = 1.0f, zero = 0.0f;
                guest(kBaseStep, Ra{0x2EC324u}, {self});
                const float speed = f(0x2DCu);
                if (equal(speed, zero))
                    return;
                setF(scroll, FPU_ADD_S(f(scroll), part(speed))); // [fr] km_fps60_scrollobj
                if (less(one, f(scroll)))
                    setF(scroll, FPU_SUB_S(f(scroll), one));
                if (less(f(scroll), zero))
                    setF(scroll, FPU_ADD_S(f(scroll), one));
            }

            // ---- func_002F5BF8 (esp31): a trail whose points hang on one another ----
            // +0x249 points (s8), +0x2BC their places, +0x2F0 their speeds, +0x300 the pull, +0x310 the longest link (0: any), +0x314 the
            // links' spring, +0x318 the damp, +0x31C the wind's strength, +0x320 its beat, +0x324 / 8 the turn (y, z), +0x32C how many
            // points it moves (record +0x197: at all), +0x330 its phase.
            static constexpr uint32_t kWind = 0x61B6E0u, kWindSet = 0x61B6F0u; // a static vector and its "constructed" word
            uint32_t place(int32_t i) const { return (word(0x2BCu) & PS2_RAM_MASK) + 16u * static_cast<uint32_t>(i); }
            uint32_t speed(int32_t i) const { return (word(0x2F0u) & PS2_RAM_MASK) + 16u * static_cast<uint32_t>(i); }
            int32_t points() const { return static_cast<int8_t>(byte(0x249u)); }
            bool worldSlow() const { return (ee::read32(env, kFlags5E4) & kSlowmo) != 0u; }
            bool clocked() const
            {
                const uint32_t rec = word(kRec) & PS2_RAM_MASK;
                return ((ee::read32(env, rec + 4u) & kRecPause) == 0u && (byte(0x11Du) & 1u) != 0u) || worldSlow();
            }
            float frameRate() const // a 30 FPS frame's (clocked() only)
            {
                float effect = at_(kEffectRate);
                if (rate::k() > 1u) // [fr]
                    effect = FPU_MUL_S(rate::effectSlowRate(), static_cast<float>(rate::k()));
                return FPU_MUL_S(effect, at_(kGameRate));
            }
            bool gusts(int32_t i) const { return env.at((word(kRec) & PS2_RAM_MASK) + 0x197u, 1u)[0] != 0u && i < static_cast<int32_t>(byte(0x32Cu)); }
            void func_002F5BF8()
            {
                guest(kAdvanceScroll, Ra{0x2F5C30u}, {self});
                const Vec4 vf0 = ee::vf(ctx, 0);
                if (!tick(env)) // [fr] the frame's later updates
                {
                    if (points() > 1 && gusts(1))
                        turnAndWind(vf0); // as on the first: the static wind is every chain's
                    movePoints(false);
                    return;
                }
                const float phase = FPU_ADD_S(f(0x330u), f(0x320u));
                setF(0x330u, phase);
                setF(0x330u, guestF(kAdjustTheta, Ra{0x2F5C50u}, {}, phase));
                turnAndWind(vf0);
                setQ(spRam + 0x50u, q(at + 0x300u));
                if (clocked())
                    guestF(kScaleVector, Ra{0x2F5DACu}, {sp + 0x50u, sp + 0x50u}, frameRate());
                guest(kApplyMatrix, Ra{0x2F5DBCu}, {sp + 0x50u, sp, sp + 0x50u});
                pullLinks(vf0);
                movePoints(true);
            }
            // the turn's matrix (sp) and the wind through it
            void turnAndWind(Vec4 vf0)
            {
                setQ(spRam + 0x40u, vf0);
                ee::write32(env, spRam + 0x44u, word(0x324u));
                ee::write32(env, spRam + 0x48u, word(0x328u));
                ee::write32(env, spRam + 0x40u, 0u);
                if (clocked())
                    guestF(kScaleVector, Ra{0x2F5CCCu}, {sp + 0x40u, sp + 0x40u}, frameRate());
                guest(kMtxInitRotVec, Ra{0x2F5CDCu}, {sp, sp + 0x40u, 4u});
                if (ee::read32(env, kWindSet) == 0u)
                {
                    setQ(kWind, vf0);
                    ee::write32(env, kWindSet, 1u);
                }
                const float x = guestF(kSin, Ra{0x2F5D04u}, {}, f(0x330u));
                ee::write32(env, kWind, floatBits(FPU_MUL_S(f(0x31Cu), x)));
                const float z = guestF(kCos, Ra{0x2F5D28u}, {}, FPU_MUL_S(f(0x330u), bitsFloat(0x3FA66666u)));
                ee::write32(env, kWind + 4u, 0u);
                ee::write32(env, kWind + 8u, floatBits(FPU_MUL_S(f(0x31Cu), z)));
                guest(kApplyMatrix, Ra{0x2F5D48u}, {kWind, sp, kWind});
            }
            void pullLinks(Vec4 vf0)
            {
                // each point drawn to the one before it, from the end
                for (int32_t i = points() - 1; i > 0;)
                {
                    const Vec4 link = sub(q(place(i - 1)), q(place(i)));
                    setQ(spRam + 0x70u, link);
                    setQ(spRam + 0x60u, link);
                    guestF(kScaleVector, Ra{0x2F5E14u}, {sp + 0x60u, sp + 0x60u}, f(0x314u));
                    setQ(speed(i), add(q(speed(i)), q(spRam + 0x60u)));
                    if (--i > 0)
                        backEdge(env);
                }
                // ... and to the one after it; a link past its length is cut to it, and the far point slowed
                for (int32_t i = 0; i < points() - 1;)
                {
                    const Vec4 link = sub(q(place(i + 1)), q(place(i)));
                    setQ(spRam + 0x60u, link);
                    setQ(spRam + 0x70u, vf0);
                    if (!equal(f(0x310u), bitsFloat(0u)))
                    {
                        const float length = guest0(kLength, Ra{0x2F5EB4u}, {sp + 0x60u});
                        if (less(f(0x310u), length))
                            cutLink(i, length, vf0);
                    }
                    guestF(kScaleVector, Ra{0x2F5FF4u}, {sp + 0x70u, sp + 0x60u}, f(0x314u));
                    setQ(speed(i), add(q(speed(i)), q(spRam + 0x70u)));
                    if (++i < points() - 1)
                        backEdge(env);
                }
            }
            // the wind (less from point to point), the pull and the damp (the frame's first update), the move; point 0 on the particle
            void movePoints(bool first)
            {
                float wind = 1.0f;
                for (int32_t i = 1; i < points();)
                {
                    if (gusts(i))
                    {
                        const Vec4 gust = scale(q(kWind), wind);
                        setQ(spRam + 0x70u, gust);
                        setQ(spRam + 0x60u, gust);
                        setQ(place(i), add(q(place(i)), partOf(gust)));
                        wind = FPU_MUL_S(wind, bitsFloat(0x3F7851ECu));
                    }
                    if (first)
                    {
                        setQ(speed(i), add(q(speed(i)), q(spRam + 0x50u)));
                        const uint32_t v = word(0x2F0u) + 16u * static_cast<uint32_t>(i);
                        guestF(kScaleVector, Ra{0x2F60E4u}, {v, v}, f(0x318u));
                    }
                    setQ(place(i), add(q(place(i)), partOf(q(speed(i)))));
                    if (++i < points())
                        backEdge(env);
                }
                guest(kWorldPos, Ra{0x2F6124u}, {sp + 0x60u, self});
                copyXyz(place(0), spRam + 0x60u);
            }
            void cutLink(int32_t i, float length, Vec4 vf0)
            {
                setQ(spRam + 0x60u, scale(q(spRam + 0x60u), ps2FpuDivide(ctx->fcr31, f(0x310u), length)));
                setQ(spRam + 0x80u, add(q(place(i)), q(spRam + 0x60u)));
                copyXyz(place(i + 1), spRam + 0x80u);
                setQ(spRam + 0x90u, vf0);
                setQ(spRam + 0x80u, sub(q(place(i + 1)), q(place(i))));
                copyXyz(spRam + 0x60u, spRam + 0x80u);
                const Vec4 spring = scale(q(spRam + 0x60u), f(0x314u)), slow = scale(spring, bitsFloat(0x3DCCCCCDu));
                setQ(spRam + 0x90u, spring);
                setQ(spRam + 0xA0u, slow);
                setQ(spRam + 0x80u, slow);
                setQ(speed(i + 1), sub(q(speed(i + 1)), slow));
            }

        private:
            uint32_t half(uint32_t o) const
            {
                uint16_t v;
                std::memcpy(&v, env.at(at + o, 2u), 2);
                return v;
            }
            float guest0(uint32_t target, Ra ra, std::initializer_list<uint32_t> args)
            {
                call(env, ctx, target, ra, args);
                return ctx->f[0];
            }
            static bool less(float a, float b) { return ee::fpuKey(floatBits(a)) < ee::fpuKey(floatBits(b)); }
            static bool equal(float a, float b) { return ee::fpuKey(floatBits(a)) == ee::fpuKey(floatBits(b)); }
            static float share() { return rate::perUpdate(); }                                             // [fr] 1 / k
            static Vec4 partOf(Vec4 move) { return rate::k() > 1u ? scale(move, share()) : move; }          // [fr]
            static float part(float speed) { return rate::k() > 1u ? FPU_MUL_S(speed, share()) : speed; } // [fr]
        };

        enum Kind
        {
            kLight,
            kUvScroll,
            kScroll,
            kChain
        };
        constexpr uint32_t kFrames[] = {0x80u, 0x10u, 0x20u, 0x150u}, kBytes[] = {0x380u, 0x2C8u, 0x2E0u, 0x334u};

        template <Kind K, class Env>
        bool run(Env &env, R5900Context *ctx)
        {
            const uint32_t self = ee::u32(ctx, ee::a0);
            uint32_t at, other;
            if ((self & 0xFu) != 0u || !recordAt(self, kBytes[K], at) || !ee::vf0Constant(ctx))
                return false;
            GuestFrame<Env> frame{env, ctx, kFrames[K]};
            if ((frame.entrySp & 0xFu) != 0u || !frame.fits(kFrames[K]))
                return false;
            Step<Env> s{env, ctx, self, at, frame.sp, frame.spRam};
            if (K == kLight && s.byte(0x2CAu) != 0u && ((s.word(0x350u) & 3u) != 0u || !recordAt(s.word(0x350u), 0xC0u, other)))
                return false;
            if (K == kChain)
            {
                const int32_t n = s.points();
                if (n < 1 || (s.word(kRec) & 3u) != 0u || !recordAt(s.word(kRec), 0x198u, other))
                    return false;
                for (uint32_t o : {0x2BCu, 0x2F0u})
                    if ((s.word(o) & 0xFu) != 0u || !recordAt(s.word(o), 16u * static_cast<uint32_t>(n), other))
                        return false;
            }
            frame.enter();
            if constexpr (K == kLight)
                s.func_002E7E10();
            else if constexpr (K == kUvScroll)
                s.UvScroll_step();
            else if constexpr (K == kScroll)
                s.ScrollObj_advanceScroll();
            else
                s.func_002F5BF8();
            return frame.leave();
        }
    }

    // Native 60 FPS family "esp_move" (EspAnim.cpp). Checked (Dec 7): K's replay of eccd961, 0 mismatches and 0 declined at 30 and
    // 60 (the light 3,081 calls compared, UvScroll_step 1,762, ScrollObj_advanceScroll 37,917, the chain 13,582); then the chain's
    // [fr] fix (kRateFix).
    void registerEspStepNatives()
    {
        auto add = [](const char *name, uint32_t address, uint32_t size, bool (*real)(RealEnv &, R5900Context *), bool (*shadow)(ShadowEnv &, R5900Context *)) {
            NativeFunction fn{name, address, "esp_move", true, real, shadow, nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kGuestCalls;
            fn.returns = 0u;
            fn.size = size;
            if (address == kChainStep)
                fn.flags |= NativeFunction::kRateFix;
            kamite::native::registerFunction(fn);
        };
        add("func_002E7E10", 0x2E7E10u, 0x198u, &guest::onFiber<&run<kLight, RealEnv>>, &run<kLight, ShadowEnv>);
        add("UvScroll_step", 0x2EA9F0u, 0xB4u, &guest::onFiber<&run<kUvScroll, RealEnv>>, &run<kUvScroll, ShadowEnv>);
        add("ScrollObj_advanceScroll", kAdvanceScroll, 0x84u, &guest::onFiber<&run<kScroll, RealEnv>>, &run<kScroll, ShadowEnv>);
        add("func_002F5BF8", kChainStep, 0x580u, &guest::onFiber<&run<kChain, RealEnv>>, &run<kChain, ShadowEnv>);
    }
}
