// Mode 0 phase handlers, group E, native (family "em_acts"; the decomp's src/cod/0023a950 .. 00245100): the enemies' guards,
// stuns, drops and reactions. Each is a step machine on the step byte (+0x2F6), one update a call, two steps a phase (an even
// step starts a motion and falls into the odd one that plays it). Most share one frame:
//
//     step 0: the motion's two records (a pair at an offset of the pack's table), the blend frames, then step 1
//     step 1: play the motion (moveMotion), the rate-free speed steps (addNullSpeed_Rotation / addNullSpeed, 1.0)
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing; at k > 1 they are what the fps60 hooks of the recompiled
// functions did (recomp/kamite.toml): the step stores the step hold reads (stepInto), the countdowns and the staggered think
// (handler.h countDown, exactLoad, guardLoad). A step store without a hook is a plain store. Timers on the speed rate (+0x600
// and the like) have no hook: they take the rate as the game does.

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kGetPlayer = 0x2DB6B0u;   // Getplayer()
        constexpr uint32_t kBlendFrames = 0x276468u; // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kRecover = 0x2705D8u;     // func_002705D8(self): the next action
        constexpr uint32_t kSetActive = 0x1351D8u;   // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kCollision = 0x462FC0u;   // D_00462FC0
        constexpr uint32_t kThinkClock = 0x7476B0u;  // D_007476B0: the 30 FPS frame count the staggered thinks read

        template <size_t N>
        KM_NATIVE_INLINE uint32_t group(const uint8_t (&table)[N], int32_t first, int32_t emNo)
        {
            const uint32_t i = static_cast<uint32_t>(emNo) - static_cast<uint32_t>(first);
            return i < N ? table[i] : 0u; // outside the table: group 0, the switch's default
        }

        template <class Env, uint32_t Frame>
        struct Act : Enemy<Env>
        {
            using E = Enemy<Env>;
            Act(Env &e, R5900Context *c) : E(e, c, Frame) {}

            bool begin() { return this->enter(view::cEm00Layout::size, Frame); }

            // cEm00's fields, read raw (the decomp's names in the comments)
            view::Field<Env, int16_t> i16(uint32_t offset) const { return this->template field<int16_t>(offset); }
            view::Field<Env, uint16_t> u16(uint32_t offset) const { return this->template field<uint16_t>(offset); }
            view::Field<Env, int32_t> i32(uint32_t offset) const { return this->template field<int32_t>(offset); }
            view::Field<Env, uint32_t> u32(uint32_t offset) const { return this->template field<uint32_t>(offset); }
            view::Field<Env, uint8_t> u8(uint32_t offset) const { return this->template field<uint8_t>(offset); }
            view::Field<Env, float> f32(uint32_t offset) const { return this->template field<float>(offset); }
            bool seq(uint32_t mask) const { return (static_cast<uint32_t>(this->em().seqFlags()) & mask) != 0u; }

            uint32_t step() const { return this->em().step(); }
            void setStep(uint8_t s) const { this->em().step() = s; } // a plain store
            void clear1864() const { u8(0x1864u) = uint8_t{0}; }
            void flags(int32_t orMask) const { this->em().emFlags() = this->em().emFlags() | orMask; }
            void flagsAnd(int32_t andMask) const { this->em().emFlags() = this->em().emFlags() & andMask; }
            void flags2Or(uint32_t m) const { this->em().emFlags2() = this->em().emFlags2() | m; }
            void flags2And(uint32_t m) const { this->em().emFlags2() = this->em().emFlags2() & m; }
            uint32_t blend(uint32_t ra) { return this->call(kBlendFrames, ra, {this->s()}) & 0xFFFFu; }
            void recover(uint32_t ra) { this->call(kRecover, ra, {this->s()}); }
            void active(uint32_t ra) { this->call(kSetActive, ra, {word(kCollision), this->s(), word(0u)}); }
            // The pair of records at `offset` / `offset + 4` of the pack, started as a motion
            void play(uint32_t ra, uint32_t offset, uint32_t n, uint32_t blendFrames, float start = 0.0f)
            {
                this->startMotion(ra, this->record(offset), this->record(offset + 4u), n, start, blendFrames);
            }
            void playFrom(uint32_t raBlend, uint32_t raMotion, uint32_t offset, uint32_t n, float start = 0.0f)
            {
                const uint32_t b = blend(raBlend);
                play(raMotion, offset, n, b, start);
            }
            void setPhase(uint8_t phase) const { this->setState(0, phase, 0, 0); } // mode 0, step 0
            uint32_t playerPos(uint32_t ra)
            {
                const uint32_t gene = this->call(kGetPlayer, ra, {});
                return static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u));
            }
            // The floor test of the falling enemies (marks 0x10 of func_00241EB0 and cEm00_stepDropToFloor): a line from the old
            // position (+0x490, half up) to the position (frame +0x30 / +0x40 / +0x50): ChkLine's hit sets the position's y.
            // (The original's compares of those addresses with the frame never hold.)
            bool dropLine(uint32_t ra)
            {
                constexpr uint32_t kA = 0x30u, kB = 0x40u, kC = 0x50u;
                this->setLocalVec(kA, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
                for (uint32_t i = 0; i < 12u; i += 4u)
                    this->template local<uint32_t>(kA + i) = this->u32(0x490u + i);
                const uint32_t pos = this->em().pos();
                for (uint32_t i = 0; i < 12u; i += 4u)
                    this->template local<uint32_t>(kB + i) = static_cast<uint32_t>(this->template mem<uint32_t>(pos + i));
                this->template local<float>(kA + 4u) = fadd(this->template local<float>(kA + 4u), 0.5f);
                for (const uint32_t o : {0x00u, 0x08u, 0x10u, 0x18u})
                    this->template local<uint32_t>(o) = 0u;
                this->template local<uint32_t>(0x20u) = 1u;
                if (this->call(0x131E10u, ra, {word(this->localAddress(kA)), word(this->localAddress(kB)), word(this->localAddress(kC)), word(0u), word(2u), word(0u), word(0u), word(0u)}) != 1u)
                    return false;
                this->template mem<float>(this->em().pos() + 4u) = this->template local<float>(kC + 4u);
                return true;
            }
            // D_007476B0 & 7 == the enemy's own slot (+0x17D0 & 7) [fr] km_fps60_think_*: at 60 FPS the update after the 30 FPS
            // frame's first never thinks (own slot + 1 is never the slot), the first reads the 30 FPS frame count
            bool thinkNow()
            {
                const uint32_t slot = this->u32(0x17D0u);
                uint32_t clock = this->template mem<uint32_t>(kThinkClock);
                if (rate::k() > 1u)
                    clock = this->held() ? slot + 1u : rate::frame30(this->env.ram);
                return (clock & 7u) == (slot & 7u);
            }
        };

        template <class Env, template <class> class Fn>
        bool act(Env &env, R5900Context *ctx)
        {
            Fn<Env> h(env, ctx);
            if (!h.begin())
                return false;
            h.run();
            return h.leave();
        }
        template <template <class> class Fn>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(
                handlerNative(name, address, size, "em_acts", true, &guest::onFiber<&act<RealEnv, Fn>>, &act<ShadowEnv, Fn>));
        }

#define EM_ACT(NAME, FRAME) \
    template <class Env> \
    struct NAME : Act<Env, FRAME> \
    { \
        using B = Act<Env, FRAME>; \
        using B::B; \
        void run(); \
    }; \
    template <class Env> \
    void NAME<Env>::run()

        // ================================================================================================================
        // The plain one-motion handlers: step 0 starts the pair at kRec (blend frames from the getter), step 1 plays it
        // ================================================================================================================
        // func_00244610: hidden from the collision, flag 0x10000; two events (0x200, 0x203) at the start; the end hands on
        EM_ACT(F244610, 0x30u)
        {
            this->active(0x244638u);
            this->flags(0x10000);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->playFrom(0x24466Cu, 0x244698u, 0x2494u, 3u);
                this->call(0x2606E8u, 0x2446A4u, {this->s(), word(0x200u)}); // func_002606E8(self, event)
                this->call(0x2606E8u, 0x2446B0u, {this->s(), word(0x203u)});
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (this->moveMotion(0x2446C4u))
                    this->recover(0x2446D4u);
                this->nullSpeeds(0x2446E8u, 0x2446F4u);
            }
        }

        // func_0023F970: one motion; the end hands on; at the motion's mark 1, when nothing is held (+0x6EC), Gene's weapon
        // (the object func_002DDAB0 finds near the enemy's position, radius 1.5) is taken
        EM_ACT(F23F970, 0x50u)
        {
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->playFrom(0x23F9C4u, 0x23F9E4u, 0x488u, 3u);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (this->moveMotion(0x23F9F8u))
                    this->recover(0x23FA08u);
                this->nullSpeeds(0x23FA1Cu, 0x23FA28u);
            }
            if (this->i32(0x6ECu) == 0 && this->seq(1u))
            {
                const uint32_t found = this->call(0x2DDAB0u, 0x23FA58u, {word(this->em().pos()), word(1u)}, {1.5f});
                if (found != 0u)
                    this->call(0x26AB20u, 0x23FA6Cu, {this->s(), word(found), word(this->template mem<uint16_t>(found + 0x2FEu))});
            }
        }

        // func_0023D410 / func_0023D568: the same pair for every enemy number (the decomp's switch arms are one); mark 8 sets the flag 0x4000
        EM_ACT(F23D410, 0x50u)
        {
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->clear1864();
                this->playFrom(0x23D4C0u, 0x23D4E0u, 0xC4Cu, 0xAu);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (this->moveMotion(0x23D4F4u))
                    this->setPhase(0x6Eu);
                this->nullSpeeds(0x23D520u, 0x23D52Cu);
            }
            if (this->seq(8u))
                this->flags(0x4000);
        }
        // step 1 goes on to 2 at the motion's end or at once when hit (+0x16EC); step 3 ends with func_0026EE40
        EM_ACT(F23D568, 0x50u)
        {
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->clear1864();
                this->playFrom(0x23D638u, 0x23D658u, 0xC2Cu, 0xAu);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (this->moveMotion(0x23D66Cu))
                    this->setStep(2);
                this->nullSpeeds(0x23D68Cu, 0x23D698u);
                if (this->i32(0x16ECu) > 0)
                    this->setStep(2);
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    this->playFrom(0x23D720u, 0x23D740u, 0xC34u, 0xAu);
                    this->nextStepInto(); // [fr]
                }
                if (this->moveMotion(0x23D754u))
                {
                    this->call(0x26EE40u, 0x23D768u, {this->s(), word(0u), word(0u)});
                    this->recover(0x23D770u);
                }
                else
                    this->nullSpeeds(0x23D78Cu, 0x23D798u);
            }
            if (this->seq(8u))
                this->flags(0x4000);
        }

        // func_0023A950: the stagger: a motion picked by the step arg (0: three at random), the end hands on; mark 1 calls func_00262750
        EM_ACT(F23A950, 0x50u)
        {
            this->flags(0x400);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                const uint32_t b = this->blend(0x23A9A0u);
                uint32_t offset = 0xC20u, second = 0xC24u;
                const uint32_t arg = this->u8(0x2F7u);
                if (arg == 2u)
                    second = 0xC28u;
                else if (arg != 1u)
                {
                    const uint32_t pick = this->irand(0x23A9C8u) % 3u;
                    offset = pick == 1u ? 0xC18u : pick == 2u ? 0xC20u : 0xC00u;
                    second = offset + 4u;
                }
                this->startMotion(0x23AA54u, this->record(offset), this->record(second), 3u, 0.0f, b);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (this->moveMotion(0x23AA68u))
                    this->recover(0x23AA78u);
                else
                    this->nullSpeeds(0x23AA90u, 0x23AA9Cu);
            }
            if (this->seq(1u))
                this->call(0x262750u, 0x23AAB4u, {this->s(), word(0u)});
        }

        // func_0023ADB8: the downed enemy (hp 0, flag 0x20000 and +0x617 set): a motion until the flag 0x20000000, then a second
        // that plays on; steps 4 / 5 replay it from frame 64
        EM_ACT(F23ADB8, 0x30u)
        {
            this->em().hitFlash() = 5.0f;
            this->active(0x23ADECu);
            this->flags(0x20000);
            this->u8(0x617u) = uint8_t{1};
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->clear1864();
                this->playFrom(0x23AE38u, 0x23AE64u, 0xBE8u, 0xAu);
                this->flagsAnd(~0x8002);
                this->nextStepInto(); // [fr]
                this->i16(0x54Au) = int16_t{0};
            }
            if (step <= 1u)
            {
                this->flags(0x400000);
                this->moveMotion(0x23AEB4u);
                this->nullSpeeds(0x23AEC0u, 0x23AECCu);
                if ((this->em().emFlags() & 0x20000000) != 0)
                    this->setStep(2);
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    this->playFrom(0x23AEF0u, 0x23AF1Cu, 0xBF0u, 3u);
                    this->nextStepInto(); // [fr]
                }
                this->moveMotion(0x23AF38u);
                this->nullSpeeds(0x23AF44u, 0x23AF50u);
            }
            else if (step <= 5u)
            {
                if (step == 4u)
                {
                    this->playFrom(0x23AF60u, 0x23AF90u, 0xBF0u, 0u, 64.0f);
                    this->nextStepInto(); // [fr]
                }
                this->moveMotion(0x23AFACu);
                this->nullSpeeds(0x23AFB8u, 0x23AFC4u);
            }
        }

        // func_0023AAD0: the healing guard: a motion (0xC08) until its end, then the same again while hp climbs one a frame to
        // its maximum, until Gene is close (+0x510 < 8, on the enemy's think), hit
        // (+0x16EC) or the motion ends with the timer (+0x5F0) down; then the stand-up (0xC10)
        EM_ACT(F23AAD0, 0x30u)
        {
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->clear1864();
                this->playFrom(0x23AB18u, 0x23AB44u, 0xC08u, 0xAu);
                this->em().emFlags() = (this->em().emFlags() | 0x8000) & ~2;
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->flags(0x400000);
                if (this->moveMotion(0x23AB80u))
                    this->setStep(static_cast<uint8_t>(this->step() + 1u));
                else
                    this->nullSpeeds(0x23AD00u, 0x23AD0Cu);
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    this->playFrom(0x23ABA0u, 0x23ABCCu, 0xC08u, 0xAu);
                    this->em().timerA() = 1;
                    this->nextStepInto(); // [fr]
                }
                const int32_t hp = this->i16(0x54Au), max = this->i16(0x548u);
                this->flags(0x400000);
                int32_t grown = hp + (this->held() ? 0 : 1); // [fr] km_rate_em_heal
                if (max < grown)
                    grown = max;
                this->i16(0x54Au) = static_cast<int16_t>(max <= grown ? max : grown);
                if (this->thinkNow()) // [fr] km_fps60_think_v0_v1
                {
                    this->flags2And(~0x8000000u);
                    const uint32_t pos = this->playerPos(0x23AC50u);
                    this->call(0x2A74E0u, 0x23AC60u, {this->s(), word(pos), word(1u)});
                    if (this->call(0x2A7CA0u, 0x23AC6Cu, {this->s(), word(this->self + 0x16A0u)}) != 0u)
                        this->flags2Or(0x8000000u);
                    if (flt(this->f32(0x510u), 8.0f))
                    {
                        this->em().timerA() = 0;
                        this->em().emFlags() = (this->em().emFlags() & ~0x8000) | 2;
                    }
                }
                if (this->i32(0x16ECu) != 0)
                    this->setStep(4);
                if (this->moveMotion(0x23ACD4u) && this->em().timerA() == 0)
                    this->setStep(4);
                this->nullSpeeds(0x23AD00u, 0x23AD0Cu);
            }
            else if (step <= 5u)
            {
                if (step == 4u)
                {
                    this->playFrom(0x23AD1Cu, 0x23AD48u, 0xC10u, 0xAu);
                    this->nextStepInto(); // [fr]
                }
                this->flags(0x400000);
                if (this->moveMotion(0x23AD6Cu))
                    this->recover(0x23AD7Cu);
                else
                    this->nullSpeeds(0x23AD94u, 0x23ADA0u);
            }
        }

        // ================================================================================================================
        // func_00241500: the held-up stagger (the motion by enemy number: kF241500Rec1), then a 60 frame wait
        // ================================================================================================================
        // the enemy number's groups (the switch's jump table 0x43C600), and each group's record pair
        constexpr uint8_t kF241500Group1[0x7d] = {1, 1, 0, 10, 10, 10, 10, 12, 7, 7, 9, 7, 7, 17, 17, 18, 0, 1, 4, 4, 1, 1, 7, 0, 4, 4, 4, 4, 4, 12, 19, 19, 19, 20, 10, 5, 17, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 2, 2, 2, 7, 7, 7, 4, 4, 0, 1, 4, 5, 4, 9, 13, 13, 6, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 14, 0, 0, 0, 15, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 17, 17, 17, 17, 17, 21, 21, 0, 8, 8, 0, 0, 0, 0, 3}; // first 0x202
        constexpr uint32_t kF241500Rec1[][2] = {
            {0x98u, 0x9Cu}, // g0 
            {0x648u, 0x64Cu}, // g1 
            {0x35CCu, 0x35D0u}, // g2 
            {0x25ACu, 0x25B0u}, // g3 
            {0x10A8u, 0x10ACu}, // g4 
            {0x3C88u, 0x3C8Cu}, // g5 
            {0x24ECu, 0x24F0u}, // g6 
            {0x828u, 0x82Cu}, // g7 
            {0x1FB0u, 0x1FB4u}, // g8 
            {0x1EACu, 0x1EB0u}, // g9 
            {0x1560u, 0x1564u}, // g10 
            {0x3A00u, 0x3A04u}, // g11 
            {0x3418u, 0x341Cu}, // g12 
            {0x18F0u, 0x18F4u}, // g13 
            {0x3038u, 0x303Cu}, // g14 
            {0x326Cu, 0x3270u}, // g15 
            {0x3724u, 0x3728u}, // g16 { int b = *(int *)(p + 0x304); cEm00 *h = *(cEm00 **)(p + 0x744); s1v = R; s0v = R; if (h != 0) { ForwardAnimParamPairByIndex_27EA50(h, 0); } } break;
            {0xCF8u, 0xCFCu}, // g17 
            {0x244Cu, 0x2450u}, // g18 
            {0x1BC0u, 0x1BC4u}, // g19 
            {0x2D38u, 0x2D3Cu}, // g20 
            {0x2274u, 0x2278u}, // g21 
        };
        template <class Env>
        struct F241500 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            // the held-down body of steps 1 and 3
            void hold()
            {
                this->flags(0x10000);
                this->flags(0x20000);
                this->u8(0x617u) = uint8_t{1};
                this->em().hitFlash() = 3.0f;
            }
            void run()
            {
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    const uint32_t b = this->blend(0x241570u);
                    const uint32_t g = group(kF241500Group1, 0x202, this->em().emNo());
                    if (g == 16u)
                    {
                        const uint32_t h = this->u32(0x744u);
                        if (h != 0u)
                            this->call(0x27EA50u, 0x2416C8u, {word(h), word(0u)});
                    }
                    this->startMotion(0x241744u, this->record(kF241500Rec1[g][0]), this->record(kF241500Rec1[g][1]), 0xAu, 0.0f, b);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    hold();
                    this->moveMotion(0x24178Cu);
                    this->nullSpeeds(0x241798u, 0x2417A4u);
                    bool done = (this->em().emFlags() & 0x20000000) != 0;
                    uint32_t q = 0u;
                    if (this->em().emNo() == 0x208)
                        q = this->template mem<uint32_t>(0x586A5Cu);
                    else if (this->em().emNo() == 0x21C)
                        q = this->template mem<uint32_t>(0x586A58u);
                    if (q != 0u)
                    {
                        if (this->template mem<int16_t>(q + 0x54Au) <= 0)
                            done = true;
                    }
                    else
                        done = true;
                    if (done)
                        this->setStep(2);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->em().timer() = 60.0f;
                        this->nextStepInto(); // [fr]
                    }
                    hold();
                    this->moveMotion(0x241864u);
                    this->nullSpeeds(0x241870u, 0x24187Cu);
                    const float left = fsub(this->em().timer(), this->em().speedRate());
                    this->em().timer() = left;
                    if (fle(left, 0.0f))
                    {
                        const uint32_t src = this->em().pos();
                        if (this->self + 0x6D0u != src)
                            for (uint32_t i = 0; i < 12u; i += 4u)
                                this->u32(0x6D0u + i) = static_cast<uint32_t>(this->template mem<uint32_t>(src + i));
                        this->u32(0x6E0u) = this->u32(0x104u);
                        this->setState(0, 0x75, 0, 0);
                    }
                }
            }
        };

        // func_002412A8: the stunned wait: a motion (0x1A50) that plays out, then a second (0x18F0, from frame 10) held until the
        // flag 0x20000000, or until Gene is no longer seen (func_00291010 on the enemy's position) for 10 calls (+0x568, [fr])
        EM_ACT(F2412A8, 0x40u)
        {
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->play(0x241324u, 0x1A50u, 3u, 0u);
                this->u16(0x568u) = uint16_t{0xA};
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->flags(0x30000);
                this->em().hitFlash() = 3.0f;
                if (this->moveMotion(0x241364u))
                    this->setStep(static_cast<uint8_t>(this->step() + 1u));
                this->call(0x14F9F0u, 0x24138Cu, {this->s()}, {1.0f});
                this->call(0x14F928u, 0x2413A0u, {this->s()}, {FPU_DIV_S(1.0f, this->f32(0x118u))});
                return;
            }
            if (step <= 3u)
            {
                if (step == 2u)
                {
                    this->play(0x2413D8u, 0x18F0u, 0u, 0u, 10.0f);
                    this->u16(0x568u) = uint16_t{0xA};
                    this->nextStepInto(); // [fr]
                }
                this->flags(0x30000);
                this->em().hitFlash() = 3.0f;
                this->moveMotion(0x241420u);
                this->nullSpeeds(0x24142Cu, 0x241438u);
                if ((this->em().emFlags() & 0x20000000) == 0)
                {
                    this->storeVec(this->localAddress(0u), this->loadVec(this->em().pos()));
                    if (this->call(0x291010u, 0x241488u, {word(0x5864F0u), word(this->localAddress(0u)), this->s(), word(2u), word(0u)},
                                   {this->f32(0x104u), 100.0f, 3.14159274f}) != 0u)
                        return;
                    this->countDown(this->u16(0x568u)); // [fr] km_fps60_countdown_self
                    if (this->i16(0x568u) > 0)
                        return;
                }
                const uint32_t src = this->em().pos();
                if (this->self + 0x6D0u != src)
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        this->u32(0x6D0u + i) = static_cast<uint32_t>(this->template mem<uint32_t>(src + i));
                this->u32(0x6E0u) = this->u32(0x104u);
                this->setState(0, 0x75, 0, 0);
            }
        }

        // ================================================================================================================
        // func_0023F5C8: the flinch: the motion pair by enemy number (kF23F5C8Rec: the pair when the motion's flag 0x200 is set,
        // then the pair when it isn't), +0x560 = 0x3D1 for scene 0x102, flag 2; the end hands on
        // ================================================================================================================
        // groups of the enemy number (the switch's jump table 0x43BA40), 0x202 up
        constexpr uint8_t kF23F5C8Group1[0x7d] = {1, 1, 0, 7, 7, 7, 7, 9, 3, 3, 3, 3, 3, 10, 11, 11, 0, 1, 0, 0, 1, 1, 3, 0, 14, 14, 14, 14, 14, 9, 12, 12, 12, 13, 7, 14, 11, 0, 0, 1, 1, 0, 14, 14, 14, 14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 1, 1, 1, 3, 3, 3, 14, 14, 0, 1, 14, 14, 14, 3, 3, 3, 14, 0, 0, 0, 2, 0, 0, 0, 14, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 11, 11, 11, 11, 0, 0, 0, 3, 3, 0, 0, 0, 0, 2}; // first 0x202
        constexpr uint32_t kF23F5C8Rec[15][4] = {
            {0x368u, 0x36Cu, 0x360u, 0x364u},     {0x7A4u, 0x7A8u, 0x7ACu, 0x7B0u},     {0x2B98u, 0x2B9Cu, 0x2B98u, 0x2B9Cu},
            {0xB04u, 0xB08u, 0xB0Cu, 0xB10u},     {0xB04u, 0xB08u, 0xB0Cu, 0xB10u},     {0x326Cu, 0x3270u, 0x326Cu, 0x3270u},
            {0x3724u, 0x3728u, 0x3724u, 0x3728u}, {0x1788u, 0x178Cu, 0x1790u, 0x1794u}, {0x3ADCu, 0x3AE0u, 0x3AE4u, 0x3AE8u},
            {0x1788u, 0x178Cu, 0x1790u, 0x1794u}, {0xFD4u, 0xFD8u, 0xFD4u, 0xFD8u},     {0xFD4u, 0xFD8u, 0xFD4u, 0xFD8u},
            {0x1D40u, 0x1D44u, 0x1D48u, 0x1D4Cu}, {0x2E7Cu, 0x2E80u, 0x2E7Cu, 0x2E80u}, {0x1360u, 0x1364u, 0x1368u, 0x136Cu}};
        // group 3 (0x20A .. 0x20E and others) picks (0xB04, 0xB08) or (0xB14, 0xB18) at random when the flag is set
        EM_ACT(F23F5C8, 0x50u)
        {
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->clear1864();
                this->em().hitFlash() = 3.0f;
                if (this->template mem<uint16_t>(0x747A50u) == 0x102u)
                    this->u32(0x560u) = 0x3D1u;
                const uint32_t g = group(kF23F5C8Group1, 0x202, this->em().emNo());
                const uint32_t *rec = kF23F5C8Rec[g];
                const uint32_t first = this->seq(0x200u) ? 0u : 2u;
                uint32_t a = rec[first], b = rec[first + 1u];
                if (g == 3u && first == 0u && (this->irand(0x23F6D0u) & 1u) == 0u)
                {
                    a = 0xB14u;
                    b = 0xB18u;
                }
                if (g == 10u)
                    this->call(0x26A638u, 0x23F810u, {this->s(), word(0u)});
                this->flags(2);
                const uint32_t bl = this->blend(0x23F8B8u);
                this->startMotion(0x23F8D8u, this->record(a), this->record(b), 0u, 0.0f, bl);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (this->moveMotion(0x23F8ECu))
                    this->recover(0x23F8FCu);
                this->nullSpeeds(0x23F910u, 0x23F91Cu);
            }
            if (this->em().emNo() == 0x20F && this->seq(1u))
                this->call(0x26A938u, 0x23F948u, {this->s(), word(0u), word(0u)});
            this->call(0x260B30u, 0x23F950u, {this->s()});
        }

        // cEm00_stepDropToFloor: the fall: a motion (0x434) until it ends or the enemy's drop mark (0x10) finds the floor with a
        // line from its old position (+0x490) half up to its position (ChkLine); then it turns toward its spot (+0x6D0) and
        // stands up with a second motion (0x10C); the end waits for a random idle time (+0x16E4)
        EM_ACT(F240FA0, 0xC0u)
        {
            constexpr uint32_t kA = 0x30u, kB = 0x40u; // the frame's vectors
            const uint32_t step = this->step();
            if (step == 0u)
            {
                const uint32_t b = this->blend(0x241008u);
                this->play(0x241034u, 0x434u, 3u, b);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->flags(0x1000);
                this->call(0x262750u, 0x241058u, {this->s(), word(2u)});
                this->flags(0x30000);
                if (this->moveMotion(0x241078u))
                    this->setStep(2);
                this->nullSpeeds(0x241098u, 0x2410A4u);
                if (this->seq(0x10u))
                {
                    if (this->dropLine(0x241154u))
                        this->setStep(2);
                }
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    const uint32_t b = this->blend(0x24117Cu);
                    const uint32_t first = this->record(0x10Cu), second = this->record(0x110u);
                    this->call(0x26E7A8u, 0x2411A0u, {this->s(), word(this->em().pos())});
                    this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                    const __m128 from = this->loadVec(this->self + 0x6D0u), to = this->loadVec(this->em().pos());
                    this->storeVec(this->localAddress(kB), PS2_VBLEND(from, PS2_VSUB(from, to), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                    this->storeVec(this->localAddress(kA), this->loadVec(this->localAddress(kB)));
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        this->u32(0x580u + i) = static_cast<uint32_t>(this->template local<uint32_t>(kA + i));
                    this->u32(0x104u) = this->u32(0x6E0u);
                    this->startMotion(0x241214u, first, second, 3u, 0.0f, b);
                    this->nextStepInto(); // [fr]
                }
                if (this->moveMotion(0x241228u))
                {
                    this->call(0x31D000u, 0x241238u, {});
                    this->f32(0x16E4u) = fadd(fmul(fmul(this->f0(), 5.0f), 30.0f), 150.0f);
                    this->recover(0x241268u);
                }
                this->nullSpeeds(0x24127Cu, 0x241288u);
            }
        }

        // func_00241EB0: the thrown-down enemy that picks up its item: fall (0xD60) with the floor test, stand up (0xD68), walk
        // toward the boss (the manager's +0x588, until closer than 8: steps 6 / 7), look around, pick the item up (the mark 1 of
        // the step 5 motion creates it, +0x70C); an item that got a flag 0x80008000 is let go
        EM_ACT(F241EB0, 0xC0u)
        {
            constexpr uint32_t kBoss = 0x5864F0u + 0x588u; // the manager's field: the boss object
            const uint32_t boss = this->template mem<uint32_t>(kBoss);
            if (const uint32_t item = this->u32(0x70Cu); item != 0u && (this->template mem<uint32_t>(item + 0x250u) & 0x80008000u) != 0u)
                this->u32(0x70Cu) = 0u;
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->playFrom(0x241F34u, 0x241F60u, 0xD60u, 0u);
                this->i16(0x54Au) = int16_t{1};
                this->i16(0x548u) = int16_t{1};
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->flags(0x1000);
                this->call(0x262750u, 0x241F90u, {this->s(), word(2u)});
                this->flags(0x30000);
                if (this->moveMotion(0x241FB0u))
                    this->setStep(2);
                this->nullSpeeds(0x241FD0u, 0x241FDCu);
                if (this->seq(0x10u) && this->dropLine(0x24208Cu))
                    this->setStep(2);
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    const uint32_t b = this->blend(0x2420B4u);
                    const uint32_t first = this->record(0xD68u), second = this->record(0xD6Cu);
                    this->call(0x26E7A8u, 0x2420D8u, {this->s(), word(this->em().pos())});
                    this->startMotion(0x2420F8u, first, second, 3u, 0.0f, b);
                    this->nextStepInto(); // [fr]
                }
                if (this->moveMotion(0x24210Cu))
                    this->setStep(static_cast<uint8_t>(this->step() + 1u));
                this->nullSpeeds(0x2422E8u, 0x2422F4u); // shared with step 7's
            }
            else if (step <= 5u)
            {
                if (step == 4u)
                {
                    this->playFrom(0x242138u, 0x242164u, 0xDDCu, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (this->moveMotion(0x242178u))
                    this->setStep(static_cast<uint8_t>(this->step() + 1u));
                this->nullSpeeds(0x2421A0u, 0x2421ACu);
                if (this->seq(1u) && this->u32(0x70Cu) == 0u)
                {
                    const uint32_t item = this->call(0x2923E8u, 0x2421DCu, {word(0x5864F0u), word(this->em().pos()), word(0x3D1u), word(0u)});
                    this->u32(0x70Cu) = item;
                    if (item != 0u)
                    {
                        this->setLocalVec(0x30u, 0.0f, 0.0f, 0.0f, 1.0f);
                        this->setLocalVec(0x40u, 0.0f, 0.0f, 0.0f, 1.0f);
                        this->call(0x1C2280u, 0x24221Cu, {word(item), this->s(), word(0xAu), word(this->localAddress(0x30u)), word(this->localAddress(0x40u))});
                        this->call(0x1C2308u, 0x242224u, {word(this->u32(0x70Cu))});
                    }
                }
            }
            else if (step <= 7u)
            {
                if (step == 6u)
                {
                    this->playFrom(0x242234u, 0x242260u, 0xDE4u, 3u);
                    this->nextStepInto(); // [fr]
                }
                this->flags(0x400);
                if (boss != 0u)
                {
                    const uint32_t bossPos = this->template mem<uint32_t>(boss + 0xF0u);
                    this->turnTo(0x24229Cu, bossPos, 0.098174770424681f);
                    this->call(0x1F7EB0u, 0x2422A8u, {word(bossPos), word(this->em().pos())});
                    if (flt(this->f0(), 64.0f))
                        this->setStep(8);
                }
                else
                    this->setStep(8);
                this->moveMotion(0x2422DCu);
                this->nullSpeeds(0x2422E8u, 0x2422F4u);
            }
            else if (step <= 9u)
            {
                if (step == 8u)
                {
                    this->playFrom(0x242304u, 0x242330u, 0xDECu, 3u);
                    this->nextStepInto(); // [fr]
                }
                this->moveMotion(0x24234Cu);
                this->nullSpeeds(0x242358u, 0x242364u);
            }
        }

        // cEm00_stepCircleTargetTurn: circles Gene (motion 0x1560), turning toward Gene every update; 150 frames later (+0x600) once
        // Gene is closer than 400 the second motion (0x1678) plays and the cycle starts over. In scene byte 5 (0x747A51) a Gene
        // within 400 and 1.5 in height hands the enemy on. The motion's marks 1 / 2 start an effect (func_0026B240, 0x365)
        EM_ACT(F242388, 0x30u)
        {
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->playFrom(0x2423E4u, 0x242410u, 0x1560u, 0u);
                this->em().timer() = 150.0f;
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                const uint32_t gene = this->call(kGetPlayer, 0x242430u, {});
                this->turnTo(0x242450u, this->template mem<uint32_t>(gene + 0xF0u), 0.19634954f);
                this->flags(0x30000);
                this->moveMotion(0x242470u);
                const float timer = this->em().timer();
                if (flt(0.0f, timer))
                    this->em().timer() = fsub(timer, this->em().speedRate());
                else if (flt(this->f32(0x618u), 400.0f))
                    this->setStep(static_cast<uint8_t>(this->step() + 1u));
                if (this->template mem<uint8_t>(0x747A51u) == 5u && flt(this->f32(0x618u), 400.0f))
                {
                    const uint32_t other = this->call(kGetPlayer, 0x242500u, {});
                    const float d = fsub(this->template mem<float>(this->template mem<uint32_t>(other + 0xF0u) + 4u), this->template mem<float>(this->em().pos() + 4u));
                    const float ad = flt(d, 0.0f) ? -d : d;
                    if (flt(ad, 1.5f))
                        this->recover(0x242550u);
                }
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    const uint32_t b = this->blend(0x242560u);
                    this->u32(0x5F8u) = 1u;
                    this->u32(0x5FCu) = 1u;
                    this->play(0x242594u, 0x1678u, 0u, b);
                    this->nextStepInto(); // [fr]
                }
                const uint32_t gene = this->call(kGetPlayer, 0x2425A8u, {});
                this->turnTo(0x2425C8u, this->template mem<uint32_t>(gene + 0xF0u), 0.19634954f);
                this->flags(0x30000);
                if (this->moveMotion(0x2425E8u))
                    this->setStep(0);
            }
            // the motion's marks: an effect once each time a mark rises
            for (const uint32_t mark : {1u, 2u})
            {
                const uint32_t armed = mark == 1u ? 0x5F8u : 0x5FCu;
                if (this->seq(mark))
                {
                    if (this->u32(armed) != 0u)
                    {
                        this->u32(armed) = 0u;
                        const uint32_t found = this->call(0x26AA30u, mark == 1u ? 0x242618u : 0x242664u, {this->s(), word(0x365u)});
                        if (found != 0u)
                            this->call(0x26B240u, mark == 1u ? 0x242630u : 0x24267Cu, {this->s(), word(found), word(0x365u), word(mark == 1u ? 0xAu : 0x10u)});
                    }
                }
                else
                    this->u32(armed) = 1u;
            }
        }

        // func_002426A0: the knocked-back wait: a motion (0x3F4, from frame 25 for enemy 0x215) until the flag 0x20000000, then a
        // second (0x1B58) that restarts the first; a slide (+0x16C0) hands the enemy on
        EM_ACT(F2426A0, 0x30u)
        {
            this->active(0x2426C8u);
            this->flags(0x11000);
            this->flags(0x20000);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                const uint32_t b = this->blend(0x24272Cu);
                this->play(0x242774u, 0x3F4u, 10u, b, this->em().emNo() == 0x215 ? 25.0f : 0.0f);
                this->flagsAnd(~0x20000000);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->moveMotion(0x2427A4u);
                this->nullSpeeds(0x2427B0u, 0x2427BCu);
                if (flt(0.0f, this->f32(0x16C0u)))
                    this->recover(0x2427E0u);
                if ((this->em().emFlags() & 0x20000000) != 0)
                    this->setStep(2);
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    this->playFrom(0x242804u, 0x242830u, 0x1B58u, 3u);
                    this->nextStepInto(); // [fr]
                }
                if (this->moveMotion(0x242844u))
                    this->setStep(0);
                this->nullSpeeds(0x242860u, 0x24286Cu);
            }
        }

        // func_00242880: the rising boss effect (SetEffect 0x69 on the enemy): a motion (0x245C) while the enemy lifts at +timer2 a
        // frame (the first 45 frames, then it slows), the level's reach in +0x172C; the motion's end hands on at the height reached
        EM_ACT(F242880, 0xB0u)
        {
            // the effect's parameter block, at the frame's start
            this->setLocalVec(0x00u, 1.0f, 1.0f, 1.0f, 1.0f);
            this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
            this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
            this->setLocalVec(0x30u, 1.0f, 1.0f, 1.0f, 1.0f);
            this->template local<float>(0x40u) = 1.0f;
            this->template local<uint32_t>(0x44u) = 0u;
            this->template local<uint32_t>(0x48u) = 0u;
            this->template local<uint8_t>(0x4Cu) = uint8_t{0xFF};
            this->template local<uint8_t>(0x4Fu) = uint8_t{0xFF};
            this->template local<uint8_t>(0x4Du) = uint8_t{0};
            this->template local<uint8_t>(0x4Eu) = uint8_t{0};
            this->template local<uint32_t>(0x50u) = 0u;
            this->setLocalVec(0x60u, 0.0f, 0.0f, 0.0f, 1.0f);
            this->template local<float>(0x40u) = this->f32(0x114u);
            this->em().hitFlash() = 3.0f;
            this->template local<uint16_t>(0x70u) = uint16_t{0};
            this->template local<uint16_t>(0x72u) = uint16_t{0};
            this->template local<uint8_t>(0x74u) = uint8_t{0};
            this->template local<uint32_t>(0x78u) = 0u;
            this->active(0x24292Cu);
            this->flags(0x10000);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->play(0x242984u, 0x245Cu, 3u, 0u);
                this->em().timer() = 45.0f;
                this->em().timer2() = 0.053333335f;
                const uint32_t level = this->call(0x1FA010u, 0x2429ACu, {word(0x569B70u)});
                this->f32(0x172Cu) = level == 2u ? 600.0f : level == 3u || level == 4u ? 750.0f : level == 5u ? 900.0f : 450.0f;
                this->call(0x26B9E8u, 0x242A34u, {this->s()}); // Spawner_spawnChild
                this->sound(0x242A5Cu, 0u, 0x107u);
                this->call(0x306528u, 0x242A7Cu, {word(0x69u), word(1u), this->s(), word(this->localAddress(0u)), word(1u), word(0xFFFFFFFFu)});
                this->flags2Or(0x20u);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                const float timer = this->em().timer();
                if (flt(0.0f, timer))
                    this->em().timer() = fsub(timer, this->em().speedRate());
                else
                    this->em().timer2() = fmul(this->em().timer2(), fsub(1.0f, fmul(this->em().speedRate(), 0.1f)));
                const uint32_t pos = this->em().pos();
                this->template mem<float>(pos + 4u) = fadd(this->template mem<float>(pos + 4u), fmul(this->em().timer2(), this->em().speedRate()));
                if (this->moveMotion(0x242B0Cu))
                {
                    this->f32(0x1738u) = this->template mem<float>(this->em().pos() + 4u);
                    this->setPhase(0x7F);
                }
                this->nullSpeeds(0x242B44u, 0x242B50u);
            }
        }

        // ================================================================================================================
        // func_00243408 / func_002439A0: the weapon-throwing boss (enemy 0x211's set piece): motion pairs at 0x2474 .. 0x24A8,
        // turning toward Gene every update, waits on the timer (+0x600, the speed rate), weapons dropped on the motions' marks; the
        // body bobs (+0x60C, a sine) on every call. Even steps start a motion, the odd ones play it.
        // ================================================================================================================
        template <class Env>
        struct Thrower : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            // Getplayer(), the turn toward it, the motion (true at its end)
            bool follow(uint32_t raPlayer, uint32_t raTurn, uint32_t raMove)
            {
                const uint32_t gene = this->call(kGetPlayer, raPlayer, {});
                this->turnTo(raTurn, this->template mem<uint32_t>(gene + 0xF0u), 0.09817477f);
                return this->moveMotion(raMove);
            }
            // the timer step of the waits: true when it has run out
            bool wait()
            {
                const float left = fsub(this->em().timer(), this->em().speedRate());
                this->em().timer() = left;
                return fle(left, 0.0f);
            }
            // The bob: the sine of +0x60C (radians, wrapped) lifts the position's y
            void bob(uint32_t raSin, uint32_t raAdjust)
            {
                this->call(0x1F7EF0u, raSin, {}, {this->f32(0x60Cu)}); // capVu0Sin
                const float lift = fmul(this->f0(), 0.02f);
                const float angle = fadd(this->f32(0x60Cu), fmul(this->em().speedRate(), 0.17453292f));
                this->f32(0x60Cu) = angle;
                this->call(0x1F7D48u, raAdjust, {}, {angle}); // Adjust_theta
                this->f32(0x60Cu) = this->f0();
                const uint32_t pos = this->em().pos();
                this->template mem<float>(pos + 4u) = fadd(this->template mem<float>(pos + 4u), fmul(lift, this->em().speedRate()));
            }
            void dropWeapons(uint32_t ra, uint32_t n) { this->call(0x26BAD8u, ra, {this->s(), word(1u), word(n)}); }
        };

        template <class Env>
        struct F243408 : Thrower<Env>
        {
            using B = Thrower<Env>;
            using B::B;
            void run()
            {
                this->active(0x243430u);
                this->flags(0x10000);
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->playFrom(0x243474u, 0x2434A0u, 0x2474u, 3u);
                    this->em().timerA() = 1;
                    this->f32(0x60Cu) = 0.0f;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->follow(0x2434C0u, 0x2434E0u, 0x2434E8u))
                        this->setStep(static_cast<uint8_t>(this->step() + 1u));
                    this->nullSpeeds(0x243510u, 0x24351Cu);
                    if (this->seq(1u) && this->em().timerA() != 0)
                    {
                        this->em().timerA() = 0;
                        this->call(0x26B600u, 0x243544u, {this->s()});
                    }
                }
                else if (step == 2u || step == 3u || step == 6u || step == 7u)
                {
                    // 2 / 6 start the wait motion, 3 / 7 wait (shared code)
                    if (step == 2u || step == 6u)
                    {
                        this->playFrom(step == 2u ? 0x243554u : 0x243688u, step == 2u ? 0x243580u : 0x2436B4u, 0x247Cu, 3u);
                        if (step == 2u)
                            this->u16(0x568u) = uint16_t{2};
                        this->em().timer() = step == 2u ? 90.0f : 45.0f;
                        this->nextStepInto(); // [fr]
                    }
                    this->follow(0x2436D4u, 0x2436FCu, 0x243704u);
                    this->nullSpeeds(0x243710u, 0x24371Cu);
                    if (this->wait())
                        this->setStep(static_cast<uint8_t>(this->step() + 1u));
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        this->playFrom(0x2435A4u, 0x2435D0u, 0x2484u, 3u);
                        this->em().timerA() = 1;
                        this->nextStepInto(); // [fr]
                    }
                    if (this->follow(0x2435ECu, 0x24360Cu, 0x243614u))
                    {
                        const int16_t left = static_cast<int16_t>(this->i16(0x568u) - 1);
                        this->i16(0x568u) = left;
                        this->setStep(left <= 0 ? 6 : 4);
                    }
                    this->nullSpeeds(0x243650u, 0x24365Cu);
                    if (this->seq(3u))
                    {
                        if (this->em().timerA() != 0)
                        {
                            this->em().timerA() = 0;
                            this->dropWeapons(0x24384Cu, 0u); // shared with step 9's second
                        }
                    }
                    else
                        this->em().timerA() = 1;
                }
                else if (step <= 9u)
                {
                    if (step == 8u)
                    {
                        this->playFrom(0x243754u, 0x243780u, 0x248Cu, 3u);
                        this->em().timerA() = 1;
                        this->nextStepInto(); // [fr]
                    }
                    if (this->follow(0x24379Cu, 0x2437BCu, 0x2437C4u))
                        this->setStep(static_cast<uint8_t>(this->step() + 1u));
                    this->nullSpeeds(0x2437ECu, 0x2437F8u);
                    if (this->seq(3u))
                    {
                        if (this->em().timerA() != 0)
                        {
                            this->em().timerA() = 0;
                            if (this->seq(1u))
                                this->dropWeapons(0x24382Cu, 0u);
                            if (this->seq(2u))
                                this->dropWeapons(0x24384Cu, 0u);
                        }
                    }
                    else
                        this->em().timerA() = 1;
                }
                else if (step <= 11u)
                {
                    if (step == 10u)
                    {
                        this->playFrom(0x243864u, 0x243890u, 0x2464u, 3u);
                        this->em().timer() = 45.0f;
                        this->nextStepInto(); // [fr]
                    }
                    this->follow(0x2438B0u, 0x2438D8u, 0x2438E0u);
                    this->nullSpeeds(0x2438ECu, 0x2438F8u);
                    if (this->wait())
                        this->setPhase(0x7F);
                }
                this->bob(0x243934u, 0x243970u);
            }
        };

        template <class Env>
        struct F2439A0 : Thrower<Env>
        {
            using B = Thrower<Env>;
            using B::B;
            // the drops of steps 5 / 7: 8 weapons two frames apart, then every 20 frames
            void drops()
            {
                if (flt(0.0f, this->em().timer()))
                    this->em().timer() = fsub(this->em().timer(), this->em().speedRate());
                else
                {
                    this->i16(0x568u) = static_cast<int16_t>(this->i16(0x568u) - 1);
                    this->dropWeapons(0x243D90u, 1u);
                    this->em().timer() = 20.0f;
                }
            }
            void run()
            {
                this->active(0x2439C8u);
                this->flags(0x10000);
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->playFrom(0x243A0Cu, 0x243A38u, 0x2474u, 3u);
                    this->em().timerA() = 1;
                    this->f32(0x60Cu) = 0.0f;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->follow(0x243A58u, 0x243A78u, 0x243A80u))
                        this->setStep(static_cast<uint8_t>(this->step() + 1u));
                    this->nullSpeeds(0x243AA8u, 0x243AB4u);
                    if (this->seq(1u) && this->em().timerA() != 0)
                    {
                        this->em().timerA() = 0;
                        this->call(0x26B600u, 0x243ADCu, {this->s()});
                    }
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->playFrom(0x243AECu, 0x243B18u, 0x247Cu, 3u);
                        this->em().timer() = 90.0f;
                        this->nextStepInto(); // [fr]
                    }
                    this->follow(0x243B38u, 0x243B60u, 0x243B68u);
                    this->nullSpeeds(0x243B74u, 0x243B80u);
                    if (this->wait())
                        this->setStep(static_cast<uint8_t>(this->step() + 1u));
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        this->playFrom(0x243BB4u, 0x243BE0u, 0x249Cu, 3u);
                        this->em().timer() = 0.0f;
                        this->u16(0x568u) = uint16_t{0};
                        this->nextStepInto(); // [fr]
                    }
                    if (this->follow(0x243BFCu, 0x243C1Cu, 0x243C24u))
                        this->setStep(static_cast<uint8_t>(this->step() + 1u));
                    this->nullSpeeds(0x243C4Cu, 0x243C58u);
                    bool check = true;
                    if (this->seq(3u))
                    {
                        if (this->i16(0x568u) <= 0)
                        {
                            this->i16(0x568u) = int16_t{8};
                            this->em().timer() = 2.0f;
                        }
                    }
                    if (this->i16(0x568u) == 0)
                        check = false;
                    if (check)
                        drops();
                }
                else if (step <= 7u)
                {
                    if (step == 6u)
                    {
                        this->playFrom(0x243CBCu, 0x243CE8u, 0x247Cu, 3u);
                        this->nextStepInto(); // [fr]
                    }
                    this->follow(0x243CFCu, 0x243D24u, 0x243D2Cu);
                    this->nullSpeeds(0x243D38u, 0x243D44u);
                    if (this->i16(0x568u) != 0)
                        drops();
                    else
                        this->setStep(static_cast<uint8_t>(this->step() + 1u));
                }
                else if (step <= 9u)
                {
                    if (step == 8u)
                    {
                        this->playFrom(0x243DB8u, 0x243DE4u, 0x24A4u, 3u);
                        this->nextStepInto(); // [fr]
                    }
                    if (this->follow(0x243DF8u, 0x243E18u, 0x243E20u))
                        this->setStep(static_cast<uint8_t>(this->step() + 1u));
                    this->nullSpeeds(0x243E48u, 0x243E54u);
                }
                else if (step <= 11u)
                {
                    if (step == 10u)
                    {
                        this->playFrom(0x243E64u, 0x243E90u, 0x2464u, 3u);
                        this->em().timer() = 90.0f;
                        this->nextStepInto(); // [fr]
                    }
                    this->follow(0x243EB0u, 0x243ED8u, 0x243EE0u);
                    this->nullSpeeds(0x243EECu, 0x243EF8u);
                    if (this->wait())
                        this->setPhase(0x7F);
                }
                this->bob(0x243F34u, 0x243F70u);
            }
        };

        // func_00243FA0: the charging rush: a turn-in (0x24B4), a run (0x24C4) that speeds up (+0x600 to 0.3, the forward speed
        // +0x338) while turning toward Gene and ends at the 150 frame timer or a hit on Gene (func_00270DB0 -> func_00129718, the
        // recoil step 6), then the stop (0x24CC); every update the height settles toward the stored one (+0x1738)
        EM_ACT(F243FA0, 0x30u)
        {
            this->active(0x243FC8u);
            this->flags(0x10000);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->play(0x24402Cu, 0x24B4u, 3u, 0u);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                const uint32_t gene = this->call(kGetPlayer, 0x244040u, {});
                this->turnTo(0x244060u, this->template mem<uint32_t>(gene + 0xF0u), 0.19634954f);
                if (this->moveMotion(0x244068u))
                    this->setStep(static_cast<uint8_t>(this->step() + 1u));
                this->nullSpeeds(0x24429Cu, 0x2442A8u); // shared with step 5's
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    this->play(0x2440BCu, 0x24C4u, 3u, 0u);
                    this->f32(0x600u) = 0.05f;
                    this->f32(0x604u) = 150.0f;
                    this->nextStepInto(); // [fr]
                }
                if (flt(64.0f, this->f32(0x618u)))
                {
                    const uint32_t gene = this->call(kGetPlayer, 0x24410Cu, {});
                    this->turnTo(0x24412Cu, this->template mem<uint32_t>(gene + 0xF0u), 0.09817477f);
                }
                this->moveMotion(0x244134u);
                const float speedRate = this->em().speedRate();
                this->f32(0x600u) = fadd(this->f32(0x600u), fmul(speedRate, 0.05f));
                if (flt(0.3f, this->f32(0x600u)))
                    this->f32(0x600u) = 0.3f;
                this->f32(0x338u) = fmul(this->f32(0x600u), this->em().speedRate());
                this->nullSpeeds(0x244194u, 0x2441A0u);
                if (this->call(0x270DB0u, 0x2441A8u, {this->s()}) != 0u)
                {
                    const uint32_t gene = this->call(kGetPlayer, 0x2441B8u, {});
                    this->call(0x129718u, 0x2441C8u, {word(gene), this->s(), word(0x12u)});
                    this->setStep(6);
                }
                else
                {
                    const float left = fsub(this->f32(0x604u), this->em().speedRate());
                    this->f32(0x604u) = left;
                    if (fle(left, 0.0f))
                        this->setStep(static_cast<uint8_t>(this->step() + 1u));
                }
            }
            else if (step <= 5u)
            {
                if (step == 4u)
                {
                    this->play(0x24422Cu, 0x24CCu, 3u, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (this->moveMotion(0x244240u))
                    this->setPhase(0x7F);
                this->f32(0x600u) = fmul(this->f32(0x600u), fsub(1.0f, fmul(this->em().speedRate(), 0.1f)));
                this->f32(0x338u) = fmul(this->f32(0x600u), this->em().speedRate());
                this->nullSpeeds(0x24429Cu, 0x2442A8u);
            }
            else if (step <= 7u)
            {
                if (step == 6u)
                {
                    this->play(0x2442DCu, 0x24BCu, 3u, 0u);
                    this->nextStepInto(); // [fr]
                }
                const uint32_t gene = this->call(kGetPlayer, 0x2442F0u, {});
                this->turnTo(0x244310u, this->template mem<uint32_t>(gene + 0xF0u), 0.19634954f);
                if (this->moveMotion(0x244318u))
                    this->setPhase(0x7F);
                this->nullSpeeds(0x244344u, 0x244350u);
            }
            // the height keeps 0.9 of itself and takes 0.1 of the stored one [fr] km_rate_em_keep_f2f3: at k > 1 the share per update
            float keep = 0.9f, share = 0.1f;
            if (rate::k() > 1u)
            {
                keep = rate::root(keep);
                share = 1.0f - keep;
            }
            const uint32_t pos = this->em().pos();
            const float stored = this->f32(0x1738u);
            this->template mem<float>(pos + 4u) = fadd(fmul(this->template mem<float>(pos + 4u), keep), fmul(stored, share));
        }

        // func_00244398: the knockdown: a motion (0x246C) that ends the enemy (hp 0, mode 2 phase 2) while the floor test lands it
        // (mode 1 phase 8, step 2, after the vtable's 0xA8 call with 0x32); the motion's mark 1 lets go of the weapon (+0x730)
        EM_ACT(F244398, 0xB0u)
        {
            this->active(0x2443C8u);
            this->flags(0x10000);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->playFrom(0x2443FCu, 0x244428u, 0x246Cu, 3u);
                this->f32(0x1730u) = 600.0f;
                this->call(0x306200u, 0x244444u, {this->s(), word(1u), word(2u)}); // KillEffect(self, 1, 2)
                this->flags2And(~0x20u);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->flags(0x1000);
                this->call(0x262750u, 0x24447Cu, {this->s(), word(2u)});
                this->flags(0x10000);
                if (this->moveMotion(0x244494u))
                {
                    this->i16(0x54Au) = int16_t{0};
                    this->setState(2, 2, 0, 1);
                }
                this->nullSpeeds(0x2444C8u, 0x2444D4u);
                if (this->dropLine(0x244578u))
                {
                    this->callEntry(this->em().vtable() + 0xA8u, 0x2445B4u, {word(0x32u), word(0u), word(0u), word(0u)});
                    this->setState(1, 8, 2, 0);
                }
                if (this->seq(1u))
                {
                    if (const uint32_t weapon = this->u32(0x730u); weapon != 0u)
                    {
                        this->call(0x1D0108u, 0x2445F0u, {word(weapon)});
                        this->u32(0x730u) = 0u;
                    }
                }
            }
        }

        // func_00244708: the bomb thrower's wait: a motion (0x4FC) while turning toward Gene, or toward the bomb it carries
        // (+0x17B1 picks it in the manager's list) once it has one; the motion's mark 1 lights its fuse
        EM_ACT(F244708, 0x50u)
        {
            const uint32_t bomb = this->call(0x2948C8u, 0x244730u, {word(0x5864F0u), word(this->u8(0x17B1u))});
            this->setLocalVec(0u, 0.0f, 0.0f, 0.0f, 1.0f);
            this->active(0x24474Cu);
            this->flags(0x10000);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->playFrom(0x244780u, 0x2447ACu, 0x4FCu, 3u);
                this->sound(0x2447D4u, 2u, 0x64u);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                const auto copyTo = [this](uint32_t from) {
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        this->template local<uint32_t>(i) = static_cast<uint32_t>(this->template mem<uint32_t>(from + i));
                };
                const uint32_t gene = this->call(kGetPlayer, 0x2447E8u, {});
                copyTo(this->template mem<uint32_t>(gene + 0xF0u));
                if (bomb != 0u)
                    copyTo(this->call(0x1B8720u, 0x24481Cu, {word(bomb)}));
                this->turnTo(0x24485Cu, this->localAddress(0u), 0.392699093f);
                if (this->moveMotion(0x244864u))
                    this->recover(0x244874u);
                this->nullSpeeds(0x244888u, 0x244894u);
            }
            if (this->seq(1u) && bomb != 0u && this->call(0x1B8640u, 0x2448B4u, {word(bomb)}) == 0u)
                this->call(0x1B8480u, 0x2448C4u, {word(bomb)});
        }

        // func_002448E0: the burning stand: a motion (0xD70), then a 90 .. 135 frame stay (the fire effect at the feet every 6,
        // a sound every 15, the flag 0x80000000 of +0x4A8 set) turning toward the spot (+0x16A0); it ends early when the floor kind
        // (+0x474) is not 1 or 9; then the finish motion (0xD78, or 0xDA8 with the motion params but enemy 0x20F) and the next action
        EM_ACT(F2448E0, 0x60u)
        {
            this->active(0x244914u);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->playFrom(0x244944u, 0x244970u, 0xD70u, 3u);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->em().hitFlash() = 2.0f;
                this->u16(0x434u) = static_cast<uint16_t>(this->u16(0x434u) | 8u);
                if (this->moveMotion(0x24499Cu))
                    this->setStep(static_cast<uint8_t>(this->step() + 1u));
                this->nullSpeeds(0x2449C4u, 0x2449D0u);
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    this->call(0x31D000u, 0x2449E0u, {}); // fRand0_1()
                    this->em().timer() = fadd(fmul(this->f0(), 45.0f), 90.0f);
                    this->u32(0x4A8u) = this->u32(0x4A8u) | 0x80000000u;
                    this->f32(0x608u) = 3.0f;
                    this->nextStepInto(); // [fr]
                    this->u32(0x604u) = 0u;
                }
                this->u8(0x623u) = uint8_t{1};
                this->em().hitFlash() = 2.0f;
                this->u8(0x531u) = uint8_t{0xFF};
                this->u8(0x617u) = uint8_t{1};
                this->turnTo(0x244A68u, this->self + 0x16A0u, 0.09817477f);
                this->u16(0x434u) = static_cast<uint16_t>(this->u16(0x434u) | 8u);
                this->moveMotion(0x244A7Cu);
                if (flt(1.0f, this->em().playerDist()))
                {
                    this->u32(0x330u) = 0u;
                    this->u32(0x334u) = 0u;
                    this->f32(0x338u) = fmul(this->em().speedRate(), 0.1f);
                }
                else
                {
                    this->u32(0x330u) = 0u;
                    this->u32(0x334u) = 0u;
                    this->u32(0x338u) = 0u;
                }
                this->nullSpeeds(0x244ADCu, 0x244AE8u);
                const float left = fsub(this->em().timer(), this->em().speedRate());
                this->em().timer() = left;
                if (fle(left, 0.0f))
                {
                    this->setStep(4);
                    return;
                }
                const float burn = fsub(this->f32(0x604u), this->em().speedRate());
                this->f32(0x604u) = burn;
                if (fle(burn, 0.0f))
                {
                    this->call(0x306838u, 0x244B48u, {word(0x58u), word(0x9Cu), word(0u), word(this->em().pos()), word(0xFFFFFFFFu)}, {1.0f});
                    this->f32(0x604u) = 6.0f;
                }
                const int32_t floor = this->i32(0x474u);
                if (floor != 1 && floor != 9)
                    this->setStep(4);
                const float sound = fsub(this->f32(0x608u), this->em().speedRate());
                this->f32(0x608u) = sound;
                if (fle(sound, 0.0f))
                {
                    this->f32(0x608u) = 15.0f;
                    this->sound(0x244BC8u, 2u, 0xFBu);
                }
            }
            else if (step <= 5u)
            {
                if (step == 4u)
                {
                    const uint32_t b = this->blend(0x244BD8u);
                    uint32_t first = 0xD78u, second = 0xD7Cu;
                    if ((this->em().emNo() ^ 0x20F) != 0)
                    {
                        first = 0xDA8u;
                        second = 0xDACu;
                        this->call(0x2609A8u, 0x244C18u, {this->s(), word(0x14u), word(0x23u), word(0x37u), word(0xFFFFFFFFu), word(0u)});
                    }
                    this->startMotion(0x244C54u, this->record(first), this->record(second), 3u, 0.0f, b);
                    this->f32(0x1744u) = 300.0f;
                    this->u8(0x531u) = uint8_t{3};
                    this->u32(0x4A8u) = this->u32(0x4A8u) & 0x7FFFFFFFu;
                    this->em().hitFlash() = 5.0f;
                    this->nextStepInto(); // [fr]
                    this->u8(0x623u) = uint8_t{0};
                }
                if (this->moveMotion(0x244CA0u))
                    this->recover(0x244CB0u);
                this->nullSpeeds(0x244CC4u, 0x244CD0u);
                this->call(0x260B30u, 0x244CD8u, {this->s()});
            }
        }

        // func_00244CF8: the guarded stand (flag 0x80000000 of +0x4A8): the guard motion (0xD78 alone) plays on until a hit
        // (+0x16EC), a close Gene (+0x618 < 64 and < 9, on the enemy's think), the flag 0x20000000 or a slide ends it; then the
        // finish motion (0xD78 / 0xD7C), and the next action
        EM_ACT(F244CF8, 0x30u)
        {
            this->active(0x244D20u);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->u32(0x4A8u) = this->u32(0x4A8u) | 0x80000000u;
                const uint32_t b = this->blend(0x244D74u);
                this->startMotion(0x244D9Cu, this->record(0xD78u), 0u, 0u, 0.0f, b);
                this->moveMotion(0x244DA4u);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->em().hitFlash() = 2.0f;
                this->u8(0x617u) = uint8_t{1};
                this->u8(0x531u) = uint8_t{0xFF};
                if ((this->u32(0x1644u) & 0x10008000u) == 0u)
                {
                    if ((this->em().emFlags() & 0x200000) != 0)
                    {
                        if (flt(this->em().playerDist(), 64.0f) && this->thinkNow()) // [fr] km_fps60_think_v0_v1
                        {
                            this->flags2And(~0x8000000u);
                            const uint32_t pos = this->playerPos(0x244E44u);
                            this->call(0x2A74E0u, 0x244E54u, {this->s(), word(pos), word(1u)});
                            if (this->call(0x2A7CA0u, 0x244E60u, {this->s(), word(this->self + 0x16A0u)}) != 0u)
                                this->flags2Or(0x8000000u);
                            if (flt(this->f32(0x510u), 8.0f))
                                this->setStep(2);
                        }
                        if (flt(this->em().playerDist(), 9.0f))
                            this->setStep(2);
                    }
                    if (this->i32(0x16ECu) != 0)
                        this->setStep(2);
                }
                if ((this->em().emFlags() & 0x20000000) != 0)
                    this->setStep(2);
                if (flt(0.0f, this->f32(0x16C0u)))
                    this->setStep(2);
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    const uint32_t b = this->blend(0x244F10u);
                    this->startMotion(0x244F3Cu, this->record(0xD78u), this->record(0xD7Cu), 0u, 0.0f, b);
                    this->f32(0x1744u) = 300.0f;
                    this->u8(0x531u) = uint8_t{3};
                    this->u32(0x4A8u) = this->u32(0x4A8u) & 0x7FFFFFFFu;
                    this->em().hitFlash() = 5.0f;
                    this->nextStepInto(); // [fr]
                }
                if (this->moveMotion(0x244F84u))
                    this->recover(0x244F94u);
                this->nullSpeeds(0x244FA8u, 0x244FB4u);
            }
        }

        // func_00244FC8: the stand-and-wander phases (steps 0..7): a motion (the pair by enemy number group, +0x3AC bit 0x200
        // picking the pair at step 0), a turn toward the spot (+0x580), a walk at a random side speed (+0x600), a stop, and the finish
        constexpr uint8_t kF244FC8Group[0x75] = {2, 2, 2, 0, 2, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1}; // first 0x205
        // the record pairs by group (0 default, 1 the 0x20A group, 2 the 0x205 group): step 0 (3AC 0x200 set, then clear), steps 2, 4, 6
        constexpr uint32_t kF244FC8Rec0[][4] = {{0xD80u, 0xD84u, 0xD88u, 0xD8Cu}, {0x8A4u, 0x8A8u, 0x8ACu, 0x8B0u}, {0x189Cu, 0x18A0u, 0x18A4u, 0x18A8u}};
        constexpr uint32_t kF244FC8Rec[3][3][2] = {
            {{0xD90u, 0xD94u}, {0x8B4u, 0x8B8u}, {0x18ACu, 0x18B0u}}, // step 2
            {{0xDA0u, 0xDA4u}, {0x8C4u, 0x8C8u}, {0x18BCu, 0x18C0u}}, // step 4
            {{0xD98u, 0xD9Cu}, {0x8BCu, 0x8C0u}, {0x18B4u, 0x18B8u}}, // step 6
        };
        EM_ACT(F244FC8, 0x50u)
        {
            const auto turn = [this](uint32_t raTurn, uint32_t raAdjust) {
                const float rate = this->f32(0x5A8u);
                this->call(0x2DA038u, raTurn, {word(this->self + 0x580u), word(this->em().pos())}, {this->f32(0x104u), fmul(rate, 0.39269909f)});
                const float yaw = fadd(this->f32(0x104u), this->f0());
                this->f32(0x104u) = yaw;
                this->call(0x1F7D48u, raAdjust, {}, {yaw});
                this->f32(0x104u) = this->f0();
            };
            // the motion of step 2, 4 or 6 (the table row k), then the step
            const auto start = [this](uint32_t k, uint32_t raBlend, uint32_t raMotion) {
                const uint32_t b = this->blend(raBlend);
                const uint32_t g = group(kF244FC8Group, 0x205, this->em().emNo());
                this->startMotion(raMotion, this->record(kF244FC8Rec[k][g][0]), this->record(kF244FC8Rec[k][g][1]), 3u, 0.0f, b);
            };
            this->active(0x244FF8u);
            const uint32_t step = this->step();
            if (step == 0u)
            {
                const uint32_t g = group(kF244FC8Group, 0x205, this->em().emNo());
                const uint32_t c = (this->u16(0x3ACu) & 0x200u) != 0u ? 0u : 2u;
                const uint32_t b = this->blend(0x2450D0u);
                this->startMotion(0x2450F0u, this->record(kF244FC8Rec0[g][c]), this->record(kF244FC8Rec0[g][c + 1u]), 5u, 0.0f, b);
                this->moveMotion(0x2450F8u);
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                turn(0x245128u, 0x24513Cu);
                if (this->moveMotion(0x245148u))
                    this->setStep(static_cast<uint8_t>(this->step() + 1u));
                this->nullSpeeds(0x245170u, 0x24517Cu);
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    start(0u, 0x24518Cu, 0x24520Cu);
                    const uint32_t odd = this->call(0x31CFE0u, 0x245214u, {});
                    this->f32(0x600u) = (odd & 1u) != 0u ? 0.0099999998f : -0.019999999f;
                    this->nextStepInto(); // [fr]
                }
                turn(0x24527Cu, 0x245290u);
                this->call(0x158288u, 0x2452ACu, {this->s()}, {fmul(this->f32(0x5A8u), 1.5f)});
                this->moveMotion(0x2452B4u);
                this->call(0x14F9F0u, 0x2452C0u, {this->s()}, {1.0f});
                this->f32(0x338u) = fmul(this->f32(0x600u), this->f32(0x5A8u));
                this->call(0x14F928u, 0x2452DCu, {this->s()}, {1.0f});
                this->call(0x1F7EB0u, 0x2452E8u, {word(this->em().pos()), word(this->self + 0x580u)});
                const float mag = this->f0();
                if (flt(mag, 4.0f))
                    this->setStep(4);
                else if (flt(fmul(this->f32(0x598u), this->f32(0x598u)), mag))
                    this->setStep(6);
            }
            else if (step <= 5u)
            {
                if (step == 4u)
                {
                    start(1u, 0x245338u, 0x2453B8u);
                    this->nextStepInto(); // [fr]
                }
                this->u16(0x434u) = static_cast<uint16_t>(this->u16(0x434u) | 8u);
                if (this->moveMotion(0x2453D8u))
                {
                    this->u32(0x16D0u) = this->u32(0x16D0u) | 0x10000u;
                    const uint32_t pos = this->em().pos();
                    this->template mem<float>(pos + 4u) = fsub(this->template mem<float>(pos + 4u), 10.0f);
                    this->u8(0x2F4u) = uint8_t{2};
                    this->u8(0x2F5u) = uint8_t{2};
                    this->u8(0x2F7u) = uint8_t{1};
                    this->u8(0x2F6u) = uint8_t{0};
                }
                this->nullSpeeds(0x245430u, 0x24543Cu);
                this->u16(0x3ACu) = static_cast<uint16_t>(this->u16(0x3ACu) | 0x400u);
            }
            else if (step <= 7u)
            {
                if (step == 6u)
                {
                    start(2u, 0x245454u, 0x2454D4u);
                    this->nextStepInto(); // [fr]
                }
                if (this->moveMotion(0x2454E8u))
                    this->recover(0x2454F8u);
                this->nullSpeeds(0x24550Cu, 0x245518u);
            }
        }

        // func_00241C18: the walk to a spot: the vector from the enemy's position to the spot (+0x6D0) is kept (+0x580, y 0) and
        // a 22nd of it (+0x590) added to the position each time the motion's mark 4 is set; it turns toward that heading
        // (+0x604) with the motion (0x111C) and ends with the action 0x79
        EM_ACT(F241C18, 0x60u)
        {
            constexpr uint32_t kBuf = 0u, kTmp = 0x10u, kWork = 0x20u; // the frame's vectors
            const __m128 xyz = _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1));
            const auto copy3 = [this](uint32_t from, uint32_t to) {
                for (uint32_t i = 0; i < 12u; i += 4u)
                    this->u32(to + i) = static_cast<uint32_t>(this->template local<uint32_t>(from + i));
            };
            this->em().hitFlash() = 3.0f;
            const uint32_t step = this->step();
            if (step == 0u)
            {
                const uint32_t b = this->blend(0x241C60u);
                this->startMotion(0x241C8Cu, this->record(0x111Cu), this->record(0x1120u), 3u, 0.0f, b);
                this->f32(0x6D0u) = bitsToFloat(0x3FFA1CACu);
                this->f32(0x6D4u) = 4.0f;
                this->f32(0x6D8u) = bitsToFloat(0xC16DF3B6u);
                this->f32(0x6E0u) = 0.0f;
                this->setLocalVec(kTmp, 0.0f, 0.0f, 0.0f, 1.0f);
                const __m128 from = this->loadVec(this->self + 0x6D0u), to = this->loadVec(this->em().pos());
                this->storeVec(this->localAddress(kTmp), PS2_VBLEND(from, PS2_VSUB(from, to), xyz));
                this->storeVec(this->localAddress(kBuf), this->loadVec(this->localAddress(kTmp)));
                copy3(kBuf, 0x580u);
                this->f32(0x584u) = 0.0f;
                this->f32(0x600u) = 22.0f;
                this->storeVec(this->localAddress(kTmp), this->loadVec(this->self + 0x580u));
                const __m128 heading = this->loadVec(this->localAddress(kTmp));
                this->storeVec(this->localAddress(kTmp), PS2_VBLEND(heading, PS2_VMUL(heading, _mm_set1_ps(bitsToFloat(0x3D3A2E8Cu))), xyz));
                this->storeVec(this->localAddress(kBuf), this->loadVec(this->localAddress(kTmp)));
                copy3(kBuf, 0x590u);
                this->call(0x1F8180u, 0x241D78u, {}, {-this->f32(0x580u), -this->f32(0x588u)}); // capVu0Atan2
                this->f32(0x604u) = this->f0();
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->u8(0x617u) = uint8_t{1};
                this->u32(0x16D0u) = this->u32(0x16D0u) | 0x31000u;
                this->call(0x2DA1F8u, 0x241DCCu, {}, {this->f32(0x104u), this->f32(0x604u), fmul(this->f32(0x5A8u), 0.392699093f)});
                const float yaw = fadd(this->f32(0x104u), this->f0());
                this->f32(0x104u) = yaw;
                this->call(0x1F7D48u, 0x241DE0u, {}, {yaw}); // Adjust_theta
                this->f32(0x104u) = this->f0();
                if (this->moveMotion(0x241DECu))
                {
                    this->u8(0x2F4u) = uint8_t{0};
                    this->u8(0x2F5u) = uint8_t{0x79};
                    this->u8(0x2F6u) = uint8_t{0};
                    this->u8(0x2F7u) = uint8_t{0};
                }
                if ((this->u16(0x3ACu) & 4u) != 0u)
                {
                    const float rate = this->f32(0x5A8u);
                    this->setLocalVec(kBuf, 0.0f, 0.0f, 0.0f, 1.0f);
                    this->storeVec(this->localAddress(kWork), this->loadVec(this->self + 0x590u));
                    const __m128 walk = this->loadVec(this->localAddress(kWork));
                    this->storeVec(this->localAddress(kWork), PS2_VBLEND(walk, PS2_VMUL(walk, _mm_set1_ps(rate)), xyz));
                    this->storeVec(this->localAddress(kTmp), this->loadVec(this->localAddress(kWork)));
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        this->template local<uint32_t>(kBuf + i) = static_cast<uint32_t>(this->template local<uint32_t>(kTmp + i));
                    this->addXyz(this->em().pos(), this->localAddress(kBuf));
                }
                this->nullSpeeds(0x241E90u, 0x241E9Cu);
            }
        }

        // func_0023B678: the held-up flinch (the motion by enemy number: kF23B678Rec), the weapon hands put away, then a wait
        // turned toward Gene until the motion ends or its mark 0x10 is set
        constexpr uint8_t kF23B678Group[0x7d] = {1, 1, 0, 6, 6, 6, 6, 8, 3, 4, 5, 3, 3, 0, 0, 0, 0, 1, 0, 0, 1, 1, 3, 0, 16, 16, 16, 16, 16, 8, 13, 13, 13, 14, 6, 16, 0, 0, 0, 1, 1, 0, 16, 16, 16, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 2, 2, 2, 3, 3, 3, 16, 16, 0, 1, 16, 16, 16, 5, 9, 9, 16, 0, 0, 0, 1, 0, 0, 0, 16, 0, 0, 0, 0, 0, 10, 0, 0, 0, 11, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 15, 15, 0, 3, 3, 0, 0, 0, 0, 1}; // first 0x202
        constexpr uint32_t kF23B678Rec[][2] = {
            {0x39Cu, 0x3A0u}, {0x7C4u, 0x7C8u}, {0x3698u, 0x369Cu}, {0xB74u, 0xB78u}, {0x1E34u, 0x1E38u}, {0x1F80u, 0x1F84u},
            {0x17D8u, 0x17DCu}, {0x3AFCu, 0x3B00u}, {0x345Cu, 0x3460u}, {0x1A18u, 0x1A1Cu}, {0x1A18u, 0x1A1Cu}, {0x326Cu, 0x3270u},
            {0x3724u, 0x3728u}, {0x1D50u, 0x1D54u}, {0x2D74u, 0x2D74u}, {0x23A8u, 0x23ACu}, {0x13B8u, 0x13BCu},
        };
        EM_ACT(F23B678, 0x60u)
        {
            this->u32(0x16D0u) = this->u32(0x16D0u) | 0x400u;
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->clear1864();
                const uint32_t g = group(kF23B678Group, 0x202, this->em().emNo());
                if (g == 9u)
                {
                    const uint32_t base = this->call(fn::kSeBase, 0x23B7A4u, {this->s()});
                    this->sound(0x23B7D0u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0x23u))));
                }
                const uint32_t b = this->blend(0x23B858u);
                this->startMotion(0x23B878u, this->record(kF23B678Rec[g][0]), this->record(kF23B678Rec[g][1]), 3u, 0.0f, b);
                if (const uint32_t p = this->u32(0x6F0u); p != 0u)
                    this->call(0x1D04D0u, 0x23B88Cu, {word(p)}); // Obj1D00_ClearState_6
                if (const uint32_t p = this->u32(0x708u); p != 0u)
                    this->call(0x1D05C0u, 0x23B8A0u, {word(p)}); // Obj1D00_ClearState_7
                this->u32(0x16E8u) = this->u32(0x16E8u) + 0x3E7u;
                this->call(0x26ECD0u, 0x23B8B8u, {this->s(), word(0u)});
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                const uint32_t pos = this->playerPos(0x23B8CCu);
                this->turnTo(0x23B8ECu, pos, 0.19634955f);
                if (this->moveMotion(0x23B8F4u) || (this->u16(0x3ACu) & 0x10u) != 0u)
                {
                    if (this->call(0x262AA8u, 0x23B914u, {this->s()}) == 0u)
                        this->recover(0x23B924u);
                }
                this->nullSpeeds(0x23B938u, 0x23B944u);
            }
        }

        // func_0023F028: the guarded stand (enemies of group 1 stand with the motion 0x1428 and may go on into a second motion, 0x1430
        // + 0x1434; the others leave at once): it ends when the motion ends near an enemy's spot, when Gene is close, when an enemy
        // is near, on a slide or on a hit; the motion mark 1 keeps the damage to the near enemies (+0x5F0) armed
        constexpr uint8_t kF23F028Group[0x41] = {1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1}; // first 0x21A
        EM_ACT(F23F028, 0x60u)
        {
            constexpr uint32_t kEnemies = 0x5864F0u; // D_005864F0, the enemy manager
            const auto asInt16 = [this](uint32_t offset) { return static_cast<int16_t>(this->u16(offset)); };
            const auto clearFlag = [this]() { this->flagsAnd(~0x8000); };
            // the next action chosen at random: none of the guard (action 0x6B, 0) or the recovery
            const auto leaveGuard = [this](uint32_t raRandom) {
                if ((this->call(0x31CFE0u, raRandom, {}) & 1u) != 0u)
                {
                    this->u8(0x2F4u) = uint8_t{0};
                    this->u8(0x2F5u) = uint8_t{0x6B};
                    this->u8(0x2F6u) = uint8_t{0};
                    this->u8(0x2F7u) = uint8_t{0};
                }
                else
                    this->recover(0x23F498u);
            };
            // one of the ways out of the stand: the flag goes, and the stand ends (leave) or goes on into step 2
            const auto goOut = [&](bool &left, uint32_t raRandom) {
                clearFlag();
                if (asInt16(0x568u) == 0)
                {
                    if (raRandom == 0x23F2FCu)
                        backEdge(this->env); // the branch back to the first random pick
                    leaveGuard(raRandom);
                    left = true;
                }
                else
                    this->setStep(2);
            };
            this->template mem<uint8_t>(kEnemies + 0x540u) = uint8_t{0xA};
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->clear1864();
                const uint32_t g = group(kF23F028Group, 0x21A, this->em().emNo());
                const uint32_t first = g == 1u ? 0x1428u : 0x41Cu, second = g == 1u ? 0x142Cu : 0x420u;
                this->u16(0x568u) = static_cast<uint16_t>(g == 1u ? 1u : 0u);
                const uint32_t b = this->blend(0x23F108u);
                const uint32_t slot = this->u32(0x17D0u) % 3u;
                float start = slot == 1u ? 20.0f : slot == 2u ? 60.0f : 0.0f;
                if (asInt16(0x568u) != 0)
                    start = 0.0f;
                this->startMotion(0x23F184u, this->record(first), this->record(second), 0xAu, start, b);
                this->u32(0x5F0u) = 1u;
                clearFlag();
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                bool left = false;
                if (this->moveMotion(0x23F1B4u))
                {
                    this->u32(0x5F0u) = 1u;
                    if (this->call(0x292DC8u, 0x23F1D4u, {word(kEnemies), word(this->em().pos())}, {4.0f}) == 0u)
                    {
                        this->nullSpeeds(0x23F1F0u, 0x23F1FCu);
                        this->u8(0x2F7u) = uint8_t{0};
                        this->u8(0x2F5u) = uint8_t{3};
                        this->u8(0x2F4u) = uint8_t{0};
                        this->u8(0x2F6u) = uint8_t{0};
                        return;
                    }
                }
                this->nullSpeeds(0x23F228u, 0x23F234u);
                if (this->u8(0x2F7u) == 0u)
                {
                    if (flt(this->em().playerDist(), 64.0f) && this->thinkNow()) // [fr] km_fps60_think_v0_v1
                    {
                        this->flags2And(~0x8000000u);
                        const uint32_t pos = this->playerPos(0x23F290u);
                        this->call(0x2A74E0u, 0x23F2A0u, {this->s(), word(pos), word(1u)});
                        if (this->call(0x2A7CA0u, 0x23F2ACu, {this->s(), word(this->self + 0x16A0u)}) != 0u)
                            this->flags2Or(0x8000000u);
                        if (flt(this->f32(0x510u), 8.0f))
                        {
                            clearFlag();
                            leaveGuard(0x23F2FCu);
                            left = true;
                        }
                    }
                    if (!left && flt(this->em().playerDist(), 9.0f))
                    {
                        goOut(left, 0x23F2FCu);
                    }
                    if (!left && this->thinkNow()) // [fr] km_fps60_think_v0_v1
                    {
                        if (this->call(0x2919F8u, 0x23F380u, {word(kEnemies), word(this->em().pos())}, {4.0f}) != 0u)
                            goOut(left, 0x23F2FCu);
                        if (!left && this->call(0x291AC8u, 0x23F3C4u, {word(kEnemies), word(this->em().pos()), word(this->self)}, {3.0f}) != 0u)
                            goOut(left, 0x23F3FCu);
                    }
                }
                if (!left)
                {
                    if (flt(0.0f, this->f32(0x16C0u)))
                    {
                        clearFlag();
                        if (asInt16(0x568u) == 0)
                        {
                            this->recover(0x23F498u);
                            left = true;
                        }
                        else
                            this->setStep(2);
                    }
                }
                if (!left && this->i32(0x16ECu) > 0)
                {
                    clearFlag();
                    if (asInt16(0x568u) == 0)
                        this->recover(0x23F498u);
                    else
                        this->setStep(2);
                }
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    this->clear1864();
                    this->startMotion(0x23F4D0u, this->record(0x1430u), this->record(0x1434u), 0xAu, 0.0f, 0u);
                    this->u32(0x5F0u) = 1u;
                    clearFlag();
                    this->nextStepInto(); // [fr]
                }
                if (this->moveMotion(0x23F4FCu))
                {
                    clearFlag();
                    if (this->i32(0x16ECu) > 0 || (this->call(0x31CFE0u, 0x23F528u, {}) & 1u) != 0u)
                        this->recover(0x23F53Cu);
                    else
                    {
                        this->u8(0x2F4u) = uint8_t{0};
                        this->u8(0x2F5u) = uint8_t{0x6B};
                        this->u8(0x2F6u) = uint8_t{0};
                        this->u8(0x2F7u) = uint8_t{0};
                    }
                }
                this->nullSpeeds(0x23F568u, 0x23F574u);
            }
            if ((this->u16(0x3ACu) & 1u) != 0u)
            {
                if (this->u32(0x5F0u) != 0u)
                {
                    this->u32(0x5F0u) = 0u;
                    this->call(0x292D18u, 0x23F59Cu, {word(kEnemies), word(this->em().pos())});
                }
            }
            else
                this->u32(0x5F0u) = 1u;
        }

        // func_0023AFD8: the flinch of a hit-away guard (the motion by enemy number: kF23AFD8Rec1; the hand weapons put away): a
        // short stay turned toward Gene while a side speed (+0x604) dies away, then a second motion (kF23AFD8Rec2) with the end of
        // the action when it is over (or the next action 0x89 when something is near)
        constexpr uint8_t kF23AFD8Group1[0x7d] = {2, 2, 0, 10, 10, 10, 10, 12, 5, 8, 9, 5, 5, 0, 0, 0, 0, 2, 1, 1, 2, 2, 7, 0, 20, 20, 20, 20, 20, 12, 17, 17, 17, 18, 10, 20, 0, 0, 0, 2, 2, 0, 20, 20, 20, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 4, 4, 4, 5, 7, 5, 20, 20, 0, 2, 20, 20, 20, 9, 13, 13, 20, 0, 0, 0, 3, 0, 0, 0, 20, 0, 0, 0, 0, 0, 14, 0, 0, 0, 15, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 19, 19, 0, 6, 7, 0, 0, 0, 0, 3}; // first 0x202
        constexpr uint32_t kF23AFD8Rec1[][2] = {
            {0x39Cu, 0x3A0u}, {0x1B80u, 0x1B84u}, {0x7C4u, 0x7C8u},
            {0x2BA8u, 0x2BACu}, {0x3698u, 0x369Cu}, {0xB74u, 0xB78u},
            {0x3C0Cu, 0x3C10u}, {0x3C1Cu, 0x3C20u}, {0x1E34u, 0x1E38u},
            {0x1F80u, 0x1F84u}, {0x17D8u, 0x17DCu}, {0x3AFCu, 0x3B00u},
            {0x345Cu, 0x3460u}, {0x1A18u, 0x1A1Cu}, {0x1A18u, 0x1A1Cu},
            {0x326Cu, 0x3270u}, {0x3724u, 0x3728u}, {0x1D50u, 0x1D54u},
            {0x2ECCu, 0x2ED0u}, {0x23A8u, 0x23ACu}, {0x13B8u, 0x13BCu},
        };
        constexpr uint8_t kF23AFD8Group2[0x7a] = {13, 13, 13, 13, 15, 4, 11, 12, 4, 4, 0, 0, 0, 0, 0, 1, 1, 0, 0, 6, 0, 19, 19, 19, 19, 19, 15, 16, 16, 16, 17, 13, 19, 0, 0, 0, 0, 0, 0, 19, 19, 19, 19, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 14, 3, 3, 3, 4, 6, 4, 19, 19, 0, 0, 19, 19, 19, 12, 7, 7, 19, 0, 0, 0, 2, 0, 0, 0, 19, 0, 0, 0, 0, 0, 8, 0, 0, 0, 9, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 18, 18, 0, 5, 6, 0, 0, 0, 0, 2}; // first 0x205
        constexpr uint32_t kF23AFD8Rec2[][2] = {
            {0x3A4u, 0x3A8u}, {0x1B88u, 0x1B8Cu}, {0x2BB8u, 0x2BBCu},
            {0x36A0u, 0x36A4u}, {0xB7Cu, 0xB80u}, {0x3C14u, 0x3C18u},
            {0x3C24u, 0x3C28u}, {0x1A20u, 0x1A24u}, {0x1A20u, 0x1A24u},
            {0x326Cu, 0x3270u}, {0x3724u, 0x3728u}, {0x1E3Cu, 0x1E40u},
            {0x1F88u, 0x1F8Cu}, {0x17E8u, 0x17ECu}, {0x3B0Cu, 0x3B10u},
            {0x346Cu, 0x3470u}, {0x1D58u, 0x1D5Cu}, {0x2ED4u, 0x2ED8u},
            {0x23B0u, 0x23B4u}, {0x13C0u, 0x13C4u},
        };
        EM_ACT(F23AFD8, 0x60u)
        {
            this->u32(0x16D0u) = this->u32(0x16D0u) | 0x400u;
            const uint32_t step = this->step();
            if (step == 0u)
            {
                this->clear1864();
                const uint32_t g = group(kF23AFD8Group1, 0x202, this->em().emNo());
                if (g == 7u)
                    this->call(0x26B1E8u, 0x23B0ECu, {this->s()}); // ReleaseField6ECByTag564
                else if (g == 13u)
                {
                    const uint32_t base = this->call(fn::kSeBase, 0x23B170u, {this->s()});
                    this->sound(0x23B19Cu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0x23u))));
                }
                const uint32_t b = this->blend(0x23B224u);
                this->startMotion(0x23B244u, this->record(kF23AFD8Rec1[g][0]), this->record(kF23AFD8Rec1[g][1]), 3u, 0.0f, b);
                this->u32(0x5F0u) = this->call(0x31CFE0u, 0x23B24Cu, {}) % 0x1Eu + 0x1Eu;
                if (this->em().emNo() - 0x250 >= 0 && this->em().emNo() - 0x250 < 2)
                    this->u32(0x5F0u) = 0x3Cu;
                if ((this->call(0x31CFE0u, 0x23B288u, {}) & 3u) != 0u)
                    this->u32(0x5F0u) = 0x14u;
                this->f32(0x604u) = 0.0f;
                if (this->u8(0x2F7u) != 0u)
                    this->f32(0x604u) = bitsToFloat(0xBE99999Au);
                if (const uint32_t p = this->u32(0x6F0u); p != 0u)
                    this->call(0x1D04D0u, 0x23B2CCu, {word(p)}); // Obj1D00_ClearState_6
                if (const uint32_t p = this->u32(0x708u); p != 0u)
                    this->call(0x1D05C0u, 0x23B2E0u, {word(p)}); // Obj1D00_ClearState_7
                this->u32(0x5F0u) = 5u;
                this->f32(0x600u) = 15.0f;
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                this->u32(0x16D0u) = this->u32(0x16D0u) | 0x2000u;
                const uint32_t left = this->u32(0x5F0u);
                if (left != 0u)
                {
                    this->countDown(this->u32(0x5F0u)); // [fr] km_fps60_countdown
                    const uint32_t pos = this->playerPos(0x23B320u);
                    this->turnTo(0x23B340u, pos, bitsToFloat(0x3EC90FDBu));
                }
                this->moveMotion(0x23B350u);
                const float rate = this->f32(0x5A8u), side = this->f32(0x604u);
                this->f32(0x338u) = fadd(this->f32(0x338u), fmul(side, rate));
                this->f32(0x604u) = fmul(side, fsub(1.0f, fmul(rate, bitsToFloat(0x3E99999Au))));
                this->nullSpeeds(0x23B390u, 0x23B39Cu);
                if (fle(this->f32(0x173Cu), 0.0f))
                {
                    const float t = fsub(this->f32(0x600u), this->f32(0x5A8u));
                    this->f32(0x600u) = t;
                    if (fle(t, 0.0f))
                    {
                        if (this->call(0x262AA8u, 0x23B3D8u, {this->s()}) != 0u)
                            return;
                        this->setStep(2);
                    }
                }
                if (this->call(0x274150u, 0x23B3F0u, {this->s()}) == 0u && !flt(0.0f, this->f32(0x1734u)))
                    return;
                this->u8(0x2F7u) = uint8_t{0};
                this->u8(0x2F5u) = uint8_t{0x89};
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
            }
            else if (step <= 3u)
            {
                if (step == 2u)
                {
                    const uint32_t g = group(kF23AFD8Group2, 0x205, this->em().emNo());
                    const uint32_t b = this->blend(0x23B5A0u);
                    this->startMotion(0x23B5C0u, this->record(kF23AFD8Rec2[g][0]), this->record(kF23AFD8Rec2[g][1]), 0xAu, 0.0f, b);
                    this->f32(0x600u) = 10.0f;
                    this->nextStepInto(); // [fr]
                }
                const float v = this->f32(0x600u);
                if (flt(0.0f, v))
                {
                    this->u32(0x16D0u) = this->u32(0x16D0u) | 0x2000u;
                    this->f32(0x600u) = fsub(v, this->f32(0x5A8u));
                }
                if (this->moveMotion(0x23B614u))
                {
                    this->call(0x26EE40u, 0x23B628u, {this->s(), word(0u), word(0u)});
                    this->recover(0x23B630u);
                }
                else
                    this->nullSpeeds(0x23B648u, 0x23B654u);
            }
        }

        // func_0023B968: the guard-break reaction: a motion chosen by enemy number (some by a random pick, each pick's record pair
        // read from the pack; a few by the enemy's own flags or +0x2F7), then a wait turned toward Gene, a second and third
        // motion (steps 2 .. 5: the catch-up with the weapon hand set, +0x708) and a last one (steps 6, 7) ending in the next action
        EM_ACT(F23B968, 0x60u)
        {
            this->u32(0x16D0u) = this->u32(0x16D0u) | 0x400u;
            const uint32_t step = this->step();
            // the turn toward Gene, the motion, the null speeds: the walk of steps 2 .. 5
            const auto follow = [this]() {
                const uint32_t pos = this->playerPos(0x23C484u);
                this->turnTo(0x23C4A4u, pos, 0.09817477f);
                if (this->moveMotion(0x23C4ACu))
                    this->nextStep();
                this->nullSpeeds(0x23C4D4u, 0x23C4E0u);
            };
            if (step == 0u)
            {
                uint32_t a = 0u, b = 0u;
                const auto pair = [&](uint32_t first, uint32_t second) {
                    a = this->record(first);
                    b = this->record(second);
                };
                // a random pick among record pairs (r % count)
                const auto pick = [&](uint32_t ra, std::initializer_list<uint32_t> offsets) {
                    const uint32_t r = this->call(0x31CFE0u, ra, {});
                    const uint32_t i = 2u * (r % static_cast<uint32_t>(offsets.size() / 2u));
                    pair(offsets.begin()[i], offsets.begin()[i + 1u]);
                };
                this->clear1864();
                switch (static_cast<int32_t>(this->em().emNo()))
                {
                    default: case 0x202:
                    {
                        pick(0x23B9F4u, {0x3C4u, 0x3C8u, 0x3CCu, 0x3D0u, 0x3D4u, 0x3D8u, 0x3DCu, 0x3E0u, 0x3ECu, 0x3F0u});
                        break;
                    }
                    case 0x204:
                    {
                        if ((this->call(0x31CFE0u, 0x23BA84u, {}) & 1u) != 0u)
                            pick(0x23BA98u, {0x3C4u, 0x3C8u, 0x3CCu, 0x3D0u, 0x3D4u, 0x3D8u, 0x3DCu, 0x3E0u, 0x3ECu, 0x3F0u});
                        else
                            pair(0x2B4u, 0x2B8u);
                        break;
                    }
                    case 0x213: case 0x217:
                    {
                        if ((this->call(0x31CFE0u, 0x23BB34u, {}) & 1u) != 0u)
                            pair(0x2FA4u, 0x2FA8u);
                        else
                            pair(0x2FACu, 0x2FB0u);
                        break;
                    }
                    case 0x275: case 0x276:
                    {
                        pair(0x23E8u, 0x23ECu);
                        break;
                    }
                    case 0x242: case 0x243:
                    {
                        pair(0x36B8u, 0x36BCu);
                        break;
                    }
                    case 0x244:
                    {
                        pair(0x36B8u, 0x36C0u);
                        break;
                    }
                    
                case 0x21A:    case 0x21B:    case 0x21C:    case 0x21D:    case 0x21E:    case 0x225:    case 0x22C:    case 0x22D:    case 0x22E:    case 0x22F:    case 0x248:    case 0x249:    case 0x24C:    case 0x24D:    case 0x24E:    case 0x25A:
                    {
                        if ((this->call(0x31CFE0u, 0x23BBFCu, {}) & 1u) != 0u)
                            pair(0x13E8u, 0x13ECu);
                        else
                            pair(0x13F0u, 0x13F4u);
                        break;
                    }
                    case 0x252:
                    {
                        pair(0x24F4u, 0x24F8u);
                        break;
                    }
                    case 0x20A: case 0x20D: case 0x245: case 0x247:
                    {
                        pick(0x23BC38u, {0xB84u, 0xB88u, 0xB8Cu, 0xB90u, 0xB94u, 0xB98u, 0xB9Cu, 0xBA0u, 0xBA4u, 0xBA8u, 0xBACu, 0xBB0u, 0xBB4u, 0xBB8u, 0xBBCu, 0xBC0u, 0xBC4u, 0xBC8u});
                        break;
                    }
                    case 0x218: case 0x246:
                    {
                        pick(0x23BD08u, {0x3BBCu, 0x3BC0u, 0x3BC4u, 0x3BC8u});
                        break;
                    }
                    case 0x278: case 0x279:
                    {
                        pick(0x23BD40u, {0x2084u, 0x2088u, 0x208Cu, 0x2090u, 0x2094u, 0x2098u, 0x209Cu, 0x20A0u});
                        break;
                    }
                    case 0x20B:
                    {
                        pick(0x23BDA8u, {0x1E4Cu, 0x1E50u, 0x1E54u, 0x1E58u});
                        break;
                    }
                    case 0x20C: case 0x24F:
                    {
                        pick(0x23BDE0u, {0x1F98u, 0x1F9Cu, 0x1FA0u, 0x1FA4u});
                        break;
                    }
                    case 0x20E:
                    {
                        pick(0x23BE18u, {0x2FBCu, 0x2FC0u, 0x2FC4u, 0x2FC8u, 0x2FCCu, 0x2FD0u});
                        break;
                    }
                    case 0x205: case 0x207:
                    {
                        pair(0x17F8u, 0x17FCu);
                        break;
                    }
                    case 0x224:
                    {
                        if ((this->call(0x31CFE0u, 0x23BE88u, {}) & 1u) != 0u)
                            pair(0x18DCu, 0x18E0u);
                        else
                            pair(0x18E4u, 0x18E8u);
                        break;
                    }
                    case 0x241:
                    {
                        if ((this->call(0x31CFE0u, 0x23BEB4u, {}) & 1u) != 0u)
                            pair(0x3B1Cu, 0x3B20u);
                        else
                            pair(0x3B24u, 0x3B28u);
                        break;
                    }
                    case 0x206:
                    {
                        pair(0x1890u, 0x1894u);
                        break;
                    }
                    case 0x208:
                    {
                        pair(0x1EA0u, 0x1EA4u);
                        break;
                    }
                    case 0x209:
                    {
                        if ((this->call(0x31CFE0u, 0x23BF00u, {}) & 1u) != 0u)
                            pair(0x34F4u, 0x34F8u);
                        else
                            pair(0x34FCu, 0x3500u);
                        break;
                    }
                    case 0x21F:
                    {
                        if ((this->call(0x31CFE0u, 0x23BF2Cu, {}) & 1u) != 0u)
                            pair(0x35C0u, 0x35C4u);
                        else
                            pair(0x34FCu, 0x3500u);
                        break;
                    }
                    case 0x250: case 0x251:
                    {
                        pick(0x23BF58u, {0x1A30u, 0x1A34u, 0x1A38u, 0x1A3Cu, 0x1A40u, 0x1A44u});
                        break;
                    }
                    case 0x260:
                    {
                        pick(0x23BFB8u, {0x31C4u, 0x31C8u, 0x31CCu, 0x31D0u, 0x31D4u, 0x31D8u, 0x31DCu, 0x31E0u});
                        break;
                    }
                    case 0x20F: case 0x210: case 0x226:
                    {
                        pair(0xF94u, 0xF98u);
                        break;
                    }
                    case 0x220: case 0x221: case 0x222:
                    {
                        if ((this->call(0x31CFE0u, 0x23C170u, {}) & 1u) != 0u)
                            pair(0x1D68u, 0x1D6Cu);
                        else
                            pair(0x1D70u, 0x1D74u);
                        break;
                    }
                    case 0x223:
                    {
                        pair(0x2D38u, 0x2D3Cu);
                        break;
                    }
                    case 0x256:
                    {
                        pick(0x23C1D4u, {0x2AFCu, 0x2B00u, 0x2B04u, 0x2B08u});
                        break;
                    }
                    case 0x27E:
                    {
                        pick(0x23C20Cu, {0x2C40u, 0x2C44u, 0x2C48u, 0x2C4Cu});
                        break;
                    }
                    case 0x214: case 0x215:
                    {
                        pair(0x1A98u, 0x1A9Cu);
                        if (this->u8(0x2F7u) != 0u)
                        {
                            a = this->record(0x13E8u);
                            b = 0u;
                            const uint32_t base = this->call(fn::kSeBase, 0x23BBC0u, {this->s()});
                            this->sound(0x23BBECu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xBu))));
                        }
                        break;
                    }
                    case 0x264:
                    {
                        pair(0x33B8u, 0x33BCu);
                        if (const uint32_t h = this->u32(0x740u); h != 0u)
                            this->call(0x27DAF0u, 0x23C03Cu, {word(h)});
                        break;
                    }
                    case 0x265:
                    {
                        if ((this->u32(0x16D4u) & 0x20000000u) != 0u)
                            pair(0x3770u, 0x3774u);
                        else
                        {
                            pair(0x372Cu, 0x3730u);
                            if (const uint32_t h = this->u32(0x744u); h != 0u)
                                this->call(0x27EA50u, 0x23C088u, {word(h), word(2u)});
                        }
                        break;
                    }
                    case 0x270:
                    {
                        pair(0x2224u, 0x2228u);
                        if (this->u8(0x2F7u) != 0u)
                            b = this->record(0x222Cu);
                        break;
                    }
                    case 0x271:
                    {
                        pair(0x2248u, 0x224Cu);
                        if (this->u8(0x2F7u) != 0u)
                            b = this->record(0x2250u);
                        break;
                    }
                    case 0x272:
                    {
                        pair(0x2230u, 0x2234u);
                        if (this->u8(0x2F7u) != 0u)
                            b = this->record(0x2238u);
                        break;
                    }
                    case 0x273:
                    {
                        pair(0x2254u, 0x2258u);
                        if (this->u8(0x2F7u) != 0u)
                            b = this->record(0x225Cu);
                        break;
                    }
                    case 0x274:
                    {
                        pair(0x223Cu, 0x2240u);
                        if (this->u8(0x2F7u) != 0u)
                            b = this->record(0x2244u);
                        break;
                    }
                    case 0x211:
                    {
                        if ((this->u32(0x16D4u) & 0x20u) != 0u)
                            pair(0x24ACu, 0x24B0u);
                        else
                            pair(0xF94u, 0xF98u);
                        break;
                    }
                    case 0x26A:
                    {
                        const uint32_t k = this->call(0x31CFE0u, 0x23C24Cu, {}) & 1u;
                        if (k == 0u)
                            pair(0x3D54u, 0x3D58u);
                        else
                            pair(0x3D5Cu, 0x3D60u);
                        if (const uint32_t h = this->u32(0x748u); h != 0u)
                            this->call(0x281278u, k == 0u ? 0x23C288u : 0x23C2DCu, {word(h), word(k)});
                        if (const uint32_t h = this->u32(0x74Cu); h != 0u)
                            this->call(0x283188u, k == 0u ? 0x23C29Cu : 0x23C2F0u, {word(h), word(k)});
                        if (const uint32_t h = this->u32(0x750u); h != 0u)
                            this->call(0x283188u, k == 0u ? 0x23C2B0u : 0x23C304u, {word(h), word(k)});
                        break;
                    }
                }
                if (this->u32(0x6ECu) != 0u)
                    pair(0x3E4u, 0x3E8u);
                const uint32_t bl = this->blend(0x23C32Cu);
                this->startMotion(0x23C34Cu, a, b, 0xAu, 0.0f, bl);
                this->u32(0x5F0u) = 1u;
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                const int32_t t = this->em().emNo();
                if (t < 0x264 || (t >= 0x266 && t != 0x26A))
                {
                    const uint32_t pos = this->playerPos(0x23C388u);
                    this->turnTo(0x23C3A8u, pos, 0.19634955f);
                }
                if (this->moveMotion(0x23C3B0u))
                    this->recover(0x23C3C0u);
                this->nullSpeeds(0x23C4D4u, 0x23C4E0u);
            }
            else if (step <= 5u)
            {
                if (step == 2u)
                {
                    this->clear1864();
                    const uint32_t bl = this->blend(0x23C3D4u);
                    this->startMotion(0x23C400u, this->record(0x2F24u), this->record(0x2F28u), 0xAu, 0.0f, bl);
                    if (const uint32_t h = this->u32(0x708u); h != 0u)
                        this->call(0x1D05D8u, 0x23C414u, {word(h)}); // Obj1D00_SetState_7_2
                    this->u32(0x5F4u) = 1u;
                    this->nextStepInto(); // [fr] the store step 4 shares
                }
                else if (step == 4u)
                {
                    this->clear1864();
                    const uint32_t bl = this->blend(0x23C430u);
                    this->startMotion(0x23C45Cu, this->record(0x2F9Cu), this->record(0x2FA0u), 3u, 0.0f, bl);
                    if (const uint32_t h = this->u32(0x708u); h != 0u)
                        this->call(0x1D0638u, 0x23C470u, {word(h)}); // Obj1D00_SetState_7_8
                    this->nextStepInto(); // [fr]
                }
                follow();
            }
            else if (step <= 7u)
            {
                if (step == 6u)
                {
                    this->clear1864();
                    const uint32_t bl = this->blend(0x23C4F4u);
                    this->startMotion(0x23C520u, this->record(0x2F2Cu), this->record(0x2F30u), 3u, 0.0f, bl);
                    if (const uint32_t h = this->u32(0x708u); h != 0u)
                        this->call(0x1D05F8u, 0x23C534u, {word(h)}); // Obj1D00_SetState_7_4
                    this->nextStepInto(); // [fr]
                }
                const uint32_t pos = this->playerPos(0x23C548u);
                this->turnTo(0x23C568u, pos, 0.09817477f);
                if (this->moveMotion(0x23C570u))
                {
                    this->nullSpeeds(0x23C588u, 0x23C594u);
                    this->recover(0x23C59Cu);
                    if (const uint32_t h = this->u32(0x708u); h != 0u)
                        this->call(0x1D05C0u, 0x23C5B0u, {word(h)}); // Obj1D00_ClearState_7
                    return;
                }
                this->nullSpeeds(0x23C5C8u, 0x23C5D4u);
            }
            if ((this->u16(0x3ACu) & 3u) != 0u && this->u32(0x5F0u) != 0u)
            {
                this->u32(0x5F0u) = 0u;
                this->call(0x2744E0u, 0x23C5FCu, {this->s()});
            }
        }

        // func_0023C620: the guard-break reaction (the variant of func_0023B968 with the +0x2F7 picks): a motion chosen by enemy number (some by a random pick, each pick's record pair
        // read from the pack; a few by the enemy's own flags or +0x2F7), then a wait turned toward Gene, a second and third
        // motion (steps 2 .. 5: the catch-up with the weapon hand set, +0x708) and a last one (steps 6, 7) ending in the next action
        EM_ACT(F23C620, 0x60u)
        {
            this->u32(0x16D0u) = this->u32(0x16D0u) | 0x400u;
            const uint32_t step = this->step();
            // the turn toward Gene, the motion, the null speeds: the walk of steps 2 .. 5
            const auto follow = [this]() {
                const uint32_t pos = this->playerPos(0x23D274u);
                this->turnTo(0x23D294u, pos, 0.09817477f);
                if (this->moveMotion(0x23D29Cu))
                    this->nextStep();
                this->nullSpeeds(0x23D2C4u, 0x23D2D0u);
            };
            if (step == 0u)
            {
                uint32_t a = 0u, b = 0u;
                const auto pair = [&](uint32_t first, uint32_t second) {
                    a = this->record(first);
                    b = this->record(second);
                };
                // a random pick among record pairs (r % count)
                const auto pick = [&](uint32_t ra, std::initializer_list<uint32_t> offsets) {
                    const uint32_t r = this->call(0x31CFE0u, ra, {});
                    const uint32_t i = 2u * (r % static_cast<uint32_t>(offsets.size() / 2u));
                    pair(offsets.begin()[i], offsets.begin()[i + 1u]);
                };
                this->clear1864();
                switch (static_cast<int32_t>(this->em().emNo()))
                {
                    default: case 0x202:
                    {
                        pick(0x23c6acu, {0x3C4u, 0x3C8u, 0x3CCu, 0x3D0u, 0x3D4u, 0x3D8u, 0x3DCu, 0x3E0u, 0x3E4u, 0x3E8u, 0x3ECu, 0x3F0u});
                        if (this->u8(0x2F7u) != 0u)
                            pair(0x3E4u, 0x3E8u);
                        break;
                    }
                    case 0x204:
                    {
                        if ((this->call(0x31CFE0u, 0x23c780u, {}) & 1u) != 0u)
                            pick(0x23c794u, {0x3C4u, 0x3C8u, 0x3CCu, 0x3D0u, 0x3D4u, 0x3D8u, 0x3DCu, 0x3E0u, 0x3E4u, 0x3E8u, 0x3ECu, 0x3F0u});
                        else
                            pair(0x2B4u, 0x2B8u);
                        break;
                    }
                    case 0x213: case 0x217:
                    {
                        if ((this->call(0x31CFE0u, 0x23c840u, {}) & 1u) != 0u)
                            pair(0x2FA4u, 0x2FA8u);
                        else
                            pair(0x2FACu, 0x2FB0u);
                        break;
                    }
                    case 0x275: case 0x276:
                    {
                        pair(0x23E8u, 0x23ECu);
                        break;
                    }
                    case 0x242: case 0x243:
                    {
                        pair(0x36B8u, 0x36BCu);
                        break;
                    }
                    case 0x244:
                    {
                        pair(0x36B8u, 0x36C0u);
                        break;
                    }
                    case 0x256:
                    {
                        pick(0x23c89cu, {0x2AFCu, 0x2B00u, 0x2B04u, 0x2B08u, 0x2BE4u, 0x2BE8u});
                        break;
                    }
                    case 0x27E:
                    {
                        pick(0x23c8fcu, {0x2C40u, 0x2C44u, 0x2C48u, 0x2C4Cu});
                        break;
                    }
                    case 0x21A:
                    case 0x21B:
                    case 0x21C:
                    case 0x21D:
                    case 0x21E:
                    case 0x225:
                    case 0x22C:
                    case 0x22D:
                    case 0x22E:
                    case 0x22F:
                    case 0x248:
                    case 0x249:
                    case 0x24C:
                    case 0x24D:
                    case 0x24E:
                    case 0x25A:
                    {
                        if ((this->call(0x31CFE0u, 0x23c9a0u, {}) & 1u) != 0u)
                            pair(0x13E8u, 0x13ECu);
                        else
                            pair(0x13F0u, 0x13F4u);
                        if (this->u8(0x2F7u) != 0u)
                            pair(0x13F0u, 0x13F4u);
                        break;
                    }
                    case 0x252:
                    {
                        pair(0x24F4u, 0x24F8u);
                        break;
                    }
                    case 0x20A: case 0x20D: case 0x245: case 0x247:
                    {
                        pick(0x23ca00u, {0xB84u, 0xB88u, 0xB8Cu, 0xB90u, 0xB94u, 0xB98u, 0xB9Cu, 0xBA0u, 0xBA4u, 0xBA8u, 0xBACu, 0xBB0u});
                        if (this->u8(0x2F7u) != 0u)
                            pair(0xB8Cu, 0xB90u);
                        break;
                    }
                    case 0x218: case 0x246:
                    {
                        pick(0x23cad4u, {0x3BBCu, 0x3BC0u, 0x3BC4u, 0x3BC8u});
                        break;
                    }
                    case 0x278:
                    {
                        pick(0x23cb0cu, {0x2084u, 0x2088u, 0x208Cu, 0x2090u, 0x2094u, 0x2098u, 0x209Cu, 0x20A0u});
                        if (this->u8(0x2F7u) != 0u)
                            pair(0x2084u, 0x2088u);
                        break;
                    }
                    case 0x279:
                    {
                        pick(0x23cba0u, {0x2084u, 0x2088u, 0x208Cu, 0x2090u, 0x2094u, 0x2098u, 0x209Cu, 0x20A0u});
                        break;
                    }
                    case 0x20B:
                    {
                        pick(0x23cc08u, {0x1E4Cu, 0x1E50u, 0x1E54u, 0x1E58u});
                        break;
                    }
                    case 0x20C: case 0x24F:
                    {
                        pick(0x23cc40u, {0x1F98u, 0x1F9Cu, 0x1FA0u, 0x1FA4u});
                        break;
                    }
                    case 0x20E:
                    {
                        pick(0x23cc78u, {0x2FBCu, 0x2FC0u, 0x2FC4u, 0x2FC8u, 0x2FCCu, 0x2FD0u});
                        break;
                    }
                    case 0x205: case 0x207:
                    {
                        pair(0x17F8u, 0x17FCu);
                        break;
                    }
                    case 0x224:
                    {
                        if ((this->call(0x31CFE0u, 0x23cce8u, {}) & 1u) != 0u)
                            pair(0x18DCu, 0x18E0u);
                        else
                            pair(0x18E4u, 0x18E8u);
                        break;
                    }
                    case 0x241:
                    {
                        if ((this->call(0x31CFE0u, 0x23cd14u, {}) & 1u) != 0u)
                            pair(0x3B1Cu, 0x3B20u);
                        else
                            pair(0x3B24u, 0x3B28u);
                        break;
                    }
                    case 0x206:
                    {
                        pair(0x1890u, 0x1894u);
                        break;
                    }
                    case 0x208:
                    {
                        pair(0x1EA0u, 0x1EA4u);
                        break;
                    }
                    case 0x209:
                    {
                        if ((this->call(0x31CFE0u, 0x23cd60u, {}) & 1u) != 0u)
                            pair(0x34F4u, 0x34F8u);
                        else
                            pair(0x34FCu, 0x3500u);
                        break;
                    }
                    case 0x21F:
                    {
                        if ((this->call(0x31CFE0u, 0x23cd8cu, {}) & 1u) != 0u)
                            pair(0x35C0u, 0x35C4u);
                        else
                            pair(0x34FCu, 0x3500u);
                        break;
                    }
                    case 0x250: case 0x251:
                    {
                        pick(0x23cdb8u, {0x1A30u, 0x1A34u, 0x1A38u, 0x1A3Cu, 0x1A40u, 0x1A44u});
                        if (this->u8(0x2F7u) != 0u)
                            pair(0x1A38u, 0x1A3Cu);
                        break;
                    }
                    case 0x260:
                    {
                        pick(0x23ce40u, {0x31C4u, 0x31C8u, 0x31CCu, 0x31D0u, 0x31D4u, 0x31D8u, 0x31DCu, 0x31E0u});
                        if (this->u8(0x2F7u) != 0u)
                            pair(0x31CCu, 0x31D0u);
                        break;
                    }
                    case 0x20F: case 0x210: case 0x211: case 0x226:
                    {
                        pair(0xF94u, 0xF98u);
                        break;
                    }
                    case 0x270:
                    {
                        pair(0x2224u, 0x2228u);
                        break;
                    }
                    case 0x271:
                    {
                        pair(0x2248u, 0x224Cu);
                        break;
                    }
                    case 0x272:
                    {
                        pair(0x2230u, 0x2234u);
                        break;
                    }
                    case 0x273:
                    {
                        pair(0x2254u, 0x2258u);
                        break;
                    }
                    case 0x274:
                    {
                        pair(0x223Cu, 0x2240u);
                        break;
                    }
                    case 0x220: case 0x221: case 0x222:
                    {
                        if ((this->call(0x31CFE0u, 0x23cff8u, {}) & 1u) != 0u)
                            pair(0x1D68u, 0x1D6Cu);
                        else
                            pair(0x1D70u, 0x1D74u);
                        break;
                    }
                    case 0x223:
                    {
                        pair(0x2D38u, 0x2D3Cu);
                        break;
                    }
                    case 0x214: case 0x215:
                    {
                        pair(0x1A98u, 0x1A9Cu);
                        if (this->u8(0x2F7u) != 0u)
                        {
                            a = this->record(0x13E8u);
                            b = 0u;
                            const uint32_t base = this->call(fn::kSeBase, 0x23c964u, {this->s()});
                            this->sound(0x23c990u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xBu))));
                        }
                        break;
                    }
                    case 0x264:
                    {
                        pair(0x33B8u, 0x33BCu);
                        if (const uint32_t h = this->u32(0x740u); h != 0u)
                            this->call(0x27DAF0u, 0x23cef8u, {word(h)});
                        break;
                    }
                    case 0x265:
                    {
                        if ((this->u32(0x16D4u) & 0x20000000u) != 0u)
                            pair(0x3770u, 0x3774u);
                        else if ((this->call(0x31CEF8u, 0x23cf2cu, {}) & 1u) != 0u)
                        {
                            pair(0x372Cu, 0x3730u);
                            if (const uint32_t h = this->u32(0x744u); h != 0u)
                                this->call(0x27EA50u, 0x23cf5cu, {word(h), word(2u)});
                        }
                        else
                        {
                            pair(0x3768u, 0x376Cu);
                            if (const uint32_t h = this->u32(0x744u); h != 0u)
                                this->call(0x27EA50u, 0x23cf88u, {word(h), word(3u)});
                        }
                        break;
                    }
                    case 0x26A:
                    {
                        const uint32_t k = this->call(0x31CFE0u, 0x23d03cu, {}) & 1u;
                        if (k == 0u)
                            pair(0x3D54u, 0x3D58u);
                        else
                            pair(0x3D5Cu, 0x3D60u);
                        if (const uint32_t h = this->u32(0x748u); h != 0u)
                            this->call(0x281278u, k == 0u ? 0x23d078u : 0x23d0ccu, {word(h), word(k)});
                        if (const uint32_t h = this->u32(0x74Cu); h != 0u)
                            this->call(0x283188u, k == 0u ? 0x23d08cu : 0x23d0e0u, {word(h), word(k)});
                        if (const uint32_t h = this->u32(0x750u); h != 0u)
                            this->call(0x283188u, k == 0u ? 0x23d0a0u : 0x23d0f4u, {word(h), word(k)});
                        break;
                    }
                }
                if (this->u32(0x6ECu) != 0u)
                    pair(0x3E4u, 0x3E8u);
                const uint32_t bl = this->blend(0x23D11Cu);
                this->startMotion(0x23D13Cu, a, b, 0xAu, 0.0f, bl);
                this->u32(0x5F0u) = 1u;
                this->nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                const int32_t t = this->em().emNo();
                if (t < 0x264 || (t >= 0x266 && t != 0x26A))
                {
                    const uint32_t pos = this->playerPos(0x23D178u);
                    this->turnTo(0x23D198u, pos, 0.19634955f);
                }
                if (this->moveMotion(0x23D1A0u))
                    this->recover(0x23D1B0u);
                this->nullSpeeds(0x23D2C4u, 0x23D2D0u);
            }
            else if (step <= 5u)
            {
                if (step == 2u)
                {
                    this->clear1864();
                    const uint32_t bl = this->blend(0x23D1C4u);
                    this->startMotion(0x23D1F0u, this->record(0x2F24u), this->record(0x2F28u), 0xAu, 0.0f, bl);
                    if (const uint32_t h = this->u32(0x708u); h != 0u)
                        this->call(0x1D05D8u, 0x23D204u, {word(h)}); // Obj1D00_SetState_7_2
                    this->u32(0x5F4u) = 1u;
                    this->nextStepInto(); // [fr] the store step 4 shares
                }
                else if (step == 4u)
                {
                    this->clear1864();
                    const uint32_t bl = this->blend(0x23D220u);
                    this->startMotion(0x23D24Cu, this->record(0x2F9Cu), this->record(0x2FA0u), 3u, 0.0f, bl);
                    if (const uint32_t h = this->u32(0x708u); h != 0u)
                        this->call(0x1D0638u, 0x23D260u, {word(h)}); // Obj1D00_SetState_7_8
                    this->nextStepInto(); // [fr]
                }
                follow();
            }
            else if (step <= 7u)
            {
                if (step == 6u)
                {
                    this->clear1864();
                    const uint32_t bl = this->blend(0x23D2E4u);
                    this->startMotion(0x23D310u, this->record(0x2F2Cu), this->record(0x2F30u), 3u, 0.0f, bl);
                    if (const uint32_t h = this->u32(0x708u); h != 0u)
                        this->call(0x1D05F8u, 0x23D324u, {word(h)}); // Obj1D00_SetState_7_4
                    this->nextStepInto(); // [fr]
                }
                const uint32_t pos = this->playerPos(0x23D338u);
                this->turnTo(0x23D358u, pos, 0.09817477f);
                if (this->moveMotion(0x23D360u))
                {
                    this->nullSpeeds(0x23D378u, 0x23D384u);
                    this->recover(0x23D38Cu);
                    if (const uint32_t h = this->u32(0x708u); h != 0u)
                        this->call(0x1D05C0u, 0x23D3A0u, {word(h)}); // Obj1D00_ClearState_7
                    return;
                }
                this->nullSpeeds(0x23D3B8u, 0x23D3C4u);
            }
            if ((this->u16(0x3ACu) & 3u) != 0u && this->u32(0x5F0u) != 0u)
            {
                this->u32(0x5F0u) = 0u;
                this->call(0x2744E0u, 0x23D3ECu, {this->s()});
            }
        }

        // cEm00_idleChooseNext (0x23D7D0): the idle of the enemies. Step 0 picks the motion by enemy number (kIdleRec by kIdleGroup),
        // its effect and sound, and the turn toward the held-by object's position; step 1 plays it, turned toward Gene for the first
        // +0x5F0 updates, and at its end picks the next phase by enemy number (kNextGroup), the game level and random rolls.
        constexpr uint8_t kIdleGroup[0x7a] = {12, 12, 12, 12, 14, 4, 6, 7, 4, 4, 0, 0, 0, 0, 0, 1, 1, 0, 0, 5, 0, 19, 19, 19, 19, 19, 15, 16, 16, 16, 17, 12, 19, 0, 0, 0, 0, 0, 0, 19, 19, 19, 19, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 13, 2, 2, 2, 4, 5, 4, 19, 19, 0, 0, 19, 19, 19, 7, 8, 8, 19, 0, 0, 0, 3, 0, 0, 0, 19, 0, 0, 0, 0, 0, 9, 0, 0, 0, 10, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 18, 18, 0, 4, 5, 0, 0, 0, 0, 3};
        constexpr uint32_t kIdleRec[20][2] = {
            {0x3BCu, 0x3C0u}, {0x1B90u, 0x1B94u}, {0x36A8u, 0x36ACu}, {0x2BB0u, 0x2BB4u}, {0xB64u, 0xB68u}, {0x3C2Cu, 0x3C30u}, {0x1E44u, 0x1E48u},
            {0x1F90u, 0x1F94u}, {0x1A28u, 0x1A2Cu}, {0x1A28u, 0x1A2Cu}, {0x326Cu, 0x3270u}, {0x3724u, 0x3728u}, {0x17E8u, 0x17ECu},
            {0x3B0Cu, 0x3B10u}, {0x346Cu, 0x3470u}, {0x355Cu, 0x3560u}, {0x1D60u, 0x1D64u}, {0x2EC4u, 0x2EC8u}, {0x23B8u, 0x23BCu},
            {0x13C8u, 0x13CCu},
        };
        constexpr uint8_t kNextGroup[0x7f] = {1, 1, 1, 1, 1, 7, 7, 7, 8, 9, 0, 5, 4, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 6, 6, 6, 6, 6, 9, 12, 0, 12, 13, 7, 6, 0, 1, 1, 1, 1, 1, 6, 6, 6, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1, 1, 6, 6, 1, 1, 6, 6, 6, 4, 10, 10, 6, 0, 0, 0, 1, 0, 0, 0, 6, 1, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 0, 3, 3, 0, 0, 0, 0, 1};
        EM_ACT(F23D7D0, 0xA0u)
        {
            this->u32(0x16D0u) = this->u32(0x16D0u) | 0x400u;
            const uint32_t step = this->step();
            const auto marks = [this]() {
                if (static_cast<int32_t>(this->em().emNo()) == 0x21F)
                    this->call(0x260B30u, 0x23E680u, {this->s()}); // func_00260B30
            };
            if (step > 1u)
            {
                marks();
                return;
            }
            if (step == 0u)
            {
                this->clear1864();
                const uint32_t g = group(kIdleGroup, 0x205, this->em().emNo());
                uint32_t a = this->record(kIdleRec[g][0]), b = this->record(kIdleRec[g][1]);
                uint32_t renderId = 0x4E2u, renderCount = 1u, renderFlag = 0u, renderObj = 0u;
                if (g == 5u)
                    this->call(0x26B1E8u, 0x23D8CCu, {this->s()}); // ReleaseField6ECByTag564
                else if (g == 15u)
                {
                    if ((this->irand(0x23D96Cu) & 1u) != 0u)
                    {
                        a = this->record(kIdleRec[14][0]);
                        b = this->record(kIdleRec[14][1]);
                    }
                    else
                    {
                        this->call(0x2609A8u, 0x23D9B4u, {this->s(), word(0x14u), word(0x1Au), word(0x37u), word(0u), word(0xF0u)});
                        renderId = 0x77u;
                        renderCount = 0xEu;
                        renderFlag = 2u;
                        renderObj = this->u32(0x704u);
                    }
                }
                const uint32_t blendFrames = this->blend(0x23DA10u);
                this->startMotion(0x23DA30u, a, b, 1u, 0.0f, blendFrames);
                if (const uint32_t p = this->u32(0x6F0u); p != 0u)
                    this->call(0x1D04D0u, 0x23DA44u, {word(p)}); // Obj1D00_ClearState_6
                if (const uint32_t p = this->u32(0x708u); p != 0u)
                    this->call(0x1D05C0u, 0x23DA58u, {word(p)}); // Obj1D00_ClearState_7
                const uint32_t parts = this->u8(0x2B4u);
                this->template local<uint32_t>(0u) = parts;
                if (const uint32_t e = this->part(4u); e != 0u)
                    this->call(0x306838u, 0x23DAA0u, {word(0x58u), word(0x11u), word(0u), word(this->template mem<uint32_t>(e + 0xF0u)), word(0xFFFFFFFFu)}, {1.0f});
                this->sound(0x23DAC8u, 0u, 0xF6u);
                if (const int32_t no = this->em().emNo(); no >= 0x205 && (no < 0x208 || no == 0x224))
                {
                    if (const uint32_t p = this->u32(0x6F8u); p != 0u)
                        this->call(0x1D0B30u, 0x23DB08u, {word(p)}, {20.0f}); // func_001D0B30
                    if (const uint32_t p = this->u32(0x6FCu); p != 0u)
                        this->call(0x1D0B30u, 0x23DB24u, {word(p)}, {20.0f});
                }
                this->call(0x262980u, 0x23DB2Cu, {this->s()}); // cEm00_armAttackVolume
                this->em().timerA() = 0;
                if (const uint32_t h = this->u32(0x698u); h != 0u)
                {
                    if (const uint32_t k = this->template mem<uint32_t>(h + 0x34u); k != 0u)
                    {
                        const uint32_t dest = this->self + 0x5D0u;
                        this->em().timerA() = 0xA;
                        const uint32_t src = this->template mem<uint32_t>(k + 0xF0u);
                        if (dest != src)
                            for (uint32_t i = 0; i < 12u; i += 4u)
                                this->template mem<uint32_t>(dest + i) = static_cast<uint32_t>(this->template mem<uint32_t>(src + i));
                    }
                }
                if ((renderId ^ 0x4E2u) != 0u)
                    this->call(0x2A8608u, 0x23DB94u, {this->s(), word(renderId), word(renderCount), word(0u), word(renderFlag), word(renderObj)});
                this->nextStepInto(); // [fr]
            }
            // step 1: the turn toward the held-by object's position, then the motion
            const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
            if (left != 0u)
            {
                this->em().timerA() = static_cast<int32_t>(left - 1u);
                this->turnTo(0x23DBD0u, this->self + 0x5D0u, 0.3926991f);
            }
            if (!(this->moveMotion(0x23DBD8u) || this->seq(0x10u)))
            {
                this->nullSpeeds(0x23E65Cu, 0x23E668u);
                marks();
                return;
            }
            this->u16(0x17CAu) = uint16_t{0x1E};
            this->call(0x26EE40u, 0x23DC04u, {this->s(), word(0u), word(0u)});
            if ((this->irand(0x23DC0Cu) & 3u) == 0u && this->call(0x268068u, 0x23DC24u, {this->s(), word(1u)}) != 0u)
                return;
            // the next phase (mode 0, step 0)
            const auto go = [this](uint8_t phase, uint8_t arg) {
                this->setState(0, phase, 0, arg);
                return true;
            };
            const auto field = [this]() { return this->u32(0x6ECu) != 0u; };
            const auto grab = [this](uint32_t ra) { return this->call(0x270D00u, ra, {this->s()}) != 0u; }; // func_00270D00
            const auto level = [this](uint32_t ra) { return this->call(0x1FA010u, ra, {word(0x569B70u)}); }; // cCoreSave_getGameLevel
            struct Rolls
            {
                uint32_t level, six, three, seven, grab, sixB, sevenB, grabB, sixC;
            };
            // the chain of the fighting enemies: true = the phase is set
            const auto chain = [&](const Rolls &r, bool firstSix) {
                const uint32_t l = level(r.level);
                if (l >= 2u && l <= 4u)
                {
                    if (firstSix && this->irand(r.six) % 6u == 0u)
                        return go(0xA, 1);
                    if ((this->irand(r.three) & 3u) != 0u)
                        return false;
                    if ((this->irand(r.seven) & 7u) != 0u)
                        return go(0x16, 0);
                    if (field())
                        return go(0x16, 0);
                    if (grab(r.grab))
                        return go(0x4B, 0);
                    return go(0x16, 0);
                }
                if (l == 5u)
                {
                    if (firstSix && this->irand(r.sixB) % 6u == 0u)
                        return go(0xA, 1);
                    if ((this->irand(r.sevenB) & 7u) == 0u && !field() && grab(r.grabB))
                        return go(0x4B, 0);
                    if (this->irand(r.sixC) % 6u == 0u)
                        return false;
                    return go(0x16, 0);
                }
                return false;
            };
            // the way back to the idle (0x205 .. 0x209, 0x21F)
            const auto recoverIdle = [this]() {
                this->u32(0x16DCu) = 0u;
                this->u32(0x16E0u) = 0u;
                if (this->call(0x262AA8u, 0x23E2B0u, {this->s()}) == 0u)
                    this->recover(0x23E2C0u);
            };
            bool done = false;
            switch (group(kNextGroup, 0x200, this->em().emNo()))
            {
                case 1:
                    done = chain({0x23DC64u, 0x23DCA0u, 0x23DCD4u, 0x23DCE8u, 0x23DD08u, 0x23DD20u, 0x23DD54u, 0x23DD74u, 0x23DD84u}, true);
                    break;
                case 2:
                    if ((this->u32(0x16D4u) & 0x10380u) != 0u)
                        done = go(0x15, 0);
                    else if ((this->irand(0x23DDC8u) & 1u) != 0u)
                        done = go(0x16, 0);
                    else
                        done = go(0x15, 0);
                    break;
                case 3:
                    if (this->irand(0x23DDE4u) % 6u == 0u)
                        done = go(0xA, 1);
                    else if ((this->irand(0x23DE18u) & 7u) == 0u && !field() && grab(0x23DE38u))
                        done = go(0x4B, 0);
                    else if (flt(this->em().playerDist(), 9.0f))
                        done = go(0x15, 1);
                    break;
                case 4:
                    if (this->irand(0x23DE78u) % 6u == 0u)
                        done = go(0xA, 1);
                    else
                        done = chain({0x23DEB0u, 0, 0x23DEECu, 0x23DF00u, 0x23DF20u, 0, 0x23DF38u, 0x23DF58u, 0x23DF68u}, false);
                    break;
                case 5:
                    if (this->irand(0x23DF94u) % 6u == 0u)
                    {
                        done = go(0xA, 1);
                        break;
                    }
                    if (const uint32_t l = level(0x23DFC8u); l >= 2u && l <= 4u)
                    {
                        if ((this->irand(0x23E004u) & 3u) == 0u)
                            done = go(0x16, 0);
                    }
                    else if (l == 5u && this->irand(0x23E020u) % 6u != 0u)
                        done = go(0x16, 0);
                    break;
                case 6:
                    done = chain({0x23E050u, 0x23E08Cu, 0x23E0C0u, 0x23E0D4u, 0x23E0F4u, 0x23E10Cu, 0x23E140u, 0x23E160u, 0x23E170u}, true);
                    break;
                case 7:
                    if ((this->irand(0x23E19Cu) & 1u) != 0u)
                        done = go(0x16, 0);
                    else
                    {
                        if ((this->irand(0x23E1B0u) & 1u) != 0u)
                            recoverIdle();
                        else
                            go(0xA, 1);
                        return;
                    }
                    break;
                case 8:
                    if (fle(this->f32(0x16E4u), 0.0f) && (this->irand(0x23E1F4u) & 3u) == 0u)
                    {
                        go(0x2D, 0);
                        this->f32(0x16E4u) = 300.0f;
                        return;
                    }
                    if ((this->irand(0x23E228u) & 1u) != 0u && this->u32(0x700u) != 0u &&
                        this->call(0x1D0B08u, 0x23E248u, {word(this->u32(0x700u))}) == 0u)
                    {
                        go(0x16, 0);
                        return;
                    }
                    if ((this->irand(0x23E258u) & 1u) != 0u)
                        recoverIdle();
                    else
                        go(0xA, 1);
                    return;
                case 9:
                    if ((this->irand(0x23E280u) & 1u) != 0u)
                    {
                        go(0x16, 0);
                        return;
                    }
                    if ((this->irand(0x23E294u) & 1u) != 0u)
                        recoverIdle();
                    else
                        go(0xA, 1);
                    return;
                case 10:
                {
                    const uint32_t l = level(0x23E2E4u);
                    const bool high = l >= 3u && l <= 5u;
                    if (static_cast<int32_t>(this->em().emNo()) == 0x251 && (this->irand(high ? 0x23E3BCu : 0x23E31Cu) & 3u) == 0u)
                        done = go(0x22, 0);
                    else if (!high)
                    {
                        if ((this->irand(0x23E330u) & 7u) == 0u)
                            done = go(0x16, 0);
                        else if (this->irand(0x23E344u) % 3u == 0u)
                            done = go(0x20, 1);
                        else if (this->irand(0x23E378u) % 6u == 0u)
                            done = go(0xA, 1);
                    }
                    else if (this->irand(0x23E3D0u) % 3u == 0u)
                        done = go(0x16, 0);
                    else if (this->irand(0x23E3F0u) % 3u == 0u)
                        done = go(0x20, 1);
                    else if (this->irand(0x23E424u) % 6u == 0u)
                        done = go(0xA, 1);
                    break;
                }
                case 11:
                {
                    const uint32_t l = level(0x23E460u);
                    if (l >= 3u && l <= 5u)
                    {
                        if (this->irand(0x23E4D0u) % 3u == 0u)
                            done = go(0x16, 0);
                        else if (this->irand(0x23E4F4u) % 6u == 0u)
                            done = go(0xA, 1);
                    }
                    else if ((this->irand(0x23E484u) & 7u) == 0u)
                        done = go(0x16, 0);
                    else if (this->irand(0x23E498u) % 6u == 0u)
                        done = go(0xA, 1);
                    break;
                }
                case 12:
                {
                    if (this->irand(0x23E52Cu) % 6u == 0u)
                    {
                        go(0x12, 1);
                        return;
                    }
                    const uint32_t l = level(0x23E560u);
                    if (l >= 2u && l <= 4u)
                        go((this->irand(0x23E59Cu) & 3u) != 0u ? 0x15 : 0x16, 0);
                    else if (l == 5u)
                        go(this->irand(0x23E5B8u) % 6u != 0u ? 0x16 : 0x15, 0);
                    else
                        go(0x15, 0);
                    return;
                }
                case 13:
                    go(0x15, 0);
                    return;
                default:
                    break;
            }
            if (done)
                return;
            if (field())
            {
                go(0x47, 0);
                return;
            }
            if ((this->irand(0x23E5F8u) & 7u) == 0u && !field() && grab(0x23E618u))
            {
                go(0x4B, 0);
                return;
            }
            this->setState(0, 0x15, 0, 0);
            this->nullSpeeds(0x23E65Cu, 0x23E668u);
            marks();
        }

#undef EM_ACT
    }

    // Family "em_acts" (KAMITE_NATIVE_OFF=em_acts: the recompiled functions with their hooks).
    void registerActENatives()
    {
        add<F244610>("func_00244610", 0x244610u, 0xF8u);
        add<F23F970>("func_0023F970", 0x23F970u, 0x118u);
        add<F23D410>("func_0023D410", 0x23D410u, 0x158u);
        add<F23D568>("func_0023D568", 0x23D568u, 0x268u);
        add<F23A950>("func_0023A950", 0x23A950u, 0x180u);
        add<F23ADB8>("func_0023ADB8", 0x23ADB8u, 0x220u);
        add<F23AAD0>("func_0023AAD0", 0x23AAD0u, 0x2E8u);
        add<F241500>("func_00241500", 0x241500u, 0x408u);
        add<F2412A8>("func_002412A8", 0x2412A8u, 0x258u);
        add<F23F5C8>("func_0023F5C8", 0x23F5C8u, 0x3A8u);
        add<F240FA0>("cEm00_stepDropToFloor", 0x240FA0u, 0x308u);
        add<F241EB0>("func_00241EB0", 0x241EB0u, 0x4D8u);
        add<F242388>("cEm00_stepCircleTargetTurn", 0x242388u, 0x318u);
        add<F2426A0>("func_002426A0", 0x2426A0u, 0x1E0u);
        add<F242880>("func_00242880", 0x242880u, 0x2E8u);
        add<F243408>("func_00243408", 0x243408u, 0x598u);
        add<F2439A0>("func_002439A0", 0x2439A0u, 0x600u);
        add<F243FA0>("func_00243FA0", 0x243FA0u, 0x3F8u);
        add<F244398>("func_00244398", 0x244398u, 0x278u);
        add<F244708>("func_00244708", 0x244708u, 0x1D8u);
        add<F2448E0>("func_002448E0", 0x2448E0u, 0x418u);
        add<F244CF8>("func_00244CF8", 0x244CF8u, 0x2D0u);
        add<F244FC8>("func_00244FC8", 0x244FC8u, 0x570u);
        add<F241C18>("func_00241C18", 0x241C18u, 0x298u);
        add<F23B678>("func_0023B678", 0x23B678u, 0x2F0u);
        add<F23F028>("func_0023F028", 0x23F028u, 0x5A0u);
        add<F23AFD8>("func_0023AFD8", 0x23AFD8u, 0x6A0u);
        add<F23B968>("func_0023B968", 0x23B968u, 0xCB8u);
        add<F23C620>("func_0023C620", 0x23C620u, 0xDF0u);
        add<F23D7D0>("cEm00_idleChooseNext", 0x23D7D0u, 0xEE0u);
    }
}
