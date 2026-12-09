// Mode 0 phase handlers, group B, native (family "em_acts"; the decomp's src/cod/00223470.c .. 00227fe8.c): the enemies' attacks.
// Each is a step machine on the step byte (+0x2F6), one update a call, two steps a phase (an even step starts a motion and falls into
// the odd one that plays it). Most of them share one frame:
//
//     step 0: pick the motion's two records (by game level, enemy number or a roll), start it, set the timers
//     step 1: turn toward Gene while the turn timer (+0x5F0) lasts, play the motion, back to mode 0 phase 0x6C at its end
//     after the switch: the motion's marks (func_00260B30 on bit 0, the attack ends on bits 0 / 1: +0x5FC)
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they are what the fps60 hooks of
// the recompiled functions did (recomp/kamite.toml): the countdowns that step once a 30 FPS frame (handler.h countDown, exactLoad)
// and the step stores the step hold reads (stepInto). A step store without a hook is a plain store.

#include "kamite/game/enemies/enemy_handler.h"

#include <cmath>

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names) the shared Enemy base doesn't have.
        constexpr uint32_t kGetPlayer = 0x2DB6B0u;     // Getplayer()
        constexpr uint32_t kGameLevel = 0x1FA010u;     // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kBlendFrames = 0x276468u;   // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kMotionParams = 0x2609A8u;  // StoreMotionParamsBoth_2609A8(self, a, b, c, d, e)
        constexpr uint32_t kCheckSlots = 0x262A10u;    // CheckSlotsShort2FEAndSetByte1864_262A10(self)
        constexpr uint32_t kMarks = 0x260B30u;         // func_00260B30(self)
        constexpr uint32_t kRecover = 0x2705D8u;       // func_002705D8(self)
        constexpr uint32_t kRecoverHp = 0x274FE8u;     // func_00274FE8(self)
        constexpr uint32_t kStopAtEnd = 0x262AA8u;     // func_00262AA8(self): nonzero when the state was left
        constexpr uint32_t kSlotEnd = 0x26EE40u;       // func_0026EE40(self, 0, 0)
        constexpr uint32_t kSeHit = 0x26BEF0u;         // func_0026BEF0(self, kind, n)
        constexpr uint32_t kGuard = 0x262750u;         // func_00262750(self, n)
        constexpr uint32_t kSetEffect = 0x306528u;     // SetEffect(kind, id, owner, params, -1, follow owner)
        constexpr uint32_t kArmAttack = 0x262980u;     // cEm00_armAttackVolume(self)
        constexpr uint32_t kCoreSave = 0x569B70u;
        constexpr uint32_t kChkLine = 0x131E10u;       // ChkLine(a, b, out, 0, kind, flags, 0, 0, five more on the stack)
        constexpr uint32_t kEmManage = 0x5864F0u;      // D_005864F0
        constexpr uint32_t kCkPlSorry = 0x293120u;     // cEmManage_CkPlSorry(&D_005864F0)
        constexpr uint32_t kCkPlCatched = 0x293100u;   // cEmManage_CkPlCatched(&D_005864F0)
        constexpr uint32_t kFindActor = 0x274018u;     // ObjList_findActor3D1()
        constexpr uint32_t kMagnitudeXZ = 0x1F7EB0u;   // capVu0MagnitudeSqXZ(pos a, pos b): f0
        constexpr uint32_t kAimSetup = 0x1C2280u;      // cObj_setupAimStep2(target, self, n, vec a, vec b)
        constexpr uint32_t kSetStep = 0x1C2308u;       // SetField_2F6_1C2308(object)
        constexpr uint32_t kDieCommon = 0x1B79B0u;     // cOmBase_dieCommon(object)      // D_00569B70
        constexpr uint32_t kTurnDest = 0x2DA038u;      // Turn_dest(from pos, yaw f12, to pos, max step f13): f0 = the turn
        constexpr uint32_t kAdjustTheta = 0x1F7D48u;   // Adjust_theta(f12): f0 = the angle wrapped

        constexpr float kTurn30 = 0.19634955f; // pi / 16, the turn a 30 FPS frame

        constexpr uint32_t k186A = 0x186Au, k1864 = 0x1864u, k16F8 = 0x16F8u;

        template <class Env, uint32_t Frame>
        struct Act : Enemy<Env>
        {
            using E = Enemy<Env>;
            Act(Env &e, R5900Context *c) : E(e, c, Frame) {}

            bool begin() { return this->enter(view::cEm00Layout::size, Frame); }

            // cEm00's unnamed fields, read raw
            view::Field<Env, int16_t> i16(uint32_t offset) const { return this->template field<int16_t>(offset); }
            view::Field<Env, uint16_t> u16(uint32_t offset) const { return this->template field<uint16_t>(offset); }
            view::Field<Env, uint32_t> u32(uint32_t offset) const { return this->template field<uint32_t>(offset); }
            view::Field<Env, uint8_t> u8(uint32_t offset) const { return this->template field<uint8_t>(offset); }
            view::Field<Env, float> f32(uint32_t offset) const { return this->template field<float>(offset); }
            bool seq(uint32_t mask) const { return (static_cast<uint32_t>(this->em().seqFlags()) & mask) != 0u; }

            uint32_t level(uint32_t ra) { return this->call(kGameLevel, ra, {word(kCoreSave)}); }
            uint32_t blend(uint32_t ra) { return this->call(kBlendFrames, ra, {this->s()}) & 0xFFFFu; }
            void clear1864() const { u8(k1864) = uint8_t{0}; }
            void idle() const { this->setState(0, 0x6C, 0, 0); } // back to mode 0 phase 0x6C
            void recover(uint32_t ra) { this->call(kRecover, ra, {this->s()}); }
            void marks(uint32_t ra) { this->call(kMarks, ra, {this->s()}); }
            void checkSlots(uint32_t ra) { this->call(kCheckSlots, ra, {this->s()}); }
            void slotEnd(uint32_t ra) { this->call(kSlotEnd, ra, {this->s(), word(0u), word(0u)}); }
            uint32_t stopAtEnd(uint32_t ra) { return this->call(kStopAtEnd, ra, {this->s()}); }
            void seHit(uint32_t ra, uint32_t kind, uint32_t n) { this->call(kSeHit, ra, {this->s(), word(kind), word(n)}); }
            void motionParams(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
            {
                this->call(kMotionParams, ra, {this->s(), word(a), word(b), word(c), word(d), word(e)});
            }
            // The pair of records at `offset` / `offset + 4` of the pack, started as a motion
            void play(uint32_t ra, uint32_t offset, uint32_t n, uint32_t blendFrames, float start = 0.0f)
            {
                this->startMotion(ra, this->record(offset), this->record(offset + 4u), n, start, blendFrames);
            }
            // Gene's position pointer (Getplayer()->pos), the object's own for the turn
            uint32_t player(uint32_t ra) { return this->call(kGetPlayer, ra, {}); }
            uint32_t playerPos(uint32_t ra) { return static_cast<uint32_t>(this->template mem<uint32_t>(player(ra) + 0xF0u)); }
            // (int)((float)n * k): cvt.s.w, mul.s, cvt.w.s
            static int32_t scaled(int32_t n, float k) { return FPU_CVT_W_S(fmul(FPU_CVT_S_W(n), k)); }
            // The turn timer (+0x5F0) by the game level: levels 1 (and any other) / 2 / 3 and 4 take the factors, level 5 keeps it
            void scaleTimerByLevel(uint32_t level, const float (&k)[3]) const
            {
                if (level == 5u)
                    return;
                const uint32_t i = level == 2u ? 1u : (level == 3u || level == 4u) ? 2u : 0u;
                this->em().timerA() = scaled(this->em().timerA(), k[i]);
            }
            // Getplayer(), then the turn toward his position by `step` radians x the speed rate
            void turnToPlayer(uint32_t raPlayer, uint32_t raTurn, float step)
            {
                const uint32_t pos = playerPos(raPlayer);
                this->turnTo(raTurn, pos, step);
            }
            // The pair of records (offset: its two words) as the state's own motion, after the blend call
            void playFrom(uint32_t raBlend, uint32_t raMotion, uint32_t offset, uint32_t n)
            {
                const uint32_t b = blend(raBlend);
                play(raMotion, offset, n, b);
            }
            // The attack's end rule: any mark 1 / 2 ends it (+0x5FC), and then the guard flag (emFlags2 0x400) goes
            void attackEnds() const
            {
                if (seq(3u))
                    this->em().timerC() = 1;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
            void prologue() const
            {
                u8(k186A) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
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

        // ================================================================================================================
        // func_00227BB0: one motion (records 0x1EAC / 0x1EB0), back to mode 0 phase 0x25 once Gene is near (+0x618 < 484)
        // ================================================================================================================
        template <class Env>
        struct F227BB0 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->prologue();
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x227C00u, 0x227C2Cu, 0x1EACu, 0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x227C48u);
                    this->nullSpeeds(0x227C54u, 0x227C60u);
                    if (flt(this->em().playerDist(), 484.0f))
                        this->setState(0, 0x25, 0, 0);
                }
            }
        };

        // ================================================================================================================
        // func_002274A0: a hold-style attack with a press counter (+0x568: the marks' count), its times by the game level
        // ================================================================================================================
        template <class Env>
        struct F2274A0 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                this->prologue();
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x2274F4u);
                    this->motionParams(0x227514u, 0x32u, 0x21u, 0x3Eu, 0xFFFFFFFFu, 0u);
                    this->em().timerA() = 0;
                    this->play(0x227544u, 0x2E0Cu, 0xAu, b);
                    static constexpr int32_t kTimes[4] = {0x46, 0x50, 0x5A, 0x5A}; // levels 1 .. 4 (any other level: the first); level 5 keeps 0
                    const uint32_t lv = this->level(0x227550u) - 1u;
                    if (lv != 4u)
                        this->em().timerA() = kTimes[lv < 4u ? lv : 0u];
                    this->em().timerC() = 0;
                    this->u16(0x568u) = uint16_t{0};
                    this->em().timerB() = 0x64;
                    this->u32(0x5F8u) = 1u;
                    this->slotEnd(0x2275B8u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->em().emFlags() = this->em().emFlags() | 0x800000;
                    if (this->moveMotion(0x2275DCu))
                        this->recover(0x2275ECu);
                    this->nullSpeeds(0x227600u, 0x22760Cu);
                }
                if (this->seq(1u))
                {
                    if (this->em().timerB() != 0)
                    {
                        this->em().timerB() = 0;
                        this->seHit(0x227638u, 0x15u, static_cast<uint32_t>(static_cast<int32_t>(this->i16(0x568u))));
                        this->u16(0x568u) = static_cast<uint16_t>(this->u16(0x568u) + 1u);
                    }
                }
                else
                    this->em().timerB() = 1;
                if (this->seq(2u))
                    this->marks(0x227664u);
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_002256C8: the turn toward Gene lasts +0x5F0 updates; the yaw copy (+0x600) turns with it
        // ================================================================================================================
        template <class Env>
        struct F2256C8 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                this->prologue();
                this->checkSlots(0x2256F8u);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x225720u);
                    this->motionParams(0x225740u, 0x28u, 0xBu, 0x42u, 0u, 0xF5u);
                    const uint32_t recA = this->record(0xCE4u);
                    uint32_t recB = this->record(0xCE8u);
                    this->em().timerA() = 10;
                    if (static_cast<uint32_t>(this->em().emNo()) - 0x250u < 2u)
                    {
                        recB = this->record(0xCECu);
                        this->em().timerA() = 8;
                    }
                    this->startMotion(0x225798u, recA, recB, 3u, 0.0f, b);
                    this->em().timerC() = 0;
                    this->em().timer() = this->f32(0x104u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        const uint32_t from = this->em().pos();
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        const uint32_t pos = this->playerPos(0x2257C8u);
                        const float max = fmul(this->em().speedRate(), kTurn30);
                        this->call(kTurnDest, 0x2257ECu, {word(from), word(pos)}, {this->em().timer(), max});
                        const float turn = this->f0();
                        float yaw = fadd(this->em().timer(), turn);
                        this->em().timer() = yaw;
                        this->call(kAdjustTheta, 0x225804u, {}, {yaw});
                        this->em().timer() = this->f0();
                        yaw = fadd(this->f32(0x104u), turn);
                        this->f32(0x104u) = yaw;
                        this->call(kAdjustTheta, 0x22581Cu, {}, {yaw});
                        this->f32(0x104u) = this->f0();
                    }
                    if (this->moveMotion(0x225828u))
                        this->recover(0x225838u);
                    this->nullSpeeds(0x22584Cu, 0x225858u);
                }
                this->marks(0x225860u);
                if (this->seq(1u))
                    this->call(kGuard, 0x225878u, {this->s(), word(0u)});
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_00223470: an attack of 15 turning updates, an effect on the motion's mark 2, the end on marks 1 / 2
        // ================================================================================================================
        template <class Env>
        struct F223470 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            void run()
            {
                this->prologue();
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x2234CCu);
                    const uint32_t recA = this->record(0x6E8u);
                    const uint32_t recB = this->level(0x2234F0u) == 5u ? this->record(0x6F0u) : this->record(0x6ECu);
                    this->startMotion(0x223528u, recA, recB, 3u, 0.0f, b);
                    this->em().timerB() = 0;
                    this->em().timerC() = 0;
                    this->em().timerA() = 0xF;
                    this->slotEnd(0x223548u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->turnToPlayer(0x223568u, 0x223588u, kTurn30);
                    }
                    if (this->moveMotion(0x223590u))
                    {
                        this->slotEnd(0x2235A4u);
                        if (this->stopAtEnd(0x2235ACu) != 0u)
                            return;
                        this->recover(0x2235BCu);
                    }
                    this->nullSpeeds(0x2235D0u, 0x2235DCu);
                    if (this->em().timerB() == 0 && this->seq(2u))
                    {
                        this->call(kSetEffect, 0x223614u, {word(0x58u), word(0x29u), this->s(), word(0u), word(0xFFFFFFFFu), word(0xFFFFFFFFu)});
                        this->em().timerB() = 1;
                    }
                }
                this->motionParams(0x223638u, 0u, 0xFu, 0x4Au, 0xFFFFFFFFu, 0u);
                if (this->seq(1u))
                    this->marks(0x223650u);
                if (static_cast<int32_t>(this->level(0x22365Cu)) >= 3)
                    if (this->call(0x26F1D8u, 0x223670u, {this->s()}) == 0u && this->seq(0x10u))
                        if (this->stopAtEnd(0x22368Cu) != 0u)
                            return;
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_002261C8: a rush: the turn lasts +0x5F0 updates (by level, a roll at level 5), a charge window +0x5F4 sets emFlags 0x800000
        // ================================================================================================================
        template <class Env>
        struct F2261C8 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            void run()
            {
                this->prologue();
                this->checkSlots(0x226204u);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x226230u);
                    this->motionParams(0x226254u, 0x28u, 0xAu, 0x3Eu, 0u, 0xF5u);
                    const uint32_t recA = this->record(0x1990u);
                    uint32_t recB = this->record(0x1994u);
                    this->em().timerA() = 0x25;
                    if (this->level(0x226278u) == 5u)
                    {
                        const bool first = (this->irand(0x22628Cu) & 1u) != 0u;
                        recB = this->record(first ? 0x1998u : 0x199Cu);
                        this->em().timerA() = first ? 0x14 : 0x19;
                    }
                    this->startMotion(0x2262D8u, recA, recB, 0xAu, 0.0f, b);
                    this->em().timerC() = 0;
                    static constexpr float kScale[3] = {0.8f, 0.9f, 1.0f};
                    this->scaleTimerByLevel(this->level(0x2262E4u), kScale);
                    this->em().timerB() = 0x32;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->turnToPlayer(0x22637Cu, 0x22639Cu, kTurn30);
                    }
                    if (this->em().timerB() != 0)
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                        this->countDown(this->em().timerB()); // [fr] countdown_a0
                    }
                    if (this->moveMotion(0x2263C4u))
                        this->recover(0x2263D4u);
                    this->nullSpeeds(0x2263E8u, 0x2263F4u);
                }
                this->marks(0x2263FCu);
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_00226450: a rush like func_002261C8 with one motion; mark 1 cuts the charge window (+0x5F4) to 10 updates
        // ================================================================================================================
        template <class Env>
        struct F226450 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                this->prologue();
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x2264A4u);
                    this->motionParams(0x2264C4u, 0u, 0x10u, 0x4Bu, 0xFFFFFFFFu, 0u);
                    const uint32_t recA = this->record(0x19B4u);
                    const uint32_t recB = this->record(0x19B8u);
                    this->em().timerA() = 0xF;
                    this->startMotion(0x2264F8u, recA, recB, 0xAu, 0.0f, b);
                    static constexpr float kScale[3] = {0.75f, 0.8f, 0.9f};
                    this->scaleTimerByLevel(this->level(0x226504u), kScale);
                    this->em().timerC() = 0;
                    this->em().timerB() = 0x64;
                    this->slotEnd(0x2265A0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->turnToPlayer(0x2265C0u, 0x2265E0u, kTurn30);
                    }
                    if (this->seq(1u) && this->em().timerB() > 0xA)
                        this->em().timerB() = 0xA;
                    if (this->em().timerB() != 0)
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                        this->countDown(this->em().timerB()); // [fr] countdown_a0
                    }
                    if (this->moveMotion(0x226630u))
                        this->recover(0x226640u);
                    this->nullSpeeds(0x226654u, 0x226660u);
                }
                this->motionParams(0x22667Cu, 0u, 0x10u, 0x4Bu, 0xFFFFFFFFu, 0u);
                this->marks(0x226684u);
                if (this->seq(0x10u) && this->stopAtEnd(0x22669Cu) != 0u)
                    return;
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_002266F0: the rush of func_00226450 with the motion and the parameter calls picked by the enemy number
        // ================================================================================================================
        template <class Env>
        struct F2266F0 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                this->prologue();
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x226744u);
                    const int32_t emNo = this->em().emNo();
                    uint32_t offset = 0x19ACu; // every other enemy (0x250 / 0x251 among them)
                    if (emNo == 0x223)
                    {
                        this->motionParams(0x22681Cu, 0x32u, 0x21u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        offset = 0x2E0Cu;
                        this->em().timerA() = 0;
                    }
                    else if (emNo == 0x260)
                    {
                        this->call(0x2609E0u, 0x2267CCu, {this->s(), word(0x46u), word(0x1Fu), word(0x3Eu), word(0xFFFFFFFFu), word(0u)}); // StoreMotionParams
                        this->call(0x2609F8u, 0x2267E8u, {this->s(), word(0x46u), word(0x20u), word(0x3Eu), word(0xFFFFFFFFu), word(0u)}); // Set_Fields_1884_1894
                        offset = 0x30BCu;
                        this->em().timerA() = 0x64;
                    }
                    else
                    {
                        this->motionParams(0x226798u, 0x50u, 0x1Eu, 0x3Eu, 0xFFFFFFFFu, 0u);
                        this->em().timerA() = 0x64;
                    }
                    this->play(0x226850u, offset, 0xAu, b);
                    static constexpr int32_t kTimes[4] = {0x46, 0x50, 0x5A, 0x5A}; // levels 1 .. 4 (any other level: the first); level 5 keeps it
                    const uint32_t lv = this->level(0x22685Cu) - 1u;
                    if (lv != 4u)
                        this->em().timerA() = kTimes[lv < 4u ? lv : 0u];
                    this->em().timerC() = 0;
                    this->em().timerB() = 0x64;
                    this->slotEnd(0x2268B8u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->turnToPlayer(0x2268D8u, 0x2268F8u, kTurn30);
                    }
                    if (this->seq(1u) && this->em().timerB() > 0xA)
                        this->em().timerB() = 0xA;
                    if (this->em().timerB() != 0)
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                        this->countDown(this->em().timerB()); // [fr] countdown_a0
                    }
                    if (this->moveMotion(0x226948u))
                        this->recover(0x226958u);
                    this->nullSpeeds(0x22696Cu, 0x226978u);
                }
                this->marks(0x226980u);
                if (this->seq(0x10u) && this->stopAtEnd(0x226998u) != 0u)
                    return;
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_00227FE8: a wind-up with a roll (+0x2F7), the attack volume armed once emFlags2 0x4000 is set, then a recovery motion
        // ================================================================================================================
        template <class Env>
        struct F227FE8 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            void run()
            {
                this->prologue();
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        this->clear1864();
                        const uint32_t b = this->blend(0x228064u);
                        this->em().stepArg() = static_cast<uint8_t>(this->irand(0x22806Cu) % 3u);
                        const uint32_t recA = this->record(0x2FECu);
                        uint32_t recB = this->record(0x2FF0u);
                        if (this->level(0x2280A4u) == 5u)
                            recB = this->record(0x2FF4u);
                        this->motionParams(0x2280D4u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        this->startMotion(0x2280F4u, recA, recB, 3u, 0.0f, b);
                        this->em().timerA() = 0x1E;
                        this->em().timer() = 20.0f;
                        this->nextStepInto(); // [fr]
                        this->em().timerB() = 0;
                        this->em().timerC() = 0;
                    }
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->turnToPlayer(0x228130u, 0x228150u, kTurn30);
                    }
                    const float t = this->em().timer();
                    if (flt(0.0f, t))
                    {
                        const float rate = this->em().speedRate();
                        this->em().emFlags() = this->em().emFlags() | 0x2000;
                        this->em().emFlags2() = this->em().emFlags2() | 0x2000u;
                        this->em().timer() = fsub(t, rate);
                    }
                    if ((this->em().emFlags2() & 0x4000u) != 0u)
                    {
                        this->em().timerC() = 1;
                        this->call(kArmAttack, 0x2281ACu, {this->s()});
                    }
                    if (this->moveMotion(0x2281B4u))
                        this->recover(0x2281C4u);
                    this->nullSpeeds(0x2281D8u, 0x2281E4u);
                    if (this->seq(0x10u) && this->em().timerC() == 0)
                        this->nextStep();
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->clear1864();
                        this->playFrom(0x22821Cu, 0x228248u, 0x2FF8u, 3u);
                        this->nextStepInto(); // [fr]
                    }
                    if (this->moveMotion(0x22825Cu))
                        this->recover(0x22826Cu);
                    this->nullSpeeds(0x228280u, 0x22828Cu);
                }
                this->marks(0x228294u);
            }
        };

        // ================================================================================================================
        // func_00227CA8: three attacks (+0x2F7: far, near, a one in four roll), each with its own records and turn time (+0x600, a float)
        // ================================================================================================================
        template <class Env>
        struct F227CA8 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            void run()
            {
                this->prologue();
                const uint32_t step = this->em().step();
                if (step > 1u)
                    return;
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x227D04u);
                    this->em().stepArg() = flt(9.0f, this->em().playerDist()) ? uint8_t{0} : uint8_t{1};
                    if ((this->irand(0x227D3Cu) & 3u) == 0u)
                        this->em().stepArg() = uint8_t{2};
                    const uint32_t arg = this->em().stepArg();
                    // the records of the attack: {first, second, level 5's second}, its turn time
                    static constexpr uint32_t kRecords[3][3] = {{0x300Cu, 0x3010u, 0x3014u}, {0x3018u, 0x301Cu, 0x3020u}, {0x3024u, 0x3028u, 0x302Cu}};
                    static constexpr float kTimes[3] = {35.0f, 25.0f, 90.0f};
                    static constexpr uint32_t kRaLevel[3] = {0x227D90u, 0x227DD8u, 0x227E1Cu};
                    const uint32_t i = arg == 1u ? 1u : arg == 2u ? 2u : 0u;
                    const uint32_t recA = this->record(kRecords[i][0]);
                    uint32_t recB = this->record(kRecords[i][1]);
                    if (this->level(kRaLevel[i]) == 5u)
                        recB = this->record(kRecords[i][2]);
                    this->em().timer() = kTimes[i];
                    this->motionParams(0x227E60u, 0x14u, 0x1Bu, 0x3Eu, 0xFFFFFFFFu, 0u);
                    this->startMotion(0x227E80u, recA, recB, 3u, 0.0f, b);
                    this->em().timerB() = 0;
                    this->nextStepInto(); // [fr]
                }
                const float t = this->em().timer();
                if (flt(0.0f, t))
                {
                    this->em().timer() = fsub(t, this->em().speedRate());
                    this->turnToPlayer(0x227EBCu, 0x227EDCu, kTurn30);
                }
                if (this->moveMotion(0x227EE4u))
                {
                    if (flt(25.0f, this->em().playerDist()))
                        this->idle();
                    else
                        this->recover(0x227F28u);
                }
                this->nullSpeeds(0x227F3Cu, 0x227F48u);
                if (this->seq(2u))
                {
                    if (this->em().timerB() != 0)
                    {
                        this->em().timerB() = 0;
                        const uint32_t arg = this->em().stepArg();
                        this->seHit(0x227FA0u, arg == 1u ? 0xBu : arg == 2u ? 0xCu : 0xAu, 0u);
                    }
                }
                else
                    this->em().timerB() = 1;
                if (this->seq(1u))
                    this->marks(0x227FC4u);
            }
        };

        // ================================================================================================================
        // func_00225E30: a two-motion attack (a roll from level 2 up picks the long one); the turn time restarts on mark 2
        // ================================================================================================================
        template <class Env>
        struct F225E30 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            static constexpr float kScale[3] = {0.75f, 0.8f, 0.9f};
            void run()
            {
                this->prologue();
                this->checkSlots(0x225E6Cu);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x225E98u);
                    this->motionParams(0x225EC0u, 0x28u, 0u, 0x3Eu, 0u, 0x111u);
                    uint32_t recA, recB;
                    int32_t window;
                    if (static_cast<int32_t>(this->level(0x225EC8u)) >= 2 && (this->irand(0x225EDCu) & 1u) != 0u)
                    {
                        recA = this->record(0x1DF0u);
                        recB = this->record(0x1DF4u);
                        if (this->level(0x225F00u) == 5u)
                            recB = this->record(0x1DF8u);
                        window = 0x66;
                    }
                    else
                    {
                        recA = this->record(0x1DE4u);
                        recB = this->record(0x1DE8u);
                        if (this->level(0x225F3Cu) == 5u)
                            recB = this->record(0x1DECu);
                        window = 0x2C;
                    }
                    this->em().timerB() = window;
                    this->em().timerC() = 0;
                    this->startMotion(0x225F80u, recA, recB, 0xAu, 0.0f, b);
                    this->em().timerA() = 0x2C;
                    this->scaleTimerByLevel(this->level(0x225F90u), kScale);
                    this->u32(0x5F8u) = 0u;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->turnToPlayer(0x226034u, 0x226054u, kTurn30);
                    }
                    if (this->moveMotion(0x22605Cu))
                        this->recover(0x22606Cu);
                    this->nullSpeeds(0x226080u, 0x22608Cu);
                }
                if (this->seq(1u))
                    this->marks(0x2260A4u);
                if (this->seq(2u))
                {
                    if (this->u32(0x5F8u) == 0u)
                    {
                        this->u32(0x5F8u) = 1u;
                        this->seHit(0x2260D8u, 4u, 0u);
                    }
                    this->em().timerA() = 0x1E;
                    this->scaleTimerByLevel(this->level(0x2260ECu), kScale);
                }
                else
                    this->u32(0x5F8u) = 0u;
                if (this->seq(3u))
                    this->em().timerC() = 1;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };

        // ================================================================================================================
        // func_002276B0: a shoot-and-wait pattern: aim (steps 0 / 1), shoot (2 / 3), wait out a timer by level (4 / 5), then
        // another round (back to step 2) or a back-off (6 / 7); too near (< 36) it goes to the melee swing (8 / 9)
        // ================================================================================================================
        template <class Env>
        struct F2276B0 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            static constexpr float kAim = 0.09817477f; // pi / 32, the turn a 30 FPS frame
            // the aim: the flag the turn needs (emFlags2 0x20000), Gene, the turn
            void aim(uint32_t raPlayer, uint32_t raTurn)
            {
                this->em().emFlags2() = this->em().emFlags2() | 0x20000u;
                this->turnToPlayer(raPlayer, raTurn, kAim);
            }
            // mark 1: the sound once (+0x5F0 is the "not yet" flag)
            void soundOnMark(uint32_t ra)
            {
                if (this->seq(1u) && this->em().timerA() != 0)
                {
                    this->em().timerA() = 0;
                    this->seHit(ra, 9u, 0u);
                }
            }
            void run()
            {
                this->prologue();
                if (this->em().step() == 0u && flt(this->em().playerDist(), 36.0f))
                    this->stepInto(8); // [fr]
                switch (this->em().step())
                {
                case 0u:
                    this->clear1864();
                    this->playFrom(0x227738u, 0x227764u, 0x1F10u, 0xAu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1u:
                    aim(0x227784u, 0x2277A4u);
                    if (this->moveMotion(0x2277ACu))
                        this->nextStep();
                    this->nullSpeeds(0x227A8Cu, 0x227A98u);
                    break;
                case 2u:
                    this->playFrom(0x2277CCu, 0x2277F8u, 0x1F18u, 3u);
                    this->em().timerA() = 1;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3u:
                    aim(0x227820u, 0x227840u);
                    if (this->moveMotion(0x227848u))
                        this->em().step() = uint8_t{4};
                    this->nullSpeeds(0x227868u, 0x227874u);
                    soundOnMark(0x2278A0u);
                    break;
                case 4u:
                {
                    this->playFrom(0x2278B0u, 0x2278DCu, 0x1F2Cu, 0xAu);
                    const uint32_t lv = this->level(0x2278E8u) - 1u;
                    this->em().timer() = lv == 1u ? 10.0f : (lv == 2u || lv == 3u) ? 5.0f : lv == 4u ? 0.0f : 20.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 5u:
                {
                    this->moveMotion(0x227960u);
                    this->nullSpeeds(0x22796Cu, 0x227978u);
                    const float left = fsub(this->em().timer(), this->em().speedRate());
                    this->em().timer() = left;
                    if (fle(left, 0.0f))
                    {
                        this->em().step() = uint8_t{2};
                        if (flt(225.0f, this->em().playerDist()))
                            this->em().step() = uint8_t{6};
                        if (flt(this->em().playerDist(), 9.0f))
                            this->em().step() = uint8_t{6};
                    }
                    break;
                }
                case 6u:
                    this->playFrom(0x2279F4u, 0x227A20u, 0x1F24u, 0xAu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 7u:
                    if (this->moveMotion(0x227A34u))
                    {
                        if (flt(25.0f, this->em().playerDist()))
                            this->idle();
                        else
                            this->recover(0x227A78u);
                    }
                    this->nullSpeeds(0x227A8Cu, 0x227A98u);
                    break;
                case 8u:
                    this->playFrom(0x227AA8u, 0x227AD4u, 0x1F34u, 3u);
                    this->em().timerA() = 1;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 9u:
                    aim(0x227AFCu, 0x227B1Cu);
                    if (this->moveMotion(0x227B24u))
                        this->recover(0x227B34u);
                    this->nullSpeeds(0x227B48u, 0x227B54u);
                    soundOnMark(0x227B80u);
                    if (this->seq(0x10u))
                        this->stopAtEnd(0x227B98u);
                    break;
                default:
                    break;
                }
            }
        };

        // ================================================================================================================
        // func_002258C0: the 0x3D1 actor (+0x70C once it is carried) is the target: walk up (0 / 1), a timed approach (2 / 3), back off
        // (4 / 5) or take it (6 / 7: a heal on mark 2, the carried actor dies), a last motion (8 / 9)
        // ================================================================================================================
        template <class Env>
        struct F2258C0 : Act<Env, 0x90u>
        {
            using B = Act<Env, 0x90u>;
            using B::B;
            uint32_t target = 0; // ObjList_findActor3D1()
            // the turn toward the target, when there is one
            void turnToTarget(uint32_t ra)
            {
                if (target != 0u)
                    this->turnTo(ra, this->template mem<uint32_t>(target + 0xF0u), kTurn30);
            }
            void run()
            {
                this->prologue();
                target = this->call(kFindActor, 0x2258FCu, {});
                this->checkSlots(0x225908u);
                switch (this->em().step())
                {
                case 0u:
                    this->clear1864();
                    {
                        const uint32_t b = this->blend(0x22593Cu);
                        this->motionParams(0x22595Cu, 0x28u, 0xAu, 0x42u, 0u, 0xF5u);
                        this->play(0x225988u, 0x2060u, 0xAu, b);
                    }
                    this->em().timerC() = 0;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1u:
                    turnToTarget(0x2259BCu);
                    if (this->moveMotion(0x2259C4u))
                        this->nextStep();
                    this->nullSpeeds(0x225B8Cu, 0x225B98u);
                    break;
                case 2u:
                {
                    const uint32_t b = this->blend(0x2259E0u);
                    const uint32_t recA = this->record(0x2068u);
                    uint32_t recB = this->record(0x206Cu);
                    if (this->level(0x225A04u) == 5u)
                        recB = this->record(0x2070u);
                    this->startMotion(0x225A3Cu, recA, recB, 3u, 0.0f, b);
                    this->em().timerA() = 8;
                    this->em().timer() = 150.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 3u:
                {
                    if (target != 0u)
                    {
                        turnToTarget(0x225A80u);
                        const uint32_t from = this->em().pos();
                        const uint32_t to = this->template mem<uint32_t>(target + 0xF0u);
                        this->call(kMagnitudeXZ, 0x225A8Cu, {word(from), word(to)});
                        if (flt(this->f0(), 4.0f))
                            this->em().step() = uint8_t{6};
                    }
                    else
                        this->em().step() = uint8_t{4};
                    const float left = fsub(this->em().timer(), this->em().speedRate());
                    this->em().timer() = left;
                    if (fle(left, 0.0f))
                        this->em().step() = uint8_t{4};
                    this->moveMotion(0x225AF0u);
                    this->nullSpeeds(0x225AFCu, 0x225B08u);
                    this->call(kGuard, 0x225B14u, {this->s(), word(3u)});
                    this->marks(0x225B1Cu);
                    break;
                }
                case 4u:
                    this->playFrom(0x225B2Cu, 0x225B58u, 0x2074u, 3u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5u:
                    if (this->moveMotion(0x225B6Cu))
                        this->em().step() = uint8_t{8};
                    this->nullSpeeds(0x225B8Cu, 0x225B98u);
                    break;
                case 6u:
                {
                    const uint32_t b = this->blend(0x225BACu);
                    this->play(0x225BD8u, 0x207Cu, 3u, b);
                    this->u32(0x70Cu) = 0u;
                    if (target != 0u)
                    {
                        this->u32(0x70Cu) = target;
                        this->setLocalVec(0u, 0.0f, 0.0f, 0.0f, 1.0f);
                        this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                        const uint32_t n = this->u8(0x17C3u) != 0u ? 0xAu : 0x10u;
                        this->call(kAimSetup, n == 0xAu ? 0x225C24u : 0x225C44u,
                                   {word(target), this->s(), word(n), word(this->localAddress(0u)), word(this->localAddress(0x10u))});
                        this->call(kSetStep, 0x225C4Cu, {word(this->u32(0x70Cu))});
                    }
                    this->em().timer() = 10.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 7u:
                {
                    const float t = this->em().timer();
                    if (flt(0.0f, t))
                    {
                        const float rate = this->em().speedRate();
                        this->em().timer() = fsub(t, rate);
                        if (target != 0u)
                            this->turnTo(0x225CACu, this->template mem<uint32_t>(target + 0xF0u), kTurn30);
                    }
                    this->call(kGuard, 0x225CB8u, {this->s(), word(3u)});
                    if (this->moveMotion(0x225CC0u))
                        this->idle();
                    this->nullSpeeds(0x225CECu, 0x225CF8u);
                    if (this->seq(2u) && this->u32(0x70Cu) != 0u)
                    {
                        const uint16_t grown = static_cast<uint16_t>(this->u16(0x54Au) + 0x12Cu);
                        this->u16(0x54Au) = grown;
                        if (this->em().hpMax() < static_cast<int16_t>(grown))
                            this->u16(0x54Au) = static_cast<uint16_t>(this->em().hpMax());
                        this->call(kDieCommon, 0x225D44u, {word(this->u32(0x70Cu))});
                        this->u32(0x70Cu) = 0u;
                    }
                    break;
                }
                case 8u:
                    this->playFrom(0x225D54u, 0x225D80u, 0x20A4u, 3u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 9u:
                    if (this->moveMotion(0x225D94u))
                        this->recover(0x225DA4u);
                    this->nullSpeeds(0x225DB8u, 0x225DC4u);
                    break;
                default:
                    break;
                }
                this->em().emFlags() = this->em().emFlags() | 0x1000;
                this->u32(k16F8) = 0xAu;
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_00225110: a leap (steps 2 / 3): the move (+0x580, scaled by the rate) is the null speed, +0x584 the rise
        // (up while > 0, a line down hits the ground and counts a bounce in +0x5F0)
        // ================================================================================================================
        template <class Env>
        struct F225110 : Act<Env, 0xD0u>
        {
            using B = Act<Env, 0xD0u>;
            using B::B;
            static constexpr uint32_t kA = 0x30u, kB = 0x40u, kC = 0x50u, kD = 0x60u, kE = 0x70u; // the frame's vectors
            // ChkLine(a, b, out, 0, kind, flags, 0, 0, 0, 0, 0, 0, 1): the stack words are the frame's first five slots
            uint32_t chkLine(uint32_t ra, uint32_t out, uint32_t kind, uint32_t flags)
            {
                for (const uint32_t o : {0x00u, 0x08u, 0x10u, 0x18u})
                    this->template local<uint32_t>(o) = 0u;
                this->template local<uint32_t>(0x20u) = 1u;
                return this->call(kChkLine, ra,
                                  {word(this->localAddress(kA)), word(this->localAddress(kB)), word(this->localAddress(out)), word(0u), word(kind), word(flags), word(0u), word(0u)});
            }
            float y(uint32_t pos) const { return this->template mem<float>(pos + 4u); }
            void run()
            {
                this->storeVec(this->localAddress(kA), this->loadVec(this->em().pos()));
                this->storeVec(this->localAddress(kB), this->loadVec(this->em().pos()));
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
                this->u8(k186A) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                this->checkSlots(0x225164u);
                switch (this->em().step())
                {
                case 0u:
                    this->clear1864();
                    {
                        const uint32_t b = this->blend(0x225198u);
                        this->motionParams(0x2251B8u, 0x28u, 0xAu, 0x41u, 0u, 0xF5u);
                        this->play(0x2251E4u, 0x974u, 0xAu, b);
                    }
                    this->em().timerC() = 0;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1u:
                {
                    const uint32_t pos = this->playerPos(0x2251FCu);
                    this->turnTo(0x22521Cu, pos, kTurn30);
                    if (this->moveMotion(0x225224u))
                        this->nextStep();
                    this->nullSpeeds(0x22524Cu, 0x225258u);
                    break;
                }
                case 2u:
                {
                    const uint32_t b = this->blend(0x22526Cu);
                    this->play(0x225298u, 0x97Cu, 2u, b);
                    this->f32(0x600u) = 0.0f;
                    this->f32(0x588u) = bitsToFloat(0x3E4CCCCDu);
                    this->f32(0x584u) = fmul(this->f32(0x170Cu), 15.0f);
                    this->em().timerA() = 4;
                    this->nextStepInto(); // [fr]
                    this->f32(0x580u) = 0.0f;
                }
                    [[fallthrough]];
                case 3u:
                    leap();
                    break;
                case 4u:
                    this->playFrom(0x2255E8u, 0x225614u, 0x984u, 2u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5u:
                    if (this->moveMotion(0x225628u))
                    {
                        this->recover(0x225638u);
                        return;
                    }
                    this->nullSpeeds(0x225650u, 0x22565Cu);
                    break;
                default:
                    break;
                }
                this->marks(0x225664u);
                if (this->seq(3u))
                {
                    this->u32(k16F8) = 0xAu;
                    this->em().emFlags() = this->em().emFlags() | 0x1000;
                    this->em().timerC() = 1;
                }
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
            void leap()
            {
                this->em().emFlags() = this->em().emFlags() | 0x10000;
                this->moveMotion(0x2252F0u);
                // the move (+0x580) x the rate, as the null speed
                const float rate = this->em().speedRate();
                this->storeVec(this->localAddress(kE), this->loadVec(this->self + 0x580u));
                const __m128 a = this->loadVec(this->localAddress(kE));
                this->storeVec(this->localAddress(kE),
                               PS2_VBLEND(a, PS2_VMUL(a, _mm_set1_ps(rate)), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                this->storeVec(this->localAddress(kD), this->loadVec(this->localAddress(kE)));
                this->f32(0x330u) = this->template local<float>(kD);
                this->f32(0x334u) = this->template local<float>(kD + 4u);
                this->f32(0x338u) = this->template local<float>(kD + 8u);
                this->nullSpeeds(0x22535Cu, 0x225368u);
                if (fle(this->f32(0x584u), 0.0f))
                {
                    // falling: a line down from a little above the feet
                    this->template local<float>(kA + 4u) = fadd(this->template local<float>(kA + 4u), 0.5f);
                    this->template local<float>(kB + 4u) = fsub(y(this->em().pos()), 10.0f);
                    if (chkLine(0x2253E0u, kC, 2u, 0x400u) == 1u)
                    {
                        const float ground = this->template local<float>(kC + 4u);
                        const uint32_t pos = this->em().pos();
                        if (fle(y(pos), fadd(ground, bitsToFloat(0x3C23D70Au))))
                        {
                            this->template mem<float>(pos + 4u) = ground;
                            this->f32(0x600u) = 3.0f;
                            this->f32(0x584u) = fmul(this->f32(0x170Cu), 15.0f);
                            const int32_t bounces = static_cast<int32_t>(this->raised(static_cast<uint32_t>(this->em().timerA()))) - 1; // [fr] em_cd_s1_5f0_post
                            this->em().timerA() = bounces;
                            if (bounces <= 0)
                                this->em().step() = uint8_t{4};
                        }
                    }
                }
                else
                {
                    // rising: a line up
                    this->setLocalVec(kD, 0.0f, 0.0f, 0.0f, 1.0f);
                    this->template local<float>(kB + 4u) = fadd(y(this->em().pos()), 10.0f);
                    if (chkLine(0x2254ACu, kD, 7u, 0u) == 1u)
                    {
                        const float ceiling = fsub(this->template local<float>(kD + 4u), bitsToFloat(0x3FC00000u));
                        const uint32_t pos = this->em().pos();
                        if (flt(ceiling, y(pos)))
                        {
                            this->template mem<float>(pos + 4u) = ceiling;
                            this->f32(0x584u) = 0.0f;
                        }
                    }
                }
                const float g = this->f32(0x170Cu);
                const float rate2 = this->em().speedRate();
                const float rise = this->f32(0x584u);
                const float time = this->em().timer();
                this->f32(0x584u) = fsub(rise, fmul(g, rate2));
                if (flt(0.0f, time))
                {
                    const float dist = this->em().playerDist();
                    this->em().timer() = fsub(time, rate2);
                    if (flt(36.0f, dist))
                    {
                        const uint32_t pos = this->playerPos(0x22553Cu);
                        this->turnTo(0x22555Cu, pos, bitsToFloat(0x3F060A92u));
                    }
                }
                if (flt(this->em().playerDist(), 16.0f) && this->em().timerA() >= 2)
                    this->em().timerA() = 1;
                if (this->call(kCkPlSorry, 0x2255A4u, {word(kEmManage)}) != 0u || this->call(kCkPlCatched, 0x2255B4u, {word(kEmManage)}) != 0u)
                    this->u8(k1864) = uint8_t{1};
                if (this->u8(k1864) != 0u)
                    this->em().timerA() = 0;
                this->call(kGuard, 0x2255D8u, {this->s(), word(1u)});
            }
        };

        // ================================================================================================================
        // func_00224A28: a grab rush: wind up turning (0 / 1), charge (2 / 3: the turn is capped by the level, the rush ends when Gene
        // is caught, gets away or the bounce count +0x5F0 runs out), a miss (4 / 5) or the hold (6 / 7)
        // ================================================================================================================
        template <class Env>
        struct F224A28 : Act<Env, 0xF0u>
        {
            using B = Act<Env, 0xF0u>;
            using B::B;
            // cEffectParam_init(&prm) and the fields the state sets (prm lies at the frame's start)
            void initParams()
            {
                for (const uint32_t o : {0x00u, 0x04u, 0x08u, 0x0Cu, 0x30u, 0x34u, 0x38u, 0x3Cu, 0x40u})
                    this->template local<float>(o) = 1.0f;
                this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<uint32_t>(0x44u) = 0u;
                this->template local<uint32_t>(0x48u) = 0u;
                this->template local<uint8_t>(0x4Cu) = uint8_t{0xFF};
                this->template local<uint8_t>(0x4Fu) = uint8_t{0xFF};
                this->template local<uint8_t>(0x4Du) = uint8_t{0};
                this->template local<uint8_t>(0x4Eu) = uint8_t{0};
                this->template local<uint32_t>(0x50u) = 0u;
                this->setLocalVec(0x60u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<float>(0x40u) = this->em().scale().y(); // prm.size
                this->template local<uint16_t>(0x70u) = uint16_t{0};
                this->template local<uint16_t>(0x72u) = uint16_t{0};
                this->template local<uint8_t>(0x74u) = uint8_t{0};
                this->template local<uint32_t>(0x78u) = 0u;
            }
            // SetEffect(0x58, 0x1C, self, &prm, -1, follow the owner): the grab's miss
            void missEffect(uint32_t ra) { this->call(kSetEffect, ra, {word(0x58u), word(0x1Cu), this->s(), word(this->frame.sp), word(0xFFFFFFFFu), word(0xFFFFFFFFu)}); }
            // the rush's flags: emFlags 0x800000 (the charge) and the unknown pair +0x16E8 / +0x16EC
            void rushFlags()
            {
                this->u32(0x16ECu) = 2u;
                this->em().emFlags() = this->em().emFlags() | 0x800000;
                this->u32(0x16E8u) = 0u;
            }
            void run()
            {
                initParams();
                this->prologue();
                switch (this->em().step())
                {
                case 0u:
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x224B0Cu);
                    const uint32_t recA = this->record(0x1E14u);
                    uint32_t recB = this->record(0x1E18u);
                    if (this->level(0x224B34u) == 5u)
                        recB = this->record(0x1E1Cu);
                    this->startMotion(0x224B6Cu, recA, recB, 3u, 0.0f, b);
                    this->em().timerC() = 0;
                    this->em().timer() = 15.0f;
                    const uint32_t lv = this->level(0x224B84u);
                    this->em().timer() = lv == 2u ? 20.0f : lv == 3u ? 25.0f : (lv == 4u || lv == 5u) ? 30.0f : 15.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1u:
                {
                    rushFlags();
                    const float t = this->em().timer();
                    if (flt(0.0f, t))
                    {
                        this->em().timer() = fsub(t, this->em().speedRate());
                        this->turnToPlayer(0x224C34u, 0x224C54u, bitsToFloat(0x3DC90FDBu));
                    }
                    if (this->moveMotion(0x224C5Cu))
                        this->nextStep();
                    this->nullSpeeds(0x224FC4u, 0x224FD0u);
                    break;
                }
                case 2u:
                {
                    const uint32_t b = this->blend(0x224C7Cu);
                    const uint32_t recA = this->record(0x1E20u);
                    uint32_t recB = this->record(0x1E24u);
                    if (this->level(0x224CA0u) == 5u)
                        recB = this->record(0x1E28u);
                    this->startMotion(0x224CD8u, recA, recB, 3u, 0.0f, b);
                    this->em().timerA() = 8;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 3u:
                    if (charge())
                        return; // Gene is held: the state is over for this update
                    break;
                case 4u:
                {
                    const uint32_t b = this->blend(0x224F40u);
                    this->play(0x224F6Cu, 0x96Cu, 3u, b);
                    missEffect(0x224F8Cu);
                    this->nextStepInto(); // [fr] step_ft_s1_v1
                }
                    [[fallthrough]];
                case 5u:
                    if (this->moveMotion(0x224FA0u))
                        this->recover(0x224FB0u);
                    this->nullSpeeds(0x224FC4u, 0x224FD0u);
                    break;
                case 6u:
                {
                    const uint32_t b = this->blend(0x224FE0u);
                    this->play(0x22500Cu, 0x1E2Cu, 3u, b);
                    missEffect(0x22502Cu);
                    this->nextStepInto(); // [fr] step_ft_s1_v1
                }
                    [[fallthrough]];
                case 7u:
                    this->u32(0x16E8u) = 0u;
                    this->u32(0x16ECu) = 2u;
                    this->em().hitFlash() = 2.0f;
                    this->call(0x1351D8u, 0x225064u, {word(0x462FC0u), this->s(), word(0u)}); // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
                    if (this->moveMotion(0x22506Cu))
                        this->idle();
                    this->nullSpeeds(0x225098u, 0x2250A4u);
                    break;
                default:
                    break;
                }
                if (this->seq(3u))
                {
                    this->u32(k16F8) = 0xAu;
                    this->em().timerC() = 1;
                    this->em().emFlags() = this->em().emFlags() | 0x1000;
                }
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
            // steps 2 / 3: the charge; true when it ended the update (Gene is caught)
            bool charge()
            {
                rushFlags();
                const uint32_t from = this->em().pos();
                const uint32_t pos = this->playerPos(0x224D10u);
                this->call(kTurnDest, 0x224D2Cu, {word(from), word(pos)}, {this->f32(0x104u), bitsToFloat(0x40490FDBu)});
                const float turn = this->f0();
                const float angle = flt(turn, 0.0f) ? -turn : turn;
                if (flt(angle, bitsToFloat(0x3F060A92u)) && flt(16.0f, this->em().playerDist()))
                {
                    static constexpr uint32_t kSteps[4] = {0x3C490FDBu, 0x3CC90FDBu, 0x3D490FDBu, 0x3DC90FDBu}; // by level: 1 (and any other) / 2 / 3 / 4 and 5
                    const uint32_t lv = this->level(0x224D8Cu) - 1u;
                    const float max = bitsToFloat(kSteps[lv == 1u ? 1u : lv == 2u ? 2u : (lv == 3u || lv == 4u) ? 3u : 0u]);
                    this->turnToPlayer(0x224E04u, 0x224E18u, max);
                }
                if (flt(this->em().playerDist(), 16.0f) && this->em().timerA() >= 3)
                    this->em().timerA() = 2;
                if (this->call(kCkPlSorry, 0x224E60u, {word(kEmManage)}) != 0u || this->call(kCkPlCatched, 0x224E70u, {word(kEmManage)}) != 0u)
                    this->em().step() = uint8_t{4};
                if (this->moveMotion(0x224E84u))
                {
                    const int32_t left = this->em().timerA() - 1;
                    this->em().timerA() = left;
                    if (left <= 0)
                        this->em().step() = uint8_t{4};
                }
                this->nullSpeeds(0x224EB8u, 0x224EC4u);
                this->call(kGuard, 0x224ED0u, {this->s(), word(1u)});
                if (this->seq(1u) && this->call(0x270DB0u, 0x224EE8u, {this->s()}) != 0u)
                {
                    const uint32_t gene = this->player(0x224EF8u);
                    this->em().step() = uint8_t{6};
                    this->call(0x129718u, 0x224F10u, {word(gene), this->s(), word(0xAu)}); // func_00129718(gene, self, 10)
                    return true;
                }
                if (this->call(0x275888u, 0x224F28u, {this->s()}, {2.0f}) != 0u)
                    this->em().step() = uint8_t{4};
                return false;
            }
        };

        // ================================================================================================================
        // func_002269F0: the attack of the enemies that pick their motion by number (or at random), turning toward Gene while +0x5F0
        // lasts; the phase (+0x2F7) then starts the attack's hit volumes (func_0026BEF0) on the motion's marks
        // ================================================================================================================
        template <class Env>
        struct F2269F0 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            // the records and timers step 0 sets: a pair of records, the two turn / rush timers, the phase
            struct Pick
            {
                uint32_t recA = 0u, recB = 0u;
            };
            void timers(int32_t a, int32_t b, uint8_t arg) const
            {
                this->em().timerA() = a;
                this->em().timerB() = b;
                this->em().stepArg() = arg;
            }
            // 0x256 / 0x27E: the long attack (records 0x278C / 0x29E0) or the short one (0x28A8 / 0x2910)
            void longAttack(Pick &p, bool first) const
            {
                if (first)
                {
                    p.recA = this->record(0x278Cu);
                    p.recB = this->record(0x2790u);
                    timers(0x50, 0x50, uint8_t{9});
                }
                else
                {
                    p.recA = this->record(0x29E0u);
                    p.recB = this->record(0x29E4u);
                    timers(0x50, 0x50, uint8_t{0xB});
                }
            }
            void shortAttack(Pick &p, bool first) const
            {
                if (first)
                {
                    p.recA = this->record(0x28A8u);
                    p.recB = this->record(0x28ACu);
                    this->em().stepArg() = uint8_t{6};
                }
                else
                {
                    p.recA = this->record(0x2910u);
                    p.recB = this->record(0x2914u);
                    this->em().stepArg() = uint8_t{7};
                }
                this->em().timerA() = 0x19;
                this->em().timerB() = 0x1E;
            }
            Pick pick(uint32_t gene)
            {
                Pick p;
                const int32_t no = this->em().emNo();
                if (no == 0x250 || no == 0x251)
                {
                    const bool arg = this->em().stepArg() != 0u;
                    p.recA = this->record(arg ? 0x19A4u : 0x19C8u);
                    p.recB = this->record(arg ? 0x19A8u : 0x19CCu);
                    this->em().timerA() = 0x32;
                    this->em().timerB() = 0x3C;
                }
                else if (no == 0x252)
                {
                    const uint32_t roll = this->call(0x12C530u, 0x226BC0u, {word(gene)}) == 0u ? this->irand(0x226BD0u) % 3u : (this->irand(0x226BF4u) & 1u);
                    if (roll == 1u)
                    {
                        p.recA = this->record(0x2514u);
                        p.recB = this->record(0x2518u);
                        this->em().stepArg() = uint8_t{4};
                        this->em().timerA() = 0x34;
                    }
                    else if (roll == 2u)
                    {
                        p.recA = this->record(0x24FCu);
                        p.recB = this->record(0x2500u);
                        this->em().stepArg() = uint8_t{5};
                        this->em().timerA() = 0x20;
                    }
                    else
                    {
                        p.recA = this->record(0x250Cu);
                        p.recB = this->record(0x2510u);
                        this->em().stepArg() = uint8_t{3};
                        this->em().timerA() = 0x34;
                    }
                }
                else if (no == 0x256)
                {
                    if (this->u8(0x186Bu) != 4u && (this->irand(0x226C84u) & 1u) != 0u)
                        longAttack(p, this->em().emNo() == no);
                    else
                        shortAttack(p, (this->irand(0x226CBCu) & 1u) != 0u || static_cast<int32_t>(this->level(0x226CD0u)) < 2);
                }
                else if (no == 0x27E)
                {
                    if (this->irand(0x226D2Cu) % 3u == 0u)
                        longAttack(p, this->em().emNo() == 0x256);
                    else
                        shortAttack(p, this->irand(0x226D9Cu) % 3u != 0u);
                }
                else if (no == 0x260)
                {
                    p.recA = this->record(0x30C4u);
                    p.recB = this->record(0x30C8u);
                    timers(0x32, 0x3C, uint8_t{8});
                }
                else if (no == 0x265)
                {
                    if ((this->em().emFlags2() & 0x20000000u) != 0u)
                    {
                        p.recA = this->record(0x38E8u);
                        p.recB = this->record(0x38ECu);
                    }
                    else
                    {
                        p.recA = this->record(0x37E8u);
                        const bool top = this->level(0x226E88u) == 5u;
                        p.recB = this->record(top ? 0x37F0u : 0x37ECu);
                        const uint32_t anim = this->u32(0x744u);
                        if (anim != 0u)
                            this->call(0x27EA50u, top ? 0x226EACu : 0x226ECCu, {word(anim), word(top ? 0xEu : 0xDu)});
                    }
                    timers(0x32, 0x3C, uint8_t{0xA});
                }
                else
                {
                    // hp at most half of the maximum (the signed halving the compiler made of / 2)
                    const int32_t max = this->em().hpMax();
                    const bool low = !(((max + (max < 0 ? 1 : 0)) >> 1) < static_cast<int32_t>(this->em().hp()));
                    p.recA = this->record(low ? 0x1CDCu : 0x1CD0u);
                    p.recB = this->record(low ? 0x1CE0u : 0x1CD4u);
                    if (this->level(low ? 0x226B54u : 0x226B8Cu) == 5u)
                        p.recB = this->record(low ? 0x1CE4u : 0x1CD8u);
                    this->em().timerA() = 0x19;
                    this->em().stepArg() = uint8_t{2};
                }
                return p;
            }
            // the mark of the attack's hit volumes the phase asks for (after the switch of the decomp)
            void hits(uint32_t arg)
            {
                const bool armed = this->seq(1u) && this->u32(0x5F8u) != 0u;
                switch (arg)
                {
                case 1u:
                    if (armed)
                    {
                        this->u32(0x5F8u) = 0u;
                        this->seHit(0x227408u, 1u, 0u);
                    }
                    break;
                case 2u:
                    if (this->seq(3u) && this->u32(0x5F8u) != 0u)
                    {
                        if (this->seq(1u))
                            this->seHit(0x2271B0u, 2u, 0u);
                        if (this->seq(2u))
                            this->seHit(0x2271CCu, 3u, 0u);
                        this->u32(0x5F8u) = 0u;
                    }
                    else
                        this->u32(0x5F8u) = 1u;
                    break;
                case 3u:
                    if (this->seq(1u))
                    {
                        const float left = fsub(this->em().timer2(), this->em().speedRate());
                        this->em().timer2() = left;
                        if (fle(left, 0.0f))
                        {
                            this->u32(0x5F8u) = 0u;
                            this->em().timer2() = 2.0f;
                            this->seHit(0x227230u, 7u, static_cast<uint32_t>(static_cast<int32_t>(this->i16(0x568u))));
                            const uint16_t n = static_cast<uint16_t>(this->u16(0x568u) + 1u);
                            this->u16(0x568u) = n;
                            if (static_cast<int16_t>(n) >= 5)
                                this->u16(0x568u) = uint16_t{0};
                        }
                    }
                    break;
                case 4u:
                    if (this->seq(1u))
                    {
                        const float left = fsub(this->em().timer2(), this->em().speedRate());
                        this->em().timer2() = left;
                        if (fle(left, 0.0f))
                        {
                            this->u32(0x5F8u) = 0u;
                            this->em().timer2() = 3.0f;
                            this->seHit(0x227408u, 0x10u, 0u);
                        }
                    }
                    break;
                case 5u:
                    if (armed)
                    {
                        this->u32(0x5F8u) = 0u;
                        this->seHit(0x2272CCu, 0x11u, 0u);
                        if (this->level(0x2272D8u) == 5u)
                        {
                            this->seHit(0x2272F4u, 0x11u, 1u);
                            this->seHit(0x22735Cu, 0x11u, 2u);
                        }
                    }
                    break;
                case 6u:
                    if (armed)
                    {
                        this->u32(0x5F8u) = 0u;
                        this->seHit(0x22732Cu, 0xEu, 0u);
                        if (this->em().emNo() == 0x27E)
                        {
                            this->seHit(0x22734Cu, 0xEu, 1u);
                            this->seHit(0x22735Cu, 0xEu, 2u);
                        }
                    }
                    break;
                case 7u:
                case 8u:
                case 9u:
                case 10u:
                    if (armed)
                    {
                        this->u32(0x5F8u) = 0u;
                        this->seHit(0x227408u, arg == 7u ? 0xFu : arg == 8u ? 0x14u : arg == 9u ? 0x17u : 0x18u, 0u);
                    }
                    break;
                case 11u:
                    if (armed)
                    {
                        this->u32(0x5F8u) = 0u;
                        this->seHit(0x22743Cu, 0x1Bu, 0u);
                        this->seHit(0x22744Cu, 0x1Bu, 1u);
                    }
                    break;
                default: // 0, and the numbers past 11
                    if (armed)
                    {
                        this->u32(0x5F8u) = 0u;
                        this->seHit(0x227408u, 0u, 0u);
                    }
                    break;
                }
            }
            void run()
            {
                const uint32_t gene = this->player(0x226A18u);
                this->prologue();
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x226A58u);
                    this->em().timerB() = 0;
                    const Pick p = pick(gene);
                    this->startMotion(0x226F04u, p.recA, p.recB, 0xAu, 0.0f, b);
                    static constexpr float kScale[3] = {0.75f, 0.8f, 0.9f};
                    this->scaleTimerByLevel(this->level(0x226F0Cu), kScale);
                    this->u32(0x5F8u) = 1u;
                    this->em().timer() = this->f32(0x104u);
                    this->nextStepInto(); // [fr]
                    this->em().timerC() = 0;
                    this->em().timer2() = 0.0f;
                    this->u16(0x568u) = uint16_t{0};
                }
                if (step <= 1u)
                {
                    if (this->em().emNo() == 0x256 || this->em().emNo() == 0x27E)
                        this->em().emFlags2() = this->em().emFlags2() | 0x400000u;
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        const uint32_t from = this->em().pos();
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        const uint32_t pos = this->playerPos(0x226FF4u);
                        const float max = fmul(this->em().speedRate(), kTurn30);
                        this->call(kTurnDest, 0x227018u, {word(from), word(pos)}, {this->em().timer(), max});
                        const float turn = this->f0();
                        float yaw = fadd(this->em().timer(), turn);
                        this->em().timer() = yaw;
                        this->call(kAdjustTheta, 0x227030u, {}, {yaw});
                        this->em().timer() = this->f0();
                        yaw = fadd(this->f32(0x104u), turn);
                        this->f32(0x104u) = yaw;
                        this->call(kAdjustTheta, 0x227048u, {}, {yaw});
                        this->f32(0x104u) = this->f0();
                    }
                    if (this->seq(1u) && this->em().timerB() >= 0xB)
                        this->em().timerB() = 10;
                    if (this->em().timerB() != 0)
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                        this->countDown(this->em().timerB()); // [fr] countdown_a0
                    }
                    if (this->moveMotion(0x22709Cu))
                    {
                        this->level(0x2270B0u);
                        if (this->em().emNo() == 0x265)
                        {
                            if (this->stopAtEnd(0x2270C8u) == 0u)
                                this->recover(0x2270D8u);
                            return;
                        }
                        this->recover(0x2270E8u);
                    }
                    this->nullSpeeds(0x2270FCu, 0x227108u);
                }
                hits(this->em().stepArg());
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_002236E8: a rush in ten steps (mode 0 phase 0x25): a wind-up turning toward Gene (0, 1), the run that slides on its own
        // velocity (+0x5C0, x the speed rate; 2, 3), the end of the run (4, 5: the velocity x 0.95 a frame), the recovery (6, 7) and
        // the second wind-up of the kinds 0x250 / 0x251 (8, 9). An even step starts a motion and runs on into the odd one.
        // ================================================================================================================
        template <class Env>
        struct F2236E8 : Act<Env, 0xA0u>
        {
            using B = Act<Env, 0xA0u>;
            using B::B;
            using B::kReal;
            // the kinds whose recovery is func_002705D8 and whose motions are the long ones (0x20C, 0x24F, 0x250, 0x251)
            static bool longKind(int32_t no) { return no == 0x20C || (no >= 0x24F && no < 0x252); }
            // lw v,0x34(record): what the attack has hit, as the 30 FPS game sees it [fr] km_rate_em_attack_hit (step_hold's frameContact)
            uint32_t contact(uint32_t record)
            {
                const uint32_t hit = static_cast<uint32_t>(this->template mem<uint32_t>(record + 0x34u));
                if constexpr (kReal)
                    return rate::hold::frameContact(this->env.ram, record, hit);
                else
                {
                    const uint32_t counter = frameCounter(this->env);
                    if (rate::subStepAt(counter) != 0u)
                        return 0u;
                    const auto &seen = rate::hold::state().contact;
                    const auto it = seen.find(record);
                    return hit != 0u || it == seen.end() || counter - it->second.counter >= rate::k() ? hit : it->second.state;
                }
            }
            static uint32_t levelIndex(uint32_t level) { return level - 1u < 5u ? level - 1u : 0u; } // levels 1 .. 5; any other: the first
            void velocityReset() const
            {
                this->u32(0x5C0u) = 0u;
                this->u32(0x5C4u) = 0u;
                this->u32(0x5C8u) = 0x3F000000u; // 0.5
                this->u32(0x5CCu) = 0x3F800000u; // 1.0
            }
            // step 0: the wind-up's motion by the kind, the run's velocity and the turn timer by the game level
            void start()
            {
                this->clear1864();
                const uint32_t gb = this->blend(0x22375Cu);
                const int32_t no = this->em().emNo();
                uint32_t recA, recB;
                if (no >= 0x250 && no < 0x252)
                {
                    static constexpr uint32_t kSpeed[5] = {0x3F4CCCCDu, 0x3F99999Au, 0x3F99999Au, 0x3F99999Au, 0x3FCCCCCDu}; // 0.8, 1.2, 1.2, 1.2, 1.6
                    static constexpr int32_t kTurn[5] = {0x14, 0x19, 0x1E, 0x1E, 0x19};
                    recA = this->record(0x19F4u);
                    recB = this->record(0x19F8u);
                    this->u32(0x5C8u) = 0x3ECCCCCDu; // 0.4
                    if (static_cast<int32_t>(this->level(0x2238FCu)) >= 5)
                    {
                        recB = this->record(0x19FCu);
                        this->u32(0x5C8u) = 0x3F400000u; // 0.75
                    }
                    this->motionParams(0x223938u, 0x3Cu, 0xAu, 0x44u, 0u, 0xF5u);
                    velocityReset();
                    this->u32(0x5C8u) = kSpeed[levelIndex(this->level(0x223960u))];
                    this->em().timerA() = kTurn[levelIndex(this->level(0x2239F4u))];
                }
                else
                {
                    static constexpr uint32_t kSpeed[5] = {0x3F000000u, 0x3F400000u, 0x3F400000u, 0x3F400000u, 0x3F800000u}; // 0.5, 0.75, 0.75, 0.75, 1.0
                    static constexpr int32_t kTurn[5] = {0x1E, 0x23, 0x28, 0x28, 0x3E7};
                    recA = this->record(0x98Cu);
                    recB = this->record(0x990u);
                    if (static_cast<int32_t>(this->level(0x2237A0u)) >= 2)
                        recB = this->record(0x994u);
                    this->motionParams(0x2237D0u, 0x28u, 0xAu, 0x41u, 0u, 0xF5u);
                    velocityReset();
                    this->u32(0x5C8u) = kSpeed[levelIndex(this->level(0x2237F8u))];
                    this->em().timerA() = kTurn[levelIndex(this->level(0x223878u))];
                }
                this->startMotion(0x223A5Cu, recA, recB, 0xAu, 0.0f, gb);
                this->em().timerC() = 0;
                this->nextStepInto(); // [fr]
            }
            // steps 0 / 1: turn toward Gene while +0x5F0 lasts, until the motion ends
            void windUp()
            {
                const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                if (left != 0u)
                {
                    this->em().timerA() = static_cast<int32_t>(left - 1u);
                    const uint32_t pos = this->playerPos(0x223A80u);
                    this->turnTo(0x223AA0u, pos, kTurn30);
                }
                if (this->moveMotion(0x223AA8u))
                    this->nextStep();
                this->nullSpeeds(0x223F14u, 0x223F20u);
            }
            // step 2: the run's motion
            void runStart()
            {
                const uint32_t gb = this->blend(0x223AC8u);
                const int32_t no = this->em().emNo();
                const uint32_t at = no == 0x24F || no == 0x20C ? 0x1F68u : (no >= 0x250 && no < 0x252) ? 0x1A00u : 0x998u;
                this->startMotion(0x223B4Cu, this->record(at), this->record(at + 4u), 2u, 0.0f, gb);
                this->em().timerA() = 4;
                this->u32(0x5D0u) = 0x47C34FF3u; // 99999.9
                this->u32(0x5D4u) = 0x47C34FF3u;
                this->u32(0x5D8u) = 0x47C34FF3u;
                this->nextStepInto(); // [fr]
                this->em().timerB() = 0;
            }
            // steps 2 / 3: the run: the null speed is the velocity x the speed rate; Gene hit or caught, or the motion's end, end it
            void run3()
            {
                if (this->moveMotion(0x223B84u))
                {
                    const int32_t left = static_cast<int32_t>(static_cast<uint32_t>(this->em().timerA()) - 1u);
                    this->em().timerA() = left;
                    if (left <= 0)
                        this->em().step() = uint8_t{longKind(this->em().emNo()) ? uint8_t{6} : uint8_t{4}};
                }
                const __m128 v = this->loadVec(this->self + 0x5C0u);
                const __m128 scaled = PS2_VBLEND(v, PS2_VMUL(v, _mm_set1_ps(this->em().speedRate())), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)));
                this->storeVec(this->localAddress(0x10u), scaled);
                this->storeVec(this->localAddress(0u), scaled);
                for (uint32_t i = 0; i < 12u; i += 4u)
                    this->u32(0x330u + i) = static_cast<uint32_t>(this->template local<uint32_t>(i));
                this->nullSpeeds(0x223C3Cu, 0x223C48u);
                if (contact(static_cast<uint32_t>(this->em().damageTake())) != 0u)
                {
                    const int32_t no = this->em().emNo();
                    if (!(no >= 0x250 && no < 0x252))
                        this->em().step() = uint8_t{6};
                }
                if (this->u8(k1864) != 0u)
                    this->em().step() = uint8_t{6};
                if (this->call(kCkPlSorry, 0x223C98u, {word(kEmManage)}) != 0u || this->call(kCkPlCatched, 0x223CA8u, {word(kEmManage)}) != 0u)
                    this->em().step() = uint8_t{6};
                if (this->call(0x275888u, 0x223CC4u, {this->s()}, {2.0f}) != 0u)
                {
                    this->em().step() = uint8_t{6};
                    const int32_t no = this->em().emNo();
                    if (no >= 0x250 && no < 0x252 && this->level(0x223CECu) == 5u && flt(64.0f, this->em().playerDist()) && this->em().stepArg() == 0u)
                    {
                        this->em().stepArg() = uint8_t{1};
                        this->em().step() = uint8_t{8};
                    }
                }
                this->call(kGuard, 0x223D3Cu, {this->s(), word(1u)});
            }
            // step 4: the run-out's motion
            void slideStart()
            {
                const uint32_t gb = this->blend(0x223D4Cu);
                this->startMotion(0x223D78u, this->record(0x9A0u), this->record(0x9A4u), 2u, 0.0f, gb);
                this->em().timerA() = 5;
                this->nextStepInto(); // [fr]
            }
            // steps 4 / 5: the velocity x 0.95 a frame, copied to the null speed; true when the motion ended the update
            bool slide()
            {
                if (this->moveMotion(0x223D94u))
                {
                    this->call(kRecoverHp, 0x223DA4u, {this->s()});
                    return true;
                }
                if (contact(static_cast<uint32_t>(this->em().damageTake())) != 0u)
                    this->em().step() = uint8_t{6};
                // 60 FPS: z x sqrt 0.95, the copy x r / (1 + r) with r = sqrt 0.95 (km_fps60_mul_root_f0f0f1 / km_fps60_slide95_*)
                const float damp = bitsToFloat(0x3F733333u);
                // d^(1/k); k = 2 a constant the compiler works out (rounded to nearest), as frame_patches.cpp slideCopy's
                const float r2 = std::sqrt(damp), r = rate::k() == 2u ? r2 : rate::root(damp);
                const float z = this->f32(0x5C8u);
                this->f32(0x5C8u) = rate::k() == 1u ? fmul(z, damp) : z * r; // [fr]
                for (uint32_t i = 0; i < 12u; i += 4u)
                {
                    if (rate::k() == 1u)
                        this->u32(0x330u + i) = static_cast<uint32_t>(this->u32(0x5C0u + i));
                    else
                        this->f32(0x330u + i) = static_cast<float>(this->f32(0x5C0u + i)) * (rate::k() == 2u ? r2 / (1.0f + r2) : rate::lastPower(r) / rate::geomSum(r)); // [fr]
                }
                this->nullSpeeds(0x223F14u, 0x223F20u);
                return false;
            }
            // step 6: the recovery's motion
            void recoverStart()
            {
                const uint32_t gb = this->blend(0x223E04u);
                const uint32_t at = longKind(this->em().emNo()) ? 0xCF0u : 0x9A8u;
                this->startMotion(0x223E78u, this->record(at), this->record(at + 4u), 2u, 0.0f, gb);
                this->em().timerA() = 5;
                this->nextStepInto(); // [fr]
            }
            // step 7: the motion's end (or its mark 0x10 from the game level 2 on) hands the enemy back
            void recovery()
            {
                if (this->moveMotion(0x223E94u) || (this->seq(0x10u) && static_cast<int32_t>(this->level(0x223EB4u)) >= 2))
                {
                    if (longKind(this->em().emNo()))
                        this->recover(0x223EF0u);
                    else
                        this->call(kRecoverHp, 0x223F00u, {this->s()});
                }
                this->nullSpeeds(0x223F14u, 0x223F20u);
            }
            // step 8: the second wind-up's motion and sound
            void secondStart()
            {
                const uint32_t gb = this->blend(0x223F30u);
                const uint32_t base = this->call(fn::kSeBase, 0x223F44u, {this->s()});
                this->sound(0x223F70u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 6u))));
                this->startMotion(0x223F9Cu, this->record(0x1A08u), this->record(0x1A0Cu), 2u, 0.0f, gb);
                this->em().timerA() = 5;
                this->nextStepInto(); // [fr]
            }
            // step 9: turns (twice as fast) on the motion's mark 0x10, back to the run's start at its end
            void secondTurn()
            {
                if (this->seq(0x10u))
                {
                    const uint32_t pos = this->playerPos(0x223FC8u);
                    this->turnTo(0x223FE8u, pos, bitsToFloat(0x3EC90FDBu));
                }
                if (this->moveMotion(0x223FF0u))
                    this->em().step() = uint8_t{2};
                this->nullSpeeds(0x224010u, 0x22401Cu);
            }
            void run()
            {
                this->prologue();
                this->checkSlots(0x223728u);
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                    windUp();
                else if (step <= 3u)
                {
                    if (step == 2u)
                        runStart();
                    run3();
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                        slideStart();
                    if (slide())
                        return;
                }
                else if (step <= 7u)
                {
                    if (step == 6u)
                        recoverStart();
                    recovery();
                }
                else if (step <= 9u)
                {
                    if (step == 8u)
                        secondStart();
                    secondTurn();
                }
                this->marks(0x224024u);
                if (this->seq(3u))
                {
                    this->u32(k16F8) = 0xAu;
                    this->em().timerC() = 1;
                    this->em().emFlags() = this->em().emFlags() | 0x1000;
                }
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };
    }

    // Family "em_acts" (KAMITE_NATIVE_OFF=em_acts: the recompiled functions with their hooks).
    void registerActBNatives()
    {
        add<F227BB0>("func_00227BB0", 0x227BB0u, 0xF8u);
        add<F2274A0>("func_002274A0", 0x2274A0u, 0x210u);
        add<F2256C8>("func_002256C8", 0x2256C8u, 0x1F8u);
        add<F223470>("func_00223470", 0x223470u, 0x278u);
        add<F2261C8>("func_002261C8", 0x2261C8u, 0x288u);
        add<F226450>("func_00226450", 0x226450u, 0x2A0u);
        add<F2266F0>("func_002266F0", 0x2266F0u, 0x300u);
        add<F227FE8>("func_00227FE8", 0x227FE8u, 0x2D0u);
        add<F227CA8>("func_00227CA8", 0x227CA8u, 0x340u);
        add<F225E30>("func_00225E30", 0x225E30u, 0x398u);
        add<F2276B0>("func_002276B0", 0x2276B0u, 0x500u);
        add<F2258C0>("func_002258C0", 0x2258C0u, 0x570u);
        add<F225110>("func_00225110", 0x225110u, 0x5B8u);
        add<F224A28>("func_00224A28", 0x224A28u, 0x6E8u);
        add<F2269F0>("func_002269F0", 0x2269F0u, 0xAB0u);
        add<F2236E8>("func_002236E8", 0x2236E8u, 0x9A8u);
    }
}
