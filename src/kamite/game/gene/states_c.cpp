// Gene's mode 0 states in 0x100CE0..0x110100, native (Native 60 FPS, family "gene_states"; the decomp's src/cod/*.c, named below): the
// state dispatcher, the sub-screen and run states, the dodges, the charged and counted attacks. Every function is a step switch whose
// cases run on into the next one; the step stores that do are marked nextStepInto() (the step hold).
//
// Frame-rate lines are marked [fr] (kamite/game/handler.h has each rule and the hook it stands for). At 30 they are the decomp's.

#include "kamite/game/handler.h"

#include <cmath>
#include <type_traits>

namespace kamite::game::gene
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names).
        constexpr uint32_t kSetActive = 0x1351D8u;      // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kSetMotionStep = 0x158288u;  // SetMotionStep(self, f12)
        constexpr uint32_t kPlayMotion = 0x2A8578u;     // func_002A8578(obj, start, end, blend, f12, 0, 0)
        constexpr uint32_t kMoveMotion = 0x157C18u;     // moveMotion(self): nonzero at the motion's end
        constexpr uint32_t kNullRotation = 0x14F9F0u;   // cObjBase_addNullSpeed_Rotation(self, f12)
        constexpr uint32_t kNullSpeed = 0x14F928u;      // cObjBase_addNullSpeed(self, f12)
        constexpr uint32_t kClearTarget = 0x124E58u;    // Obj0000_Clear_Fields_640_648_124E58(self)
        constexpr uint32_t kClearMotionCam = 0x124F60u; // pl00_clearMotionCam(self, a, b)
        constexpr uint32_t kHeatSwitch = 0x123938u;     // func_00123938(self, n): nonzero ends the state
        constexpr uint32_t kLookSpeed = 0x124E68u;      // InvokeVirtualAtField214AndForward_124E68(self, f12)
        constexpr uint32_t kAdjustTheta = 0x1F7D48u;    // Adjust_theta(f12)
        constexpr uint32_t kTurnDestDir = 0x2DA1F8u;    // Turn_dest_dir(f12, f13, f14)
        constexpr uint32_t kCalcNullPart = 0x14A2B0u;   // cModel_calcNullPart(self)
        constexpr uint32_t kAddNullDir = 0x2DA9E0u;     // Add_nullspeedDir(self, f12)
        constexpr uint32_t kStartJump = 0x12BFB8u;      // cEm00_startJumpSetup(self)
        constexpr uint32_t kSeCall = 0x2CBA48u;         // cSnd_SeCall_2CBA48(&D_005FEE00, bank, id, owner, 0, 0, 0, 0)
        constexpr uint32_t kHurtAll = 0x12C348u;        // func_0012C348(self, n)
        constexpr uint32_t kIrand = 0x31CFE0u;          // irand()
        constexpr uint32_t kFRand = 0x31D020u;          // fRand1_1(): f0 in -1 .. 1
        constexpr uint32_t kApplyMatrix = 0x30A2B0u;    // sceVu0ApplyMatrix(out, mtx, in)
        constexpr uint32_t kSetEffect = 0x306528u;      // SetEffect(0, id, owner, 0, -1, -1)
        constexpr uint32_t kCatchTarget = 0x124540u;    // pl00_catchTarget(self, n)
        constexpr uint32_t kStopMove = 0x1268F0u;       // func_001268F0(self)
        constexpr uint32_t kSeStop = 0x2CBBA0u;         // cSnd_SeStop(&D_005FEE00, handle)
        constexpr uint32_t kAddLevelPoint = 0x1FA280u;  // cCoreSave_addGameLevelPoint(&D_00569B70, n)
        constexpr uint32_t kNearCollision = 0x2B8E10u;  // cCollisionManager_checkNearCollision(&D_005E8040, 2, &pos, f12 radius)
        constexpr uint32_t kAddComboHit = 0x129430u;    // pl00_addComboHit(self)
        constexpr uint32_t kSetFieldsA = 0x10A408u;     // Obj0000_Set_Fields_1668_1660_1670_1678_1680_10A408(self, n, a, b, 0, c)
        constexpr uint32_t kSetFieldsB = 0x10A420u;     // Obj0000_Set_Fields_166C_1664_1674_167C_Short_1682_10A420(self, n, a, b, 0, c)
        constexpr uint32_t kIsPlaying = 0x10B2E8u;      // func_0010B2E8(self, 0)
        constexpr uint32_t kMagnitudeSqXZ = 0x1F7EB0u;  // capVu0MagnitudeSqXZ(a, b)
        constexpr uint32_t kTail = 0x10A438u;           // func_0010A438(self)
        constexpr uint32_t kMagnitudeXZ = 0x1F7E80u;    // capVu0MagnitudeXZ(a, b)
        constexpr uint32_t kGetPlayer = 0x2DB6B0u;      // Getplayer()
        constexpr uint32_t kKillEffect = 0x306200u;     // KillEffect(owner, 2, 2)
        constexpr uint32_t kInitRender = 0x2A8608u;     // InitRenderStruct_2A8608(self, 0, 0x31, 2, 2, 0)
        constexpr uint32_t kSetSlotWait = 0x292030u;    // cEmManage_SetSlotWait(&D_005864F0, 2)
        constexpr uint32_t kSetBigHitWait = 0x292EF0u;  // cEmManage_SetBigHitEffWait(&D_005864F0, 2)
        constexpr uint32_t kSetSpeedRate = 0x292F38u;   // cEmManage_SetSpeedRate(&D_005864F0, f12)
        constexpr uint32_t kUseGodItem = 0x1FAC00u;     // cCoreSave_useGodItem(&D_00569B70)
        constexpr uint32_t kFaceMotion = 0x124EC0u;     // func_00124EC0(self)
        constexpr uint32_t kHeldDrop = 0x129578u;       // func_00129578(self)
        constexpr uint32_t kHeldDone = 0x129630u;       // func_00129630(self)
        constexpr uint32_t kSetEffectPos = 0x306838u;   // SetEffectPos(0, id, 0, &pos, f12 scale, -1)

        constexpr uint32_t kCollision = 0x462FC0u, kSound = 0x5FEE00u, kCoreSave = 0x569B70u, kCollisionMgr = 0x5E8040u, kEmManage = 0x5864F0u;
        constexpr uint32_t kObjectSize = 0x1688u;

        // Gene's fields (pl00; the decomp's unkNNN).
        constexpr uint32_t kPack = 0x304u;       // the motion pack
        constexpr uint32_t kFlags = 0x15F4u;
        constexpr uint32_t kPartner = 0x6A0u;    // the object that runs with him (a second motion)
        constexpr uint32_t kRunSpeed = 0x15F0u;  // float

        // Common steps of a Gene state.
        template <class Env>
        struct Gs : Handler<Env>
        {
            using H = Handler<Env>;
            using H::obj, H::s, H::self, H::env, H::call, H::f0;
            static constexpr uint32_t kSize = kObjectSize; // the object's bytes the state touches

            Gs(Env &e, R5900Context *c, uint32_t frame) : H(e, c, frame) {}

            // the object's fields by size, and memory by address
            view::Field<Env, int8_t> I8(uint32_t o) const { return this->template field<int8_t>(o); }
            view::Field<Env, uint8_t> U8(uint32_t o) const { return this->template field<uint8_t>(o); }
            view::Field<Env, int16_t> I16(uint32_t o) const { return this->template field<int16_t>(o); }
            view::Field<Env, uint16_t> U16(uint32_t o) const { return this->template field<uint16_t>(o); }
            view::Field<Env, int32_t> I32(uint32_t o) const { return this->template field<int32_t>(o); }
            view::Field<Env, uint32_t> U32(uint32_t o) const { return this->template field<uint32_t>(o); }
            view::Field<Env, float> F32(uint32_t o) const { return this->template field<float>(o); }
            uint32_t rdU32(uint32_t a) const { return this->template mem<uint32_t>(a); }
            float rdF(uint32_t a) const { return this->template mem<float>(a); }

            uint32_t pack() const { return U32(kPack); }
            // the pack's record at `offset`: an offset from the pack, as an address
            uint32_t rec(uint32_t offset) const
            {
                const uint32_t p = pack();
                return rdU32(p + offset) + p;
            }
            void play(Arg who, uint32_t start, uint32_t end, uint32_t blend, uint32_t ra, float f12 = 0.0f)
            {
                call(kPlayMotion, ra, {who, word(start), word(end), word(blend), word(0u), word(0u)}, {f12});
            }
            // func_002A8578(self, pack records `first` / `second`, blend)
            void playRec(uint32_t first, uint32_t second, uint32_t blend, uint32_t ra)
            {
                const uint32_t p = pack();
                play(s(), rdU32(p + first) + p, rdU32(p + second) + p, blend, ra);
            }
            void clearCombo() const
            {
                I16(0x5E0u) = int16_t{0}; // comboSlot, comboSet
                I16(0x5E2u) = int16_t{0};
            }
            void setActive(uint32_t ra) { call(kSetActive, ra, {word(kCollision), s(), word(0u)}); }
            void motionStep(float rate, uint32_t ra) { call(kSetMotionStep, ra, {s()}, {rate}); }
            uint32_t moveMotion(uint32_t ra) { return call(kMoveMotion, ra, {s()}); }
            void nullSpeeds(uint32_t raRotation, uint32_t raSpeed)
            {
                call(kNullRotation, raRotation, {s()}, {1.0f});
                call(kNullSpeed, raSpeed, {s()}, {1.0f});
            }
            void clearCam(uint32_t ra, uint32_t a = 0u, uint32_t b = 0u) { call(kClearMotionCam, ra, {s(), word(a), word(b)}); }
            // the bytes mode / phase / step / stepArg, written one by one as the decomp does
            void clearBytes() const
            {
                U8(0x2F4u) = uint8_t{0};
                U8(0x2F5u) = uint8_t{0};
                U8(0x2F6u) = uint8_t{0};
                U8(0x2F7u) = uint8_t{0};
            }
            void sound(uint32_t id, uint32_t ra) { call(kSeCall, ra, {word(kSound), word(0u), word(id), s(), word(0u), word(0u), word(0u), word(0u)}); }
            void setEffect(uint32_t id, uint32_t ra) { call(kSetEffect, ra, {word(0u), word(id), s(), word(0u), word(0xFFFFFFFFu), word(0xFFFFFFFFu)}); }
            void catchTarget(uint32_t ra, uint32_t n = 5u) { call(kCatchTarget, ra, {s(), word(n)}); }
            // func_002A8578(self, start, end, blend, f12, t0, 0)
            void playWith(uint32_t start, uint32_t end, uint32_t blend, float f12, uint32_t t0, uint32_t ra)
            {
                call(kPlayMotion, ra, {s(), word(start), word(end), word(blend), word(t0), word(0u)}, {f12});
            }
            void setFields(uint32_t n, uint32_t a, uint32_t b, uint32_t c, uint32_t raA, uint32_t raB)
            {
                call(kSetFieldsA, raA, {s(), word(n), word(a), word(b), word(0u), word(c)});
                call(kSetFieldsB, raB, {s(), word(n), word(a), word(b), word(0u), word(c)});
            }
            // The held enemy's point: its virtual function at vtable + 0x68 {delta, index, function}, called on enemy + delta (a pointer to a vector).
            uint32_t enemyPoint(uint32_t enemy, uint32_t ra)
            {
                const uint32_t vt = rdU32(enemy + 0x214u);
                const int32_t delta = this->template mem<int16_t>(vt + 0x68u);
                const uint32_t fn = rdU32(vt + 0x6Cu);
                ee::setLow64(this->ctx, ee::a0, word(enemy + static_cast<uint32_t>(delta)).v);
                this->env.callGuest(this->ctx, fn, kamite::native::Ra{ra}, true, 1, 0);
                return ee::u32(this->ctx, ee::v0);
            }
            // Gene's distance to the held enemy's point: the callee at `fn` (capVu0MagnitudeXZ / SqXZ) -> f0
            float distanceTo(uint32_t enemy, uint32_t fn, uint32_t raPoint, uint32_t raDistance)
            {
                const uint32_t pos = U32(0xF0u);
                const uint32_t there = enemyPoint(enemy, raPoint);
                call(fn, raDistance, {word(pos), word(there)});
                return f0();
            }
            // A float step taken at the 30 FPS frame's first update only (km_fps60_charge_sub_f1, _charge_add_f2f0: the hooks' plain operators)
            float subParity(float a, float b) const { return rate::k() > 1u ? (this->held() ? a : a - b) : fsub(a, b); }
            float addParity(float a, float b) const { return rate::k() > 1u ? (this->held() ? a : a + b) : fadd(a, b); }
            // z += v; v x= r a frame, at k x the rate (km_fps60_lunge_add_*, km_fps60_mul_root_*: v / (1 + sqrt r) and v x sqrt r)
            static float lungeAdd(float z, float v, float r)
            {
                return rate::k() > 1u ? z + v / rate::geomSum(r > 0.0f ? rate::root(r) : 0.0f) : fadd(z, v);
            }
            static float rootMul(float v, float r) { return rate::k() > 1u ? v * rate::root(r) : fmul(v, r); }
            uint32_t heat(uint32_t n, uint32_t ra) { return call(kHeatSwitch, ra, {s(), word(n)}); }
            void orFlag(uint32_t offset, uint32_t bits) const { U32(offset) = U32(offset) | bits; }
        };

#define GS_USING                                                                                                                         \
    using G = Gs<Env>;                                                                                                                   \
    using G::obj, G::s, G::self, G::call, G::I8, G::U8, G::I16, G::U16, G::I32, G::U32, G::F32, G::rdU32, G::rdF, G::pack, G::rec,    \
        G::play, G::playRec, G::clearCombo, G::setActive, G::motionStep, G::moveMotion, G::nullSpeeds, G::clearCam, G::clearBytes,       \
        G::heat, G::enemyPoint, G::distanceTo, G::subParity, G::addParity, G::lungeAdd, G::rootMul, G::sound, G::setEffect, G::catchTarget, G::playWith, G::setFields, G::orFlag, G::f0

        // ---------------------------------------------------------------------------------------------------------------
        // StepPlayerSubscreenMode_10B780 (cod/00107ec8.c): mode 5, the sub-screen: plays a pack record (0x28 / 0x2C) and waits for its end.
        template <class Env>
        struct Subscreen10B780 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x20u;
            explicit Subscreen10B780(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                setActive(0x10B7B0u);
                orFlag(kFlags, 0x2000u);
                obj().speedRate() = 1.0f;
                motionStep(1.0f, 0x10B7D4u);
                const uint32_t st = obj().step();
                switch (st)
                {
                case 0:
                    playRec(0x28u, 0x2Cu, 0xAu, 0x10B83Cu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    moveMotion(0x10B850u);
                    break;
                case 2:
                    this->stepInto(static_cast<uint8_t>(st + 1u)); // [fr]
                    [[fallthrough]];
                case 3:
                    if (moveMotion(0x10B864u) != 0u)
                        obj().step() = uint8_t{0};
                    break;
                default:
                    break;
                }
                obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 0x404u);
            }
        };

        // func_0010CB10 (cod/00102de8.c): the dodge's recovery: plays a pack record pair (0x7C / 0x80, with a partner 0x39C / 0x3A0 -> 0x3A4 / 0x3A8).
        template <class Env>
        struct Recover10CB10 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Recover10CB10(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                if (obj().hp() <= 0)
                    obj().hp() = int16_t{1};
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    call(kClearTarget, 0x10CB64u, {s()});
                    const uint32_t t0 = pack();
                    uint32_t p1 = rdU32(t0 + 0x7Cu) + t0, p2 = rdU32(t0 + 0x80u) + t0;
                    const uint32_t partner = U32(kPartner);
                    if (partner != 0u)
                    {
                        play(word(partner), rdU32(t0 + 0x39Cu) + t0, rdU32(t0 + 0x3A0u) + t0, 5u, 0x10CBA4u);
                        p1 = rec(0x3A4u);
                        p2 = rec(0x3A8u);
                    }
                    play(s(), p1, p2, 5u, 0x10CBD0u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    F32(kRunSpeed) = rdF(0x3BD488u);
                    if (moveMotion(0x10CBF0u) != 0u)
                    {
                        clearCam(0x10CC04u, 1u, 0u);
                        clearBytes();
                    }
                    nullSpeeds(0x10CC28u, 0x10CC34u);
                    heat(1u, 0x10CC40u);
                    break;
                default:
                    break;
                }
            }
        };

        // UpdateStatePhase2F6_10CC58 (cod/0010cc58.c): the dodge: a 16 frame look at the lock target while the motion runs.
        template <class Env>
        struct Dodge10CC58 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x20u;
            explicit Dodge10CC58(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    playRec(0x220u, 0x278u, 3u, 0x10CCB8u);
                    I32(0x15B0u) = 0x10;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                {
                    const uint32_t n = this->exactLoad(0x15B0u); // [fr]
                    F32(kRunSpeed) = rdF(0x3BD48Cu);
                    if (n != 0u)
                    {
                        I32(0x15B0u) = static_cast<int32_t>(n - 1u);
                        call(kLookSpeed, 0x10CCFCu, {s()}, {0.19634954f});
                    }
                    if (moveMotion(0x10CD04u) != 0u)
                        clearBytes();
                    break;
                }
                default:
                    break;
                }
                heat(1u, 0x10CD24u);
            }
        };

        // func_0010B9C0 (cod/0010b9c0.c): the sub-screen's crouch: plays 0x28 / 0x2C, then 0x94C / 0x950 (a spark at the markers seqFlags & 3,
        // once), then one of three pack pairs picked by irand() % 3.
        template <class Env>
        struct Crouch10B9C0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x40u;
            explicit Crouch10B9C0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void spark()
            {
                this->setLocalVec(0u, 0.0f, 0.0f, 0.0f, 1.0f);
                const float k = bitsToFloat(0x3DCCCCCDu);
                call(kFRand, 0x10BB30u, {});
                this->template local<float>(0u) = fadd(fmul(f0(), k), bitsToFloat(0xBE4CCCCDu));
                call(kFRand, 0x10BB4Cu, {});
                this->template local<float>(4u) = fadd(fmul(f0(), k), 1.5f);
                call(kFRand, 0x10BB68u, {});
                this->template local<float>(8u) = fadd(fmul(f0(), k), 0.5f);
                const uint32_t v = this->localAddress(0u);
                call(kApplyMatrix, 0x10BB8Cu, {word(v), word(self + 0x80u), word(v)});
                I16(0x568u) = int16_t{0};
                call(kSetEffectPos, 0x10BBB0u, {word(0u), word(0x40u), word(0u), word(v), word(0xFFFFFFFFu)}, {1.0f});
                sound(0x111u, 0x10BBD8u);
            }
            void run()
            {
                obj().hitFlash() = 5.0f;
                setActive(0x10B9F4u);
                orFlag(kFlags, 0x2000u);
                obj().speedRate() = 1.0f;
                motionStep(1.0f, 0x10BA18u);
                switch (obj().step())
                {
                case 0:
                    playRec(0x28u, 0x2Cu, 5u, 0x10BA6Cu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    moveMotion(0x10BA80u);
                    break;
                case 2:
                    playRec(0x94Cu, 0x950u, 3u, 0x10BAD8u);
                    I16(0x568u) = int16_t{1};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    if (moveMotion(0x10BAF4u) != 0u)
                        obj().step() = uint8_t{0};
                    if ((obj().seqFlags() & 3u) != 0u && I16(0x568u) != 0)
                        spark();
                    break;
                case 4:
                {
                    static constexpr uint32_t kPairs[3][2] = {{0x140u, 0x144u}, {0x4DCu, 0x4E0u}, {0x4E4u, 0x4E8u}};
                    const uint32_t pick = call(kIrand, 0x10BBE8u, {}) % 3u;
                    playRec(kPairs[pick][0], kPairs[pick][1], 1u, 0x10BC5Cu);
                    sound(0xCEu, 0x10BC84u);
                    call(kHurtAll, 0x10BC90u, {s(), word(0u)});
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 5:
                    if (moveMotion(0x10BCA4u) != 0u)
                        obj().step() = uint8_t{0};
                    break;
                default:
                    break;
                }
            }
        };

        // func_0010CD38 (cod/0010cd38.c): knocked down: the motion and the effect picked by stepArg (0 / 1 the fall, 2 / 3 a throw he is caught in),
        // run at the scale +0x15C0 until the motion ends.
        template <class Env>
        struct Down10CD38 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Down10CD38(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                switch (obj().step())
                {
                case 0:
                {
                    if (U8(0x2F7u) != 0u && U32(0x640u) != 0u)
                    {
                        const uint32_t id = this->template mem<uint16_t>(U32(0x640u) + 0x2FEu); // the held enemy's actor number
                        if (id >= 0x200u && id < 0x300u)
                            call(kAddLevelPoint, 0x10CDBCu, {word(kCoreSave), word(8u)});
                    }
                    clearCombo();
                    call(kStopMove, 0x10CDCCu, {s()});
                    F32(0x15C0u) = 1.0f;
                    call(kSeStop, 0x10CDECu, {word(kSound), word(U32(0x1620u))});
                    U32(0x1620u) = 0u;
                    I16(0x568u) = int16_t{0};
                    uint32_t p1, p2;
                    switch (U8(0x2F7u))
                    {
                    case 1:
                        obj().hitFlash() = 12.0f;
                        call(kClearTarget, 0x10CE9Cu, {s()});
                        p1 = rec(0x50u);
                        p2 = rec(0x54u);
                        setEffect(0x18u, 0x10CED0u);
                        break;
                    case 2:
                    case 3:
                    {
                        const bool two = U8(0x2F7u) == 2u;
                        obj().hitFlash() = 5.0f;
                        catchTarget(two ? 0x10CEF0u : 0x10CF24u);
                        p1 = rec(two ? 0x40u : 0x38u);
                        p2 = rec(two ? 0x44u : 0x3Cu);
                        setEffect(two ? 0x16u : 0x15u, 0x10CF58u);
                        sound(0x2Au, 0x10CF7Cu);
                        F32(0x15C0u) = bitsToFloat(0x3F99999Au);
                        break;
                    }
                    default:
                        call(kClearTarget, 0x10CE24u, {s()});
                        p1 = rec(0x48u);
                        p2 = rec(0x4Cu);
                        setEffect(0x17u, 0x10CE58u);
                        sound(0x2Au, 0x10CE7Cu);
                        I16(0x568u) = int16_t{0xC};
                        break;
                    }
                    play(s(), p1, p2, 3u, 0x10CFB0u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    if (U32(0x640u) != 0u)
                        I8(0x648u) = int8_t{0x14};
                    if (U8(0x2F7u) == 0u)
                        orFlag(kFlags, 0x4000u);
                    const uint32_t arg = U8(0x2F7u);
                    if (arg >= 2u && arg < 4u && U32(0x640u) == 0u)
                        catchTarget(0x10D01Cu);
                    const auto n = I16(0x568u);
                    if (n > 0)
                    {
                        this->countDown(n); // [fr]
                        if (U8(0x61Fu) != 0u)
                            orFlag(kFlags, 0x8000u);
                    }
                    call(kLookSpeed, 0x10D058u, {s()}, {0.19634954f});
                    if (moveMotion(0x10D060u) != 0u)
                        clearBytes();
                    const float scale = F32(0x15C0u);
                    const float x = fmul(F32(0x330u), scale);
                    const float z = fmul(F32(0x338u), scale);
                    F32(0x330u) = x;
                    F32(0x338u) = z;
                    nullSpeeds(0x10D0A8u, 0x10D0B4u);
                    break;
                }
                default:
                    break;
                }
                heat(1u, 0x10D0C0u);
            }
        };

        // pl00_stepCountedAttack (cod/0010d0e0.c): a stagger: one of three motions (+0x1614 picks, then moves on), then 8 frames (+0x15B4)
        // in which a unit near him (+0x15B0 = 1) makes the combo hit at the end (+0x15B0 = 2); the heat switch can cut it short.
        template <class Env>
        struct Counted10D0E0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x80u;
            explicit Counted10D0E0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            // the pair played, and the next one: {first, second, the next when irand() & 1 is 1, and when it is 0}
            struct Pick
            {
                uint32_t first, second;
                uint8_t odd, even;
            };
            void run()
            {
                switch (obj().step())
                {
                case 0:
                {
                    static constexpr Pick kPicks[3] = {{0x284u, 0x288u, 1, 2}, {0x27Cu, 0x280u, 0, 2}, {0x28Cu, 0x290u, 0, 1}};
                    clearCombo();
                    call(kStopMove, 0x10D13Cu, {s()});
                    catchTarget(0x10D148u);
                    call(kSeStop, 0x10D154u, {word(kSound), word(U32(0x1620u))});
                    const uint32_t kind = U8(0x1614u);
                    U32(0x1620u) = 0u;
                    const Pick &pick = kPicks[kind == 1u ? 1u : kind == 2u ? 2u : 0u];
                    const uint32_t s2 = rec(pick.first), s0 = rec(pick.second);
                    const uint32_t roll = call(kIrand, kind == 1u ? 0x10D1B8u : kind == 2u ? 0x10D1E4u : 0x10D18Cu, {});
                    U8(0x1614u) = (roll & 1u) != 0u ? pick.odd : pick.even;
                    sound(0x41u, 0x10D218u);
                    play(s(), s2, s0, 3u, 0x10D23Cu, 2.0f);
                    I32(0x15B4u) = 8;
                    I32(0x15B0u) = 0;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    if (U32(0x640u) != 0u)
                        I8(0x648u) = int8_t{0x14};
                    call(kLookSpeed, 0x10D278u, {s()}, {0.19634954f});
                    if (moveMotion(0x10D280u) != 0u)
                        clearBytes();
                    nullSpeeds(0x10D2ACu, 0x10D2B8u);
                    const auto left = I32(0x15B4u);
                    I16(0x5E2u) = int16_t{0};
                    if (left != 0)
                    {
                        this->countDown(left); // [fr]
                        orFlag(kFlags, 0x10000u);
                        U8(0x1603u) = uint8_t{2};
                        if (I32(0x15B0u) == 0)
                        {
                            this->storeVec(this->localAddress(0u), this->loadVec(U32(0xF0u)));
                            this->template local<float>(4u) = fadd(this->template local<float>(4u), 1.0f);
                            if (call(kNearCollision, 0x10D320u, {word(kCollisionMgr), word(2u), word(this->localAddress(0u))}, {1.5f}) != 0u)
                                I32(0x15B0u) = 1;
                        }
                        if (I32(0x15B4u) == 0 && I32(0x15B0u) == 1)
                        {
                            I32(0x15B0u) = 2;
                            call(kAddComboHit, 0x10D354u, {s()});
                        }
                    }
                    break;
                }
                default:
                    break;
                }
                if (heat(1u, 0x10D360u) != 0u && I32(0x15B0u) == 1)
                {
                    I32(0x15B0u) = 2;
                    call(kAddComboHit, 0x10D384u, {s()});
                }
            }
        };

        // func_0010DE70 (cod/0010de70.c): the charged attack, case 1 (stepArg 0 / 1 / 2: the pack pair, the hit fields scaled by +0x600): runs the
        // motion, and calls the attack's hit (func_0010A438) every frame while +0x15BC (999, cut to 2 by func_0010B2E8) counts down.
        template <class Env>
        struct Charged10DE70 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x40u;
            explicit Charged10DE70(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            struct Kind
            {
                float scale;
                uint32_t a2, a3, first, second;
                float f12;
                uint32_t raA, raB;
            };
            void run()
            {
                static constexpr Kind kKinds[3] = {{15.0f, 4u, 0x1Au, 0x830u, 0x834u, 2.0f, 0x10DF54u, 0x10DF7Cu},
                                                   {10.0f, 4u, 0x1Au, 0x61Cu, 0x624u, 5.0f, 0x10DFC4u, 0x10DFECu},
                                                   {10.0f, 3u, 0x1Bu, 0x838u, 0x83Cu, 2.0f, 0x10E030u, 0x10E058u}};
                if (obj().hp() <= 0)
                    obj().hp() = int16_t{1};
                if (call(kIsPlaying, 0x10DEA4u, {s(), word(0u)}) != 0u && I32(0x15BCu) >= 3)
                    I32(0x15BCu) = 2;
                switch (obj().step())
                {
                case 0:
                {
                    catchTarget(0x10DEECu, 1u);
                    clearCombo();
                    if (I8(0x648u) > 0)
                        I8(0x648u) = int8_t{0x2D};
                    const uint32_t arg = U8(0x2F7u);
                    const Kind &k = kKinds[arg == 1u ? 1u : arg == 2u ? 2u : 0u];
                    const int32_t nA = FPU_CVT_W_S(fmul(F32(0x600u), k.scale));
                    call(kSetFieldsA, k.raA, {s(), word(static_cast<uint32_t>(nA)), word(k.a2), word(k.a3), word(0u), word(0x77u)});
                    const int32_t nB = FPU_CVT_W_S(fmul(F32(0x600u), k.scale));
                    call(kSetFieldsB, k.raB, {s(), word(static_cast<uint32_t>(nB)), word(k.a2), word(k.a3), word(0u), word(0x77u)});
                    const uint32_t p1 = rec(k.first), p2 = rec(k.second);
                    if (arg == 2u)
                        U8(0x1603u) = uint8_t{0xF};
                    playWith(p1, p2, 3u, k.f12, 0x40u, 0x10E090u);
                    F32(0x15C0u) = 1.0f;
                    I32(0x15B8u) = 1;
                    I32(0x15BCu) = 999;
                    I16(0x568u) = int16_t{10};
                    this->nextStepInto(); // [fr]
                    F32(0x15C4u) = 0.0f;
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 0;
                    F32(0x1588u) = 0.0f;
                }
                    [[fallthrough]];
                case 1:
                {
                    const auto timer = I16(0x568u);
                    if (timer != 0)
                    {
                        this->countDown(timer); // [fr]
                        call(kLookSpeed, 0x10E0F8u, {s()}, {bitsToFloat(0x3EC90FDBu)});
                    }
                    if (U32(0x640u) != 0u)
                        I8(0x648u) = int8_t{0x14};
                    if (moveMotion(0x10E110u) != 0u)
                    {
                        clearCam(0x10E124u, 1u, 0u);
                        clearBytes();
                    }
                    const uint32_t enemy = U32(0x640u);
                    if (enemy != 0u && U8(0x2F7u) != 0u)
                    {
                        const float gap = this->distanceTo(enemy, kMagnitudeSqXZ, 0x10E164u, 0x10E170u);
                        if (flt(gap, bitsToFloat(0x3FFAE147u)))
                        {
                            U32(0x330u) = 0u;
                            U32(0x338u) = 0u;
                        }
                    }
                    if ((obj().seqFlags() & 0x200u) != 0u)
                        F32(0x338u) = fmul(F32(0x338u), 1.5f);
                    nullSpeeds(0x10E1D4u, 0x10E1E0u);
                    break;
                }
                default:
                    break;
                }
                const uint32_t left = this->exactLoad(0x15BCu); // [fr]
                if (static_cast<int32_t>(left) > 0)
                {
                    I32(0x15BCu) = static_cast<int32_t>(left - 1u);
                    call(kTail, 0x10E1F8u, {s()});
                }
                if (heat(1u, 0x10E204u) != 0u)
                    clearCam(0x10E218u, 1u, 0u);
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // The charged lunges (func_0010E230, func_0010E5B8): the first steps close the gap to the held enemy with a lunge (null speed z += +0x1588,
        // +0x1588 x= 0.9 a frame), the motion runs, the attack's hit (func_0010A438) comes every frame.
        template <class Env>
        struct Lunge : Gs<Env>
        {
            GS_USING;
            Lunge(Env &e, R5900Context *c, uint32_t frame) : G(e, c, frame) {}
            // the enemy's point nearer than `limit` (squared): the null speed x / z stop
            void stopNear(uint32_t enemy, uint32_t raPoint, uint32_t raDistance, float limit)
            {
                if (flt(this->distanceTo(enemy, kMagnitudeSqXZ, raPoint, raDistance), limit))
                {
                    U32(0x330u) = 0u;
                    U32(0x338u) = 0u;
                }
            }
            // the held enemy's actor number in 0x200..0x2FF
            bool heldIsBoss() const
            {
                const uint32_t id = this->template mem<uint16_t>(U32(0x640u) + 0x2FEu);
                return id >= 0x200u && id < 0x300u;
            }
            // 0x1588 is the lunge speed: z += it, it x= 0.9; then the rotation and speed adds
            void lunge(uint32_t raRotation, uint32_t raSpeed)
            {
                const float v = F32(0x1588u), z = F32(0x338u), damp = bitsToFloat(0x3F666666u);
                const float nextZ = this->lungeAdd(z, v, damp); // [fr]
                const float nextV = this->rootMul(v, damp);     // [fr]
                F32(0x338u) = nextZ;
                F32(0x1588u) = nextV;
                nullSpeeds(raRotation, raSpeed);
            }
        };

        // func_0010E230 (cod/0010e230.c): the lunge: it takes the gap to the held enemy (minus 1.2, at most 1.0 / 0.5) x 0.2 as the speed.
        template <class Env>
        struct Lunge10E230 : Lunge<Env>
        {
            GS_USING;
            using L = Lunge<Env>;
            using L::stopNear, L::heldIsBoss, L::lunge;
            static constexpr uint32_t kFrame = 0x40u;
            explicit Lunge10E230(Env &e, R5900Context *c) : L(e, c, kFrame) {}
            void run()
            {
                orFlag(kFlags, 0x40000u);
                if (obj().hp() <= 0)
                    obj().hp() = int16_t{1};
                switch (obj().step())
                {
                case 0:
                {
                    F32(0x1588u) = 0.0f;
                    const uint32_t enemy = U32(0x640u);
                    if (enemy != 0u)
                    {
                        float d = fsub(this->distanceTo(enemy, kMagnitudeXZ, 0x10E2A8u, 0x10E2B4u), bitsToFloat(0x3F99999Au));
                        const float most = U16(0x5E0u) == 0u && U8(0x61Fu) != 0u ? 1.0f : 0.5f;
                        if (flt(most, d))
                            d = most;
                        if (flt(0.0f, d))
                            F32(0x1588u) = fmul(d, bitsToFloat(0x3E4CCCCDu));
                    }
                    if (U32(0x640u) != 0u && heldIsBoss())
                        call(kAddLevelPoint, 0x10E36Cu, {word(kCoreSave), word(0x14u)});
                    catchTarget(0x10E378u, 0u);
                    clearCombo();
                    if (I8(0x648u) > 0)
                        I8(0x648u) = int8_t{0x2D};
                    const int32_t nA = FPU_CVT_W_S(fmul(F32(0x600u), 8.0f));
                    call(kSetFieldsA, 0x10E3C4u, {s(), word(static_cast<uint32_t>(nA)), word(2u), word(0x18u), word(0u), word(0xAu)});
                    const int32_t nB = FPU_CVT_W_S(fmul(F32(0x600u), 8.0f));
                    call(kSetFieldsB, 0x10E3ECu, {s(), word(static_cast<uint32_t>(nB)), word(2u), word(0x18u), word(0u), word(0xAu)});
                    const uint32_t t0 = pack();
                    const uint32_t p1 = rdU32(t0 + 0x1ACu) + t0, p2 = rdU32(t0 + 0x1B4u) + t0;
                    playWith(p1, p2, 3u, 0.0f, 0u, 0x10E418u);
                    F32(0x15C0u) = 1.0f;
                    I32(0x15B8u) = 1;
                    F32(0x1588u) = 0.0f;
                    I16(0x568u) = int16_t{0x32};
                    U8(0x1603u) = uint8_t{2};
                    this->nextStepInto(); // [fr]
                    F32(0x15C4u) = 0.0f;
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 0;
                }
                    [[fallthrough]];
                case 1:
                {
                    const auto timer = I16(0x568u);
                    if (timer != 0)
                    {
                        this->countDown(timer); // [fr]
                        call(kLookSpeed, 0x10E480u, {s()}, {bitsToFloat(0x3E490FDBu)});
                    }
                    if ((obj().seqFlags() & 0x10u) == 0u)
                        U8(0x1603u) = uint8_t{2};
                    if (U32(0x640u) != 0u)
                        I8(0x648u) = int8_t{0x14};
                    if (moveMotion(0x10E4B0u) != 0u)
                    {
                        clearCam(0x10E4C4u, 1u, 0u);
                        clearBytes();
                    }
                    const uint32_t enemy = U32(0x640u);
                    if (enemy != 0u)
                        stopNear(enemy, 0x10E4F8u, 0x10E504u, bitsToFloat(0x3F9AE148u));
                    lunge(0x10E564u, 0x10E570u);
                    break;
                }
                default:
                    break;
                }
                call(kTail, 0x10E578u, {s()});
                if (heat(1u, 0x10E584u) != 0u)
                    clearCam(0x10E598u, 1u, 0u);
            }
        };

        // func_0010E5B8 (cod/0010e5b8.c): the charged punch: the same lunge (the gap x 0.15), then while the button is held (D_007474A0 & 0xD0) the
        // charge +0x15C4 drains 0.025 a frame at that speed rate and the power +0x15C0 grows by 0.05; at 1.1 the sound, past 2.5 the stronger hit.
        template <class Env>
        struct Charge10E5B8 : Lunge<Env>
        {
            GS_USING;
            using L = Lunge<Env>;
            using L::stopNear, L::heldIsBoss, L::lunge;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Charge10E5B8(Env &e, R5900Context *c) : L(e, c, kFrame) {}
            void killPlayerEffect(uint32_t raPlayer, uint32_t raKill)
            {
                call(kGetPlayer, raPlayer, {});
                call(kKillEffect, raKill, {Arg{ee::u64(this->ctx, ee::v0)}, word(2u), word(2u)});
            }
            void charging() // the charge is out: the hit / the end of it
            {
                if ((obj().seqFlags() & 3u) != 0u)
                    killPlayerEffect(0x10E9C8u, 0x10E9D8u);
                if (I32(0x15B4u) != 0)
                {
                    I32(0x15B4u) = 0;
                    if (fle(2.5f, F32(0x15C0u)))
                    {
                        killPlayerEffect(0x10EA0Cu, 0x10EA1Cu);
                        setEffect(0x32u, 0x10EA3Cu);
                    }
                    call(kSeStop, 0x10EA4Cu, {word(kSound), word(U32(0x1620u))});
                    U32(0x1620u) = 0u;
                }
            }
            void run()
            {
                if (obj().hp() <= 0)
                    obj().hp() = int16_t{1};
                switch (obj().step())
                {
                case 0:
                {
                    catchTarget(0x10E60Cu, 0u);
                    clearCombo();
                    if (I8(0x648u) > 0)
                        I8(0x648u) = int8_t{0x2D};
                    if (U32(0x640u) != 0u && heldIsBoss())
                        call(kAddLevelPoint, 0x10E660u, {word(kCoreSave), word(0x14u)});
                    const int32_t nA = FPU_CVT_W_S(fmul(F32(0x600u), 10.0f));
                    call(kSetFieldsA, 0x10E69Cu, {s(), word(static_cast<uint32_t>(nA)), word(8u), word(0x13u), word(0u), word(0xAu)});
                    const int32_t nB = FPU_CVT_W_S(fmul(F32(0x600u), 10.0f));
                    call(kSetFieldsB, 0x10E6C4u, {s(), word(static_cast<uint32_t>(nB)), word(8u), word(0x13u), word(0u), word(0xAu)});
                    const uint32_t t0 = pack();
                    const uint32_t p1 = rdU32(t0 + 0x18Cu) + t0, p2 = rdU32(t0 + 0x194u) + t0;
                    playWith(p1, p2, 5u, 0.0f, 0u, 0x10E6F0u);
                    I32(0x15B8u) = 1;
                    const uint32_t enemy = U32(0x640u);
                    F32(0x1588u) = 0.0f;
                    F32(0x15C0u) = 1.0f;
                    F32(0x15C4u) = 0.0f;
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 0;
                    if (enemy != 0u)
                    {
                        float d = fsub(this->distanceTo(enemy, kMagnitudeXZ, 0x10E72Cu, 0x10E738u), bitsToFloat(0x3F99999Au));
                        const float most = U16(0x5E0u) == 0u && U8(0x61Fu) != 0u ? 1.0f : 0.5f;
                        if (flt(most, d))
                            d = most;
                        if (flt(0.0f, d))
                            F32(0x1588u) = fmul(d, bitsToFloat(0x3E19999Au));
                    }
                    I16(0x5F0u) = int16_t{0xA};
                    I16(0x568u) = int16_t{0x32};
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    const auto timer = I16(0x568u);
                    if (timer != 0)
                    {
                        this->countDown(timer); // [fr]
                        call(kLookSpeed, 0x10E804u, {s()}, {bitsToFloat(0x3E490FDBu)});
                    }
                    if (U32(0x640u) != 0u)
                        I8(0x648u) = int8_t{0x14};
                    obj().speedRate() = 1.0f;
                    F32(0x5DCu) = 1.0f;
                    if ((obj().seqFlags() & 0x80u) != 0u && I32(0x15B0u) != 0 && fle(F32(0x15C4u), 0.0f))
                        F32(0x15C4u) = 1.0f;
                    if (flt(0.0f, F32(0x15C4u)) && I32(0x15B0u) != 0)
                    {
                        if (I32(0x15B4u) == 0)
                        {
                            I32(0x15B4u) = 1;
                            call(kInitRender, 0x10E8B0u, {s(), word(0u), word(0x31u), word(2u), word(2u), word(0u)});
                        }
                        if ((this->template mem<uint32_t>(0x7474A0u) & 0xD0u) != 0u)
                        {
                            const float rate = bitsToFloat(0x3CCCCCCDu);
                            const float left = F32(0x15C4u);
                            obj().speedRate() = rate;
                            const float drained = this->subParity(left, rate); // [fr]
                            F32(0x5DCu) = rate;
                            F32(0x15C4u) = drained;
                            call(kSetMotionStep, 0x10E8ECu, {s()}, {rate});
                            float power = this->addParity(F32(0x15C0u), bitsToFloat(0x3D4CCCCDu)); // [fr]
                            const float after = F32(0x15C4u);
                            F32(0x15C0u) = power;
                            if (fle(after, 0.0f))
                            {
                                power = fadd(power, 1.0f);
                                F32(0x15C0u) = power;
                            }
                            if (fle(bitsToFloat(0x3F8CCCCDu), F32(0x15C0u)) && I32(0x15B8u) != 0)
                            {
                                I32(0x15B8u) = 0;
                                const uint32_t handle = call(kSeCall, 0x10E980u, {word(kSound), word(0u), word(0x11Bu), s(), word(0u), word(0u), word(0u), word(0u)});
                                U32(0x1620u) = handle;
                            }
                        }
                        else
                        {
                            F32(0x15C4u) = 0.0f;
                            I32(0x15B0u) = 0;
                        }
                        if (fle(F32(0x15C4u), 0.0f))
                            I32(0x15B0u) = 0;
                    }
                    else
                        charging();
                    if (moveMotion(0x10EA58u) != 0u)
                    {
                        clearCam(0x10EA6Cu, 1u, 0u);
                        clearBytes();
                    }
                    const uint32_t enemy = U32(0x640u);
                    if (enemy != 0u)
                        stopNear(enemy, 0x10EAA0u, 0x10EAACu, bitsToFloat(0x3F9AE148u));
                    lunge(0x10EB0Cu, 0x10EB18u);
                    break;
                }
                default:
                    break;
                }
                const float power = F32(0x15C0u);
                F32(0x1610u) = power;
                if (flt(2.5f, power))
                    this->setFields(0x10u, 8u, 0x14u, 0xAu, 0x10EB54u, 0x10EB70u);
                call(kTail, 0x10EB78u, {s()});
                if ((obj().seqFlags() & 0x10u) != 0u)
                {
                    if (I16(0x5F0u) != 0)
                    {
                        const auto n = I16(0x5F0u);
                        orFlag(kFlags, 0x20000u);
                        this->countDown(n); // [fr]
                    }
                    else
                        clearCombo();
                }
                if (heat(1u, 0x10EBC4u) != 0u)
                    clearCam(0x10EBD8u, 1u, 0u);
            }
        };

        // func_0010EBF8 (cod/0010ebf8.c): a charged hit on the held enemy: plays 0x100 / 0x108, the lunge stops 1.1 m from it.
        template <class Env>
        struct Hit10EBF8 : Lunge<Env>
        {
            GS_USING;
            using L = Lunge<Env>;
            using L::stopNear, L::heldIsBoss;
            static constexpr uint32_t kFrame = 0x40u;
            explicit Hit10EBF8(Env &e, R5900Context *c) : L(e, c, kFrame) {}
            void run()
            {
                if (obj().hp() <= 0)
                    obj().hp() = int16_t{1};
                switch (obj().step())
                {
                case 0:
                {
                    catchTarget(0x10EC48u, 0u);
                    clearCombo();
                    if (I8(0x648u) > 0)
                        I8(0x648u) = int8_t{0x2D};
                    if (U32(0x640u) != 0u && heldIsBoss())
                        call(kAddLevelPoint, 0x10EC9Cu, {word(kCoreSave), word(0x14u)});
                    const int32_t nA = FPU_CVT_W_S(fmul(F32(0x600u), 10.0f));
                    call(kSetFieldsA, 0x10ECD0u, {s(), word(static_cast<uint32_t>(nA)), word(0xBu), word(0xAu), word(0u), word(0xAu)});
                    const int32_t nB = FPU_CVT_W_S(fmul(F32(0x600u), 10.0f));
                    call(kSetFieldsB, 0x10ECF8u, {s(), word(static_cast<uint32_t>(nB)), word(0xBu), word(0xAu), word(0u), word(0xAu)});
                    const uint32_t t0 = pack();
                    const uint32_t p1 = rdU32(t0 + 0x100u) + t0, p2 = rdU32(t0 + 0x108u) + t0;
                    playWith(p1, p2, 5u, 0.0f, 0u, 0x10ED24u);
                    I32(0x15B8u) = 1;
                    F32(0x15C0u) = 1.0f;
                    F32(0x1588u) = 0.0f;
                    I16(0x568u) = int16_t{0x32};
                    this->nextStepInto(); // [fr]
                    F32(0x15C4u) = 0.0f;
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 0;
                }
                    [[fallthrough]];
                case 1:
                {
                    const auto timer = I16(0x568u);
                    if (timer != 0)
                    {
                        this->countDown(timer); // [fr]
                        call(kLookSpeed, 0x10ED84u, {s()}, {bitsToFloat(0x3E490FDBu)});
                    }
                    if (U32(0x640u) != 0u)
                        I8(0x648u) = int8_t{0x14};
                    if (moveMotion(0x10ED9Cu) != 0u)
                    {
                        clearCam(0x10EDB0u, 1u, 0u);
                        clearBytes();
                    }
                    const uint32_t enemy = U32(0x640u);
                    if (enemy != 0u)
                        stopNear(enemy, 0x10EDE4u, 0x10EDF0u, bitsToFloat(0x3F9AE148u));
                    nullSpeeds(0x10EE2Cu, 0x10EE38u);
                    break;
                }
                default:
                    break;
                }
                call(kTail, 0x10EE40u, {s()});
                if (heat(1u, 0x10EE4Cu) != 0u)
                    clearCam(0x10EE60u, 1u, 0u);
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // The god-item bursts (func_0010EE80, func_0010F1F0): the slow-motion hits he plays with the enemies held back: step 0 picks the hit fields
        // and the pack pair, step 1 runs the motion; the slow-motion rate and the hit come after, the end releases him.
        struct Burst
        {
            uint32_t address, size;
            uint32_t ra[13]; // the original's calls after step 0, in address order: FaceMotion, LookSpeed, MoveMotion, HeldDone, ClearMotionCam, NullRotation,
                             // NullSpeed, SetSpeedRate, Tail, HeatSwitch, HeldDone, ClearMotionCam, SeStop
        };
        constexpr Burst kBursts[] = {
            {0x10EE80u, 0x370u, {0x10F0ACu, 0x10F0C0u, 0x10F0C8u, 0x10F0D8u, 0x10F0F8u, 0x10F10Cu, 0x10F118u, 0x10F13Cu, 0x10F144u, 0x10F150u, 0x10F160u, 0x10F170u, 0x10F194u}},
            {0x10F1F0u, 0x2C8u, {0x10F370u, 0x10F384u, 0x10F38Cu, 0x10F39Cu, 0x10F3BCu, 0x10F3D0u, 0x10F3DCu, 0x10F400u, 0x10F408u, 0x10F414u, 0x10F424u, 0x10F434u, 0x10F458u}},
        };

        template <class Env>
        struct BurstState : Gs<Env>
        {
            GS_USING;
            const Burst &m;
            static constexpr uint32_t kFrame = 0x50u;
            BurstState(Env &e, R5900Context *c, const Burst &b) : G(e, c, kFrame), m(b) {}
            // the hit fields (the damage n, 0xD / 0xE and 0x1D / 0x1C, 0, 0x123)
            void fields(uint32_t n, uint32_t a, uint32_t b, uint32_t raA, uint32_t raB)
            {
                call(kSetFieldsA, raA, {s(), word(n), word(a), word(b), word(0u), word(0x123u)});
                call(kSetFieldsB, raB, {s(), word(n), word(a), word(b), word(0u), word(0x123u)});
            }
            void motionStep1()
            {
                call(kFaceMotion, m.ra[0], {s()});
                call(kLookSpeed, m.ra[1], {s()}, {bitsToFloat(0x3E060A92u)});
                if (moveMotion(m.ra[2]) != 0u)
                {
                    call(kHeldDone, m.ra[3], {s()});
                    clearBytes();
                    clearCam(m.ra[4], 1u, 0u);
                }
                nullSpeeds(m.ra[5], m.ra[6]);
            }
            void post()
            {
                if ((obj().seqFlags() & 0x100u) != 0u)
                    call(kSetSpeedRate, m.ra[7], {word(kEmManage)}, {bitsToFloat(0x3DCCCCCDu)});
                call(kTail, m.ra[8], {s()});
                if (heat(1u, m.ra[9]) != 0u)
                {
                    call(kHeldDone, m.ra[10], {s()});
                    clearCam(m.ra[11], 1u, 0u);
                    return;
                }
                if ((obj().seqFlags() & 1u) != 0u)
                {
                    call(kSeStop, m.ra[12], {word(kSound), word(U32(0x161Cu))});
                    U32(0x161Cu) = 0u;
                    const uint32_t b0 = this->template mem<uint32_t>(kSound + 0xB0u), ac = this->template mem<uint32_t>(kSound + 0xACu);
                    this->template mem<uint32_t>(kSound + 0xB0u) = b0 & 0xFFBFFFFFu;
                    this->template mem<uint32_t>(kSound + 0xACu) = ac & 0xFFBFFFFFu;
                }
                obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 0x800u);
                F32(0x674u) = bitsToFloat(0x3D4CCCCDu);
            }
        };

        // func_0010EE80 (cod/0010ee80.c): the god-item blow: the damage 0x50 / 0x64 (0xC8 / 0xE6 with stepArg), by D_00747A0C; a god item is used at
        // the marker func_0010B2E8 reports, once (+0x649).
        template <class Env>
        struct Burst10EE80 : BurstState<Env>
        {
            GS_USING;
            using B = BurstState<Env>;
            explicit Burst10EE80(Env &e, R5900Context *c) : B(e, c, kBursts[0]) {}
            void run()
            {
                obj().hitFlash() = 30.0f;
                call(kSetSlotWait, 0x10EEC0u, {word(kEmManage), word(2u)});
                call(kSetBigHitWait, 0x10EECCu, {word(kEmManage), word(2u)});
                orFlag(kFlags, 0x200u);
                if (obj().step() != 0u && U8(0x649u) == 0u && call(kIsPlaying, 0x10EEF8u, {s(), word(1u)}) != 0u)
                {
                    U8(0x649u) = uint8_t{1};
                    call(kUseGodItem, 0x10EF10u, {word(kCoreSave)});
                }
                switch (obj().step())
                {
                case 0:
                {
                    call(kHeldDrop, 0x10EF34u, {s()});
                    clearCombo();
                    catchTarget(0x10EF48u, 1u);
                    const bool strong = U8(0x2F7u) != 0u, god = this->template mem<uint32_t>(0x747A0Cu) != 0u;
                    if (strong)
                        god ? this->fields(0xE6u, 0xDu, 0x1Du, 0x10EF78u, 0x10EF94u) : this->fields(0xC8u, 0xDu, 0x1Du, 0x10EFB8u, 0x10EFD4u);
                    else
                        god ? this->fields(0x64u, 0xDu, 0x1Du, 0x10F008u, 0x10F024u) : this->fields(0x50u, 0xDu, 0x1Du, 0x10F048u, 0x10F064u);
                    const uint32_t p1 = rec(0xD4u), p2 = rec(strong ? 0xDCu : 0xD8u);
                    U8(0x1684u) = uint8_t{1};
                    play(s(), p1, p2, 3u, 0x10F098u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    this->motionStep1();
                    break;
                default:
                    break;
                }
                this->post();
            }
        };

        // func_0010F1F0 (cod/0010f1f0.c): the same with two god items (stepArg) or one, and the damage 0x190 / 0x5A.
        template <class Env>
        struct Burst10F1F0 : BurstState<Env>
        {
            GS_USING;
            using B = BurstState<Env>;
            explicit Burst10F1F0(Env &e, R5900Context *c) : B(e, c, kBursts[1]) {}
            void run()
            {
                obj().hitFlash() = 30.0f;
                call(kSetSlotWait, 0x10F230u, {word(kEmManage), word(2u)});
                call(kSetBigHitWait, 0x10F23Cu, {word(kEmManage), word(2u)});
                orFlag(kFlags, 0x200u);
                switch (obj().step())
                {
                case 0:
                {
                    call(kHeldDrop, 0x10F26Cu, {s()});
                    clearCombo();
                    call(kClearTarget, 0x10F27Cu, {s()});
                    const bool strong = U8(0x2F7u) != 0u;
                    if (strong)
                    {
                        this->fields(0x190u, 0xEu, 0x1Cu, 0x10F2A0u, 0x10F2BCu);
                        call(kUseGodItem, 0x10F2CCu, {word(kCoreSave)});
                        call(kUseGodItem, 0x10F2D4u, {word(kCoreSave)});
                    }
                    else
                    {
                        this->fields(0x5Au, 0xEu, 0x1Cu, 0x10F300u, 0x10F31Cu);
                        call(kUseGodItem, 0x10F328u, {word(kCoreSave)});
                    }
                    const uint32_t p1 = rec(0xC8u), p2 = rec(strong ? 0xD0u : 0xCCu);
                    U8(0x1684u) = uint8_t{1};
                    play(s(), p1, p2, 3u, 0x10F35Cu);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    this->motionStep1();
                    break;
                default:
                    break;
                }
                this->post();
            }
        };

        // func_0010F4B8 (cod/0010f4b8.c): the hit on the held enemy (step 0 picks the fields and the pack pair by stepArg), step 1 runs the motion.
        template <class Env>
        struct Hit10F4B8 : Lunge<Env>
        {
            GS_USING;
            using L = Lunge<Env>;
            using L::heldIsBoss;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Hit10F4B8(Env &e, R5900Context *c) : L(e, c, kFrame) {}
            // clears the held enemy unless stepArg says it stays held
            void release(uint32_t raTarget, uint32_t raCam)
            {
                if (obj().stepArg() == 0u)
                    call(kClearTarget, raTarget, {s()});
                clearCam(raCam, 1u, 0u);
            }
            void run()
            {
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    catchTarget(0x10F4FCu, 0u);
                    if (U32(0x640u) != 0u && heldIsBoss())
                        call(kAddLevelPoint, 0x10F538u, {word(kCoreSave), word(0x14u)});
                    const bool alt = obj().stepArg() != 0u;
                    const uint32_t a = alt ? 0x19u : 0x18u, b = alt ? 0xBu : 0x1Du;
                    const int32_t nA = FPU_CVT_W_S(fmul(F32(0x600u), 20.0f));
                    call(kSetFieldsA, alt ? 0x10F570u : 0x10F5DCu, {s(), word(static_cast<uint32_t>(nA)), word(a), word(b), word(0u), word(0x123u)});
                    const int32_t nB = FPU_CVT_W_S(fmul(F32(0x600u), 20.0f));
                    call(kSetFieldsB, alt ? 0x10F598u : 0x10F604u, {s(), word(static_cast<uint32_t>(nB)), word(a), word(b), word(0u), word(0x123u)});
                    U8(0x1684u) = uint8_t{0};
                    const uint32_t t0 = pack();
                    const uint32_t p1 = rdU32(t0 + (alt ? 0x1C8u : 0x1A4u)) + t0, p2 = rdU32(t0 + (alt ? 0x1CCu : 0x1A8u)) + t0;
                    playWith(p1, p2, 3u, 0.0f, 0u, 0x10F634u);
                    obj().hitFlash() = 15.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    call(kFaceMotion, 0x10F654u, {s()});
                    if (U32(0x640u) != 0u)
                        I8(0x648u) = int8_t{0x14};
                    if (moveMotion(0x10F66Cu) != 0u)
                    {
                        if (obj().stepArg() == 0u)
                            call(kClearTarget, 0x10F688u, {s()});
                        clearCam(0x10F698u, 1u, 0u);
                        clearBytes();
                    }
                    break;
                }
                default:
                    break;
                }
                call(kTail, 0x10F6B0u, {s()});
                if ((obj().seqFlags() & 0x100u) != 0u)
                    call(kSetSpeedRate, 0x10F6D4u, {word(kEmManage)}, {bitsToFloat(0x3DCCCCCDu)});
                if (heat(1u, 0x10F6E0u) != 0u)
                    release(0x10F6FCu, 0x10F70Cu);
            }
        };

        // func_0010FE18 (cod/0010fe18.c): the stand-still hit: plays 0x100 / 0x108 holding +0x15B0, which func_00129EB0 ends with the motion's flags.
        constexpr uint32_t kStopMove2 = 0x126770u; // func_00126770(self)
        constexpr uint32_t kEndHold = 0x129EB0u;   // func_00129EB0(self)
        template <class Env>
        struct Stand10FE18 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Stand10FE18(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    call(kClearTarget, 0x10FE58u, {s()});
                    call(kStopMove2, 0x10FE60u, {s()});
                    clearCam(0x10FE70u);
                    setFields(0x14u, 0xBu, 0xAu, 0xAu, 0x10FE8Cu, 0x10FEA8u);
                    U8(0x1684u) = uint8_t{0};
                    const uint32_t t0 = pack();
                    const uint32_t p1 = rdU32(t0 + 0x100u) + t0, p2 = rdU32(t0 + 0x108u) + t0;
                    playWith(p1, p2, 3u, 0.0f, 0u, 0x10FED8u);
                    I32(0x15B0u) = 1;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (moveMotion(0x10FEF4u) != 0u)
                        clearBytes();
                    nullSpeeds(0x10FF20u, 0x10FF2Cu);
                    break;
                default:
                    break;
                }
                call(kTail, 0x10FF34u, {s()});
                if ((obj().seqFlags() & 3u) != 0u && I32(0x15B0u) != 0)
                {
                    I32(0x15B0u) = 0;
                    call(kEndHold, 0x10FF5Cu, {s()});
                }
                heat(1u, 0x10FF68u);
            }
        };

        // func_0010FF80 (cod/0010ff80.c): the slide to a lit bomb: 0x590 = the burning spot - his position, then each update he moves by 0.1 of it
        // (1 - sqrt 0.9 = 0.0513 at 60, the const patch of 0x110090 / 0x110094) and it shrinks by the same.
        constexpr uint32_t kFindBurning = 0x12A2E0u; // cGameObj_findBurningPos(self): the spot's address
        constexpr uint32_t kBurnEffect = 0x12A3C0u;  // func_0012A3C0(self)
        template <class Env>
        struct Slide10FF80 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x70u;
            explicit Slide10FF80(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            static __m128 xyzOf(__m128 keep, __m128 value) { return PS2_VBLEND(keep, value, _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))); }
            // the three floats of the quad at `from`, stored on to `to`
            void copyXyz(uint32_t to, uint32_t from)
            {
                for (uint32_t i = 0u; i < 12u; i += 4u)
                    this->template mem<uint32_t>(to + i) = static_cast<uint32_t>(this->template mem<uint32_t>(from + i));
            }
            void run()
            {
                const uint32_t b = this->localAddress(0u), b10 = this->localAddress(0x10u), b20 = this->localAddress(0x20u);
                const uint32_t spot = self + 0x580u, drift = self + 0x590u;
                this->setLocalVec(0u, 0.0f, 0.0f, 0.0f, 1.0f); // sqc2 vf0
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    call(kClearTarget, 0x10FFCCu, {s()});
                    call(kStopMove2, 0x10FFD4u, {s()});
                    clearCam(0x10FFE4u);
                    const uint32_t found = call(kFindBurning, 0x10FFECu, {s()});
                    if (spot != found)
                        copyXyz(spot, found);
                    const uint32_t p1 = rec(0x20Cu), p2 = rec(0x6DCu);
                    playWith(p1, p2, 3u, 15.0f, 0u, 0x11003Cu);
                    const uint32_t there = U32(0xF0u);
                    this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f); // sqc2 vf0
                    this->storeVec(b20, xyzOf(this->loadVec(spot), PS2_VSUB(this->loadVec(spot), this->loadVec(there))));
                    this->storeVec(b10, this->loadVec(b20));
                    copyXyz(drift, b10);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    const float k = rate::perFrame(0x3DCCCCCDu, 0x3D523176u, rate::Per::Pull); // [fr] const patch 0x110090 / 0x110094
                    this->storeVec(b20, this->loadVec(drift));
                    const __m128 d = this->loadVec(b20);
                    this->storeVec(b20, xyzOf(d, PS2_VMUL(d, _mm_set1_ps(k))));
                    this->storeVec(b10, this->loadVec(b20));
                    copyXyz(b, b10);
                    const uint32_t there = U32(0xF0u);
                    this->addXyz(there, b);
                    const __m128 left = this->loadVec(drift);
                    this->storeVec(drift, xyzOf(left, PS2_VSUB(left, this->loadVec(b))));
                    if (moveMotion(0x110114u) != 0u)
                        clearBytes();
                    call(kNullRotation, 0x110140u, {s()}, {1.0f});
                    if ((obj().seqFlags() & 4u) == 0u)
                        call(kNullSpeed, 0x11015Cu, {s()}, {1.0f});
                    break;
                }
                default:
                    break;
                }
                if ((obj().seqFlags() & 1u) != 0u)
                    call(kBurnEffect, 0x110174u, {s()});
                const uint16_t seq = obj().seqFlags();
                obj().seqFlags() = static_cast<uint16_t>(seq | 0x200u);
                heat(1u, 0x11018Cu);
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // The run states (func_0010C300, func_0010C5A8, func_0010C930): Gene runs on the motion's null speed, turning toward the
        // stick (+0x604 the side, +0x608 the angle, +0x61F the stick is held); while +0x5D8 is 4 he turns toward +0x15FC instead.
        constexpr uint32_t kStick = 0x61Fu, kStickSide = 0x604u, kStickAngle = 0x608u, kStickPower = 0x60Cu, kMoveMode = 0x5D8u, kMoveDir = 0x15FCu;
        constexpr uint32_t kRunDamp = 0x3BD478u; // float: the most he turns a frame (30 FPS)
        constexpr uint32_t kHeld = 0x5CB010u;    // D_005CB010 (byte)

        // [fr] a per-frame step, halved at 60 (km_fps60_stick_turn_half)
        float halved(float x) { return rate::k() > 1u ? x * rate::perUpdate() : x; } // 1 / k

        template <class Env>
        struct RunState : Gs<Env>
        {
            GS_USING;
            RunState(Env &e, R5900Context *c, uint32_t frame) : G(e, c, frame) {}
            uint8_t rdU8(uint32_t a) const { return this->template mem<uint8_t>(a); }
            // the turn toward the stick: `angle` is how far beyond the dead zone he is
            void turnToStick(float angle, uint32_t raAdjust)
            {
                float v = angle;
                if (flt(v, 0.0f))
                    v = 0.0f;
                v = fmul(v, 0.400000006f);
                const float most = rdF(kRunDamp);
                if (flt(most, v))
                    v = most;
                if (flt(F32(kStickSide), 0.0f))
                    v = -v;
                v = halved(v); // [fr]
                const float heading = fadd(F32(0x104u), v);
                F32(0x104u) = heading;
                call(kAdjustTheta, raAdjust, {}, {heading});
                F32(0x104u) = f0();
            }
            // the turn toward +0x15FC, the motion, and a move along it
            void turnToDir(uint32_t raTurn, uint32_t raAdjust, uint32_t raMove, uint32_t raPart, uint32_t raDir)
            {
                const float toward = F32(kMoveDir);
                call(kTurnDestDir, raTurn, {}, {F32(0x104u), toward, 0.39269909f});
                const float heading = fadd(F32(0x104u), f0());
                F32(0x104u) = heading;
                call(kAdjustTheta, raAdjust, {}, {heading});
                F32(0x104u) = f0();
                moveMotion(raMove);
                call(kCalcNullPart, raPart, {s()});
                call(kAddNullDir, raDir, {s()}, {F32(kMoveDir)});
            }
            // the run's end: the heat switch, else the jump check
            void jumpCheck(uint32_t raHeat, uint32_t raJump)
            {
                if (heat(0u, raHeat) == 0u)
                    call(kStartJump, raJump, {s()});
            }
            // case 0's motion pair at `first` / `second`, a partner's pair at `pFirst` / `pSecond` and the pair it then plays at `again` / `again2`
            void startRun(uint32_t first, uint32_t second, uint32_t pFirst, uint32_t pSecond, uint32_t again, uint32_t again2, uint32_t raPartner,
                          uint32_t raSelf)
            {
                clearCombo();
                if (I8(0x648u) >= 0xB)
                    I8(0x648u) = int8_t{0xA};
                const uint32_t t0 = pack();
                const uint32_t partner = U32(kPartner);
                uint32_t p1 = rdU32(t0 + first) + t0, p2 = rdU32(t0 + second) + t0;
                if (partner != 0u)
                {
                    play(word(partner), rdU32(t0 + pFirst) + t0, rdU32(t0 + pSecond) + t0, 0xAu, raPartner);
                    p1 = rec(again);
                    p2 = rec(again2);
                }
                play(s(), p1, p2, 0xAu, raSelf);
                this->nextStepInto(); // [fr]
            }
        };

        // func_0010C300 (cod/0010c300.c): the run, level 1: speed 1.6 while +0x5F2 is 3, else 1.3.
        template <class Env>
        struct Run10C300 : RunState<Env>
        {
            GS_USING;
            using R = RunState<Env>;
            using R::startRun, R::turnToStick, R::turnToDir, R::jumpCheck;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Run10C300(Env &e, R5900Context *c) : R(e, c, kFrame) {}
            void run()
            {
                if (obj().hp() <= 0)
                    obj().hp() = int16_t{1};
                if (U16(0x5F2u) == 3u)
                {
                    obj().speedRate() = bitsToFloat(0x3FCCCCCDu);
                    motionStep(bitsToFloat(0x3FCCCCCDu), 0x10C354u);
                }
                else
                {
                    obj().speedRate() = bitsToFloat(0x3FA66666u);
                    motionStep(bitsToFloat(0x3FA66666u), 0x10C378u);
                }
                switch (obj().step())
                {
                case 0:
                    startRun(0x58u, 0x5Cu, 0x370u, 0x38Cu, 0x34Cu, 0x350u, 0x10C3F0u, 0x10C41Cu);
                    [[fallthrough]];
                case 1:
                    F32(kRunSpeed) = rdF(0x3BD480u);
                    if (I32(kMoveMode) != 4)
                    {
                        if (U8(kStick) != 0u)
                            turnToStick(fsub(F32(kStickAngle), 0.52359879f), 0x10C4C4u);
                        moveMotion(0x10C4D8u);
                        nullSpeeds(0x10C4E4u, 0x10C4F0u);
                    }
                    else
                        turnToDir(0x10C510u, 0x10C524u, 0x10C530u, 0x10C538u, 0x10C544u);
                    break;
                default:
                    break;
                }
                if (U8(kStick) != 0u && flt(F32(kStickPower), 10000.0f))
                    U8(0x1601u) = uint8_t{2};
                jumpCheck(0x10C584u, 0x10C594u);
            }
        };

        // func_0010C930 (cod/0010c930.c): the backward run: speed 1.5, the turn from the opposite side of the stick.
        template <class Env>
        struct Run10C930 : RunState<Env>
        {
            GS_USING;
            using R = RunState<Env>;
            using R::startRun, R::turnToStick, R::jumpCheck;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Run10C930(Env &e, R5900Context *c) : R(e, c, kFrame) {}
            void run()
            {
                if (obj().hp() <= 0)
                    obj().hp() = int16_t{1};
                obj().speedRate() = bitsToFloat(0x3FC00000u);
                motionStep(bitsToFloat(0x3FC00000u), 0x10C96Cu);
                switch (obj().step())
                {
                case 0:
                    startRun(0x60u, 0x64u, 0x374u, 0x390u, 0x354u, 0x358u, 0x10C9E4u, 0x10CA10u);
                    [[fallthrough]];
                case 1:
                    if (U8(kStick) != 0u)
                        turnToStick(fsub(fsub(bitsToFloat(0x40490FDBu), F32(kStickAngle)), 0.52359879f), 0x10CAB0u);
                    moveMotion(0x10CAC4u);
                    nullSpeeds(0x10CAD0u, 0x10CADCu);
                    break;
                default:
                    break;
                }
                jumpCheck(0x10CAE8u, 0x10CAF8u);
            }
        };

        // func_0010C5A8 (cod/0010c5a8.c): the run: speed 1.6 while D_005CB010 or stepArg, 1.3 with a partner; keeps +0x674 = 0.04 x the distance
        // from +0x630.
        template <class Env>
        struct Run10C5A8 : RunState<Env>
        {
            GS_USING;
            using R = RunState<Env>;
            using R::startRun, R::turnToStick, R::turnToDir, R::jumpCheck;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Run10C5A8(Env &e, R5900Context *c) : R(e, c, kFrame) {}
            bool pressed() const { return this->rdU8(kHeld) != 0u || U8(0x2F7u) != 0u; } // D_005CB010 or stepArg
            void run()
            {
                if (obj().hp() <= 0)
                    obj().hp() = int16_t{1};
                const __m128 d = PS2_VSUB(this->loadVec(U32(0xF0u)), this->loadVec(self + 0x630u));
                alignas(16) float v[4];
                _mm_store_ps(v, d);
                const float dist = ps2FpuSqrt(this->ctx->fcr31, fadd(fmul(v[0], v[0]), fmul(v[2], v[2])));
                F32(0x674u) = fmul(dist, bitsToFloat(0x3D23D70Au));
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    call(kClearTarget, 0x10C67Cu, {s()});
                    const uint32_t t0 = pack();
                    uint32_t p1, p2;
                    if (pressed())
                    {
                        p1 = rdU32(t0 + 0x6B4u) + t0;
                        p2 = rdU32(t0 + 0x6B8u) + t0;
                        U8(0x2F7u) = uint8_t{1};
                    }
                    else
                    {
                        p1 = rdU32(t0 + 0x68u) + t0;
                        p2 = rdU32(t0 + 0x6Cu) + t0;
                    }
                    if (U32(kPartner) != 0u)
                    {
                        const uint32_t q = pack();
                        play(word(U32(kPartner)), rdU32(q + 0x4B4u) + q, rdU32(q + 0x4B8u) + q, 0xAu, 0x10C6F0u);
                        p1 = rec(0x4ACu);
                        p2 = rec(0x4B0u);
                    }
                    play(s(), p1, p2, 0xAu, 0x10C720u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (pressed())
                    {
                        obj().speedRate() = bitsToFloat(0x3FCCCCCDu);
                        motionStep(bitsToFloat(0x3FCCCCCDu), 0x10C764u);
                    }
                    if (U32(kPartner) != 0u)
                    {
                        obj().speedRate() = bitsToFloat(0x3FA66666u);
                        motionStep(bitsToFloat(0x3FA66666u), 0x10C78Cu);
                    }
                    F32(kRunSpeed) = rdF(0x3BD484u);
                    if (I32(kMoveMode) != 4)
                    {
                        if (U8(kStick) != 0u)
                            turnToStick(fsub(F32(kStickAngle), 0.52359879f), 0x10C828u);
                        moveMotion(0x10C83Cu);
                        nullSpeeds(0x10C848u, 0x10C854u);
                    }
                    else
                        turnToDir(0x10C874u, 0x10C888u, 0x10C894u, 0x10C89Cu, 0x10C8A8u);
                    break;
                default:
                    break;
                }
                if (U8(kStick) != 0u)
                {
                    if (fle(10000.0f, F32(kStickPower)))
                        U8(0x1602u) = uint8_t{2};
                    if (U8(0x2F7u) != 0u && this->rdU8(kHeld) == 0u)
                        orFlag(kFlags, 0x8000u);
                }
                jumpCheck(0x10C90Cu, 0x10C91Cu);
            }
        };

        // cPartner_moveHover (cod/00100ce0.c): Gene's coat while the roulette's sway bit (+0x3AC & 0x800 of the player) is up: the wind
        // push is (sin(phase) + 1) / 2 x 0.1 along the unit of the wind vector turned by his heading, the phase 0x3BC740 += 0.8 a frame.
        constexpr uint32_t kMtxRotY = 0x147988u; // MtxInitRotY(mtx, f12)
        constexpr uint32_t kVecLength = 0x101E28u; // Tramp_001F7DF8_00101E28(&v): f0 = its length
        constexpr uint32_t kSin = 0x1F7EF0u;       // capVu0Sin(f12)
        constexpr uint32_t kClothStep = 0x104010u; // func_00104010(self, work, self + 0x4D0)
        constexpr uint32_t kWind = 0x3BC730u;      // the wind x, y, z (+0x0, +0x4, +0x8), the strength (+0xC), the phase (+0x10), its step (+0x14)
        template <class Env>
        struct Hover100CE0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0xB0u;
            static constexpr uint32_t kSize = 0x20D4u; // cPartner: the cloth work at +0x2050, the target at +0x20D0
            explicit Hover100CE0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                if (U16(0x2FEu) == 0x101u) // ACTOR_PARTNER
                {
                    const uint32_t flags = U32(0x20ACu);
                    const uint32_t target = U32(0x20D0u);
                    U32(0x20ACu) = flags & ~0x400u;
                    if (target != 0u && this->template mem<uint16_t>(target + 0x2FEu) == 0x100u) // ACTOR_PLAYER
                    {
                        const uint32_t pl = call(kGetPlayer, 0x100D3Cu, {});
                        if ((this->template mem<uint16_t>(pl + 0x3ACu) & 0x800u) != 0u)
                            wind(pl);
                    }
                }
                call(kClothStep, 0x100EC0u, {s(), word(self + 0x2050u), word(self + 0x4D0u)});
            }
            void wind(uint32_t pl)
            {
                const uint32_t mtx = this->localAddress(0u), v = this->localAddress(0x40u), unit = this->localAddress(0x60u), copy = this->localAddress(0x50u);
                this->setLocalVec(0x40u, 0.0f, 0.0f, 0.0f, 1.0f); // sqc2 vf0
                const float rotY = rdF(pl + 0x104u);
                call(kMtxRotY, 0x100D60u, {word(mtx)}, {rotY});
                this->template mem<float>(v) = rdF(kWind);
                this->template mem<float>(v + 4u) = rdF(kWind + 4u);
                this->template mem<float>(v + 8u) = rdF(kWind + 8u);
                call(kApplyMatrix, 0x100D94u, {word(v), word(mtx), word(v)});
                this->setLocalVec(0x60u, 0.0f, 0.0f, 0.0f, 1.0f); // sqc2 vf0
                call(kVecLength, 0x100DA0u, {word(v)});
                const float length = f0();
                if (flt(0.0f, length))
                {
                    const float inv = FPU_DIV_S(1.0f, length);
                    const float x = rdF(v), y = rdF(v + 4u), z = rdF(v + 8u), w = rdF(v + 12u);
                    this->template mem<float>(unit + 12u) = w;
                    this->template mem<float>(unit + 8u) = fmul(z, inv);
                    this->template mem<float>(unit) = fmul(x, inv);
                    this->template mem<float>(unit + 4u) = fmul(y, inv);
                }
                this->storeVec(copy, this->loadVec(unit));
                this->template mem<float>(v + 4u) = rdF(copy + 4u);
                this->template mem<float>(v + 8u) = rdF(copy + 8u);
                this->template mem<float>(v) = rdF(copy);
                const float phase0 = rdF(kWind + 0x10u);
                call(kSin, 0x100E28u, {}, {phase0});
                float push = fadd(f0(), 1.0f);
                const float step = rdF(kWind + 0x14u), strength = rdF(kWind + 0xCu);
                float phase = rdF(kWind + 0x10u);
                phase = rate::k() > 1u ? phase + step * rate::perUpdate() : fadd(phase, step); // [fr] km_fps60_coat_wind: 0.4 a frame at 60
                push = fmul(push, 0.5f);
                this->template mem<float>(kWind + 0x10u) = phase;
                push = fmul(push, strength);
                call(kAdjustTheta, 0x100E68u, {}, {phase});
                this->template mem<float>(kWind + 0x10u) = f0();
                const __m128 a = this->loadVec(v);
                this->storeVec(v, PS2_VBLEND(a, PS2_VMUL(a, _mm_set1_ps(push)), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                U32(0x20B0u) = this->template mem<uint32_t>(v);
                U32(0x20B4u) = this->template mem<uint32_t>(v + 4u);
                U32(0x20B8u) = this->template mem<uint32_t>(v + 8u);
                orFlag(0x20ACu, 0x400u);
            }
        };

        // The held update's work through the native's env (step_hold.h runHeld's Act, as cEm00_dispatch.cpp's): RAM through the env, the repeats
        // as host calls; the commit side only in the real run.
        template <class Env>
        struct HoldAct
        {
            static constexpr bool kReal = std::is_same_v<Env, RealEnv>;
            Env &env;
            R5900Context *ctx;
            uint32_t objAt;
            uint32_t &handler;
            void callsBegin()
            {
                if constexpr (kReal)
                    rate::hold::heldCalls(true);
            }
            void callsEnd()
            {
                if constexpr (kReal)
                    rate::hold::heldCalls(false);
            }
            uint32_t read32(uint32_t offset) { return ee::read32(env, objAt + offset); }
            void write32(uint32_t offset, uint32_t v) { ee::write32(env, objAt + offset, v); }
            void setF32(uint32_t offset, float v) { write32(offset, floatToBits(v)); }
            void call(uint32_t fn, uint32_t a0, float f12) { hostCall(env, ctx, fn, {a0}, 1, f12); }
            void request(const rate::hold::ActionRequest &r)
            {
                hostCall(env, ctx, r.fn, {r.args[0], r.args[1], r.args[2], r.args[3], r.args[4], r.args[5], r.args[6]});
            }
            void noop() { handler = rate::hold::kNoOp; }
        };

        // func_0010B6B0 (cod/00102728.c): Gene's mode 0 dispatcher: runs the handler of the phase (+0x2F5) from the table D_003BD0F0 once an update:
        // {delta s16, index s16, function | field offset s16}: a direct function on self + delta, or (index >= 0) entry index of the vtable at the
        // field, whose own {delta, function} adds. A phase past 0x46 is 0.
        constexpr uint32_t kGenePhases = 0x3BD0F0u;
        constexpr uint32_t kGenePhaseCount = 0x47u;
        template <class Env>
        struct Dispatch10B6B0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x10u;
            explicit Dispatch10B6B0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            // [fr] the step hold before the handler's jalr (km_fps60_gene_step_hold at 0x10B740 / 0x10B744; k > 1): a change the handler made on the update before is held (the jalr goes to NoOp_100318, the tick's work is repeated)
            void stepHold(uint32_t &handler)
            {
                rate::hold::Dispatch d;
                d.obj = self;
                d.state = U32(rate::hold::kState);
                d.motion = U32(rate::hold::kMotion);
                d.counter = frameCounter(this->env);
                d.gene = true;
                const rate::hold::Plan p = rate::hold::decide(d);
                if constexpr (Gs<Env>::kReal)
                    rate::hold::begin(d, this->env.ram);
                if (p.held)
                {
                    HoldAct<Env> act{this->env, this->ctx, this->at, handler};
                    rate::hold::runHeld(p, self, act);
                    if constexpr (Gs<Env>::kReal)
                        rate::hold::afterHeld(d, this->env.ram);
                }
                if constexpr (Gs<Env>::kReal)
                    rate::hold::upkeep(d.counter);
            }
            void run()
            {
                if (U8(0x2F5u) >= kGenePhaseCount)
                    U8(0x2F5u) = uint8_t{0};
                const uint32_t phase = U8(0x2F5u);
                const uint32_t e = kGenePhases + 8u * phase;
                const int32_t delta = this->template mem<int16_t>(e);
                const int32_t index = this->template mem<int16_t>(e + 2u);
                uint32_t handler = 0u, arg = 0u;
                if (index < 0)
                {
                    handler = rdU32(e + 4u);
                    arg = self + static_cast<uint32_t>(delta);
                }
                else
                {
                    const int32_t field = this->template mem<int16_t>(e + 4u);
                    const uint32_t vtable = rdU32(self + static_cast<uint32_t>(field));
                    const uint32_t entry = vtable + (static_cast<uint32_t>(index) << 3) - 8u;
                    handler = rdU32(entry + 4u);
                    arg = self + static_cast<uint32_t>(static_cast<int32_t>(this->template mem<int16_t>(entry)) + delta);
                }
                if (rate::k() > 1u)
                    stepHold(handler); // [fr]
                ee::setLow64(this->ctx, ee::a0, word(arg).v);
                this->env.callGuest(this->ctx, handler, kamite::native::Ra{0x10B750u}, true, 1, 0);
                if constexpr (Gs<Env>::kReal)
                    if (rate::k() > 1u)
                        rate::hold::handlerEnd(this->env.ram); // [fr] km_fps60_hold_handler_end
            }
        };

        template <class Env, template <class> class S>
        bool plain(Env &env, R5900Context *ctx)
        {
            S<Env> h(env, ctx);
            if (!h.enter(S<Env>::kSize, S<Env>::kFrame))
                return false;
            h.run();
            return h.leave();
        }
        template <bool (*Real)(RealEnv &, R5900Context *), bool (*Shadow)(ShadowEnv &, R5900Context *)>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(handlerNative(name, address, size, "gene_states", true, &guest::onFiber<Real>, Shadow));
        }
        template <template <class> class S>
        void addPlain(const char *name, uint32_t address, uint32_t size)
        {
            add<&plain<RealEnv, S>, &plain<ShadowEnv, S>>(name, address, size);
        }
    }

    // Family "gene_states" (KAMITE_NATIVE_GENE_STATES=0 / KAMITE_NATIVE_OFF=gene_states: the recompiled functions with their hooks).
    void registerStatesCNatives()
    {
        addPlain<Subscreen10B780>("StepPlayerSubscreenMode_10B780", 0x10B780u, 0x108u);
        addPlain<Crouch10B9C0>("func_0010B9C0", 0x10B9C0u, 0x300u);
        addPlain<Down10CD38>("func_0010CD38", 0x10CD38u, 0x3A8u);
        addPlain<Counted10D0E0>("pl00_stepCountedAttack", 0x10D0E0u, 0x2C8u);
        addPlain<Charged10DE70>("func_0010DE70", 0x10DE70u, 0x3C0u);
        addPlain<Lunge10E230>("func_0010E230", 0x10E230u, 0x388u);
        addPlain<Charge10E5B8>("func_0010E5B8", 0x10E5B8u, 0x640u);
        addPlain<Hit10EBF8>("func_0010EBF8", 0x10EBF8u, 0x288u);
        addPlain<Burst10EE80>("func_0010EE80", 0x10EE80u, 0x370u);
        addPlain<Burst10F1F0>("func_0010F1F0", 0x10F1F0u, 0x2C8u);
        addPlain<Hit10F4B8>("func_0010F4B8", 0x10F4B8u, 0x268u);
        addPlain<Stand10FE18>("func_0010FE18", 0x10FE18u, 0x168u);
        addPlain<Slide10FF80>("func_0010FF80", 0x10FF80u, 0x228u);
        addPlain<Hover100CE0>("cPartner_moveHover", 0x100CE0u, 0x1F8u);
        addPlain<Dispatch10B6B0>("func_0010B6B0", 0x10B6B0u, 0xB0u);
        addPlain<Recover10CB10>("func_0010CB10", 0x10CB10u, 0x148u);
        addPlain<Dodge10CC58>("UpdateStatePhase2F6_10CC58", 0x10CC58u, 0xE0u);
        addPlain<Run10C300>("func_0010C300", 0x10C300u, 0x2A8u);
        addPlain<Run10C5A8>("func_0010C5A8", 0x10C5A8u, 0x388u);
        addPlain<Run10C930>("func_0010C930", 0x10C930u, 0x1E0u);
    }
}
