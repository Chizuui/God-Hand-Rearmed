// Mode 0 phase handlers, group C, native (family "em_acts"; the decomp's src/cod/002282b8.c .. 0022c3f8.c): the enemies' attacks.
// Same frame as act_b.cpp: step machines on the step byte (+0x2F6), an even step starts a motion and falls into the odd one that plays
// it, the marks and the attack's end after the switch. [fr] lines do nothing at k = 1; at k > 1 they are what the fps60 hooks of the
// recompiled functions did: the countdowns that step once a 30 FPS frame (handler.h countDown, exactLoad) and the step stores the step
// hold reads (stepInto). A step store without a hook is a plain store.

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names) the shared Enemy base doesn't have.
        constexpr uint32_t kGameLevel = 0x1FA010u;   // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kGetPlayer = 0x2DB6B0u;   // Getplayer()
        constexpr uint32_t kBlendFrames = 0x276468u; // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kMotionParams = 0x2609A8u; // StoreMotionParamsBoth_2609A8(self, a, b, c, d, e)
        constexpr uint32_t kParamsA = 0x2609E0u;     // StoreMotionParams_2609E0(self, a, b, c, d, e)
        constexpr uint32_t kParamsB = 0x2609F8u;     // Set_Fields_1884_1894_2609F8(self, a, b, c, d, e)
        constexpr uint32_t kRender = 0x2A8608u;      // InitRenderStruct_2A8608(self, a, b, c, d, e)
        constexpr uint32_t kCheckSlots = 0x262A10u;  // CheckSlotsShort2FEAndSetByte1864_262A10(self)
        constexpr uint32_t kMarks = 0x260B30u;       // func_00260B30(self)
        constexpr uint32_t kRecover = 0x2705D8u;     // func_002705D8(self)
        constexpr uint32_t kStopAtEnd = 0x262AA8u;   // func_00262AA8(self): nonzero when the state was left
        constexpr uint32_t kSlotEnd = 0x26EE40u;     // func_0026EE40(self, 0, 0)
        constexpr uint32_t kSeHit = 0x26BEF0u;       // func_0026BEF0(self, kind, n)
        constexpr uint32_t kFindWeapon = 0x26AA30u;  // func_0026AA30(self, id)
        constexpr uint32_t kGiveWeapon = 0x26BBD0u;  // func_0026BBD0(self, weapon)
        constexpr uint32_t kHoldWeapon = 0x26BDD0u;  // func_0026BDD0(self, weapon)
        constexpr uint32_t kSound26B240 = 0x26B240u; // func_0026B240(self, r, id, n)
        constexpr uint32_t kReleaseA = 0x26A638u;    // func_0026A638(self, n)
        constexpr uint32_t kReleaseB = 0x26A838u;    // func_0026A838(self, n)
        constexpr uint32_t kThrowHeld = 0x26A938u;   // EmThrower_throwHeld(self, a, b)
        constexpr uint32_t kForwardAnim = 0x27EA50u; // ForwardAnimParamPairByIndex_27EA50(p, n)
        constexpr uint32_t kRushTest = 0x275888u;    // func_00275888(self, f12)
        constexpr uint32_t kHoldTest = 0x273960u;    // func_00273960(self, f12)
        constexpr uint32_t kInitPose = 0x26F120u;    // func_0026F120(self)
        constexpr uint32_t kEndPose = 0x270C78u;     // func_00270C78(self)
        constexpr uint32_t kMoveByNull = 0x14FA60u;  // cObjBase_MoveByNullSpeed(self, f12 yaw, f13)
        constexpr uint32_t kTickSpent = 0x1B1A80u;   // CountdownObj_tickIsSpent(obj)
        constexpr uint32_t kEmManage = 0x5864F0u;    // D_005864F0
        constexpr uint32_t kCkPlSorry = 0x293120u;   // cEmManage_CkPlSorry(&D_005864F0)
        constexpr uint32_t kCkPlCatched = 0x293100u; // cEmManage_CkPlCatched(&D_005864F0)
        constexpr uint32_t kOrByte5A3 = 0x293718u;   // Obj293_OrByte_5A3(g, n)
        constexpr uint32_t kClearBytes = 0x293728u;  // Obj293_ClearBytes_5A0_5A3(g)
        constexpr uint32_t kOrByte5A4 = 0x293738u;   // Obj293_OrByte_5A4(g, n)
        constexpr uint32_t kOrByte5A5 = 0x293750u;   // Obj293_OrByte_5A5_1(g)
        constexpr uint32_t kTurnDest = 0x2DA038u;    // Turn_dest(from pos, yaw f12, to pos, max step f13): f0 = the turn
        constexpr uint32_t kTurnDestDir = 0x2DA1F8u; // Turn_dest_dir(yaw f12, goal f13, max step f14): f0 = the turn
        constexpr uint32_t kAdjustTheta = 0x1F7D48u; // Adjust_theta(f12): f0 = the angle wrapped
        constexpr uint32_t kMagnitudeXZ = 0x1F7EB0u; // capVu0MagnitudeSqXZ(pos a, pos b): f0
        constexpr uint32_t kMotionStep = 0x158288u;  // SetMotionStep(self, f12)
        constexpr uint32_t kSetActive = 0x1351D8u;   // cCollisionSolidManage_SetActive(&D_00462FC0, obj, 0)
        constexpr uint32_t kSolidManage = 0x462FC0u; // D_00462FC0
        constexpr uint32_t kCoreSave = 0x569B70u;

        constexpr float kTurn30 = 0.19634955f;                    // pi / 16, the turn of a 30 FPS frame (0x3E490FDB)
        constexpr float kTurn15 = 0.09817477f;                    // pi / 32 (0x3DC90FDB)
        constexpr float kPi = 3.14159274f;                        // 0x40490FDB
        constexpr uint32_t kFarBits = 0x47C34FF3u;                // 99999.9f
        constexpr uint32_t k186A = 0x186Au, k1864 = 0x1864u, k1869 = 0x1869u, k568 = 0x568u, k56A = 0x56Au, k104 = 0x104u;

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
            void recover(uint32_t ra) { this->call(kRecover, ra, {this->s()}); }
            void marks(uint32_t ra) { this->call(kMarks, ra, {this->s()}); }
            void checkSlots(uint32_t ra) { this->call(kCheckSlots, ra, {this->s()}); }
            void slotEnd(uint32_t ra) { this->call(kSlotEnd, ra, {this->s(), word(0u), word(0u)}); }
            uint32_t stopAtEnd(uint32_t ra) { return this->call(kStopAtEnd, ra, {this->s()}); }
            // a callee taking (self, a, b, c, d, e)
            void five(uint32_t target, uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
            {
                this->call(target, ra, {this->s(), word(a), word(b), word(c), word(d), word(e)});
            }
            void motionParams(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) { five(kMotionParams, ra, a, b, c, d, e); }
            // The pair of records at `offset` / `offset + 4` of the pack, started as a motion
            void play(uint32_t ra, uint32_t offset, uint32_t n, uint32_t blendFrames, float start = 0.0f)
            {
                this->startMotion(ra, this->record(offset), this->record(offset + 4u), n, start, blendFrames);
            }
            void playFrom(uint32_t raBlend, uint32_t raMotion, uint32_t offset, uint32_t n)
            {
                const uint32_t b = blend(raBlend);
                play(raMotion, offset, n, b);
            }
            uint32_t playerPos(uint32_t ra)
            {
                const uint32_t gene = this->call(kGetPlayer, ra, {});
                return static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u));
            }
            // Getplayer(), then the turn toward his position by `step` radians x the speed rate
            void turnToPlayer(uint32_t raPlayer, uint32_t raTurn, float step)
            {
                const uint32_t pos = playerPos(raPlayer);
                this->turnTo(raTurn, pos, step);
            }
            // The turn timer (+0x5F0) by the game level: levels 1 (and any other) / 2 / 3 and 4 take the factors, level 5 keeps it
            static int32_t scaled(int32_t n, float k) { return FPU_CVT_W_S(fmul(FPU_CVT_S_W(n), k)); }
            void scaleTimerByLevel(uint32_t lv, const float (&k)[3]) const
            {
                if (lv == 5u)
                    return;
                const uint32_t i = lv == 2u ? 1u : (lv == 3u || lv == 4u) ? 2u : 0u;
                this->em().timerA() = scaled(this->em().timerA(), k[i]);
            }
            // The yaw copy (+0x600) and the yaw (+0x104) both turn toward Gene by the same Turn_dest, each wrapped by Adjust_theta
            void yawTurn(uint32_t raPlayer, uint32_t raTurn, uint32_t raAdjA, uint32_t raAdjB, float step)
            {
                const uint32_t from = this->em().pos();
                const uint32_t pos = playerPos(raPlayer);
                const float max = fmul(this->em().speedRate(), step);
                this->call(kTurnDest, raTurn, {word(from), word(pos)}, {this->em().timer(), max});
                const float turn = this->f0();
                float yaw = fadd(this->em().timer(), turn);
                this->em().timer() = yaw;
                this->call(kAdjustTheta, raAdjA, {}, {yaw});
                this->em().timer() = this->f0();
                yaw = fadd(this->f32(k104), turn);
                this->f32(k104) = yaw;
                this->call(kAdjustTheta, raAdjB, {}, {yaw});
                this->f32(k104) = this->f0();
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
            void rushFlag() const { this->em().emFlags() = this->em().emFlags() | 0x800000; }
            // The release calls of the marks 1 / 2 of the throwing attacks
            void releaseA(uint32_t raHeld, uint32_t raNone)
            {
                if (u8(0x17C3u) != 0u)
                    this->call(kReleaseA, raHeld, {this->s(), word(1u)});
                else
                    this->call(kReleaseA, raNone, {this->s(), word(0u)});
            }
            bool ckPlayer(uint32_t raSorry, uint32_t raCatched)
            {
                return this->call(kCkPlSorry, raSorry, {word(kEmManage)}) != 0u || this->call(kCkPlCatched, raCatched, {word(kEmManage)}) != 0u;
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

        // The timer of 15 / 20 / 30 updates scaled by game level, the factors of most of the attacks here
        constexpr float kScale75[3] = {0.75f, 0.8f, 0.9f};

        // ================================================================================================================
        // func_0022A258: one motion, the turn (+0x5F0 isn't used) and two sound marks on mark 1
        // ================================================================================================================
        template <class Env>
        struct F22A258 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            // mark 1 plays the sound once (the latch is 1 again when the mark is gone)
            void markSound(const view::Field<Env, int32_t> &latch, uint32_t raFind, uint32_t raPlay, uint32_t n)
            {
                if (this->seq(1u))
                {
                    if (latch != 0)
                    {
                        latch = 0;
                        const uint32_t r = this->call(kFindWeapon, raFind, {this->s(), word(0x37Eu)});
                        if (r != 0u)
                            this->call(kSound26B240, raPlay, {this->s(), word(r), word(0x37Eu), word(n)});
                    }
                }
                else
                    latch = 1;
            }
            void run()
            {
                this->u8(k186A) = uint8_t{2};
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->playFrom(0x22A298u, 0x22A2C4u, 0x3914u, 3u);
                    this->em().timerA() = 1;
                    this->em().timerB() = 1;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->turnToPlayer(0x22A2E4u, 0x22A304u, kTurn15);
                    this->rushFlag();
                    if (this->moveMotion(0x22A31Cu))
                        this->recover(0x22A32Cu);
                    this->nullSpeeds(0x22A340u, 0x22A34Cu);
                    markSound(this->em().timerA(), 0x22A374u, 0x22A38Cu, 0xEu);
                    markSound(this->em().timerB(), 0x22A3C0u, 0x22A3D8u, 0x12u);
                }
            }
        };

        // ================================================================================================================
        // func_002282B8: a turn of 15 updates scaled by level (+0x5F0), the first motion; marks only when +0x1864 is 0
        // ================================================================================================================
        template <class Env>
        struct F2282B8 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                this->prologue();
                this->checkSlots(0x2282E8u);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x228310u);
                    this->motionParams(0x228330u, 0x14u, 3u, 0x46u, 0xFFFFFFFFu, 0u);
                    this->play(0x22835Cu, 0x15F0u, 0xAu, b);
                    this->em().timerA() = 0xF;
                    this->scaleTimerByLevel(this->level(0x228370u), kScale75);
                    this->em().timerC() = 0;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->turnToPlayer(0x228414u, 0x228434u, kTurn30);
                    }
                    if (this->moveMotion(0x22843Cu))
                        this->recover(0x22844Cu);
                    this->nullSpeeds(0x228460u, 0x22846Cu);
                }
                if (this->u8(k1864) == 0u)
                    this->marks(0x228480u);
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_002284C8: a turn, then a charge of up to 3 rounds (+0x568 left) with its own yaw copy (+0x600), then the recovery
        // ================================================================================================================
        template <class Env>
        struct F2284C8 : Act<Env, 0x80u>
        {
            using B = Act<Env, 0x80u>;
            using B::B;
            void run()
            {
                this->prologue();
                this->checkSlots(0x228508u);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    this->playFrom(0x22853Cu, 0x228568u, 0x1E84u, 3u);
                    this->em().timerC() = 0;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->turnToPlayer(0x228580u, 0x2285A0u, kTurn30);
                    if (this->moveMotion(0x2285A8u))
                        this->nextStep();
                    this->nullSpeeds(0x2288C4u, 0x2288D0u);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->clear1864();
                        const uint32_t b = this->blend(0x2285CCu);
                        this->motionParams(0x2285F4u, 0x14u, 3u, 0x37u, 0xFFFFFFFFu, 0u);
                        const uint32_t recA = this->record(0x1E8Cu);
                        uint32_t recB = this->record(0x1E90u);
                        if (this->level(0x228610u) == 5u)
                            recB = this->record(0x1E94u);
                        this->startMotion(0x228648u, recA, recB, 3u, 0.0f, b);
                        this->em().timerA() = 0xF;
                        this->scaleTimerByLevel(this->level(0x228658u), kScale75);
                        this->i16(k568) = int16_t{1};
                        this->em().timer() = this->f32(k104);
                        if (static_cast<int32_t>(this->level(0x2286F4u)) >= 2)
                            this->i16(k568) = int16_t{2};
                        if (static_cast<int32_t>(this->level(0x22870Cu)) >= 3)
                            this->i16(k568) = int16_t{2};
                        if (static_cast<int32_t>(this->level(0x228724u)) >= 5)
                            this->i16(k568) = int16_t{3};
                        this->nextStepInto(); // [fr]
                    }
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->yawTurn(0x22875Cu, 0x228780u, 0x228798u, 0x2287B0u, kTurn30);
                    }
                    if (this->moveMotion(0x2287BCu))
                    {
                        this->em().timerA() = 0xF;
                        this->scaleTimerByLevel(this->level(0x2287D4u), kScale75);
                        this->em().timer() = this->f32(k104);
                        if (this->u8(k1864) != 0u)
                            this->i16(k568) = int16_t{0};
                        this->countDown(this->u16(k568)); // [fr] countdown_self
                        if (this->i16(k568) <= 0)
                            this->em().step() = uint8_t{4};
                        if (this->ckPlayer(0x228894u, 0x2288A4u))
                            this->em().step() = uint8_t{4};
                    }
                    this->nullSpeeds(0x2288C4u, 0x2288D0u);
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        this->clear1864();
                        this->playFrom(0x2288E4u, 0x228910u, 0x1E98u, 3u);
                        this->nextStepInto(); // [fr]
                    }
                    if (this->moveMotion(0x228924u))
                        this->recover(0x228934u);
                    this->nullSpeeds(0x228948u, 0x228954u);
                }
                this->marks(0x22895Cu);
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_002289B8 / func_00228E18: two motions, a turn of N updates each (by level); the first one may be cut by mark 0x10
        // into the second. One body, the call sites and numbers of each in a table.
        // ================================================================================================================
        struct Phase
        {
            uint32_t blend, params, level5, start, scale; // the return addresses of the step's start calls
            uint32_t paramB, n, timer;                     // StoreMotionParamsBoth's second argument, the motion's n, the base timer
        };
        struct Turn
        {
            uint32_t player, turn, move, recover, nullRot, nullSpeed;
        };
        struct C2289B8
        {
            static constexpr uint32_t kCheck = 0x2289F8u, kMarks = 0x228DBCu, kParamA = 0x14u;
            static constexpr Phase kFirst = {0x228A40u, 0x228A60u, 0x228A84u, 0x228ABCu, 0x228ACCu, 0u, 3u, 0xFu};
            static constexpr Phase kSecond = {0x228C2Cu, 0x228C4Cu, 0x228C70u, 0x228CA4u, 0x228CB0u, 3u, 1u, 5u};
            static constexpr Turn kTurn1 = {0x228B70u, 0x228B90u, 0x228B98u, 0x228BA8u, 0x228BBCu, 0x228BC8u};
            static constexpr Turn kTurn3 = {0x228D50u, 0x228D70u, 0x228D78u, 0x228D88u, 0x228D9Cu, 0x228DA8u};
            static constexpr uint32_t kRec0 = 0x15F8u, kRec2 = 0x1604u; // the record pairs; the level 5 record is +8
            static constexpr uint32_t kLevel = 0x228BECu, kRoll = 0x228C00u;
            static constexpr bool kByRoll = true;
        };
        struct C228E18
        {
            static constexpr uint32_t kCheck = 0x228E54u, kMarks = 0x22920Cu, kParamA = 0x28u;
            static constexpr Phase kFirst = {0x228E9Cu, 0x228EBCu, 0x228EE0u, 0x228F18u, 0x228F28u, 0u, 3u, 0x1Eu};
            static constexpr Phase kSecond = {0x229074u, 0x229094u, 0x2290B8u, 0x2290F0u, 0x229100u, 3u, 1u, 0x14u};
            static constexpr Turn kTurn1 = {0x228FCCu, 0x228FECu, 0x228FF4u, 0x229004u, 0x229018u, 0x229024u};
            static constexpr Turn kTurn3 = {0x2291A0u, 0x2291C0u, 0x2291C8u, 0x2291D8u, 0x2291ECu, 0x2291F8u};
            static constexpr uint32_t kRec0 = 0x254Cu, kRec2 = 0x2558u;
            static constexpr uint32_t kLevel = 0u, kRoll = 0u;
            static constexpr bool kByRoll = false;
        };
        template <class Env, class C>
        struct FTwoMotions : Act<Env, (C::kByRoll ? 0x80u : 0x70u)>
        {
            using B = Act<Env, (C::kByRoll ? 0x80u : 0x70u)>;
            using B::B;
            void start(const Phase &p, uint32_t rec, bool first)
            {
                this->clear1864();
                const uint32_t b = this->blend(p.blend);
                this->motionParams(p.params, C::kParamA, p.paramB, 0x37u, 0xFFFFFFFFu, 0u);
                const uint32_t recA = this->record(rec);
                uint32_t recB = this->record(rec + 4u);
                if (this->level(p.level5) == 5u)
                    recB = this->record(rec + 8u);
                this->startMotion(p.start, recA, recB, p.n, 0.0f, b);
                this->em().timerA() = static_cast<int32_t>(p.timer);
                this->scaleTimerByLevel(this->level(p.scale), kScale75);
                if (first)
                    this->em().timerC() = 0;
                this->nextStepInto(); // [fr]
            }
            void turn(const Turn &t)
            {
                const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
                if (left != 0u)
                {
                    this->em().timerA() = static_cast<int32_t>(left - 1u);
                    this->turnToPlayer(t.player, t.turn, kTurn30);
                }
                if (this->moveMotion(t.move))
                    this->recover(t.recover);
                this->nullSpeeds(t.nullRot, t.nullSpeed);
            }
            void run()
            {
                this->prologue();
                this->checkSlots(C::kCheck);
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                        start(C::kFirst, C::kRec0, true);
                    turn(C::kTurn1);
                    if (this->seq(0x10u))
                    {
                        bool cut;
                        if constexpr (C::kByRoll)
                            cut = this->u8(k1864) == 0u && static_cast<int32_t>(this->level(C::kLevel)) >= 2 && !this->held() && (this->irand(C::kRoll) & 1u) != 0u; // [fr] km_rate_em_roll_43
                        else
                            cut = flt(this->em().playerDist(), 5.29f);
                        if (cut)
                            this->nextStep();
                    }
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                        start(C::kSecond, C::kRec2, false);
                    turn(C::kTurn3);
                }
                if (this->u8(k1864) == 0u)
                    this->marks(C::kMarks);
                this->attackEnds();
            }
        };
        template <class Env>
        using F2289B8 = FTwoMotions<Env, C2289B8>;
        template <class Env>
        using F228E18 = FTwoMotions<Env, C228E18>;

        // ================================================================================================================
        // func_00229268: one motion with a turn of 15 updates scaled by level; at its end the recovery unless +0x1864 and func_00273960
        // ================================================================================================================
        template <class Env>
        struct F229268 : Act<Env, 0x40u>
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
                    const uint32_t b = this->blend(0x2292BCu);
                    this->motionParams(0x2292DCu, 0u, 0x10u, 0x4Cu, 0xFFFFFFFFu, 0u);
                    const uint32_t recA = this->record(0x1E7Cu);
                    const uint32_t recB = this->record(0x1E80u);
                    this->em().timerA() = 0xF;
                    this->startMotion(0x229310u, recA, recB, 0xAu, 0.0f, b);
                    this->scaleTimerByLevel(this->level(0x22931Cu), kScale75);
                    this->em().timerC() = 0;
                    this->slotEnd(0x2293B0u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->turnToPlayer(0x2293D0u, 0x2293F0u, kTurn30);
                    }
                    if (this->moveMotion(0x2293F8u))
                    {
                        this->nullSpeeds(0x229410u, 0x22941Cu);
                        if (this->u8(k1864) == 0u || this->call(kHoldTest, 0x229438u, {this->s()}, {6.0f}) == 0u)
                            this->recover(0x229448u);
                        return;
                    }
                    this->nullSpeeds(0x229460u, 0x22946Cu);
                }
                this->marks(0x229474u);
                if (this->seq(0x10u) && this->stopAtEnd(0x22948Cu) != 0u)
                    return;
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_0022B790: one motion with a turn of 10 updates scaled by level
        // ================================================================================================================
        template <class Env>
        struct F22B790 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            void run()
            {
                this->prologue();
                this->checkSlots(0x22B7CCu);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x22B7F4u);
                    this->motionParams(0x22B814u, 0x14u, 0u, 0x37u, 0xFFFFFFFFu, 0u);
                    const uint32_t recA = this->record(0x21F4u);
                    uint32_t recB = this->record(0x21F8u);
                    if (this->level(0x22B838u) == 5u)
                        recB = this->record(0x21FCu);
                    this->startMotion(0x22B870u, recA, recB, 5u, 0.0f, b);
                    this->em().timerA() = 0xA;
                    this->scaleTimerByLevel(this->level(0x22B880u), kScale75);
                    this->em().timerC() = 0;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->turnToPlayer(0x22B924u, 0x22B944u, kTurn30);
                    }
                    if (this->moveMotion(0x22B94Cu))
                        this->recover(0x22B95Cu);
                    this->nullSpeeds(0x22B970u, 0x22B97Cu);
                }
                this->marks(0x22B984u);
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_00229D08: a rush in six parts (each an even step that starts a part's motion, the odd one that plays it):
        // run up (+0x568 follows Gene while he is far), the rush (+0x56A rounds), the hit part, two ends
        // ================================================================================================================
        template <class Env>
        struct F229D08 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            // EM_START_PART: the pair of records of the part, its animation pair forwarded when +0x744 has one, the motion (n = 3)
            void forward(uint32_t ra, uint32_t index)
            {
                const uint32_t pair = this->u32(0x744u);
                if (pair != 0u)
                    this->call(kForwardAnim, ra, {word(pair), word(index)});
            }
            void part(uint32_t raBlend, uint32_t raForward, uint32_t raStart, uint32_t offset, uint32_t index)
            {
                const uint32_t b = this->blend(raBlend);
                const uint32_t recA = this->record(offset);
                const uint32_t recB = this->record(offset + 4u);
                forward(raForward, index);
                this->startMotion(raStart, recA, recB, 3u, 0.0f, b);
            }
            // moveMotion's step on to the next part, the nulls: the code steps 1, 5 and 7 share
            void playOn()
            {
                if (this->moveMotion(0x22A0E8u))
                    this->nextStep();
                this->nullSpeeds(0x22A18Cu, 0x22A198u);
            }
            void playEnd(uint32_t raMove, uint32_t raRecover, uint32_t raRotation, uint32_t raSpeed)
            {
                if (this->moveMotion(raMove))
                    this->recover(raRecover);
                this->nullSpeeds(raRotation, raSpeed);
            }
            void run()
            {
                this->u8(k186A) = uint8_t{2};
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        part(0x229D60u, 0x229D8Cu, 0x229DACu, 0x3758u, 0x11u);
                        this->em().timerA() = 1;
                        this->i16(k568) = int16_t{0};
                        this->nextStepInto(); // [fr]
                    }
                    this->turnToPlayer(0x229DCCu, 0x229DECu, kTurn15);
                    playOn();
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        const uint32_t b = this->blend(0x229DFCu);
                        const uint32_t recA = this->record(0x37ACu);
                        uint32_t recB;
                        if (this->level(0x229E18u) == 5u)
                        {
                            recB = this->record(0x37B0u);
                            forward(0x229E3Cu, 0x12u);
                        }
                        else
                        {
                            recB = this->record(0x37B4u);
                            forward(0x229E5Cu, 0x13u);
                        }
                        this->startMotion(0x229E7Cu, recA, recB, 3u, 0.0f, b);
                        this->motionParams(0x229E98u, 0x28u, 0x38u, 0x3Eu, 0u, 0xF0u);
                        this->f32(0x5D0u) = bitsToFloat(kFarBits);
                        this->f32(0x5D4u) = bitsToFloat(kFarBits);
                        this->f32(0x5D8u) = bitsToFloat(kFarBits);
                        this->i16(k568) = int16_t{1};
                        this->i16(k56A) = int16_t{4};
                        this->nextStepInto(); // [fr]
                        this->em().timerB() = 0;
                    }
                    this->rushFlag();
                    if (flt(25.0f, this->em().playerDist()) && this->i16(k568) != 0)
                        this->turnToPlayer(0x229F08u, 0x229F28u, kTurn15);
                    else
                        this->i16(k568) = int16_t{0};
                    if (this->moveMotion(0x229F3Cu))
                    {
                        const uint32_t rounds = static_cast<uint32_t>(this->u16(k56A)) - 1u;
                        this->u16(k56A) = static_cast<uint16_t>(rounds);
                        if (static_cast<int32_t>(rounds << 16) <= 0)
                            this->em().step() = uint8_t{10};
                    }
                    this->nullSpeeds(0x229F74u, 0x229F80u);
                    this->marks(0x229F88u);
                    if (this->call(kRushTest, 0x229F98u, {this->s()}, {5.0f}) != 0u)
                        this->em().step() = uint8_t{4};
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        part(0x229FB0u, 0x229FDCu, 0x229FFCu, 0x37B8u, 0x14u);
                        // the idle time by level (1 and any other: 180)
                        const uint32_t lv = this->level(0x22A008u);
                        static constexpr uint32_t kIdle[5] = {0x43340000u, 0x43160000u, 0x42F00000u, 0x42F00000u, 0x42B40000u};
                        this->em().idleTimer() = bitsToFloat(kIdle[lv - 1u < 5u ? lv - 1u : 0u]);
                        this->nextStepInto(); // [fr]
                    }
                    playOn();
                }
                else if (step <= 7u)
                {
                    if (step == 6u)
                    {
                        part(0x22A088u, 0x22A0B4u, 0x22A0D4u, 0x37C0u, 0x15u);
                        this->nextStepInto(); // [fr]
                    }
                    playOn();
                }
                else if (step <= 9u)
                {
                    if (step == 8u)
                    {
                        part(0x22A108u, 0x22A134u, 0x22A154u, 0x37C8u, 0x16u);
                        this->nextStepInto(); // [fr]
                    }
                    playEnd(0x22A168u, 0x22A178u, 0x22A18Cu, 0x22A198u);
                }
                else if (step <= 11u)
                {
                    if (step == 10u)
                    {
                        part(0x22A1A8u, 0x22A1D4u, 0x22A1F4u, 0x3760u, 0x17u);
                        this->nextStepInto(); // [fr]
                    }
                    playEnd(0x22A208u, 0x22A218u, 0x22A22Cu, 0x22A238u);
                }
            }
        };

        // ================================================================================================================
        // func_0022A3F8: turn on the spot (step 1), then a slide in the yaw copy's direction for +0x568 rounds, then the end pose
        // ================================================================================================================
        template <class Env>
        struct F22A3F8 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                this->prologue();
                this->checkSlots(0x22A428u);
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        this->clear1864();
                        const uint32_t b = this->blend(0x22A45Cu);
                        this->play(0x22A488u, 0xE0Cu, 0xAu, b);
                        this->motionParams(0x22A4A4u, 5u, 0x23u, 0x3Du, 0u, 0xF0u);
                        this->em().timerC() = 0;
                        this->em().timer() = this->f32(k104);
                        this->nextStepInto(); // [fr]
                    }
                    this->yawTurn(0x22A4C4u, 0x22A4E8u, 0x22A500u, 0x22A518u, kTurn15);
                    if (this->moveMotion(0x22A524u))
                        this->nextStep();
                    this->nullSpeeds(0x22A54Cu, 0x22A558u);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->playFrom(0x22A568u, 0x22A594u, 0xE14u, 0u);
                        static constexpr int16_t kRounds[5] = {5, 6, 7, 7, 8}; // levels 1 .. 5 (any other: 5)
                        const uint32_t lv = this->level(0x22A5A0u) - 1u;
                        this->i16(k568) = kRounds[lv < 5u ? lv : 0u];
                        this->nextStepInto(); // [fr]
                    }
                    if (flt(9.0f, this->em().playerDist()))
                        this->yawTurn(0x22A624u, 0x22A648u, 0x22A660u, 0x22A678u, kTurn15);
                    if (this->u8(k1864) != 0u && this->i16(k568) >= 2)
                        this->i16(k568) = int16_t{1};
                    if (this->moveMotion(0x22A6A4u))
                    {
                        if (this->i16(k568) != 0)
                            this->u16(k568) = static_cast<uint16_t>(this->u16(k568) - 1u);
                        else
                            this->em().step() = uint8_t{4};
                    }
                    if (this->ckPlayer(0x22A6DCu, 0x22A6ECu))
                        this->em().step() = uint8_t{4};
                    this->call(fn::kNullRotation, 0x22A708u, {this->s()}, {1.0f});
                    this->u32(0x330u) = 0u;
                    this->u32(0x334u) = 0u;
                    this->f32(0x338u) = this->level(0x22A71Cu) == 5u ? 0.2f : 0.15f;
                    this->f32(0x338u) = fmul(this->f32(0x338u), this->em().speedRate());
                    this->call(kMoveByNull, 0x22A7CCu, {this->s()}, {this->em().timer(), 1.0f});
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        this->playFrom(0x22A7DCu, 0x22A808u, 0xE1Cu, 0u);
                        this->em().timerB() = 0;
                        this->f32(0x5D0u) = bitsToFloat(kFarBits);
                        this->f32(0x5D4u) = bitsToFloat(kFarBits);
                        this->f32(0x5D8u) = bitsToFloat(kFarBits);
                        this->u32(0x5B4u) = 99999u;
                        this->call(kInitPose, 0x22A838u, {this->s()});
                        this->nextStepInto(); // [fr]
                    }
                    if (this->moveMotion(0x22A84Cu))
                        this->call(kEndPose, 0x22A85Cu, {this->s()});
                    this->nullSpeeds(0x22A870u, 0x22A87Cu);
                }
                this->marks(0x22A884u);
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_0022A8D0: the turn of func_0022A3F8 with the render structs set up, a hold of +0x568 rounds (the yaw copy turns), the end
        // ================================================================================================================
        template <class Env>
        struct F22A8D0 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                this->prologue();
                this->checkSlots(0x22A900u);
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        this->clear1864();
                        this->playFrom(0x22A934u, 0x22A960u, 0x251Cu, 3u);
                        this->five(kRender, 0x22A97Cu, 0xAAu, 7u, 0u, 2u, 0u);
                        this->five(kParamsA, 0x22A998u, 0x28u, 0x1Cu, 0x3Eu, 0xFFFFFFFFu, 0u);
                        this->five(kParamsB, 0x22A9B4u, 0x3Cu, 0x1Bu, 0x3Eu, 0xFFFFFFFFu, 0u);
                        this->em().timerC() = 0;
                        this->em().timer() = this->f32(k104);
                        this->nextStepInto(); // [fr]
                    }
                    this->rushFlag();
                    this->yawTurn(0x22A9E4u, 0x22AA08u, 0x22AA20u, 0x22AA38u, kTurn15);
                    if (this->moveMotion(0x22AA44u))
                        this->nextStep();
                    this->nullSpeeds(0x22ABD4u, 0x22ABE0u);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        const uint32_t b = this->blend(0x22AA60u);
                        // the 7th argument of the start call is 1 here
                        this->call(fn::kMotionStart, 0x22AA8Cu,
                                   {this->s(), word(this->record(0x2524u)), word(this->record(0x2528u)), word(0u), word(b), word(1u)}, {0.0f});
                        static constexpr int16_t kRounds[5] = {1, 2, 2, 2, 3}; // levels 1 .. 5 (any other: 1)
                        const uint32_t lv = this->level(0x22AA98u) - 1u;
                        this->i16(k568) = kRounds[lv < 5u ? lv : 0u];
                        this->nextStepInto(); // [fr]
                    }
                    this->rushFlag();
                    this->yawTurn(0x22AB0Cu, 0x22AB30u, 0x22AB48u, 0x22AB60u, kTurn15);
                    if (this->moveMotion(0x22AB6Cu))
                    {
                        if (this->i16(k568) != 0)
                            this->u16(k568) = static_cast<uint16_t>(this->u16(k568) - 1u);
                        else
                            this->em().step() = uint8_t{4};
                    }
                    if (this->call(kCkPlSorry, 0x22ABA4u, {word(kEmManage)}) != 0u)
                        this->em().step() = uint8_t{4};
                    else if (this->call(kCkPlCatched, 0x22ABB4u, {word(kEmManage)}) != 0u)
                        this->em().step() = uint8_t{4};
                    this->nullSpeeds(0x22ABD4u, 0x22ABE0u);
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        this->playFrom(0x22ABF0u, 0x22AC1Cu, 0x252Cu, 0u);
                        this->five(kRender, 0x22AC38u, 0xAAu, 8u, 0u, 2u, 0u);
                        this->nextStepInto(); // [fr]
                    }
                    this->rushFlag();
                    if (this->moveMotion(0x22AC5Cu))
                        this->recover(0x22AC6Cu);
                    this->nullSpeeds(0x22AC80u, 0x22AC8Cu);
                }
                this->marks(0x22AC94u);
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_0022ACE0: a throw (held weapons released on mark 2), the motion by a roll and Gene's distance
        // ================================================================================================================
        template <class Env>
        struct F22ACE0 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            void run()
            {
                this->prologue();
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    const uint32_t b = this->blend(0x22AD38u);
                    uint32_t far = this->irand(0x22AD40u) & 1u;
                    if (flt(64.0f, this->em().playerDist()))
                        far = 0u;
                    if (flt(this->em().playerDist(), 16.0f))
                        far = 1u;
                    uint32_t recA, recB;
                    if (far != 0u)
                    {
                        recA = this->record(0xDD0u);
                        recB = this->record(0xDD4u);
                        if (this->level(0x22ADA4u) == 5u)
                            recB = this->record(0xDD4u);
                        this->em().stepArg() = uint8_t{1};
                    }
                    else
                    {
                        recA = this->record(0xDC4u);
                        recB = this->record(0xDC8u);
                        if (this->level(0x22ADE4u) == 5u)
                            recB = this->record(0xDCCu);
                        this->em().stepArg() = uint8_t{0};
                    }
                    this->startMotion(0x22AE20u, recA, recB, 3u, 0.0f, b);
                    this->em().timerA() = 0x64;
                    this->em().timerC() = 0;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->u32(0x16DCu) = 0x64u;
                    this->u32(0x16E0u) = 0x96u;
                    if (this->em().timerA() != 0)
                    {
                        this->countDown(this->em().timerA()); // [fr] countdown_v0a0
                        this->turnToPlayer(0x22AE5Cu, 0x22AE7Cu, kTurn30);
                    }
                    if (this->moveMotion(0x22AE84u))
                        this->recover(0x22AE94u);
                    this->nullSpeeds(0x22AEA8u, 0x22AEB4u);
                    if (this->seq(1u))
                        this->releaseA(0x22AED8u, 0x22AEE8u);
                    if (this->seq(2u))
                    {
                        if (this->em().stepArg() != 0)
                        {
                            this->call(kThrowHeld, 0x22AF10u, {this->s(), word(0u), word(0u)});
                            this->call(kThrowHeld, 0x22AF20u, {this->s(), word(1u), word(0u)});
                        }
                        else
                        {
                            this->call(kReleaseB, 0x22AF30u, {this->s(), word(0u)});
                            this->call(kReleaseB, 0x22AF3Cu, {this->s(), word(1u)});
                        }
                    }
                }
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_0022AF90: walk toward Gene by the yaw (step 1) until he is in the line of attack, then one motion (2 / 3)
        // ================================================================================================================
        template <class Env>
        struct F22AF90 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                this->u8(k186A) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        this->em().emFlags() = (this->em().emFlags() | 2) & static_cast<int32_t>(0xFFFF7FFFu);
                        this->playFrom(0x22B018u, 0x22B044u, 0xCF8u, 0xAu);
                        this->em().timerC() = 0;
                        this->nextStepInto(); // [fr]
                    }
                    const uint32_t from = this->em().pos();
                    const uint32_t pos = this->playerPos(0x22B05Cu);
                    this->call(kTurnDest, 0x22B080u, {word(from), word(pos)}, {this->f32(0x1670u), bitsToFloat(0x3F060A92u)});
                    const float goal = fadd(this->f0(), this->f32(0x1670u));
                    this->call(kAdjustTheta, 0x22B08Cu, {}, {goal});
                    const float dir = this->f0();
                    this->call(kTurnDestDir, 0x22B0ACu, {}, {this->f32(k104), dir, fmul(this->em().speedRate(), kTurn30)});
                    this->f32(k104) = fadd(this->f32(k104), this->f0());
                    this->moveMotion(0x22B0C0u);
                    this->nullSpeeds(0x22B0CCu, 0x22B0D8u);
                    const uint32_t gene = this->call(kGetPlayer, 0x22B0E0u, {});
                    if (static_cast<int16_t>(this->template mem<int16_t>(gene + 0x54Au)) <= 0)
                        return;
                    if (this->call(kCkPlCatched, 0x22B0F4u, {word(kEmManage)}) != 0u)
                        return;
                    const float dist = this->em().playerDist();
                    if (flt(9.0f, dist) && flt(dist, 400.0f) && fle(this->f32(0x1714u), 0.0f))
                    {
                        const uint32_t from2 = this->em().pos();
                        const uint32_t pos2 = this->playerPos(0x22B15Cu);
                        this->call(kTurnDest, 0x22B178u, {word(from2), word(pos2)}, {this->f32(k104), kPi});
                        const float turn = this->f0();
                        const float mag = flt(turn, 0.0f) ? -turn : turn;
                        if (flt(mag, bitsToFloat(0x3E860A92u)))
                            this->nextStep();
                    }
                    if (flt(this->em().playerDist(), 25.0f))
                    {
                        const uint32_t g2 = this->call(kGetPlayer, 0x22B1E0u, {});
                        const uint32_t theirs = this->template mem<uint32_t>(g2 + 0xF0u);
                        const uint32_t mine = this->em().pos();
                        const float dy = fsub(this->template mem<float>(mine + 4u), this->template mem<float>(theirs + 4u));
                        const float ady = flt(dy, 0.0f) ? -dy : dy;
                        if (flt(ady, 0.5f))
                            this->recover(0x22B230u);
                    }
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->playFrom(0x22B240u, 0x22B26Cu, 0xDBCu, 0xAu);
                        this->em().timerA() = 0x64;
                        this->nextStepInto(); // [fr]
                    }
                    if (this->moveMotion(0x22B288u))
                        this->em().step() = uint8_t{0};
                    this->nullSpeeds(0x22B2A4u, 0x22B2B0u);
                    if (this->seq(1u))
                        this->releaseA(0x22B2D4u, 0x22B2E4u);
                    if (this->seq(2u))
                    {
                        this->call(kReleaseB, 0x22B2FCu, {this->s(), word(0u)});
                        this->call(kReleaseB, 0x22B308u, {this->s(), word(1u)});
                    }
                }
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_0022B358: a walk toward a point (+0x16A0) in two speeds; the enemy numbers of one group start the second walk
        // and take its own records; a thrown-weapon check at the end
        // ================================================================================================================
        // The enemy numbers 0x21A .. 0x25A of the group (the same three jump tables 0x4388E0 / 0x438A10 / 0x438B20 of the original); out of range: not
        constexpr uint8_t kWalkGroup[0x41] = {1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                              0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1};
        template <class Env>
        struct F22B358 : Act<Env, 0x50u>
        {
            using B = Act<Env, 0x50u>;
            using B::B;
            bool inGroup() const
            {
                const uint32_t i = static_cast<uint32_t>(this->em().emNo()) - 0x21Au;
                return i < 0x41u && kWalkGroup[i] != 0u;
            }
            // a step that starts a walk motion: the group's records or the others'
            void startWalk(uint32_t raBlend, uint32_t raStart, uint32_t group, uint32_t other)
            {
                const uint32_t b = this->blend(raBlend);
                const uint32_t off = inGroup() ? group : other;
                this->startMotion(raStart, this->record(off), this->record(off + 4u), 3u, 0.0f, b);
                this->nextStepInto(); // [fr]
            }
            void walk(uint32_t raTurn, uint32_t raMove, uint32_t raRotation, uint32_t raSpeed)
            {
                this->u32(0x16DCu) = 0x64u;
                this->u32(0x16E0u) = 0x96u;
                this->em().emFlags() = this->em().emFlags() | 0x400;
                this->turnTo(raTurn, this->self + 0x16A0u, kTurn15);
                this->moveMotion(raMove);
                this->nullSpeeds(raRotation, raSpeed);
            }
            void run()
            {
                this->prologue();
                if (this->em().step() == 0u && inGroup())
                    this->em().step() = uint8_t{2};
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        this->playFrom(0x22B3F4u, 0x22B420u, 0xDDCu, 3u);
                        this->em().timerC() = 0;
                        this->nextStepInto(); // [fr]
                    }
                    this->u32(0x16DCu) = 0x64u;
                    this->u32(0x16E0u) = 0x96u;
                    this->turnTo(0x22B460u, this->self + 0x16A0u, kTurn15);
                    if (this->moveMotion(0x22B468u))
                        this->nextStep();
                    this->nullSpeeds(0x22B490u, 0x22B49Cu);
                    if (this->seq(1u))
                        this->releaseA(0x22B4C0u, 0x22B4D0u);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                        startWalk(0x22B4E0u, 0x22B548u, 0x152Cu, 0xDE4u);
                    walk(0x22B590u, 0x22B5A0u, 0x22B5ACu, 0x22B5B8u);
                    if (flt(this->em().playerDist(), 2.25f))
                        this->em().step() = uint8_t{4};
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                        startWalk(0x22B5E8u, 0x22B650u, 0x1534u, 0xDECu);
                    walk(0x22B698u, 0x22B6A8u, 0x22B6B4u, 0x22B6C0u);
                    if (flt(6.25f, this->em().playerDist()))
                        this->em().step() = uint8_t{2};
                }
                for (uint32_t i = 0; i < 2u; ++i)
                {
                    const uint32_t held = this->em().held()[i];
                    if (held != 0u && this->call(kTickSpent, 0x22B718u, {word(held)}) != 0u)
                    {
                        this->call(kThrowHeld, 0x22B72Cu, {this->s(), word(0u), word(1u)});
                        this->call(kThrowHeld, 0x22B73Cu, {this->s(), word(1u), word(1u)});
                        break;
                    }
                    backEdge(this->env);
                }
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_0022B9E0: a swing in three parts; +0x2F7 holds the turn off; mark 1 plays a hit sound once +0x600 has run out
        // ================================================================================================================
        template <class Env>
        struct F22B9E0 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->u8(k186A) = uint8_t{2};
                this->em().emFlags() = this->em().emFlags() | 0x400;
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        this->clear1864();
                        this->playFrom(0x22BA48u, 0x22BA74u, 0x2200u, 3u);
                        this->em().timerC() = 0;
                        this->i16(k56A) = int16_t{0};
                        this->nextStepInto(); // [fr]
                    }
                    if (this->em().stepArg() == 0u)
                        this->turnToPlayer(0x22BA9Cu, 0x22BABCu, kTurn30);
                    if (this->moveMotion(0x22BAC4u))
                        this->nextStep();
                    this->nullSpeeds(0x22BBB0u, 0x22BBBCu);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->clear1864();
                        this->playFrom(0x22BAE4u, 0x22BB10u, 0x2208u, 3u);
                        this->em().timer() = 0.0f;
                        this->u32(0x5F8u) = 1u;
                        this->i16(k568) = int16_t{1};
                        this->nextStepInto(); // [fr]
                    }
                    if (this->em().stepArg() == 0u)
                    {
                        const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
                        if (left != 0u)
                        {
                            this->em().timerA() = static_cast<int32_t>(left - 1u);
                            this->turnToPlayer(0x22BB4Cu, 0x22BB6Cu, bitsToFloat(0x3D490FDBu));
                        }
                    }
                    if (this->moveMotion(0x22BB74u))
                    {
                        const uint32_t n = static_cast<uint32_t>(this->u16(k568)) - 1u;
                        this->u16(k568) = static_cast<uint16_t>(n);
                        if (static_cast<int32_t>(n << 16) <= 0)
                            this->nextStep();
                    }
                    this->nullSpeeds(0x22BBB0u, 0x22BBBCu);
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        this->clear1864();
                        this->playFrom(0x22BBD0u, 0x22BBFCu, 0x2210u, 3u);
                        this->nextStepInto(); // [fr]
                    }
                    if (this->moveMotion(0x22BC10u))
                    {
                        const uint8_t arg = this->em().stepArg();
                        this->u8(0x2F5u) = uint8_t{0x6B};
                        this->em().stepArg() = arg;
                        this->u8(0x2F4u) = uint8_t{0};
                        this->em().step() = uint8_t{0};
                    }
                    this->nullSpeeds(0x22BC40u, 0x22BC4Cu);
                }
                const float wait = this->em().timer();
                if (flt(0.0f, wait))
                    this->em().timer() = fsub(wait, this->em().speedRate());
                else if (this->seq(1u))
                {
                    this->call(kSeHit, 0x22BC90u, {this->s(), word(6u), word(0u)});
                    this->em().timer() = 3.0f;
                    this->sound(0x22BCC4u, 1u, 0x22u);
                }
                if (this->seq(3u))
                    this->em().timerC() = 1;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };

        // ================================================================================================================
        // func_0022BD10: a combo of up to 4 swings (+0x568 left, by level and a roll, at most +0x1869), then the finish
        // ================================================================================================================
        template <class Env>
        struct F22BD10 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            // a start: the roll for +0x2F7, the records (the second by level 5), the motion
            void swing(uint32_t raBlend, uint32_t raRoll, uint32_t raLevel, uint32_t raStart, uint32_t offset)
            {
                this->clear1864();
                const uint32_t b = this->blend(raBlend);
                this->em().stepArg() = static_cast<uint8_t>(this->irand(raRoll) & 1u);
                const uint32_t recA = this->record(offset);
                uint32_t recB = this->record(offset + 4u);
                if (this->level(raLevel) == 5u)
                    recB = this->record(offset + 8u);
                this->startMotion(raStart, recA, recB, 3u, 0.0f, b);
            }
            void run()
            {
                this->u8(k186A) = uint8_t{2};
                this->em().emFlags() = this->em().emFlags() | 0x400;
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        swing(0x22BD88u, 0x22BD90u, 0x22BDBCu, 0x22BDF4u, 0x2330u);
                        this->em().timerC() = 0;
                        this->em().timer2() = 35.0f;
                        this->em().timerA() = 1;
                        this->i16(k568) = int16_t{1};
                        const uint32_t lv = this->level(0x22BE18u);
                        switch (lv)
                        {
                        case 2u:
                            this->i16(k568) = int16_t{2};
                            if ((this->irand(0x22BE68u) & 1u) != 0u)
                                this->i16(k568) = int16_t{3};
                            break;
                        case 3u:
                        case 4u:
                            this->i16(k568) = int16_t{2};
                            if ((this->irand(0x22BE88u) & 1u) != 0u)
                                this->i16(k568) = int16_t{4};
                            break;
                        case 5u:
                            this->i16(k568) = int16_t{4};
                            break;
                        default:
                            if ((this->irand(0x22BE48u) & 1u) != 0u)
                                this->i16(k568) = int16_t{2};
                            break;
                        }
                        const int32_t cap = static_cast<int8_t>(this->u8(k1869));
                        if (cap < static_cast<int32_t>(this->i16(k568)))
                            this->i16(k568) = static_cast<int16_t>(cap);
                        this->nextStepInto(); // [fr]
                    }
                    this->rushFlag();
                    this->turnToPlayer(0x22BEDCu, 0x22BEFCu, kTurn30);
                    if (this->moveMotion(0x22BF04u))
                        this->em().step() = uint8_t{2};
                    this->nullSpeeds(0x22C058u, 0x22C064u);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        swing(0x22BF20u, 0x22BF28u, 0x22BF50u, 0x22BF88u, 0x233Cu);
                        this->em().timerC() = 0;
                        this->em().timerA() = 1;
                        this->sound(0x22BFBCu, 1u, 0x23u);
                        this->countDown(this->u16(k568)); // [fr] countdown_v1
                        if (static_cast<int32_t>(static_cast<int8_t>(this->u8(k1869))) > 0)
                        {
                            const uint32_t weapon = this->call(kFindWeapon, 0x22BFDCu, {this->s(), word(0x36Au)});
                            if (weapon != 0u)
                                this->call(kGiveWeapon, 0x22BFECu, {this->s(), word(weapon)});
                        }
                        this->nextStepInto(); // [fr]
                    }
                    this->turnToPlayer(0x22C000u, 0x22C020u, kTurn30);
                    if (this->moveMotion(0x22C028u))
                        this->em().step() = this->i16(k568) > 0 ? uint8_t{2} : uint8_t{4};
                    this->nullSpeeds(0x22C058u, 0x22C064u);
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        swing(0x22C078u, 0x22C080u, 0x22C0A8u, 0x22C0E0u, 0x2348u);
                        this->nextStepInto(); // [fr]
                    }
                    this->turnToPlayer(0x22C0F4u, 0x22C114u, kTurn30);
                    if (this->moveMotion(0x22C11Cu))
                        this->recover(0x22C12Cu);
                    this->nullSpeeds(0x22C140u, 0x22C14Cu);
                }
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_0022C1A8: one swing with a charge window (+0x604, 35 updates of the rush flag) and a weapon pick-up on mark 1
        // ================================================================================================================
        template <class Env>
        struct F22C1A8 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            void run()
            {
                this->u8(k186A) = uint8_t{2};
                this->em().emFlags() = this->em().emFlags() | 0x400;
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->clear1864();
                    const uint32_t b = this->blend(0x22C210u);
                    this->em().stepArg() = static_cast<uint8_t>(this->irand(0x22C218u) & 1u);
                    const uint32_t recA = this->record(0x22E0u);
                    uint32_t recB = this->record(0x22E4u);
                    if (this->level(0x22C240u) == 5u)
                        recB = this->record(0x22E8u);
                    this->startMotion(0x22C278u, recA, recB, 3u, 0.0f, b);
                    this->em().timerA() = 1;
                    this->em().timer2() = 35.0f;
                    this->nextStepInto(); // [fr]
                    this->em().timerC() = 0;
                }
                if (step <= 1u)
                {
                    if (flt(0.0f, this->em().timer2()))
                    {
                        this->em().timer2() = fsub(this->em().timer2(), this->em().speedRate());
                        this->rushFlag();
                    }
                    this->turnToPlayer(0x22C2D8u, 0x22C2F8u, kTurn30);
                    if (this->moveMotion(0x22C300u))
                        this->recover(0x22C310u);
                    this->nullSpeeds(0x22C324u, 0x22C330u);
                }
                if (this->seq(1u))
                {
                    if (this->em().timerA() != 0)
                    {
                        this->em().timerA() = 0;
                        uint32_t r;
                        if (this->em().emNo() == 0x276)
                            r = this->call(kFindWeapon, 0x22C364u, {this->s(), word(0x373u)});
                        else
                            r = this->call(kFindWeapon, 0x22C378u, {this->s(), word(0x36Bu)});
                        if (r != 0u)
                        {
                            this->call(kHoldWeapon, 0x22C388u, {this->s(), word(r)});
                            this->em().emFlags2() = this->em().emFlags2() | 0x10000u;
                        }
                    }
                }
                else
                    this->em().timerA() = 1;
                this->attackEnds();
            }
        };

        // ================================================================================================================
        // func_0022C3F8: the two-enemy hand-over (the Obj293 flags in D_005864F0): one walks to a spot, the other turns toward him, then
        // the hand-over turn motions; the partner's mode / phase (+0x2F4 / +0x2F5) is tested as one 64 bit word
        // ================================================================================================================
        template <class Env>
        struct F22C3F8 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            uint32_t manage(uint32_t offset) const { return this->template mem<uint32_t>(kEmManage + offset); }
            uint8_t manageByte(uint32_t offset) const { return this->template mem<uint8_t>(kEmManage + offset); }
            // the partner's end: the hand-over flags cleared, the recovery
            void giveUp()
            {
                this->call(kClearBytes, 0x22C78Cu, {word(kEmManage)});
                this->recover(0x22C794u);
            }
            // the pair of records at offset, started with no blend
            void startPlain(uint32_t ra, uint32_t offset, uint32_t n)
            {
                this->startMotion(ra, this->record(offset), this->record(offset + 4u), n, 0.0f, 0u);
            }
            void turnToPartner(uint32_t s2, uint32_t ra)
            {
                if (s2 != 0u)
                    this->turnTo(ra, this->template mem<uint32_t>(s2 + 0xF0u), kTurn30);
            }
            void nullsAndTimer()
            {
                this->em().timer() = fsub(this->em().timer(), this->em().speedRate());
            }
            // the marks (a motion param call and the marks) of the last steps
            void markStep(uint32_t raParams, uint32_t raMarks)
            {
                if (this->seq(1u))
                {
                    this->motionParams(raParams, 0x28u, 0u, 0x3Fu, 0xFFFFFFFFu, 0u);
                    this->marks(raMarks);
                }
            }
            void run()
            {
                this->em().emFlags2() = this->em().emFlags2() | 4u;
                const uint32_t s2 = this->em().emNo() == 0x214 ? manage(0x564u) : manage(0x560u);
                if (this->em().step() == 0xBu && manageByte(0x5A2u) != 0u)
                    this->stepInto(0xC); // [fr]
                bool partnerIdle = false; // the partner stands in mode 0x3C, phase 0
                if (s2 != 0u)
                    partnerIdle = (static_cast<uint64_t>(this->template mem<int64_t>(s2 + 0x2F0u)) & 0xFFFF00000000ull) == 0x3C0000000000ull;
                const uint32_t step = this->em().step();
                bool toTail = true; // false: left through the hand-over's return
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        this->clear1864();
                        this->startMotion(0x22C504u, this->record(0x10C0u), this->record(0x10C8u), 0xAu, 0.0f, 0u);
                        const uint32_t base = this->call(fn::kSeBase, 0x22C514u, {this->s()});
                        this->sound(0x22C540u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xAu))));
                        this->em().timer() = 150.0f;
                        this->nextStepInto(); // [fr]
                    }
                    this->turnTo(0x22C584u, this->self + 0x580u, kTurn30);
                    this->moveMotion(0x22C58Cu);
                    this->nullSpeeds(0x22C598u, 0x22C5A4u);
                    this->call(kMagnitudeXZ, 0x22C5B0u, {word(this->self + 0x580u), word(this->em().pos())});
                    if (flt(this->f0(), 1.0f))
                        this->nextStep();
                    nullsAndTimer();
                    if (s2 == 0u || fle(this->em().timer(), 0.0f))
                        giveUp();
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        startPlain(0x22C62Cu, 0x1A98u, 0xAu);
                        if (this->em().emNo() == 0x214)
                            this->call(kOrByte5A3, 0x22C644u, {word(kEmManage), word(1u)});
                        else
                            this->call(kOrByte5A3, 0x22C654u, {word(kEmManage), word(2u)});
                        this->em().timer() = 90.0f;
                        this->nextStepInto(); // [fr]
                    }
                    turnToPartner(s2, 0x22C694u);
                    this->moveMotion(0x22C6A4u);
                    this->nullSpeeds(0x22C6B0u, 0x22C6BCu);
                    nullsAndTimer();
                    if (s2 == 0u || fle(this->em().timer(), 0.0f))
                        giveUp();
                    else if (manageByte(0x5A0u) != 0u)
                        this->nextStep();
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        this->em().timer() = this->level(0x22C6FCu) == 5u ? 16.0f : 45.0f;
                        this->nextStepInto(); // [fr]
                    }
                    turnToPartner(s2, 0x22C754u);
                    this->moveMotion(0x22C764u);
                    this->nullSpeeds(0x22C770u, 0x22C77Cu);
                    if (s2 != 0u)
                    {
                        nullsAndTimer();
                        if (fle(this->em().timer(), 0.0f))
                            this->nextStep();
                    }
                    else
                        giveUp();
                }
                else if (step <= 7u)
                {
                    if (step == 6u)
                    {
                        if (this->em().emNo() == 0x214)
                            this->call(kOrByte5A4, 0x22C7D8u, {word(kEmManage), word(1u)});
                        else
                            this->call(kOrByte5A4, 0x22C7E8u, {word(kEmManage), word(2u)});
                        startPlain(0x22C814u, 0x1AA0u, 3u);
                        this->nextStepInto(); // [fr]
                    }
                    if (this->moveMotion(0x22C828u))
                        this->recover(0x22C838u);
                    this->nullSpeeds(0x22C84Cu, 0x22C858u);
                    if (manageByte(0x5A1u) != 0u)
                        this->nextStep();
                }
                else if (step <= 11u)
                {
                    if (step <= 9u)
                    {
                        if (step == 8u)
                        {
                            startPlain(0x22C8A4u, 0x1AB0u, 0u);
                            this->nextStepInto(); // [fr]
                        }
                        if (this->moveMotion(0x22C8B8u))
                            this->nextStep();
                        this->nullSpeeds(0x22C8E0u, 0x22C8ECu);
                    }
                    else
                    {
                        if (step == 10u)
                        {
                            startPlain(0x22C920u, 0x1AC0u, 0u);
                            this->em().timer2() = 1.0f;
                            this->nextStepInto(); // [fr]
                        }
                        float acc = fadd(this->em().timer2(), fmul(this->em().speedRate(), bitsToFloat(0x3CA3D70Au)));
                        this->em().timer2() = acc;
                        if (flt(2.0f, acc))
                            this->em().timer2() = 2.0f;
                        const float partnerRate = this->template mem<float>(s2 + 0x5A8u);
                        this->call(kMotionStep, 0x22C98Cu, {this->s()}, {fmul(partnerRate, this->em().timer2())});
                        this->moveMotion(0x22C994u);
                        this->nullSpeeds(0x22C9A0u, 0x22C9ACu);
                        if (fle(2.0f, this->em().timer2()))
                        {
                            this->call(kAdjustTheta, 0x22C9D8u, {}, {fadd(this->f32(k104), kPi)});
                            const float theta = this->f0();
                            const uint32_t from = this->em().pos();
                            const uint32_t pos = this->playerPos(0x22C9E4u);
                            this->call(kTurnDest, 0x22C9F8u, {word(from), word(pos)}, {theta, kPi});
                            const float turn = this->f0();
                            if ((this->irand(0x22CA00u) & 1u) != 0u && flt(bitsToFloat(0xBF490FDBu), turn) && flt(turn, bitsToFloat(0xBE860A92u)))
                            {
                                this->call(kOrByte5A5, 0x22CA54u, {word(kEmManage)});
                                this->call(kAdjustTheta, 0x22CA5Cu, {}, {fadd(theta, turn)});
                                this->template mem<float>(kEmManage + 0x59Cu) = this->f0();
                            }
                        }
                    }
                    markStep(0x22CA88u, 0x22CA90u);
                    if (!partnerIdle)
                    {
                        this->em().step() = uint8_t{0};
                        this->u8(0x2F4u) = uint8_t{1};
                        this->u8(0x2F5u) = uint8_t{0x11};
                        this->em().stepArg() = uint8_t{0};
                        toTail = false;
                    }
                }
                else if (step <= 13u)
                {
                    if (step == 12u)
                    {
                        this->f32(k104) = fadd(this->template mem<float>(kEmManage + 0x59Cu), kPi);
                        this->call(kAdjustTheta, 0x22CAD8u, {}, {this->f32(k104)});
                        this->f32(k104) = this->f0();
                        startPlain(0x22CB08u, 0x1AD0u, 0u);
                        this->nextStepInto(); // [fr]
                    }
                    if (this->moveMotion(0x22CB1Cu))
                        this->recover(0x22CB2Cu);
                    this->nullSpeeds(0x22CB40u, 0x22CB4Cu);
                    markStep(0x22CB74u, 0x22CB7Cu);
                }
                if (toTail && this->seq(0x20u))
                    this->call(kSetActive, 0x22CB9Cu, {word(kSolidManage), this->s(), word(0u)});
            }
        };
    }

    // Family "em_acts" (KAMITE_NATIVE_OFF=em_acts: the recompiled functions with their hooks).
    void registerActCNatives()
    {
        add<F22A258>("func_0022A258", 0x22A258u, 0x1A0u);
        add<F2282B8>("func_002282B8", 0x2282B8u, 0x210u);
        add<F2284C8>("func_002284C8", 0x2284C8u, 0x4F0u);
        add<F2289B8>("func_002289B8", 0x2289B8u, 0x460u);
        add<F228E18>("func_00228E18", 0x228E18u, 0x450u);
        add<F229268>("func_00229268", 0x229268u, 0x278u);
        add<F22B790>("func_0022B790", 0x22B790u, 0x250u);
        add<F229D08>("func_00229D08", 0x229D08u, 0x550u);
        add<F22A3F8>("func_0022A3F8", 0x22A3F8u, 0x4D8u);
        add<F22A8D0>("func_0022A8D0", 0x22A8D0u, 0x410u);
        add<F22ACE0>("func_0022ACE0", 0x22ACE0u, 0x2B0u);
        add<F22AF90>("func_0022AF90", 0x22AF90u, 0x3C8u);
        add<F22B358>("func_0022B358", 0x22B358u, 0x438u);
        add<F22B9E0>("func_0022B9E0", 0x22B9E0u, 0x330u);
        add<F22BD10>("func_0022BD10", 0x22BD10u, 0x498u);
        add<F22C1A8>("func_0022C1A8", 0x22C1A8u, 0x250u);
        add<F22C3F8>("func_0022C3F8", 0x22C3F8u, 0x7D0u);
    }
}
