// Mode 0 phase handlers, group D, native (family "em_acts"; the decomp's src/cod/00245538.c .. 0024b660.c): the enemies' set
// pieces, waits and reactions. Each is a step machine on the step byte (+0x2F6), one update a call, two steps a phase (an even
// step starts a motion and falls into the odd one that plays it). Most share one frame:
//
//     step 0: the motion's two records (a pair at an offset of the pack's table), the blend frames, then step 1
//     step 1: play the motion (moveMotion), the rate-free speed steps (addNullSpeed_Rotation / addNullSpeed, 1.0)
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they are what the fps60 hooks
// of the recompiled functions did (recomp/kamite.toml): the step stores the step hold reads (stepInto) and the press counter that
// steps once a 30 FPS frame (handler.h countDown, guardLoad). A step store without a hook is a plain store. The timers that run
// on the speed rate (+0x600 and the like) have no hook: they take the rate as the game does.

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names) the shared Enemy base doesn't have.
        constexpr uint32_t kGetPlayer = 0x2DB6B0u;    // Getplayer()
        constexpr uint32_t kGameLevel = 0x1FA010u;    // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kBlendFrames = 0x276468u;  // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kRecover = 0x2705D8u;      // func_002705D8(self)
        constexpr uint32_t kSetActive = 0x1351D8u;    // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kMarkHit = 0x26DB00u;      // func_0026DB00(self, kind, n)
        constexpr uint32_t kCoreSave = 0x569B70u;     // D_00569B70
        constexpr uint32_t kCollision = 0x462FC0u;    // D_00462FC0

        constexpr uint32_t k1864 = 0x1864u;

        // A jump table's group of an enemy number (outside the table: group 0, the switch's default)
        template <size_t N>
        KM_NATIVE_INLINE uint32_t group(const uint8_t (&table)[N], int32_t first, int32_t emNo)
        {
            const uint32_t i = static_cast<uint32_t>(emNo) - static_cast<uint32_t>(first);
            return i < N ? table[i] : 0u;
        }

        template <class Env, uint32_t Frame>
        struct Act : Enemy<Env>
        {
            using E = Enemy<Env>;
            Act(Env &e, R5900Context *c) : E(e, c, Frame) {}

            bool begin() { return this->enter(view::cEm00Layout::size, Frame); }

            // cEm00's unnamed fields, read raw
            view::Field<Env, int16_t> i16(uint32_t offset) const { return this->template field<int16_t>(offset); }
            view::Field<Env, uint16_t> u16(uint32_t offset) const { return this->template field<uint16_t>(offset); }
            view::Field<Env, int32_t> i32(uint32_t offset) const { return this->template field<int32_t>(offset); }
            view::Field<Env, uint32_t> u32(uint32_t offset) const { return this->template field<uint32_t>(offset); }
            view::Field<Env, uint8_t> u8(uint32_t offset) const { return this->template field<uint8_t>(offset); }
            view::Field<Env, float> f32(uint32_t offset) const { return this->template field<float>(offset); }
            bool seq(uint32_t mask) const { return (static_cast<uint32_t>(this->em().seqFlags()) & mask) != 0u; }

            uint32_t level(uint32_t ra) { return this->call(kGameLevel, ra, {word(kCoreSave)}); }
            uint32_t blend(uint32_t ra) { return this->call(kBlendFrames, ra, {this->s()}) & 0xFFFFu; }
            void clear1864() const { u8(k1864) = uint8_t{0}; }
            void recover(uint32_t ra) { this->call(kRecover, ra, {this->s()}); }
            void active(uint32_t ra) { this->call(kSetActive, ra, {word(kCollision), this->s(), word(0u)}); }
            void markHit(uint32_t ra, uint32_t kind, uint32_t n) { this->call(kMarkHit, ra, {this->s(), word(kind), word(n)}); }
            void flags(int32_t orMask) const { this->em().emFlags() = this->em().emFlags() | orMask; }
            // The pair of records at `offset` / `offset + 4` of the pack, started as a motion
            void play(uint32_t ra, uint32_t offset, uint32_t n, uint32_t blendFrames, float start = 0.0f)
            {
                this->startMotion(ra, this->record(offset), this->record(offset + 4u), n, start, blendFrames);
            }
            // blend frames, then the pair's motion
            void playFrom(uint32_t raBlend, uint32_t raMotion, uint32_t offset, uint32_t n, float start = 0.0f)
            {
                const uint32_t b = blend(raBlend);
                play(raMotion, offset, n, b, start);
            }
            void seHit(uint32_t ra, uint32_t kind, uint32_t n) { this->call(0x26BEF0u, ra, {this->s(), word(kind), word(n)}); } // func_0026BEF0
            // The sub-objects (+0x748 / +0x74C / +0x750): a call with the pointer (and up to two more arguments) when it is set
            void sub(uint32_t offset, uint32_t target, uint32_t ra)
            {
                if (const uint32_t p = this->u32(offset); p != 0u)
                    this->call(target, ra, {word(p)});
            }
            void sub(uint32_t offset, uint32_t target, uint32_t ra, uint32_t a)
            {
                if (const uint32_t p = this->u32(offset); p != 0u)
                    this->call(target, ra, {word(p), word(a)});
            }
            void sub(uint32_t offset, uint32_t target, uint32_t ra, uint32_t a, uint32_t b)
            {
                if (const uint32_t p = this->u32(offset); p != 0u)
                    this->call(target, ra, {word(p), word(a), word(b)});
            }
            // cEm00_orbitAnchorBlend(self, 0.0f)
            void orbit(uint32_t ra) { this->call(0x2495E0u, ra, {this->s()}, {0.0f}); }
            void setPhase(uint8_t phase) const { this->setState(0, phase, 0, 0); } // mode 0, step 0
            uint32_t playerPos(uint32_t ra)
            {
                const uint32_t gene = this->call(kGetPlayer, ra, {});
                return static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u));
            }
            // the enemy's own position pointer's value
            uint32_t pos() const { return this->em().pos(); }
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

        // ================================================================================================================
        // func_002477F0, func_00247708: one motion, no end; the second hands the enemy back at its end
        // ================================================================================================================
        template <class Env>
        struct F2477F0 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->em().hitFlash() = 3.0f;
                this->flags(0x20000);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->playFrom(0x247844u, 0x247870u, 0x23F8u, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x24788Cu);
                    this->nullSpeeds(0x247898u, 0x2478A4u);
                }
            }
        };
        template <class Env>
        struct F247708 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->flags(0x30000);
                this->em().hitFlash() = 3.0f;
                this->em().objFlags() = this->em().objFlags() | 0x10000;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->playFrom(0x24776Cu, 0x247798u, 0x2148u, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->moveMotion(0x2477ACu))
                        this->recover(0x2477BCu);
                    this->nullSpeeds(0x2477D0u, 0x2477DCu);
                }
            }
        };

        // ================================================================================================================
        // func_002464E0: a motion (0x2504), then a second (0x24EC) that runs until the enemy's flag 0x20000000
        // ================================================================================================================
        template <class Env>
        struct F2464E0 : Act<Env, 0x50u>
        {
            using B = Act<Env, 0x50u>;
            using B::B;
            void run()
            {
                this->em().hitFlash() = 3.0f;
                this->u8(0x617u) = uint8_t{1};
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x246570u);
                    this->em().emFlags() = this->em().emFlags() & 0xDFFFFFFF;
                    this->play(0x2465A4u, 0x2504u, 0xAu, b);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->moveMotion(0x2465B8u))
                        this->em().step() = static_cast<uint8_t>(this->em().step() + 1u);
                    this->nullSpeeds(0x2465E0u, 0x2465ECu);
                    return;
                }
                if (step == 2u)
                {
                    this->clear1864();
                    this->playFrom(0x246600u, 0x24662Cu, 0x24ECu, 0xAu);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    this->moveMotion(0x246648u);
                    this->nullSpeeds(0x246654u, 0x246660u);
                    if ((this->em().emFlags() & 0x20000000) != 0)
                        this->recover(0x24667Cu);
                }
            }
        };

        // ================================================================================================================
        // func_00246D18: the wait: a motion (0x98) until the flag 0x20000000, a second (0x3CC), twice (0x3E4 the second time,
        // back to step 4); the motion's marks 1 / 2 end the timer (+0x5F0)
        // ================================================================================================================
        template <class Env>
        struct F246D18 : Act<Env, 0x20u>
        {
            using B = Act<Env, 0x20u>;
            using B::B;
            // step 0 / 4: the first motion, until the flag
            void waitStart(uint32_t raBlend, uint32_t raMotion)
            {
                this->clear1864();
                const uint32_t b = this->blend(raBlend);
                this->play(raMotion, 0x98u, 0xAu, b);
                this->em().emFlags() = this->em().emFlags() & 0xDFFFFFFF;
                this->nextStepInto(); // [fr]
            }
            void secondStart(uint32_t raBlend, uint32_t raMotion, uint32_t offset)
            {
                this->clear1864();
                this->playFrom(raBlend, raMotion, offset, 6u);
                this->nextStepInto(); // [fr]
            }
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                    waitStart(0x246D5Cu, 0x246D88u);
                if (step <= 1u)
                {
                    this->moveMotion(0x246DB0u);
                    if ((this->em().emFlags() & 0x20000000) != 0)
                        this->nextStep();
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                        secondStart(0x246DDCu, 0x246E08u, 0x3CCu);
                    if (this->moveMotion(0x246E1Cu))
                        this->nextStep();
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                        waitStart(0x246E3Cu, 0x246E68u);
                    this->moveMotion(0x246E90u);
                    if ((this->em().emFlags() & 0x20000000) != 0)
                        this->nextStep();
                }
                else if (step <= 7u)
                {
                    if (step == 6u)
                        secondStart(0x246EBCu, 0x246EE8u, 0x3E4u);
                    if (this->moveMotion(0x246EFCu))
                        this->em().step() = uint8_t{4};
                }
                if (this->seq(3u) && this->em().timerA() != 0)
                {
                    this->em().timerA() = 0;
                    this->call(0x2744E0u, 0x246F30u, {this->s()});
                }
            }
        };

        // ================================================================================================================
        // func_00246F40: the enemy hidden from the collision, one motion (0xC34, started at frame 80), handed on at its end
        // ================================================================================================================
        template <class Env>
        struct F246F40 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->active(0x246F68u);
                this->flags(0x20000);
                this->flags(0x10000);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->playFrom(0x246FA4u, 0x246FD4u, 0xC34u, 0xAu, 80.0f);
                    this->i32(0x5B4u) = 0x1869F;
                    this->call(0x26F120u, 0x246FE8u, {this->s()});
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->flags(0x20000);
                    if (this->moveMotion(0x24700Cu))
                        this->call(0x270C78u, 0x24701Cu, {this->s()});
                    this->nullSpeeds(0x247030u, 0x24703Cu);
                }
            }
        };

        // ================================================================================================================
        // func_00246088: a motion (0xBCC) while turning toward Gene; it ends after three of its ends (+0x568 counts them)
        // ================================================================================================================
        template <class Env>
        struct F246088 : Act<Env, 0x50u>
        {
            using B = Act<Env, 0x50u>;
            using B::B;
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    bool plain = true;
                    if (static_cast<uint32_t>(this->template mem<uint32_t>(0x747A50u)) == 0x303u && (this->em().emFlags2() & 0x2000000u) == 0u)
                    {
                        this->em().emFlags2() = this->em().emFlags2() | 0x2000000u;
                        this->em().hitFlash() = 10.0f;
                        plain = false;
                    }
                    if (plain)
                        this->call(0x260438u, 0x24610Cu, {this->s()});
                    const uint32_t b = this->blend(0x246128u);
                    this->startMotion(0x246148u, this->record(0xBCCu), this->record(0xBD4u), 10u, 0.0f, b);
                    this->i16(0x568u) = int16_t{3};
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t pos = this->playerPos(0x246164u);
                    this->turnTo(0x246184u, pos, 0.19634954f);
                    if (this->moveMotion(0x24618Cu))
                    {
                        const int16_t left = static_cast<int16_t>(this->i16(0x568u) - 1);
                        this->i16(0x568u) = left;
                        if (left <= 0)
                            this->recover(0x2461B0u);
                    }
                    this->nullSpeeds(0x2461C4u, 0x2461D0u);
                }
            }
        };

        // ================================================================================================================
        // The held-back turns: func_002461F0, func_00246370 (enemy 0x256 has its own records)
        //   step 0: the motion, the turn timer (+0x600); step 1: while it lasts the flag 0x800000 is set and it counts down
        //   by the speed rate; turn toward Gene; the motion's end or its mark 0x10 hands the enemy back
        // ================================================================================================================
        struct Turn
        {
            uint32_t recSpecial, recOther;       // the pair's offset for enemy 0x256 / the others
            float timerSpecial, timerOther;      // the timer's start (the same for both when the timer is set after the motion)
            bool timerFirst;                     // the timer is stored before the blend call (else after the motion starts)
            uint32_t raBlend, raMotion, raPlayer, raTurn, raMove, raRecover, raRot, raSpeed;
        };
        constexpr Turn kTurn2461F0 = {0x2B7Cu, 0x2C30u, 45.0f, 60.0f, true, 0x246280u, 0x2462A0u, 0x2462E8u, 0x246308u, 0x246310u, 0x246330u, 0x246344u, 0x246350u};
        constexpr Turn kTurn246370 = {0x2B84u, 0x2C38u, 30.0f, 30.0f, false, 0x2463E4u, 0x246404u, 0x246458u, 0x246478u, 0x246480u, 0x2464A0u, 0x2464B4u, 0x2464C0u};

        template <class Env, const Turn &P>
        struct TurnFn : Act<Env, 0x50u>
        {
            using B = Act<Env, 0x50u>;
            using B::B;
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const bool special = this->em().emNo() == 0x256;
                    if (P.timerFirst)
                        this->em().timer() = special ? P.timerSpecial : P.timerOther;
                    this->playFrom(P.raBlend, P.raMotion, special ? P.recSpecial : P.recOther, 10u);
                    if (!P.timerFirst)
                        this->em().timer() = P.timerOther;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const float t = this->em().timer();
                    if (flt(0.0f, t))
                    {
                        this->flags(0x800000);
                        this->em().timer() = fsub(t, this->em().speedRate());
                    }
                    const uint32_t pos = this->playerPos(P.raPlayer);
                    this->turnTo(P.raTurn, pos, 0.19634955f);
                    if (this->moveMotion(P.raMove) || this->seq(0x10u))
                        this->recover(P.raRecover);
                    this->nullSpeeds(P.raRot, P.raSpeed);
                }
            }
        };
        template <class Env> using F2461F0 = TurnFn<Env, kTurn2461F0>;
        template <class Env> using F246370 = TurnFn<Env, kTurn246370>;

        // ================================================================================================================
        // func_00247218: a motion (enemy 0x24F: its own records); +0x568 counts 10 updates down (the flag byte +0x623 on meanwhile)
        // ================================================================================================================
        template <class Env>
        struct F247218 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->u8(0x617u) = uint8_t{1};
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    const uint32_t b = this->blend(0x247258u);
                    this->play(0x24729Cu, this->em().emNo() == 0x24F ? 0x1F70u : 0x1F78u, 0xAu, b);
                    this->i16(0x568u) = int16_t{0xA};
                    this->u8(0x623u) = uint8_t{1};
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->moveMotion(0x2472C0u))
                        this->recover(0x2472D0u);
                    this->nullSpeeds(0x2472E4u, 0x2472F0u);
                    if (this->guardLoad(this->i16(0x568u), 1, 0x568u) > 0) // [fr]
                        this->countDown(this->i16(0x568u));                // [fr]
                    else
                        this->u8(0x623u) = uint8_t{0};
                }
            }
        };

        // ================================================================================================================
        // func_00247320: the enemy hidden from the collision; one motion (0x36F0 / 0x3708 for 0x21C / 0x3710 for 0x22C); enemy
        // 0x244 goes on to a second (0x36F8) until the flag 0x20000000 or its slide time, then a third (0x3700)
        // ================================================================================================================
        template <class Env>
        struct F247320 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->flags(0x20000);
                this->active(0x247358u);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    const uint32_t b = this->blend(0x247388u);
                    const int32_t no = this->em().emNo();
                    this->play(0x2473F0u, no == 0x22C ? 0x3710u : no == 0x21C ? 0x3708u : 0x36F0u, 0u, b);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->moveMotion(0x247404u))
                    {
                        if (this->em().emNo() == 0x244)
                            this->nextStep();
                        else
                            this->recover(0x247430u);
                    }
                    this->nullSpeeds(0x247444u, 0x247450u);
                    return;
                }
                if (step == 2u)
                {
                    this->playFrom(0x247460u, 0x24748Cu, 0x36F8u, 3u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    this->moveMotion(0x2474A8u);
                    this->nullSpeeds(0x2474B4u, 0x2474C0u);
                    if ((this->em().emFlags() & 0x20000000) != 0)
                        this->em().step() = uint8_t{4};
                    if (flt(0.0f, this->em().slideTime()))
                        this->em().step() = uint8_t{4};
                    return;
                }
                if (step == 4u)
                {
                    this->playFrom(0x247504u, 0x247530u, 0x3700u, 3u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 5u)
                {
                    if (this->moveMotion(0x247544u))
                        this->recover(0x247554u);
                    this->nullSpeeds(0x247568u, 0x247574u);
                }
            }
        };

        // ================================================================================================================
        // func_00245538: the walk to a point (+0x6C0): step 0 plays a motion (records by enemy group) and hands on; step 2 turns
        // toward the point while the timer (+0x5F0) lasts; a node by the hit sends the enemy to step 2 from step 0
        // ================================================================================================================
        // emNo 0x20A .. 0x279: jump tables 0x43d0f0 and 0x43d2b0 (the same groups): 0 = the default, 1 = 0x20A group, 2 = 0x21A group
        constexpr uint8_t kWalkGroup[0x70] = {1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 2, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 2, 2, 0, 0, 2, 2, 2, 1, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1};

        template <class Env>
        struct F245538 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            // the pair's offset: a table of three (default, group 1, group 2)
            uint32_t pick(const uint32_t (&offsets)[3]) const { return offsets[group(kWalkGroup, 0x20A, this->em().emNo())]; }
            void run()
            {
                if (this->em().step() == 0u &&
                    this->call(0x2C2490u, 0x245570u, {word(0x5FEA60u), word(this->pos()), word(this->self + 0x6C0u)}) == 1u)
                    this->stepInto(2); // [fr]
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    static constexpr uint32_t kStart[3] = {0x348u, 0xAE4u, 0x13D8u};
                    const uint32_t b = this->blend(0x2455CCu);
                    this->play(0x245644u, pick(kStart), 3u, b);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->moveMotion(0x245658u))
                    {
                        this->f32(0x1734u) = 0.0f;
                        this->recover(0x24566Cu);
                    }
                    this->nullSpeeds(0x245680u, 0x24568Cu);
                    return;
                }
                if (step == 2u)
                {
                    static constexpr uint32_t kTurn[3] = {0x350u, 0xAECu, 0x13E0u};
                    const uint32_t b = this->blend(0x24569Cu);
                    this->play(0x245714u, pick(kTurn), 3u, b);
                    this->em().timerA() = 1;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    this->call(0x1F7EB0u, 0x245738u, {word(this->self + 0x6C0u), word(this->pos())});
                    if (flt(0.25f, this->f0()) && this->em().timerA() != 0)
                        this->turnTo(0x24577Cu, this->self + 0x6C0u, bitsToFloat(0x3EC90FDBu));
                    else
                        this->em().timerA() = 0;
                    if (this->moveMotion(0x245790u))
                        this->em().step() = uint8_t{0};
                    this->nullSpeeds(0x2457ACu, 0x2457B8u);
                }
            }
        };

        // ================================================================================================================
        // func_002457D0: a three-part reaction (0x23D8, then 0x23E0 with a pick of the +0x17BE counter, then 0x2388)
        // ================================================================================================================
        template <class Env>
        struct F2457D0 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            // the second part's start: +0x17BE counts the visits 0 .. 2 and sets a flag of emFlags2 by it
            void thirdPick()
            {
                this->play(0x245890u, 0x23E0u, 0u, 0u);
                this->u8(0x17BEu) = static_cast<uint8_t>(this->u8(0x17BEu) + 1u);
                const uint32_t kept = this->em().emFlags2() & 0xFFFEFC7Fu;
                this->em().emFlags2() = kept;
                this->u8(0x17BEu) = static_cast<uint8_t>(this->u8(0x17BEu) % 3u);
                const bool special = this->em().emNo() == 0x276;
                switch (this->u8(0x17BEu))
                {
                case 1:
                    this->em().emFlags2() = kept | (special ? 0x280u : 0x80u);
                    break;
                case 2:
                    this->em().emFlags2() = kept | (special ? 0x300u : 0x100u);
                    break;
                default:
                    break;
                }
                this->u8(0x1869u) = uint8_t{4};
                this->i32(0x17A8u) = 0;
                this->nextStepInto(); // [fr]
            }
            void run()
            {
                this->em().objFlags() = this->em().objFlags() | 0x10000;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->play(0x245848u, 0x23D8u, 3u, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (step == 2u)
                    thirdPick();
                if (step == 4u)
                {
                    this->play(0x2459C0u, 0x2388u, 0u, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    this->em().hitFlash() = step <= 1u ? 3.0f : 2.0f;
                    if (this->moveMotion(0x245958u))
                        this->nextStep();
                    this->nullSpeeds(0x245980u, 0x24598Cu);
                }
                else if (step <= 5u)
                {
                    if (this->moveMotion(0x2459D4u))
                        this->recover(0x2459E4u);
                    this->nullSpeeds(0x2459F8u, 0x245A04u);
                }
            }
        };

        // ================================================================================================================
        // The big enemy's states (emFlags 0x30400 on, phase 0xA1 back): its sub-objects (+0x748 / +0x74C / +0x750) are told
        // the state by one call each
        // ================================================================================================================

        // func_00249EF8, func_0024B218, func_0024B3D0: one motion; at game level 5 the second record is the one after the pair, and
        // the sub-objects get 1 (else 0)
        struct Level5
        {
            uint32_t rec;                        // the pair (rec, rec + 4); level 5: (rec, rec + 8)
            uint32_t fn0, fn1, fn2;              // the sub-objects' functions (sub2's takes the argument when `arg2`)
            bool arg2;
            uint32_t raBlend, raLevel, raSub0[2], raSub1[2], raSub2[2], raPlay;
        };
        constexpr Level5 kLevel249EF8 = {0x3D64u, 0x281290u, 0x2831B0u, 0x283170u, false, 0x249F54u, 0x249F78u, {0x249F9Cu, 0x249FDCu}, {0x249FB0u, 0x249FF0u}, {0x249FC4u, 0x24A004u}, 0x24A024u};
        constexpr Level5 kLevel24B218 = {0x3DA4u, 0x2813C0u, 0x283270u, 0x283170u, false, 0x24B274u, 0x24B298u, {0x24B2BCu, 0x24B2FCu}, {0x24B2D0u, 0x24B310u}, {0x24B2E4u, 0x24B324u}, 0x24B344u};
        constexpr Level5 kLevel24B3D0 = {0x3DB0u, 0x2813D8u, 0x283288u, 0x283288u, true, 0x24B42Cu, 0x24B450u, {0x24B474u, 0x24B4B4u}, {0x24B488u, 0x24B4C8u}, {0x24B49Cu, 0x24B4DCu}, 0x24B4FCu};

        template <class Env, const Level5 &P>
        struct Level5Fn : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            // step 0's start: the motion and the sub-objects
            void start()
            {
                this->clear1864();
                const uint32_t b = this->blend(P.raBlend);
                const uint32_t a1 = this->record(P.rec);
                uint32_t a2 = this->record(P.rec + 4u);
                const bool five = this->level(P.raLevel) == 5u;
                if (five)
                    a2 = this->record(P.rec + 8u);
                const uint32_t arg = five ? 1u : 0u, at = five ? 0u : 1u; // the level 5 calls come first in the code
                this->sub(0x748u, P.fn0, P.raSub0[at], arg);
                this->sub(0x74Cu, P.fn1, P.raSub1[at], arg);
                if (P.arg2)
                    this->sub(0x750u, P.fn2, P.raSub2[at], arg);
                else
                    this->sub(0x750u, P.fn2, P.raSub2[at]);
                this->startMotion(P.raPlay, a1, a2, 0xAu, 0.0f, b);
            }
        };

        // func_00249EF8 / func_0024B218: the motion runs to its end; the marks 1 hit (kind 2 / 4)
        template <class Env, const Level5 &P, uint32_t RaMove, uint32_t RaRot, uint32_t RaSpd, uint32_t RaMark, uint32_t Kind>
        struct Level5Plain : Level5Fn<Env, P>
        {
            using B = Level5Fn<Env, P>;
            using B::B;
            void run()
            {
                this->flags(0x30400);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->start();
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->moveMotion(RaMove))
                        this->setPhase(0xA1);
                    this->nullSpeeds(RaRot, RaSpd);
                }
                if (this->seq(1u))
                    this->markHit(RaMark, Kind, 0u);
            }
        };
        template <class Env> using F249EF8 = Level5Plain<Env, kLevel249EF8, 0x24A038u, 0x24A064u, 0x24A070u, 0x24A08Cu, 2u>;
        template <class Env> using F24B218 = Level5Plain<Env, kLevel24B218, 0x24B358u, 0x24B384u, 0x24B390u, 0x24B3ACu, 4u>;

        // func_0024B3D0: the same start, then 30 frames of turning toward Gene; the marks 1 / 2 hit (kind 3)
        template <class Env>
        struct F24B3D0 : Level5Fn<Env, kLevel24B3D0>
        {
            using B = Level5Fn<Env, kLevel24B3D0>;
            using B::B;
            void run()
            {
                this->flags(0x30400);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->start();
                    this->em().timer() = 30.0f;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (flt(0.0f, this->em().timer()))
                    {
                        this->em().timer() = fsub(this->em().timer(), this->em().speedRate());
                        const uint32_t pos = this->playerPos(0x24B540u);
                        this->turnTo(0x24B560u, pos, bitsToFloat(0x3C490FDBu));
                    }
                    bool nulls = true;
                    if (this->moveMotion(0x24B568u))
                    {
                        if (static_cast<int32_t>(this->level(0x24B57Cu)) < 3 && (this->irand(0x24B590u) & 1u) != 0u && flt(64.0f, this->em().playerDist()))
                        {
                            this->setPhase(0x6C);
                            nulls = false;
                        }
                        else
                            this->setPhase(0xA1);
                    }
                    if (nulls)
                        this->nullSpeeds(0x24B5F8u, 0x24B604u);
                }
                if (this->seq(1u))
                    this->markHit(0x24B620u, 3u, 0u);
                if (this->seq(2u))
                    this->markHit(0x24B63Cu, 3u, 1u);
            }
        };

        // func_00249960: the wait before the fight: a motion (0x3D34) while the orbit follows the anchor; leaves when the flag byte
        // at 0x5CB010 is 0 (func_00262AA8)
        template <class Env>
        struct F249960 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                const uint32_t gene = this->call(kGetPlayer, 0x249978u, {});
                this->call(0x1F7EB0u, 0x249988u, {word(static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u))), word(0x5850B0u)});
                this->flags(0x30400);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x2499C4u, 0x2499F0u, 0x3D34u, 0xAu);
                    this->sub(0x748u, 0x281260u, 0x249A04u);
                    this->sub(0x74Cu, 0x283170u, 0x249A18u);
                    this->sub(0x750u, 0x283170u, 0x249A2Cu);
                    this->em().emFlags() = this->em().emFlags() & 0xFCFFFFFF;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->orbit(0x249A60u);
                    this->moveMotion(0x249A68u);
                    this->nullSpeeds(0x249A74u, 0x249A80u);
                }
                if (this->template mem<uint8_t>(0x5CB010u) == uint8_t{0})
                    this->call(0x262AA8u, 0x249A9Cu, {this->s()});
            }
        };

        // func_00249AB0: the same wait, timed (+0x600), then a sway (+0x604 swings the facing, +0x568 the direction) and the way back
        template <class Env>
        struct F249AB0 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            static constexpr uint32_t kRate = 0x3A64C388u, kLimit = 0x3C8EFA35u; // pi / 3600 and pi / 180 radians
            void stopSubs(uint32_t ra0, uint32_t ra1, uint32_t ra2)
            {
                this->sub(0x748u, 0x281260u, ra0);
                this->sub(0x74Cu, 0x283170u, ra1);
                this->sub(0x750u, 0x283170u, ra2);
            }
            // func_00249770(self, timer2 * rate)
            void sway(uint32_t ra) { this->call(0x249770u, ra, {this->s()}, {fmul(this->em().timer2(), this->em().speedRate())}); }
            void back(bool up)
            {
                const float step = fmul(this->em().speedRate(), bitsToFloat(kRate));
                const float v = up ? fadd(this->em().timer2(), step) : fsub(this->em().timer2(), step);
                this->em().timer2() = v;
            }
            void run()
            {
                const uint32_t gene = this->call(kGetPlayer, 0x249ACCu, {});
                this->call(0x1F7EB0u, 0x249ADCu, {word(static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u))), word(0x5850B0u)});
                this->flags(0x30400);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x249B24u, 0x249B50u, 0x3D34u, 0xAu);
                    this->em().timer() = 30.0f;
                    stopSubs(0x249B6Cu, 0x249B80u, 0x249B94u);
                    this->em().emFlags() = this->em().emFlags() & 0xFCFFFFFF;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->orbit(0x249BCCu);
                    this->moveMotion(0x249BD4u);
                    this->nullSpeeds(0x249BE0u, 0x249BECu);
                    if (this->template mem<uint8_t>(0x5CB010u) != uint8_t{0})
                        this->setPhase(0x6B);
                    else
                    {
                        const float d = fsub(this->em().timer(), this->em().speedRate());
                        this->em().timer() = d;
                        if (fle(d, 0.0f))
                            this->nextStep();
                    }
                    return;
                }
                if (step == 2u)
                {
                    this->clear1864();
                    this->playFrom(0x249C4Cu, 0x249C78u, 0x3D34u, 0xAu);
                    this->em().timer() = 60.0f;
                    stopSubs(0x249C94u, 0x249CA8u, 0x249CBCu);
                    this->clear1864();
                    this->em().emFlags() = this->em().emFlags() & 0xFCFFFFFF;
                    this->blend(0x249CDCu);
                    this->i16(0x568u) = flt(0.0f, this->f32(0x75Cu)) ? int16_t{0} : int16_t{1};
                    this->i32(0x604u) = 0;
                    this->call(0x31D000u, 0x249D04u, {});
                    const float rv = fmul(this->f0(), 60.0f);
                    this->nextStepInto(); // [fr]
                    this->em().timer() = fadd(rv, 60.0f);
                }
                if (step <= 3u)
                {
                    const float lim = bitsToFloat(kLimit);
                    if ((this->u16(0x568u) & 1u) != 0u)
                    {
                        back(true);
                        if (flt(lim, this->em().timer2()))
                            this->em().timer2() = lim;
                    }
                    else
                    {
                        back(false);
                        if (flt(this->em().timer2(), -lim))
                            this->em().timer2() = -lim;
                    }
                    sway(0x249DB4u);
                    this->moveMotion(0x249DBCu);
                    this->nullSpeeds(0x249DC8u, 0x249DD4u);
                    if (this->template mem<uint8_t>(0x5CB010u) != uint8_t{0})
                        this->em().step() = uint8_t{4};
                    const float d = fsub(this->em().timer(), this->em().speedRate());
                    this->em().timer() = d;
                    if (fle(d, 0.0f))
                        this->em().step() = uint8_t{4};
                    return;
                }
                if (step == 4u)
                {
                    this->clear1864();
                    this->blend(0x249E20u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 5u)
                {
                    const bool up = (this->u16(0x568u) & 1u) == 0u;
                    back(up);
                    const float t = this->em().timer2();
                    if (up ? flt(0.0f, t) : flt(t, 0.0f))
                    {
                        this->em().timer2() = 0.0f;
                        this->setPhase(0xA1);
                    }
                    sway(0x249EC0u);
                    this->moveMotion(0x249EC8u);
                    this->nullSpeeds(0x249ED4u, 0x249EE0u);
                }
            }
        };

        // func_0024A518: a motion until the timer at +0x176C is out, then a second one (30 frames of the flag 0x1000000 on)
        template <class Env>
        struct F24A518 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->flags(0x30400);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x24A588u, 0x24A5B4u, 0x3D7Cu, 10u);
                    this->sub(0x748u, 0x2812A8u, 0x24A5C8u, 1u, 0u);
                    this->sub(0x74Cu, 0x2831C8u, 0x24A5DCu, 1u, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x24A5F8u);
                    this->nullSpeeds(0x24A604u, 0x24A610u);
                    if (fle(this->f32(0x176Cu), 0.0f))
                        this->nextStep();
                    return;
                }
                if (step == 2u)
                {
                    this->clear1864();
                    this->playFrom(0x24A648u, 0x24A674u, 0x3D84u, 10u);
                    this->sub(0x748u, 0x2812A8u, 0x24A688u, 2u, 0u);
                    this->sub(0x74Cu, 0x2831C8u, 0x24A69Cu, 2u, 0u);
                    this->em().timer() = 30.0f;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    const float t = this->em().timer();
                    if (flt(0.0f, t))
                        this->em().timer() = fsub(t, this->em().speedRate());
                    else
                        this->em().emFlags() = this->em().emFlags() & 0xFEFFFFFF;
                    this->orbit(0x24A6FCu);
                    this->flags(0x800000);
                    if (this->moveMotion(0x24A714u))
                    {
                        this->em().emFlags() = this->em().emFlags() & 0xFEFFFFFF;
                        this->recover(0x24A734u);
                    }
                    this->nullSpeeds(0x24A748u, 0x24A754u);
                }
            }
        };

        // func_0024A768: a swing that hits on its marks: the sound and the hits of a side picked by a roll every 35 frames (+0x568 keeps the side);
        // its end walks away (phase 0x6C) at level 2 and below on half the rolls when Gene is far
        template <class Env>
        struct F24A768 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            // the sound and the four (two at level 1 and 2) hits of one side
            void side(uint32_t ra0, uint32_t ra1, uint32_t raLevel, uint32_t ra2, uint32_t ra3, uint32_t first)
            {
                this->seHit(ra0, 0x19u, first);
                this->seHit(ra1, 0x19u, first + 2u);
                if (static_cast<int32_t>(this->level(raLevel)) >= 3)
                {
                    this->seHit(ra2, 0x19u, first + 1u);
                    this->seHit(ra3, 0x19u, first + 3u);
                }
            }
            void run()
            {
                this->flags(0x30400);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x24A7BCu, 0x24A7E8u, 0x3D8Cu, 0xAu);
                    this->sub(0x748u, 0x281320u, 0x24A7FCu);
                    this->sub(0x74Cu, 0x283240u, 0x24A810u);
                    this->sub(0x750u, 0x283240u, 0x24A824u);
                    this->call(0x2609A8u, 0x24A840u, {this->s(), word(0x32u), word(0x3Bu), word(0x3Eu), word(0xFFFFFFFFu), word(0u)});
                    this->em().timer() = 0.0f;
                    this->i16(0x568u) = int16_t{0};
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->flags(0x800000);
                    bool nulls = true;
                    if (this->moveMotion(0x24A86Cu))
                    {
                        if (static_cast<int32_t>(this->level(0x24A880u)) < 3 && (this->irand(0x24A894u) & 1u) != 0u && flt(64.0f, this->em().playerDist()))
                        {
                            this->setPhase(0x6C);
                            nulls = false;
                        }
                        else
                            this->setPhase(0xA1);
                    }
                    if (nulls)
                        this->nullSpeeds(0x24A8FCu, 0x24A908u);
                }
                if (this->seq(1u))
                {
                    const float t = fsub(this->em().timer(), this->em().speedRate());
                    this->em().timer() = t;
                    if (fle(t, 0.0f))
                    {
                        this->em().timer() = 35.0f;
                        this->sound(0x24A96Cu, 1u, 0x1Eu);
                        if ((this->irand(0x24A974u) & 1u) != 0u)
                        {
                            side(0x24A98Cu, 0x24A99Cu, 0x24A9A8u, 0x24A9C4u, 0x24A9D4u, 0u);
                            this->i16(0x568u) = int16_t{1};
                        }
                        else
                        {
                            side(0x24A9ECu, 0x24A9FCu, 0x24AA08u, 0x24AA24u, 0x24AA34u, 4u);
                            this->i16(0x568u) = int16_t{0};
                        }
                    }
                    if (this->seq(1u))
                        this->markHit(0x24AA54u, 5u, 0u);
                }
            }
        };

        // func_0024ABC0: the same walk-away end; the wait before the third mark (timer: 0 / 5 / 10 / 10 / 15 by level) lets the
        // marks 0x10 call func_002DC4B8 once it is out
        template <class Env>
        struct F24ABC0 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->flags(0x30400);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x24AC14u, 0x24AC40u, 0x3D9Cu, 0xAu);
                    this->sub(0x748u, 0x281350u, 0x24AC54u);
                    this->sub(0x74Cu, 0x283258u, 0x24AC68u);
                    this->sub(0x750u, 0x283258u, 0x24AC7Cu);
                    this->em().timer() = 0.0f;
                    static constexpr float kTimes[5] = {0.0f, 5.0f, 10.0f, 10.0f, 15.0f}; // levels 1 .. 5 (any other level: the first)
                    const uint32_t i = this->level(0x24AC8Cu) - 1u;
                    this->em().timer() = kTimes[i < 5u ? i : 0u];
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->flags(0x800000);
                    bool nulls = true;
                    if (this->moveMotion(0x24AD20u))
                    {
                        if (static_cast<int32_t>(this->level(0x24AD34u)) < 3 && (this->irand(0x24AD48u) & 1u) != 0u && flt(64.0f, this->em().playerDist()))
                        {
                            this->setPhase(0x6C);
                            nulls = false;
                        }
                        else
                            this->setPhase(0xA1);
                    }
                    if (nulls)
                    {
                        this->nullSpeeds(0x24ADB0u, 0x24ADBCu);
                        if (this->seq(0x10u))
                        {
                            if (flt(0.0f, this->em().timer()))
                                this->em().timer() = fsub(this->em().timer(), this->em().speedRate());
                            else
                                this->call(0x2DC4B8u, 0x24AE00u, {this->s()});
                        }
                    }
                }
                if (this->seq(1u))
                    this->markHit(0x24AE1Cu, 1u, 0u);
                if (this->seq(2u))
                    this->markHit(0x24AE38u, 1u, 1u);
            }
        };

        // func_0024AA68: a motion for 30 frames with the flag 0x800000 on, then back to phase 0xA1
        template <class Env>
        struct F24AA68 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->flags(0x30400);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x24AAB8u, 0x24AAE4u, 0x3D94u, 10u);
                    this->sub(0x748u, 0x281338u, 0x24AAF8u);
                    this->sub(0x74Cu, 0x283170u, 0x24AB0Cu);
                    this->sub(0x750u, 0x283170u, 0x24AB20u);
                    this->em().timer() = 30.0f;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const float t = this->em().timer();
                    if (flt(0.0f, t))
                    {
                        this->flags(0x800000);
                        this->em().timer() = fsub(t, this->em().speedRate());
                    }
                    if (this->moveMotion(0x24AB74u))
                        this->setPhase(0xA1);
                    this->nullSpeeds(0x24ABA0u, 0x24ABACu);
                }
            }
        };

        // func_0024AE50: the charge: a motion, then (step 2) the facing placed before the anchor (toward Gene, or by a roll when he is
        // within 8) and one of two motions by the distance read at the start (100)
        template <class Env>
        struct F24AE50 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            // the facing: the direction from Gene's position pointer's point to the anchor point (D_005850B0), through the frame
            float facing()
            {
                const uint32_t gene = this->call(kGetPlayer, 0x24AFACu, {});
                const __m128 q = this->loadVec(static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u)));
                const __m128 sb = this->loadVec(0x5850B0u);
                this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                const __m128 diff = PS2_VBLEND(q, PS2_VSUB(q, sb), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)));
                this->storeVec(this->localAddress(0x20u), diff);
                this->storeVec(this->localAddress(0x10u), this->loadVec(this->localAddress(0x20u)));
                for (uint32_t i = 0; i < 12u; i += 4u)
                    this->template local<uint32_t>(i) = static_cast<uint32_t>(this->template local<uint32_t>(0x10u + i));
                this->call(0x1F8180u, 0x24AFFCu, {}, {this->template local<float>(0u), this->template local<float>(8u)});
                float ang = this->f0();
                const uint32_t gene2 = this->call(kGetPlayer, 0x24B004u, {});
                this->call(0x1F7EB0u, 0x24B010u, {word(static_cast<uint32_t>(this->template mem<uint32_t>(gene2 + 0xF0u))), word(0x5850B0u)});
                if (flt(this->f0(), 64.0f))
                {
                    this->call(0x31D020u, 0x24B034u, {});
                    ang = fmul(this->f0(), bitsToFloat(0x40490FDBu));
                }
                return ang;
            }
            // the charge's motion and the sub-objects' state (1: far, 2: near)
            void charge(uint32_t ra, uint32_t offset, uint32_t b, uint32_t arg, uint32_t ra0, uint32_t ra1, uint32_t ra2, float timer)
            {
                this->play(ra, offset, 0xAu, b);
                this->sub(0x748u, 0x281368u, ra0, arg);
                this->sub(0x74Cu, 0x2832A0u, ra1, arg);
                this->sub(0x750u, 0x2832A0u, ra2, arg);
                this->em().timer() = timer;
            }
            void run()
            {
                this->storeVec(this->localAddress(0u), _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f));
                const uint32_t gene = this->call(kGetPlayer, 0x24AE78u, {});
                this->call(0x1F7EB0u, 0x24AE8Cu, {word(static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u))), word(0x5850B0u)});
                const float dist = this->f0();
                this->flags(0x30400);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x24AEECu, 0x24AF18u, 0x3D3Cu, 0xAu);
                    this->sub(0x748u, 0x281368u, 0x24AF2Cu, 0u);
                    this->sub(0x74Cu, 0x2832A0u, 0x24AF40u, 0u);
                    this->sub(0x750u, 0x2832A0u, 0x24AF54u, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->u8(0x617u) = uint8_t{1};
                    if (this->moveMotion(0x24AF70u))
                        this->em().step() = uint8_t{2};
                    this->nullSpeeds(0x24AF90u, 0x24AF9Cu);
                }
                else
                {
                    if (step == 2u)
                    {
                        const float ang = facing();
                        this->call(0x2498A8u, 0x24B054u, {this->s()}, {ang});
                        this->clear1864();
                        const uint32_t b = this->blend(0x24B060u);
                        if (flt(100.0f, dist))
                            charge(0x24B0A4u, 0x3D44u, b, 1u, 0x24B0B8u, 0x24B0CCu, 0x24B0E0u, 35.0f);
                        else
                            charge(0x24B118u, 0x3D4Cu, b, 2u, 0x24B12Cu, 0x24B140u, 0x24B154u, 15.0f);
                        this->nextStepInto(); // [fr]
                    }
                    if (step <= 3u)
                    {
                        if (flt(0.0f, this->em().timer()))
                        {
                            this->u8(0x617u) = uint8_t{1};
                            this->em().timer() = fsub(this->em().timer(), this->em().speedRate());
                        }
                        if (this->moveMotion(0x24B1A4u))
                            this->setPhase(0xA1);
                        this->nullSpeeds(0x24B1D0u, 0x24B1DCu);
                    }
                }
                if (this->seq(1u))
                    this->markHit(0x24B1F8u, 6u, 0u);
            }
        };

        // func_0024B660: the last stand (enemy 0x220 .. 0x222 are the others it waits on): the sub-objects get the stage (0 .. 3);
        // step 3 waits for them to be gone (step 4) or, from level 2 on, out of time (step 6)
        template <class Env>
        struct F24B660 : Act<Env, 0x50u>
        {
            using B = Act<Env, 0x50u>;
            using B::B;
            // the stage's start: the motion (pair at `offset`), the sub-objects told `stage`
            void stage(uint32_t raBlend, uint32_t raPlay, uint32_t offset, uint32_t stageNo, uint32_t ra0, uint32_t ra1, uint32_t ra2)
            {
                this->clear1864();
                this->playFrom(raBlend, raPlay, offset, 0xAu);
                this->sub(0x748u, 0x2813F0u, ra0, stageNo);
                this->sub(0x74Cu, 0x2832F8u, ra1, stageNo);
                this->sub(0x750u, 0x2832F8u, ra2, stageNo);
            }
            void run()
            {
                this->flags(0x30400);
                this->f32(0x16E4u) = 2700.0f;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    stage(0x24B6D4u, 0x24B700u, 0x3E14u, 0u, 0x24B714u, 0x24B728u, 0x24B73Cu);
                    this->em().timerA() = 1;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->flags(0x800000);
                    if (this->moveMotion(0x24B768u))
                        this->nextStep();
                    this->nullSpeeds(0x24B790u, 0x24B79Cu);
                    if (this->seq(1u) && this->em().timerA() != 0)
                    {
                        this->em().timerA() = 0;
                        if ((this->irand(0x24B7C0u) & 1u) != 0u && static_cast<int32_t>(this->level(0x24B7D4u)) >= 2)
                            this->call(0x260278u, 0x24B7E8u, {this->s()});
                        this->call(0x260278u, 0x24B7F0u, {this->s()});
                    }
                    return;
                }
                if (step == 2u)
                {
                    stage(0x24B804u, 0x24B830u, 0x3E1Cu, 1u, 0x24B844u, 0x24B858u, 0x24B86Cu);
                    static constexpr float kTimes[5] = {600.0f, 300.0f, 210.0f, 210.0f, 150.0f}; // levels 1 .. 5 (any other level: the first)
                    const uint32_t i = this->level(0x24B878u) - 1u;
                    this->em().timer() = kTimes[i < 5u ? i : 0u];
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    this->u8(0x617u) = uint8_t{1};
                    this->moveMotion(0x24B914u);
                    this->nullSpeeds(0x24B920u, 0x24B92Cu);
                    if (static_cast<int32_t>(this->level(0x24B938u)) >= 2)
                    {
                        const float t = fsub(this->em().timer(), this->em().speedRate());
                        this->em().timer() = t;
                        if (fle(t, 0.0f))
                            this->em().step() = uint8_t{6};
                    }
                    uint32_t n = this->call(0x2919C0u, 0x24B984u, {word(0x5864F0u), word(0x220u), word(0x220u)});
                    n += this->call(0x2919C0u, 0x24B998u, {word(0x5864F0u), word(0x220u), word(0x221u)});
                    n += this->call(0x2919C0u, 0x24B9ACu, {word(0x5864F0u), word(0x220u), word(0x222u)});
                    if (n == 0u)
                        this->em().step() = uint8_t{4};
                    return;
                }
                if (step == 4u)
                {
                    stage(0x24B9D0u, 0x24B9FCu, 0x3E24u, 2u, 0x24BA10u, 0x24BA24u, 0x24BA38u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 5u)
                {
                    if (this->moveMotion(0x24BA4Cu))
                        this->setPhase(0xA1);
                    this->nullSpeeds(0x24BA78u, 0x24BA84u);
                    return;
                }
                if (step == 6u)
                {
                    stage(0x24BA98u, 0x24BAC4u, 0x3E2Cu, 3u, 0x24BAD8u, 0x24BAECu, 0x24BB00u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 7u)
                {
                    this->u8(0x617u) = uint8_t{1};
                    if (this->moveMotion(0x24BB1Cu))
                        this->em().step() = uint8_t{2};
                    this->nullSpeeds(0x24BB3Cu, 0x24BB48u);
                }
            }
        };

        // ================================================================================================================
        // func_00247050: a motion (0x10A8) for a rolled time (+0x600: 150 .. 450), then a second one (0x11A8 / 0x11B4) back to step 0
        // ================================================================================================================
        template <class Env>
        struct F247050 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->u8(0x617u) = uint8_t{1};
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->playFrom(0x2470B4u, 0x2470E0u, 0x10A8u, 0xAu);
                    this->call(0x31D020u, 0x2470E8u, {});
                    this->em().timer() = fadd(fmul(this->f0(), 150.0f), 150.0f);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x247118u);
                    this->nullSpeeds(0x247124u, 0x247130u);
                    const float t = fsub(this->em().timer(), this->em().speedRate());
                    this->em().timer() = t;
                    if (fle(t, 0.0f))
                        this->em().step() = uint8_t{2};
                    if (flt(0.0f, this->em().slideTime()))
                        this->recover(0x247174u);
                    return;
                }
                if (step == 2u)
                {
                    const uint32_t b = this->blend(0x247184u);
                    this->startMotion(0x2471B0u, this->record(0x11A8u), this->record(0x11B4u), 0xAu, 0.0f, b);
                    this->sub(0x6F0u, 0x1D05A0u, 0x2471C4u, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    if (this->moveMotion(0x2471D8u))
                        this->em().step() = uint8_t{0};
                    this->nullSpeeds(0x2471F4u, 0x247200u);
                }
            }
        };

        // ================================================================================================================
        // cEm00_stepSetGrabPrompt (func_002478D8): the enemy stands where it was (+0x580 keeps the point) with one motion (0x2BC)
        // restarted every update, and offers the grab prompt (button 7, id 0x2A) while Gene is in front and near
        // ================================================================================================================
        template <class Env>
        struct F2478D8 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            // 12 bytes (x, y, z) of the vector at `from` to the one at `to`, when they are not the same
            void copyXyz(uint32_t from, uint32_t to)
            {
                if (to == from)
                    return;
                const uint32_t x = this->template mem<uint32_t>(from), y = this->template mem<uint32_t>(from + 4u), z = this->template mem<uint32_t>(from + 8u);
                this->template mem<uint32_t>(to) = x;
                this->template mem<uint32_t>(to + 4u) = y;
                this->template mem<uint32_t>(to + 8u) = z;
            }
            void run()
            {
                const uint32_t kept = this->self + 0x580u;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->em().stepArg() = uint8_t{0};
                    copyXyz(this->pos(), kept);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    copyXyz(kept, this->pos());
                    this->u8(0x617u) = uint8_t{1};
                    this->em().hitFlash() = 3.0f;
                    this->playFrom(0x2479A4u, 0x2479D8u, 0x2BCu, 0u);
                    this->moveMotion(0x2479E0u);
                    this->nullSpeeds(0x2479ECu, 0x2479F8u);
                    this->em().seqFlags() = static_cast<uint16_t>(this->em().seqFlags() | 0x400u);
                    if (flt(this->f32(0x768u), bitsToFloat(0x3F490FDBu))) // pi / 4
                    {
                        const float lim = this->em().stepArg() != 0u ? 9.0f : 4.0f;
                        if (flt(this->em().playerDist(), lim))
                        {
                            this->em().stepArg() = uint8_t{1};
                            this->call(0x1F7858u, 0x247A74u, {word(0x568288u), word(7u), word(0x2Au), word(0u), word(0x2478B8u), this->s(), word(0u)});
                            return;
                        }
                    }
                    this->em().stepArg() = uint8_t{0};
                    return;
                }
                if (step == 2u)
                {
                    this->playFrom(0x247A8Cu, 0x247AB8u, 0x2BCu, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    if (this->moveMotion(0x247ACCu))
                        this->recover(0x247ADCu);
                    this->nullSpeeds(0x247AF0u, 0x247AFCu);
                }
            }
        };

        // ================================================================================================================
        // The parts camera and the effect: func_00247588, func_00247B18 (the camera follows two of the enemy's parts through the
        // motion, Gene's motion camera is cleared at its end), func_00247E60 (the effect alone)
        // ================================================================================================================
        constexpr uint32_t kCamManager = 0x463050u;  // D_00463050: cCamManager; its parts camera lies at +0x920
        constexpr uint32_t kSetPartsCamera = 0x138E38u; // cCamManager_setPartsCamera(&D_00463050, 0)
        constexpr uint32_t kSetParts = 0x139B68u;       // cPartsCamera_SetParts(parts camera, self, part a, part b)
        constexpr uint32_t kClearMotionCam = 0x124F60u; // pl00_clearMotionCam(Gene, 0, 1)
        constexpr uint32_t kReleaseObj = 0x312708u;     // ReleaseObj(object)
        constexpr uint32_t kSetEffect = 0x306528u;      // SetEffect(kind, id, owner, params, 1, follow owner)

        template <class Env, uint32_t Frame>
        struct CamAct : Act<Env, Frame>
        {
            using B = Act<Env, Frame>;
            using B::B;
            // the child part at an index (0 past the part count); the part count is spilled to the frame's first word
            uint32_t partAt(uint32_t index)
            {
                const uint32_t n = this->em().partNum();
                this->template local<uint32_t>(0u) = n;
                return index < n ? static_cast<uint32_t>(this->template mem<uint32_t>(this->em().children() + 4u * index)) : 0u;
            }
            void partsCamera(uint32_t raCam, uint32_t raParts, uint32_t first)
            {
                this->call(kSetPartsCamera, raCam, {word(kCamManager), word(0u)});
                const uint32_t a = partAt(first);
                const uint32_t b = partAt(first + 1u);
                this->call(kSetParts, raParts, {word(kCamManager + 0x920u), this->s(), word(a), word(b)});
            }
            // cEffectParam_init(&prm) and the fields the state sets (prm lies at the frame's `at`)
            void initParams(uint32_t at)
            {
                for (const uint32_t o : {0x00u, 0x04u, 0x08u, 0x0Cu, 0x30u, 0x34u, 0x38u, 0x3Cu, 0x40u})
                    this->template local<float>(at + o) = 1.0f;
                this->setLocalVec(at + 0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(at + 0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<uint32_t>(at + 0x44u) = 0u;
                this->template local<uint32_t>(at + 0x48u) = 0u;
                this->template local<uint8_t>(at + 0x4Cu) = uint8_t{0xFF};
                this->template local<uint8_t>(at + 0x4Fu) = uint8_t{0xFF};
                this->template local<uint8_t>(at + 0x4Du) = uint8_t{0};
                this->template local<uint8_t>(at + 0x4Eu) = uint8_t{0};
                this->template local<uint32_t>(at + 0x50u) = 0u;
                this->setLocalVec(at + 0x60u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<float>(at + 0x40u) = this->em().scale().y(); // prm.size
                this->template local<uint16_t>(at + 0x70u) = uint16_t{0};
                this->template local<uint16_t>(at + 0x72u) = uint16_t{0};
                this->template local<uint8_t>(at + 0x74u) = uint8_t{0};
                this->template local<uint32_t>(at + 0x78u) = 0u;
            }
            // SetEffect(0xBD, 0x19, self, &prm, 1, follow the owner)
            void effect(uint32_t ra, uint32_t at)
            {
                this->call(kSetEffect, ra, {word(0xBDu), word(0x19u), this->s(), word(this->localAddress(at)), word(1u), word(0xFFFFFFFFu)});
            }
            // the child enemy's release (+0x744), then func_00275DA8
            void releaseChild(uint32_t raRelease, uint32_t raAfter)
            {
                if (const uint32_t child = this->u32(0x744u); child != 0u)
                {
                    this->call(kReleaseObj, raRelease, {word(child)});
                    this->u32(0x744u) = 0u;
                    this->call(0x275DA8u, raAfter, {this->s()});
                }
            }
            // the mesh's flag 1 off (cModel_getMeshPtr_14B730(self, &D_0042CAD0))
            void meshOff(uint32_t ra)
            {
                const uint32_t mesh = this->call(0x14B730u, ra, {this->s(), word(0x42CAD0u)});
                if (mesh != 0u)
                    this->template mem<uint32_t>(mesh + 0x380u) = static_cast<uint32_t>(this->template mem<uint32_t>(mesh + 0x380u)) & 0xFFFFFFFEu;
            }
        };

        // func_00247588: one motion (0x2FB4) with the parts camera on its parts 0x1B / 0x1C
        template <class Env>
        struct F247588 : CamAct<Env, 0x60u>
        {
            using B = CamAct<Env, 0x60u>;
            using B::B;
            void run()
            {
                const uint32_t gene = this->call(kGetPlayer, 0x2475A8u, {});
                this->flags(0x30000);
                this->em().hitFlash() = 3.0f;
                this->em().objFlags() = this->em().objFlags() | 0x10000;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->playFrom(0x2475FCu, 0x247628u, 0x2FB4u, 0u);
                    this->call(0x1D0778u, 0x247630u, {word(this->u32(0x708u))});
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->partsCamera(0x247650u, 0x2476A4u, 0x1Bu);
                    if (this->moveMotion(0x2476ACu))
                    {
                        this->call(kClearMotionCam, 0x2476C0u, {word(gene), word(0u), word(1u)});
                        this->recover(0x2476C8u);
                    }
                    this->nullSpeeds(0x2476DCu, 0x2476E8u);
                }
            }
        };

        // func_00247B18: the grab's end: step 0 (the held child is attached, 0x1768 = 600), step 1 (the camera; at the motion's end the
        // child is released and the effect set), step 2 / 3 a second motion (0x3778) back to phase 0x9C
        template <class Env>
        struct F247B18 : CamAct<Env, 0xE0u>
        {
            using B = CamAct<Env, 0xE0u>;
            using B::B;
            void run()
            {
                const uint32_t gene = this->call(kGetPlayer, 0x247B38u, {});
                this->em().objFlags() = this->em().objFlags() | 0x40000;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x247B98u, 0x247BC4u, 0x38B0u, 0u);
                    if (const uint32_t child = this->u32(0x744u); child != 0u)
                        this->call(0x27E7F0u, 0x247BD8u, {word(child), this->s()});
                    this->f32(0x1768u) = 600.0f;
                    this->meshOff(0x247BF4u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->em().hitFlash() = 3.0f;
                    this->partsCamera(0x247C40u, 0x247C94u, 0x24u);
                    this->flags(0x800000);
                    if (this->moveMotion(0x247CACu))
                    {
                        this->call(kClearMotionCam, 0x247CC0u, {word(gene), word(0u), word(1u)});
                        this->releaseChild(0x247CD4u, 0x247CE0u);
                        this->initParams(0x10u);
                        this->effect(0x247D78u, 0x10u);
                        this->em().emFlags2() = this->em().emFlags2() | 0x20000000u;
                        this->u8(0x186Cu) = uint8_t{2};
                        this->em().step() = uint8_t{2};
                    }
                    this->nullSpeeds(0x247DA8u, 0x247DB4u);
                    return;
                }
                if (step == 2u)
                {
                    this->clear1864();
                    this->playFrom(0x247DC8u, 0x247DF4u, 0x3778u, 3u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    if (this->moveMotion(0x247E08u))
                        this->setPhase(0x9C);
                    this->nullSpeeds(0x247E34u, 0x247E40u);
                }
            }
        };

        // func_00247E60: the same effect, set at the start (the child released first), one motion (0x38C0) back to phase 0x9C
        template <class Env>
        struct F247E60 : CamAct<Env, 0xB0u>
        {
            using B = CamAct<Env, 0xB0u>;
            using B::B;
            void run()
            {
                this->em().objFlags() = this->em().objFlags() | 0x40000;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x247EACu);
                    this->em().emFlags2() = this->em().emFlags2() | 0x20000000u;
                    this->u8(0x186Cu) = uint8_t{2};
                    this->play(0x247EF0u, 0x38C0u, 10u, b);
                    this->f32(0x1768u) = 600.0f;
                    this->releaseChild(0x247F0Cu, 0x247F18u);
                    this->initParams(0u);
                    this->effect(0x247FB4u, 0u);
                    this->meshOff(0x247FC4u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->flags(0x800000);
                    if (this->moveMotion(0x248008u))
                        this->setPhase(0x9C);
                    this->nullSpeeds(0x248034u, 0x248040u);
                }
            }
        };

        // ================================================================================================================
        // func_00248D00: a short dash start: step 0 looks for a wall 8 ahead (ChkLine; or a one in four roll) and picks the
        // motion (0x38E0 against a wall, else 0x38C8); step 1 turns toward Gene, then runs on to the walk (phases 0x17 / 0x31)
        // when Gene is between 16 and 144 away
        // ================================================================================================================
        template <class Env>
        struct F248D00 : Act<Env, 0xE0u>
        {
            using B = Act<Env, 0xE0u>;
            using B::B;
            static constexpr uint32_t kMtx = 0x30u, kFrom = 0x70u, kTo = 0x80u; // the frame's matrix and the two points of the line
            // the wall test's line: from (0, 0.5, 0) to (0, 0.5, -8), both turned by the enemy's yaw
            void wallTest()
            {
                this->storeVec(this->localAddress(kFrom), _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f));
                this->storeVec(this->localAddress(kTo), _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f));
                const float yaw = this->em().rot().y();
                this->call(0x147988u, 0x248D4Cu, {word(this->localAddress(kMtx))}, {yaw}); // MtxInitRotY(mtx, yaw)
                this->call(0x147C40u, 0x248D58u, {word(this->localAddress(kMtx)), word(this->pos())});      // CopyVec3ToField30
                this->template local<float>(kFrom + 0u) = 0.0f;
                this->template local<float>(kFrom + 4u) = 0.5f;
                this->template local<float>(kFrom + 8u) = 0.0f;
                this->template local<float>(kTo + 0u) = 0.0f;
                this->template local<float>(kTo + 4u) = 0.5f;
                this->template local<float>(kTo + 8u) = -8.0f;
                this->call(0x30A2B0u, 0x248D94u, {word(this->localAddress(kFrom)), word(this->localAddress(kMtx)), word(this->localAddress(kFrom))});
                this->call(0x30A2B0u, 0x248DA4u, {word(this->localAddress(kTo)), word(this->localAddress(kMtx)), word(this->localAddress(kTo))});
                for (const uint32_t o : {0x00u, 0x08u, 0x10u, 0x18u})
                    this->template local<uint32_t>(o) = 0u;
                this->template local<uint32_t>(0x20u) = 1u;
                if (this->call(0x131E10u, 0x248DDCu, {word(this->localAddress(kFrom)), word(this->localAddress(kTo)), word(0u), word(0u), word(7u), word(0u), word(0u), word(0u)}) == 1u)
                    this->em().stepArg() = uint8_t{1};
                if ((this->call(0x31CEF8u, 0x248DECu, {}) & 3u) == 0u)
                    this->em().stepArg() = uint8_t{1};
            }
            void run()
            {
                this->em().objFlags() = this->em().objFlags() | 0x40000;
                if (this->em().step() == 0u)
                    wallTest();
                const uint32_t step = this->em().step(); // read again: the wall test's calls may have changed it
                if (step == 0u)
                {
                    const uint32_t b = this->blend(0x248E1Cu);
                    this->play(0x248E5Cu, this->em().stepArg() != 0u ? 0x38E0u : 0x38C8u, 10u, b);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->flags(0x800000);
                    const uint32_t pos = this->playerPos(0x248E7Cu);
                    this->turnTo(0x248E9Cu, pos, 0.19634955f);
                    if (this->moveMotion(0x248EA4u))
                    {
                        if (flt(16.0f, this->em().playerDist()) && flt(this->em().playerDist(), 144.0f))
                        {
                            this->setPhase((this->irand(0x248EF0u) & 1u) != 0u ? 0x17 : 0x31);
                            this->nullSpeeds(0x248F24u, 0x248F30u);
                            return;
                        }
                        if (this->call(0x262AA8u, 0x248F40u, {this->s()}) != 0u)
                            return;
                        this->recover(0x248F50u);
                    }
                    this->nullSpeeds(0x248F64u, 0x248F70u);
                    if (this->seq(1u))
                    {
                        this->u8(0x617u) = uint8_t{1};
                        this->em().hitFlash() = 3.0f;
                    }
                    if (this->seq(0x10u) && static_cast<int32_t>(this->level(0x248FACu)) >= 3)
                        this->call(0x262AA8u, 0x248FC0u, {this->s()});
                }
            }
        };

        // ================================================================================================================
        // func_00248FE0: a two-motion reaction (0x3990 / 0x3998; the stepArg picks 0x3978 / 0x3980); at 0 life the flash stays and the
        // enemy goes to mode 2 at the end
        // ================================================================================================================
        template <class Env>
        struct F248FE0 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            void run()
            {
                this->u8(0x617u) = uint8_t{1};
                this->em().objFlags() = this->em().objFlags() | 0x40000;
                if (this->em().hp() <= 0)
                    this->em().hitFlash() = 3.0f;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    const uint32_t b = this->blend(0x249078u);
                    this->f32(0x1764u) = 300.0f;
                    this->play(0x2490D4u, this->em().stepArg() != 0u ? 0x3978u : 0x3990u, 3u, b);
                    this->em().emFlags2() = this->em().emFlags2() & 0xDFFFFFFFu;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->flags(0x800000);
                    if (this->moveMotion(0x24910Cu))
                        this->em().step() = uint8_t{2};
                    this->nullSpeeds(0x24912Cu, 0x249138u);
                    return;
                }
                if (step == 2u)
                {
                    const uint32_t b = this->blend(0x249148u);
                    const uint32_t offset = this->em().stepArg() != 0u ? 0x3980u : 0x3998u;
                    this->call(0x306200u, 0x249188u, {this->s(), word(1u), word(2u)});
                    this->play(0x2491A8u, offset, 3u, b);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    if (this->moveMotion(0x2491BCu))
                    {
                        if (this->em().hp() <= 0)
                        {
                            this->setState(2, 0, 0, 0);
                            return;
                        }
                        if (this->call(0x26F1D8u, 0x2491ECu, {this->s()}) != 0u)
                        {
                            this->call(0x270C78u, 0x2491FCu, {this->s()});
                            return;
                        }
                        this->recover(0x24920Cu);
                    }
                    this->nullSpeeds(0x249220u, 0x24922Cu);
                }
            }
        };

        // ================================================================================================================
        // cEm00_stepHopAway (func_00249250): the hop: a motion (0x1D80) and a drift toward a point rolled at the start (+0x580, within
        // 5 of the enemy: x and z; y 2.724), 90 frames (+0x600) long after 30 frames (+0x604) standing, then the landing (0x1D88)
        // ================================================================================================================
        template <class Env>
        struct F249250 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            // the render struct by the enemy: 0x220 and the others 0x14 / 0x15 (the second site 0x222: 0x18 / 0x19, 0x221: 0x1A / 0x1B)
            void render(uint32_t raA, uint32_t raB, uint32_t plain, uint32_t no221, uint32_t no222)
            {
                const int32_t no = this->em().emNo();
                const uint32_t which = no == 0x221 ? no221 : no == 0x222 ? no222 : plain;
                this->call(0x2A8608u, no == 0x222 ? raB : raA, {this->s(), word(0xC2u), word(which), word(0u), word(2u), word(0u)});
            }
            void run()
            {
                this->storeVec(this->localAddress(0u), _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f));
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->playFrom(0x2492B8u, 0x2492ECu, 0x1D80u, 0u);
                    this->call(0x31D020u, 0x2492F4u, {});
                    this->f32(0x580u) = fadd(fmul(this->f0(), 5.0f), 0.0f);
                    this->f32(0x584u) = bitsToFloat(0x402E5604u); // 2.724
                    this->call(0x31D020u, 0x249318u, {});
                    this->f32(0x588u) = fadd(fmul(this->f0(), 5.0f), 0.0f);
                    this->em().timer() = 90.0f;
                    this->em().timer2() = 30.0f;
                    render(0x249388u, 0x2493A4u, 0x14u, 0x1Au, 0x18u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->flags(0x30000);
                    this->active(0x2493D4u);
                    if (flt(0.0f, this->em().timer2()))
                    {
                        this->em().timer2() = fsub(this->em().timer2(), this->em().speedRate());
                        this->em().hitFlash() = 3.0f;
                    }
                    else
                    {
                        const uint32_t pos = this->pos();
                        const __m128 target = this->loadVec(this->self + 0x580u), at = this->loadVec(pos);
                        const __m128 diff = PS2_VBLEND(target, PS2_VSUB(target, at), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)));
                        this->storeVec(this->localAddress(0x20u), diff);
                        this->storeVec(this->localAddress(0x10u), diff);
                        for (uint32_t i = 0; i < 12u; i += 4u)
                            this->template local<uint32_t>(i) = static_cast<uint32_t>(this->template local<uint32_t>(0x10u + i));
                        const float k = fmul(this->em().speedRate(), bitsToFloat(0x3D4CCCCDu)); // 0.05
                        const __m128 va = this->loadVec(this->localAddress(0u));
                        this->storeVec(this->localAddress(0u), PS2_VBLEND(va, PS2_VMUL(va, _mm_set1_ps(k)), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                        this->addXyz(this->em().pos(), this->localAddress(0u));
                        const float t = fsub(this->em().timer(), this->em().speedRate());
                        this->em().timer() = t;
                        if (fle(t, 0.0f))
                            this->nextStep();
                    }
                    this->moveMotion(0x2494C8u);
                    this->nullSpeeds(0x2494D4u, 0x2494E0u);
                    return;
                }
                if (step == 2u)
                {
                    this->playFrom(0x2494F0u, 0x24951Cu, 0x1D88u, 3u);
                    render(0x249568u, 0x249584u, 0x15u, 0x1Bu, 0x19u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    if (this->moveMotion(0x249598u))
                        this->recover(0x2495A8u);
                    this->nullSpeeds(0x2495BCu, 0x2495C8u);
                }
            }
        };

        // ================================================================================================================
        // func_00246698: the stand-by of the wait-in-place enemies: step 0 plays the motion of its enemy group (the start frame by the
        // entry number), step 1 waits (+0x600 counts a roll of 150 .. 450 down while the flag 0x20000000 holds), step 2 / 3 play the
        // second motion and, on the marks 1 / 2, make and drop the weapon effect (object 0x3B1, +0x738)
        // ================================================================================================================
        // emNo 0x205 .. 0x279: jump table 0x43d530: the group of the pair's offset (0: the default; 6 also tells the child (+0x744) the
        // animation pair; 10 rolls between two pairs)
        constexpr uint8_t kStandGroup[0x75] = {8, 11, 8, 12, 13, 2, 2, 7, 2, 2, 14, 14, 14, 0, 0, 0, 0, 0, 0, 2, 0, 1, 1, 1, 1, 1, 13, 15, 15, 15, 16, 9, 1, 14, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 2, 2, 2, 1, 1, 0, 0, 1, 1, 1, 7, 3, 3, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 14, 14, 14, 14, 14, 17, 17, 0, 2, 2};
        constexpr uint32_t kStandRecord[18] = {0x43Cu, 0x1458u, 0xBF8u, 0xB84u, 0x3038u, 0x326Cu, 0x3724u, 0xB84u, 0x17F8u, 0x18DCu, 0x3B1Cu, 0x1890u, 0x1EA0u, 0x3418u, 0xF94u, 0x1BC0u, 0x2D38u, 0x3F4u};
        constexpr float kStartFrame[8] = {0.0f, 30.0f, 15.0f, 45.0f, 10.0f, 40.0f, 5.0f, 25.0f}; // by (+0x640 & 7)

        template <class Env>
        struct F246698 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            static constexpr uint32_t kManage = 0x5864F0u;  // D_005864F0
            static constexpr uint32_t kManageFlag = 0x586A30u; // D_005864F0[0x540]
            // timer = fRand1_1() * 300 + 150
            void rollTimer(uint32_t ra)
            {
                this->call(0x31D020u, ra, {});
                this->em().timer() = fadd(fmul(this->f0(), 300.0f), 150.0f);
            }
            // the weapon effect: make it, put it on the enemy and parent it to part 10
            void makeEffect()
            {
                const uint32_t obj = this->call(0x30FA98u, 0x246B7Cu, {word(0x3B1u), word(0xFFFFu)});
                this->em().gotoEffect() = obj;
                if (obj == 0u)
                    return;
                this->setLocalVec(0u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t vt = this->template mem<uint32_t>(obj + 0x214u);
                const int32_t delta = this->template mem<int16_t>(vt + 0x40u);
                const uint32_t initial = this->template mem<uint32_t>(vt + 0x44u);
                ee::setLow64(this->ctx, ee::a0, word(obj + static_cast<uint32_t>(delta)).v);
                this->env.callGuest(this->ctx, initial, kamite::native::Ra{0x246BA4u}, true, 1, 0); // vt->initial(obj + vt->initialDelta)
                const uint32_t dst = this->template mem<uint32_t>(this->em().gotoEffect() + 0xF0u);
                const uint32_t src = this->pos();
                this->copyXyz(src, dst);
                const uint32_t child = this->em().gotoEffect();
                this->copyXyz(this->pos(), child + 0x490u);
                const uint32_t again = this->em().gotoEffect();
                this->template mem<uint32_t>(again + 0x100u) = 0u;
                this->template mem<uint32_t>(again + 0x104u) = 0u;
                this->template mem<uint32_t>(again + 0x108u) = 0u;
                this->template local<float>(4u) = -0.3f;
                this->template local<float>(8u) = 0.1f;
                this->template local<float>(0x10u) = 1.3f;
                this->template local<uint32_t>(0u) = 0u;
                this->template local<uint32_t>(0x14u) = 0u;
                this->template local<uint32_t>(0x18u) = 0u;
                this->call(0x1CF160u, 0x246C64u, {word(this->em().gotoEffect()), this->s(), word(10u), word(this->localAddress(0u)), word(this->localAddress(0x10u))});
            }
            void copyXyz(uint32_t from, uint32_t to)
            {
                if (to == from)
                    return;
                const uint32_t x = this->template mem<uint32_t>(from), y = this->template mem<uint32_t>(from + 4u), z = this->template mem<uint32_t>(from + 8u);
                this->template mem<uint32_t>(to) = x;
                this->template mem<uint32_t>(to + 4u) = y;
                this->template mem<uint32_t>(to + 8u) = z;
            }
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t g = group(kStandGroup, 0x205, this->em().emNo());
                    uint32_t offset = kStandRecord[g];
                    if (g == 6u)
                    {
                        if (const uint32_t child = this->u32(0x744u); child != 0u)
                            this->call(0x27EA50u, 0x2467ACu, {word(child), word(0u)});
                    }
                    else if (g == 10u && (this->irand(0x2467ECu) & 1u) == 0u)
                        offset = 0x3B24u;
                    const float start = kStartFrame[static_cast<uint32_t>(this->u16(0x640u)) & 7u];
                    const uint32_t b = this->blend(0x24692Cu);
                    this->play(0x24694Cu, offset, 10u, b, start);
                    this->em().timerA() = 1;
                    rollTimer(0x246958u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x246990u);
                    this->nullSpeeds(0x2469A0u, 0x2469ACu);
                    if ((this->em().emFlags() & 0x20000000) != 0)
                    {
                        if ((this->em().seqFlags() & 3u) != 0u && this->em().timerA() != 0)
                        {
                            this->em().timerA() = 0;
                            this->call(0x2744E0u, 0x2469E8u, {this->s()});
                        }
                        if (this->call(0x294A68u, 0x2469FCu, {word(kManage)}) != 0u)
                            rollTimer(0x246A0Cu);
                        else
                        {
                            const float t = fsub(this->em().timer(), this->em().speedRate());
                            this->em().timer() = t;
                            if (fle(t, 0.0f))
                            {
                                this->template mem<uint8_t>(kManageFlag) = uint8_t{10};
                                this->em().step() = uint8_t{2};
                            }
                        }
                    }
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->clear1864();
                        const int32_t no = this->em().emNo();
                        const bool near = no == 0x20A || no == 0x20D || no == 0x20E || no == 0x218 || no == 0x245 || no == 0x246 || no == 0x247;
                        const uint32_t b = this->blend(0x246ADCu);
                        this->play(0x246AFCu, near ? 0xC54u : 0x504u, 10u, b);
                        this->em().timerA() = 1;
                        this->nextStepInto(); // [fr]
                    }
                    this->template mem<uint8_t>(kManageFlag) = uint8_t{10};
                    if (this->moveMotion(0x246B2Cu))
                        this->em().step() = uint8_t{0};
                    this->nullSpeeds(0x246B48u, 0x246B54u);
                    if ((this->em().seqFlags() & 1u) != 0u && this->em().gotoEffect() == 0u)
                        makeEffect();
                    if ((this->em().seqFlags() & 2u) != 0u && this->em().gotoEffect() != 0u)
                    {
                        this->call(0x1D0340u, 0x246C88u, {word(this->em().gotoEffect())});
                        this->em().gotoEffect() = 0u;
                    }
                }
                if (this->call(0x292DC8u, 0x246CA0u, {word(kManage), word(this->pos())}, {10.0f}) == 0u)
                {
                    if (this->em().gotoEffect() != 0u)
                    {
                        this->call(0x1D0408u, 0x246CBCu, {word(this->em().gotoEffect())});
                        this->em().gotoEffect() = 0u;
                    }
                    this->recover(0x246CC8u);
                }
                else if (flt(0.0f, this->em().slideTime()) || this->i32(0x16ECu) > 0)
                    this->recover(0x246CFCu);
            }
        };
    }

    // Family "em_acts" (KAMITE_NATIVE_OFF=em_acts: the recompiled functions with their hooks).
    void registerActDNatives()
    {
        add<F247708>("func_00247708", 0x247708u, 0xE8u);
        add<F2477F0>("func_002477F0", 0x2477F0u, 0xC8u);
        add<F246088>("func_00246088", 0x246088u, 0x168u);
        add<F2461F0>("func_002461F0", 0x2461F0u, 0x180u);
        add<F246370>("func_00246370", 0x246370u, 0x170u);
        add<F246F40>("func_00246F40", 0x246F40u, 0x110u);
        add<F247218>("func_00247218", 0x247218u, 0x108u);
        add<F2464E0>("func_002464E0", 0x2464E0u, 0x1B8u);
        add<F246D18>("func_00246D18", 0x246D18u, 0x228u);
        add<F247320>("func_00247320", 0x247320u, 0x268u);
        add<F2457D0>("func_002457D0", 0x2457D0u, 0x248u);
        add<F245538>("func_00245538", 0x245538u, 0x298u);
        add<F247050>("func_00247050", 0x247050u, 0x1C8u);
        add<F247588>("func_00247588", 0x247588u, 0x180u);
        add<F2478D8>("cEm00_stepSetGrabPrompt", 0x2478D8u, 0x240u);
        add<F247B18>("func_00247B18", 0x247B18u, 0x348u);
        add<F247E60>("func_00247E60", 0x247E60u, 0x1F8u);
        add<F248D00>("func_00248D00", 0x248D00u, 0x2E0u);
        add<F248FE0>("func_00248FE0", 0x248FE0u, 0x270u);
        add<F249250>("cEm00_stepHopAway", 0x249250u, 0x390u);
        add<F249960>("func_00249960", 0x249960u, 0x150u);
        add<F249AB0>("func_00249AB0", 0x249AB0u, 0x448u);
        add<F249EF8>("func_00249EF8", 0x249EF8u, 0x1B8u);
        add<F24A518>("func_0024A518", 0x24A518u, 0x250u);
        add<F24A768>("func_0024A768", 0x24A768u, 0x300u);
        add<F24AA68>("func_0024AA68", 0x24AA68u, 0x158u);
        add<F24ABC0>("func_0024ABC0", 0x24ABC0u, 0x290u);
        add<F24AE50>("func_0024AE50", 0x24AE50u, 0x3C8u);
        add<F24B218>("func_0024B218", 0x24B218u, 0x1B8u);
        add<F24B3D0>("func_0024B3D0", 0x24B3D0u, 0x290u);
        add<F24B660>("func_0024B660", 0x24B660u, 0x508u);
        add<F246698>("func_00246698", 0x246698u, 0x680u);
    }
}
