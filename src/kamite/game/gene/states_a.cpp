// Gene's small state handlers, native (Native 60 FPS, family "gene_states"): the holds and finishers, the hit reactions and the
// short moves of mode / phase tables in 0x116000..0x12C000 (the decomp's src/cod/*.c, named below). Every function is a
// step switch whose cases run on into the next one; the step stores that do are marked nextStepInto() (the step hold).
//
// Frame-rate lines are marked [fr] (kamite/game/handler.h has each rule and the hook it stands for). At 30 they are the decomp's.

#include "kamite/game/handler.h"
#include "kamite/mash_assist.h"

#include <cmath>
#include <iterator>

namespace kamite::game::gene
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names).
        constexpr uint32_t kSetActive = 0x1351D8u;      // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kSetPlCatched = 0x2930F0u;   // cEmManage_SetPlCatched(&D_005864F0)
        constexpr uint32_t kSetSlotWait = 0x292030u;    // cEmManage_SetSlotWait(&D_005864F0, 2)
        constexpr uint32_t kSetSpeedRate = 0x292F38u;   // cEmManage_SetSpeedRate(&D_005864F0, f12)
        constexpr uint32_t kDropHeld = 0x12AC28u;       // CallWithAndClearField698_12AC28(self)
        constexpr uint32_t kCatchReset = 0x12B928u;     // func_0012B928(self)
        constexpr uint32_t kPlaceAt = 0x1299F0u;        // func_001299F0(self, enemy, offset[4], how, f12 angle)
        constexpr uint32_t kGetPlMotion = 0x23A300u;    // cEm00_GetPlMotion(enemy, motion, f12, f13)
        constexpr uint32_t kAddLevelPoint = 0x1FA280u;  // cCoreSave_addGameLevelPoint(&D_00569B70, n)
        constexpr uint32_t kFaceMotion = 0x124EC0u;     // func_00124EC0(self)
        constexpr uint32_t kMoveMotion = 0x157C18u;     // moveMotion(self): nonzero at the motion's end
        constexpr uint32_t kClearMotionCam = 0x124F60u; // pl00_clearMotionCam(self, a, b)
        constexpr uint32_t kNullRotation = 0x14F9F0u;   // cObjBase_addNullSpeed_Rotation(self, f12)
        constexpr uint32_t kNullSpeed = 0x14F928u;      // cObjBase_addNullSpeed(self, f12)
        constexpr uint32_t kPlayMotion = 0x2A8578u;     // func_002A8578(obj, start, end, blend, f12 0.0, 0, 0)
        constexpr uint32_t kClearTarget = 0x124E58u;    // Obj0000_Clear_Fields_640_648_124E58(self)
        constexpr uint32_t kSetFieldsA = 0x10A408u;     // Obj0000_Set_Fields_1668_1660_1670_1678_1680_10A408(self, n, a, b, 0, 0xA)
        constexpr uint32_t kSetFieldsB = 0x10A420u;     // Obj0000_Set_Fields_166C_1664_1674_167C_Short_1682_10A420(self, n, a, b, 0, 0xA)
        constexpr uint32_t kHeatSwitch = 0x123938u;     // func_00123938(self, 1): nonzero ends the state
        constexpr uint32_t kTail = 0x10A438u;           // func_0010A438(self)
        constexpr uint32_t kApplyMatrix = 0x30A2B0u;    // sceVu0ApplyMatrix(out, mtx, in)
        constexpr uint32_t kAdjustTheta = 0x1F7D48u;    // Adjust_theta(f12)
        constexpr uint32_t kSeCall = 0x2CBA48u;         // cSnd_SeCall_2CBA48(&D_005FEE00, bank, id, owner, 0, 0, 0, 0)
        constexpr uint32_t kStopMove = 0x1268F0u;       // func_001268F0(self)
        constexpr uint32_t kBlockAction = 0x12C540u;    // func_0012C540(self, 1)
        constexpr uint32_t kIsPlaying = 0x10B2E8u;      // func_0010B2E8(self, 0)
        constexpr uint32_t kIrand = 0x31CFE0u;          // irand()
        constexpr uint32_t kHurtAll = 0x12C348u;        // func_0012C348(self, n)
        constexpr uint32_t kHurtSet = 0x12C0F8u;        // func_0012C0F8(self, damage)
        constexpr uint32_t kAtan2 = 0x1F8180u;          // capVu0Atan2(f12 x, f13 z)
        constexpr uint32_t kMashPrompt = 0x2DB770u;     // func_002DB770()
        constexpr uint32_t kDieDemoStart = 0x2CA718u;   // cSnd_DieDemoStart(&D_005FEE00)
        constexpr uint32_t kGetLevel = 0x1FA010u;       // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kSubHeat = 0x2A9AD0u;        // cHeatSys_SubHeatGage(&D_005CB000, 0, f12)
        constexpr uint32_t kInitRotY = 0x147988u;       // MtxInitRotY(mtx, f12)
        constexpr uint32_t kStopMove2 = 0x126770u;      // func_00126770(self)

        constexpr uint32_t kCollision = 0x462FC0u, kEmManage = 0x5864F0u, kCoreSave = 0x569B70u, kHeatSys = 0x5CB000u, kSound = 0x5FEE00u;
        constexpr uint32_t kObjectSize = 0x1688u;
        constexpr float kPi = 3.14159274f;

        // Gene's fields (pl00; the decomp's unkNNN).
        constexpr uint32_t kPack = 0x304u;       // the motion pack
        constexpr uint32_t kCaught = 0x694u;     // the enemy he holds
        constexpr uint32_t kFollowLeft = 0x56Eu; // short: frames he moves with the held enemy
        constexpr uint32_t kMove = 0x550u;       // cVec: an object's move this frame
        constexpr uint32_t kFlags = 0x15F4u;
        constexpr uint32_t kPadBtn = 0x7474A8u;   // the buttons pressed this frame (D_007474A0 + 8)
        constexpr uint32_t kPadRaw = 0x7474A0u;   // D_007474A0
        constexpr uint32_t kFlagsWord = 0x747A24u; // D_00747A24

        // [fr] a per-frame step, halved at 60 (km_fps60_tension_drain)
        float halved(float x) { return rate::k() > 1u ? x * rate::perUpdate() : x; } // 1 / k

        // Common steps of a Gene state.
        template <class Env>
        struct Gs : Handler<Env>
        {
            using H = Handler<Env>;
            using H::obj, H::s, H::self, H::env, H::call, H::f0;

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
            int32_t rdI32(uint32_t a) const { return this->template mem<int32_t>(a); }
            uint32_t rdU16(uint32_t a) const { return this->template mem<uint16_t>(a); }
            float rdF(uint32_t a) const { return this->template mem<float>(a); }
            void wrU32(uint32_t a, uint32_t v) const { this->template mem<uint32_t>(a) = v; }
            void wrF(uint32_t a, float v) const { this->template mem<float>(a) = v; }

            uint32_t pack() const { return U32(kPack); }
            // the pack's record at `offset`: an offset from the pack, as an address
            uint32_t rec(uint32_t offset) const
            {
                const uint32_t p = pack();
                return rdU32(p + offset) + p;
            }
            void play(Arg who, uint32_t start, uint32_t end, uint32_t blend, uint32_t ra)
            {
                call(kPlayMotion, ra, {who, word(start), word(end), word(blend), word(0u), word(0u)}, {0.0f});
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
            void setFields(uint32_t n, uint32_t a, uint32_t b, uint32_t raA, uint32_t raB)
            {
                call(kSetFieldsA, raA, {s(), word(n), word(a), word(b), word(0u), word(0xAu)});
                call(kSetFieldsB, raB, {s(), word(n), word(a), word(b), word(0u), word(0xAu)});
            }
            void nullSpeeds(uint32_t raRotation, uint32_t raSpeed)
            {
                call(kNullRotation, raRotation, {s()}, {1.0f});
                call(kNullSpeed, raSpeed, {s()}, {1.0f});
            }
            void clearCam(uint32_t ra, uint32_t a = 0u, uint32_t b = 0u) { call(kClearMotionCam, ra, {s(), word(a), word(b)}); }
            // mode / phase / step / stepArg = 0 once the motion has ended, the camera released
            void endState(uint32_t raCam)
            {
                clearCam(raCam);
                this->setState(0, 0, 0, 0);
            }
            void addLevel(int32_t n, uint32_t ra) { call(kAddLevelPoint, ra, {word(kCoreSave), word(static_cast<uint32_t>(n))}); }
            void sound(uint32_t id, uint32_t ra) { call(kSeCall, ra, {word(kSound), word(0u), word(id), s(), word(0u), word(0u), word(0u), word(0u)}); }
            // func_001299F0(self, enemy, {x, 0, z, 1}, how, f12 angle): Gene placed against the enemy
            void placeAt(uint32_t enemy, float x, float z, uint32_t how, float angle, uint32_t ra)
            {
                this->setLocalVec(0u, x, 0.0f, z, 1.0f);
                call(kPlaceAt, ra, {s(), word(enemy), word(this->localAddress(0u)), word(how)}, {angle});
            }
            // cEm00_GetPlMotion(enemy, motion, f12, f13): the enemy plays its half of the pair's motion
            void pairMotion(uint32_t enemy, uint32_t motion, float f12, float f13, uint32_t ra)
            {
                call(kGetPlMotion, ra, {word(enemy), word(motion)}, {f12, f13});
            }
            // `irand() % n` (unsigned: the original divides with divu)
            uint32_t irandMod(uint32_t ra, uint32_t n) { return call(kIrand, ra, {}) % n; }
            // `irand() & mask`
            uint32_t irandMask(uint32_t ra, uint32_t mask) { return call(kIrand, ra, {}) & mask; }
            // the bytes mode / phase / step / stepArg, written one by one as the decomp does
            void clearBytes() const
            {
                U8(0x2F4u) = uint8_t{0};
                U8(0x2F5u) = uint8_t{0};
                U8(0x2F6u) = uint8_t{0};
                U8(0x2F7u) = uint8_t{0};
            }
            // CVEC_PUT: d.xyz = s.xyz (nothing when they are the same vector)
            void copyXyz(uint32_t d, uint32_t from) const
            {
                if (d != from)
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        wrU32(d + i, rdU32(from + i));
            }
            // who.rot.y = Adjust_theta(y)
            void turnTo(uint32_t who, float y, uint32_t ra)
            {
                wrF(who + 0x104u, y);
                call(kAdjustTheta, ra, {}, {y});
                wrF(who + 0x104u, f0());
            }
            // the held enemy's move this frame added to Gene's position, for the frames left in +0x56E
            void follow(uint32_t enemy)
            {
                const auto left = I16(kFollowLeft);
                if (left != 0 && enemy != 0u)
                {
                    this->countDown(left); // [fr]
                    this->addXyz(obj().pos(), enemy + kMove);
                }
            }
            void holdHeader(uint32_t raActive, uint32_t raCatched)
            {
                call(kSetActive, raActive, {word(kCollision), s(), word(0u)});
                call(kSetPlCatched, raCatched, {word(kEmManage)});
            }
            void slotWait(uint32_t ra) { call(kSetSlotWait, ra, {word(kEmManage), word(2u)}); }
            // the end of a state that may be cut short: the heat switch, else the slow-motion
            void orFlag(uint32_t offset, uint32_t bits) const { U32(offset) = U32(offset) | bits; }
        };

#define GS_USING                                                                                                                         \
    using G = Gs<Env>;                                                                                                                   \
    using G::obj, G::s, G::self, G::call, G::I8, G::U8, G::I16, G::U16, G::I32, G::U32, G::F32, G::rdU32, G::rdI32, G::rdU16, G::rdF, \
        G::wrU32, G::wrF, G::pack, G::rec, G::play, G::playRec, G::clearCombo, G::setFields, G::nullSpeeds, G::clearCam, G::endState,   \
        G::addLevel, G::sound, G::placeAt, G::pairMotion, G::irandMod, G::irandMask, G::clearBytes, G::copyXyz, G::turnTo, G::follow, G::holdHeader, G::slotWait, G::orFlag, G::f0

        // ---------------------------------------------------------------------------------------------------------------
        // func_001160A0 (cod/0010fe18.c): he is placed at the saved spot (+0x660 / +0x668), plays a pack record and waits for its end.
        template <class Env>
        struct Return160A0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Return160A0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kStopMove, 0x1160ECu, {s()});
                    call(kClearTarget, 0x1160F4u, {s()});
                    wrF(U32(0xF0u), F32(0x660u));
                    wrF(U32(0xF0u) + 8u, F32(0x668u));
                    copyXyz(self + 0x490u, U32(0xF0u));
                    obj().rot().y() = F32(0x670u);
                    playRec(0x954u, 0x958u, 0u, 0x116168u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x11617Cu, {s()});
                    if (call(kMoveMotion, 0x116184u, {s()}) != 0u)
                    {
                        clearCam(0x116198u, 1u, 0u);
                        this->setState(0, 0, 0, 0);
                    }
                    nullSpeeds(0x1161BCu, 0x1161C8u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_001161E0 (UpdateAttackState2F6_1161E0): plays a pack record (+0x8D8) and runs it out (the state is left by others).
        template <class Env>
        struct Play161E0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Play161E0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                orFlag(kFlags, 0x2080u);
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kStopMove, 0x116238u, {s()});
                    call(kClearTarget, 0x116240u, {s()});
                    playRec(0x8D8u, 0x8DCu, 0u, 0x11626Cu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x116288u, {s()});
                    call(kMoveMotion, 0x116290u, {s()});
                    nullSpeeds(0x11629Cu, 0x1162A8u);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // A hold that sets Gene against the enemy he has, plays the pair's motion and follows the enemy's move for a few frames.
        // func_00117600, func_001177F8, func_00117F78 (the same template in the decomp: cod/00117600.c, 001177f8.c, 0010c930.c).
        struct Finisher
        {
            uint32_t address, size;
            uint32_t ra[13]; // the original's calls in address order: SetActive, SetPlCatched, SetSlotWait, DropHeld, CatchReset, PlaceAt, GetPlMotion,
                             // AddLevelPoint, FaceMotion, MoveMotion, ClearMotionCam, NullRotation, NullSpeed
            bool scaled;     // the offset is divided by the enemy's size (+0x110 / +0x118)
            float x, z;
            uint32_t motion;
            int16_t frames;  // the frames he follows the enemy
            bool clampHp;    // hp 0 becomes 1
            bool faceFirst;  // the face call before the follow
        };
        constexpr Finisher kFinishers[] = {
            {0x117600u, 0x1F8u, {0x117650u, 0x117660u, 0x11766Cu, 0x1176A0u, 0x1176A8u, 0x11770Cu, 0x117720u, 0x117730u, 0x117760u, 0x117798u, 0x1177ACu, 0x1177D0u, 0x1177DCu},
             true, -0.5842f, 0.1376f, 0x38u, 0x1E, true, true},
            {0x1177F8u, 0x1D0u, {0x117848u, 0x117858u, 0x117864u, 0x117898u, 0x1178A0u, 0x1178ECu, 0x117900u, 0x117910u, 0x11795Cu, 0x117964u, 0x117978u, 0x11799Cu, 0x1179A8u},
             false, -0.329299986f, 1.66460001f, 0x39u, 0xF, false, false},
            {0x117F78u, 0x1E0u, {0x117FC8u, 0x117FD8u, 0x117FE4u, 0x118018u, 0x118020u, 0x11806Cu, 0x118080u, 0x118090u, 0x1180C0u, 0x1180F8u, 0x11810Cu, 0x118130u, 0x11813Cu},
             false, -0.51910001f, 0.0427000001f, 0x3Du, 0x1E, true, true},
        };

        template <class Env>
        struct FinisherState : Gs<Env>
        {
            GS_USING;
            const Finisher &m;
            static constexpr uint32_t kFrame = 0x60u;
            FinisherState(Env &e, R5900Context *c, const Finisher &f) : G(e, c, kFrame), m(f) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(m.ra[0], m.ra[1]);
                slotWait(m.ra[2]);
                orFlag(kFlags, 0x80000u);
                switch (obj().step())
                {
                case 0:
                {
                    call(kDropHeld, m.ra[3], {s()});
                    call(kCatchReset, m.ra[4], {s()});
                    float x = m.x, z = m.z;
                    if (m.scaled)
                    {
                        x = fmul(FPU_DIV_S(1.0f, rdF(enemy + 0x110u)), x);
                        z = fmul(FPU_DIV_S(1.0f, rdF(enemy + 0x118u)), z);
                    }
                    this->setLocalVec(0u, x, 0.0f, z, 1.0f);
                    call(kPlaceAt, m.ra[5], {s(), word(enemy), word(this->localAddress(0u)), word(0u)}, {0.0f});
                    call(kGetPlMotion, m.ra[6], {word(enemy), word(m.motion)}, {0.0f, 0.0f});
                    addLevel(100, m.ra[7]);
                    if (m.clampHp && obj().hp() <= 0)
                        obj().hp() = int16_t{1};
                    I16(kFollowLeft) = m.frames;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (m.faceFirst)
                    {
                        call(kFaceMotion, m.ra[8], {s()});
                        follow(enemy);
                    }
                    else
                    {
                        follow(enemy);
                        call(kFaceMotion, m.ra[8], {s()});
                    }
                    if (call(kMoveMotion, m.ra[9], {s()}) != 0u)
                        this->endState(m.ra[10]);
                    nullSpeeds(m.ra[11], m.ra[12]);
                    break;
                default:
                    break;
                }
            }
        };

        // func_0011A060 (cod/0011a060.c): the hold that turns the enemy's matrix into Gene's place; the end of the state may cut it short.
        template <class Env>
        struct Hold11A060 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x70u;
            explicit Hold11A060(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x11A0C0u, 0x11A0C8u);
                slotWait(0x11A0D4u);
                orFlag(kFlags, 0x200u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x11A104u, {s()});
                    call(kCatchReset, 0x11A10Cu, {s()});
                    if (enemy != 0u)
                    {
                        const uint32_t v = this->localAddress(0u);
                        this->setLocalVec(0u, 0.0f, 0.0f, 0.99630004f, 1.0f);
                        call(kApplyMatrix, 0x11A140u, {word(v), word(enemy + 0x80u), word(v)});
                        wrF(U32(0xF0u), this->template local<float>(0u));
                        wrF(U32(0xF0u) + 8u, this->template local<float>(8u));
                        turnTo(self, fadd(rdF(enemy + 0x104u), kPi), 0x11A178u);
                    }
                    call(kGetPlMotion, 0x11A190u, {word(enemy), word(0x52u)}, {0.0f, 0.0f});
                    clearCombo();
                    call(kClearTarget, 0x11A1A0u, {s()});
                    setFields(5u, 0u, 0x2Au, 0x11A1BCu, 0x11A1D8u);
                    U8(0x1684u) = uint8_t{1};
                    addLevel(100, 0x11A1F0u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x11A204u, {s()});
                    if (call(kMoveMotion, 0x11A20Cu, {s()}) != 0u)
                        this->endState(0x11A220u);
                    nullSpeeds(0x11A244u, 0x11A250u);
                    break;
                default:
                    break;
                }
                if (call(kHeatSwitch, 0x11A25Cu, {s(), word(1u)}) != 0u)
                    clearCam(0x11A270u);
                else if ((obj().seqFlags() & 0x100u) != 0u)
                    call(kSetSpeedRate, 0x11A29Cu, {word(kEmManage)}, {0.1f});
            }
        };

        // func_0011A2C0 (cod/0011a2c0.c): the same, placed straight in front of the enemy; a sound while func_0010B2E8 says so.
        template <class Env>
        struct Hold11A2C0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x70u;
            explicit Hold11A2C0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().objFlags() = obj().objFlags() | 0x10000;
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x11A320u, 0x11A328u);
                slotWait(0x11A334u);
                orFlag(kFlags, 0x200u);
                if (call(kIsPlaying, 0x11A34Cu, {s(), word(0u)}) != 0u)
                    sound(0x32u, 0x11A378u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x11A39Cu, {s()});
                    call(kCatchReset, 0x11A3A4u, {s()});
                    this->setLocalVec(0u, 0.0f, 0.0f, 1.8f, 1.0f);
                    call(kPlaceAt, 0x11A3E4u, {s(), word(enemy), word(this->localAddress(0u)), word(0u)}, {0.0f});
                    call(kGetPlMotion, 0x11A3F8u, {word(enemy), word(0x53u)}, {0.0f, 0.0f});
                    clearCombo();
                    call(kClearTarget, 0x11A408u, {s()});
                    setFields(5u, 0u, 0x2Au, 0x11A424u, 0x11A440u);
                    U8(0x1684u) = uint8_t{1};
                    addLevel(100, 0x11A458u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x11A46Cu, {s()});
                    if (call(kMoveMotion, 0x11A474u, {s()}) != 0u)
                        this->endState(0x11A488u);
                    nullSpeeds(0x11A4ACu, 0x11A4B8u);
                    break;
                default:
                    break;
                }
                call(kTail, 0x11A4C0u, {s()});
                if (call(kHeatSwitch, 0x11A4CCu, {s(), word(1u)}) != 0u)
                    clearCam(0x11A4E0u);
                else if ((obj().seqFlags() & 0x100u) != 0u)
                    call(kSetSpeedRate, 0x11A50Cu, {word(kEmManage)}, {0.1f});
            }
        };

        // func_0011A530 (cod/00102938.c): a pack motion, picked by what Gene holds / is held by, played to its end.
        template <class Env>
        struct Pick11A530 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Pick11A530(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                orFlag(kFlags, 0x80u);
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    const uint32_t t0 = pack();
                    uint32_t p1 = rdU32(t0 + 0x28u) + t0, p2 = rdU32(t0 + 0x2Cu) + t0;
                    if (U32(0x6A0u) != 0u)
                    {
                        play(word(U32(0x6A0u)), rdU32(t0 + 0x36Cu) + t0, rdU32(t0 + 0x388u) + t0, 10u, 0x11A5B8u);
                        p1 = rec(0x344u);
                        p2 = rec(0x348u);
                        obj().stepArg() = uint8_t{3};
                    }
                    if (U32(0x698u) != 0u)
                    {
                        p1 = rec(0x3ACu);
                        p2 = rec(0x3B0u);
                        obj().stepArg() = uint8_t{3};
                    }
                    play(s(), p1, p2, 3u, 0x11A614u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    call(kMoveMotion, 0x11A630u, {s()});
                    nullSpeeds(0x11A63Cu, 0x11A648u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_0011A660 (cod/0011a660.c): a counter that plays a motion, locks actions, plays a second and a third (steps 0..5).
        template <class Env>
        struct Chain11A660 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x20u;
            explicit Chain11A660(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void markObject() const
            {
                obj().objFlags() = obj().objFlags() | 2;
                const uint32_t p = U32(0x68Cu);
                if (p != 0u)
                    wrU32(p + 0x250u, rdU32(p + 0x250u) | 2u);
            }
            void run()
            {
                call(kSetActive, 0x11A684u, {word(kCollision), s(), word(0u)});
                obj().hitFlash() = 2.0f;
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    playRec(0x6F0u, 0x6F4u, 3u, 0x11A6ECu);
                    call(kDropHeld, 0x11A6F4u, {s()});
                    call(kCatchReset, 0x11A6FCu, {s()});
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    if (call(kMoveMotion, 0x11A710u, {s()}) == 0u)
                        return;
                    call(kBlockAction, 0x11A724u, {s(), word(1u)});
                    this->nextStep();
                    markObject();
                    break;
                case 2:
                    playRec(0x28u, 0x2Cu, 3u, 0x11A76Cu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    call(kMoveMotion, 0x11A780u, {s()});
                    orFlag(kFlags, 0x1000u);
                    markObject();
                    break;
                case 4:
                    clearCombo();
                    playRec(0x6F8u, 0x6FCu, 0u, 0x11A7E4u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5:
                    if (call(kMoveMotion, 0x11A7F8u, {s()}) == 0u)
                        return;
                    this->setState(0, 0, 0, 0);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // The hit reactions that play one of several pack motions and wait for its end (cod/0011a8f8.c, 00111210.c, 0011ac80.c,
        // 00111a20.c). The motion is picked by irand; the end of the state is left to func_00123938.
        template <class Env>
        struct Flinch11A8F8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Flinch11A8F8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                static constexpr uint32_t kRec[3][2] = {{0x140u, 0x144u}, {0x4DCu, 0x4E0u}, {0x4E4u, 0x4E8u}};
                switch (obj().step())
                {
                case 0:
                {
                    const uint32_t r = irandMod(0x11A930u, 3u);
                    playRec(kRec[r][0], kRec[r][1], 1u, 0x11A9A4u);
                    sound(0xCEu, 0x11A9CCu);
                    call(kHurtAll, 0x11A9D8u, {s(), word(0u)});
                    clearCam(0x11A9E8u);
                    call(kDropHeld, 0x11A9F0u, {s()});
                    call(kCatchReset, 0x11A9F8u, {s()});
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (call(kMoveMotion, 0x11AA0Cu, {s()}) != 0u)
                    {
                        if (call(kHeatSwitch, 0x11AA20u, {s(), word(1u)}) != 0u)
                            return;
                        clearBytes();
                    }
                    nullSpeeds(0x11AA4Cu, 0x11AA58u);
                    break;
                default:
                    break;
                }
                if (fle(obj().hitFlash(), 1.0f))
                    obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 0x40u);
                call(kHeatSwitch, 0x11AA8Cu, {s(), word(1u)});
            }
        };

        template <class Env>
        struct Flinch11AAA0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Flinch11AAA0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                static constexpr uint32_t kRec[4][2] = {{0x148u, 0x14Cu}, {0x150u, 0x154u}, {0x4ECu, 0x4F0u}, {0x4F4u, 0x4F8u}};
                switch (obj().step())
                {
                case 0:
                {
                    const uint32_t r = irandMask(0x11AAD8u, 3u);
                    playRec(kRec[r][0], kRec[r][1], 1u, 0x11AB54u);
                    if (irandMask(0x11AB5Cu, 1u) != 0u)
                        sound(0xCFu, 0x11AB8Cu);
                    else
                        sound(0xD0u, 0x11ABBCu);
                    call(kHurtAll, 0x11ABC8u, {s(), word(1u)});
                    clearCam(0x11ABD8u);
                    call(kDropHeld, 0x11ABE0u, {s()});
                    call(kCatchReset, 0x11ABE8u, {s()});
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (call(kMoveMotion, 0x11ABFCu, {s()}) != 0u)
                        clearBytes();
                    nullSpeeds(0x11AC28u, 0x11AC34u);
                    break;
                default:
                    break;
                }
                if (fle(obj().hitFlash(), 1.0f))
                    obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 0x40u);
                call(kHeatSwitch, 0x11AC68u, {s(), word(1u)});
            }
        };

        // func_0011B900: the same as func_0011AAA0 with func_00126770, and the death check.
        template <class Env>
        struct Flinch11B900 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Flinch11B900(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void dead() const // hp <= 0 with the death motion done: the mode 2 state
            {
                U8(0x2F7u) = uint8_t{0};
                U8(0x2F5u) = uint8_t{0};
                U8(0x2F6u) = uint8_t{0};
                U8(0x2F4u) = uint8_t{2};
            }
            void run()
            {
                static constexpr uint32_t kRec[4][2] = {{0x148u, 0x14Cu}, {0x150u, 0x154u}, {0x4ECu, 0x4F0u}, {0x4F4u, 0x4F8u}};
                switch (obj().step())
                {
                case 0:
                {
                    const uint32_t r = irandMask(0x11B938u, 3u);
                    playRec(kRec[r][0], kRec[r][1], 1u, 0x11B9B4u);
                    if (irandMask(0x11B9BCu, 1u) != 0u)
                        sound(0xCFu, 0x11B9ECu);
                    else
                        sound(0xD0u, 0x11BA1Cu);
                    call(kHurtAll, 0x11BA28u, {s(), word(1u)});
                    clearCam(0x11BA38u);
                    call(kStopMove2, 0x11BA40u, {s()});
                    call(kDropHeld, 0x11BA48u, {s()});
                    call(kCatchReset, 0x11BA50u, {s()});
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (call(kMoveMotion, 0x11BA64u, {s()}) != 0u)
                    {
                        if (obj().hp() <= 0)
                        {
                            dead();
                            return;
                        }
                        clearBytes();
                    }
                    nullSpeeds(0x11BA9Cu, 0x11BAA8u);
                    break;
                default:
                    break;
                }
                if (obj().hp() <= 0)
                {
                    if ((obj().seqFlags() & 0x10u) != 0u)
                        dead();
                }
                else
                    call(kHeatSwitch, 0x11BAE0u, {s(), word(1u)});
            }
        };

        // func_0011AC80 (cod/0011ac80.c)
        template <class Env>
        struct Flinch11AC80 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Flinch11AC80(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                switch (obj().step())
                {
                case 0:
                {
                    const uint32_t p1 = rec(0x878u), p2 = rec(0x87Cu);
                    sound(0xCFu, 0x11ACF4u);
                    obj().hitFlash() = 10.0f;
                    play(s(), p1, p2, 1u, 0x11AD20u);
                    clearCam(0x11AD30u);
                    call(kHurtAll, 0x11AD3Cu, {s(), word(0u)});
                    if (irandMask(0x11AD44u, 1u) != 0u)
                    {
                        call(kDropHeld, 0x11AD58u, {s()});
                        call(kCatchReset, 0x11AD60u, {s()});
                    }
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (call(kMoveMotion, 0x11AD74u, {s()}) != 0u)
                        clearBytes();
                    nullSpeeds(0x11ADA0u, 0x11ADACu);
                    break;
                default:
                    break;
                }
                call(kHeatSwitch, 0x11ADB8u, {s(), word(1u)});
            }
        };

        // func_0011B280 (cod/0011b280.c): a motion picked by the pad / stepArg, then the heat switch and the tail.
        template <class Env>
        struct Pad11B280 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Pad11B280(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 15.0f;
                switch (obj().step())
                {
                case 0:
                {
                    uint32_t p1, p2;
                    if (U8(0x2F7u) != 0u || (rdU32(kPadRaw) & 0xF0u) != 0u)
                    {
                        p1 = rec(0x51Cu);
                        p2 = rec(0x520u);
                        setFields(10u, 0x17u, 0x2Au, 0x11B310u, 0x11B32Cu);
                        U8(0x1684u) = uint8_t{0};
                    }
                    else
                    {
                        p1 = rec(0x174u);
                        p2 = rec(0x178u);
                    }
                    play(s(), p1, p2, 10u, 0x11B364u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (call(kMoveMotion, 0x11B378u, {s()}) != 0u)
                        clearBytes();
                    nullSpeeds(0x11B3A4u, 0x11B3B0u);
                    if (call(kHeatSwitch, 0x11B3BCu, {s(), word(1u)}) == 0u)
                        call(kTail, 0x11B3CCu, {s()});
                    break;
                default:
                    break;
                }
            }
        };

        // cEm00_stepFaceLinkTarget (cod/0011b3e8.c): a motion at the start, the facing taken toward the target of the link record.
        template <class Env>
        struct FaceLink : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x90u;
            explicit FaceLink(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                switch (obj().step())
                {
                case 0:
                {
                    const uint32_t p1 = rec(0x270u), p2 = rec(0x274u);
                    sound(0xCFu, 0x11B464u);
                    sound(0x2Du, 0x11B488u);
                    sound(0x32u, 0x11B4ACu);
                    obj().hitFlash() = 5.0f;
                    call(kHurtAll, 0x11B4C4u, {s(), word(2u)});
                    call(kDropHeld, 0x11B4CCu, {s()});
                    call(kCatchReset, 0x11B4D4u, {s()});
                    call(kPlayMotion, 0x11B4F8u, {s(), word(p1), word(p2), word(2u), word(0u)}, {15.0f});
                    const uint32_t link = U32(0x678u);
                    if (link != 0u)
                    {
                        const uint32_t target = rdU32(link + 0x34u);
                        if (target != 0u)
                        {
                            this->setLocalVec(0x0u, 0.0f, 0.0f, 0.0f, 1.0f);
                            const uint32_t a = rdU32(target + 0xF0u);
                            this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                            const __m128 d = this->loadVec(a), e2 = this->loadVec(U32(0xF0u));
                            const __m128 diff = PS2_VSUB(d, e2); // xyz only: w stays the target's
                            this->storeVec(this->localAddress(0x20u), PS2_VBLEND(d, diff, _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                            this->storeVec(this->localAddress(0x10u), this->loadVec(this->localAddress(0x20u)));
                            for (uint32_t i = 0; i < 12u; i += 4u)
                                this->template local<uint32_t>(i) = static_cast<uint32_t>(this->template local<uint32_t>(0x10u + i));
                            call(kAtan2, 0x11B568u, {}, {this->template local<float>(0u), this->template local<float>(8u)});
                            obj().rot().y() = f0();
                        }
                    }
                    this->nextStepInto(); // [fr]
                    I32(0x15B0u) = 0x1E;
                }
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x11B588u, {s()});
                    if (call(kMoveMotion, 0x11B590u, {s()}) != 0u)
                        this->endState(0x11B5A4u);
                    nullSpeeds(0x11B5C8u, 0x11B5D4u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_0011ADD8 (cod/0011add8.c): the grab-escape hit: a motion by stepArg, the press window in step 1, step 2 / 3 the way out.
        template <class Env>
        struct Escape11ADD8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x70u;
            explicit Escape11ADD8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 15.0f;
                switch (obj().step())
                {
                case 0:
                {
                    static constexpr uint32_t kRandom[5][2] = {{0x158u, 0x15Cu}, {0x4FCu, 0x500u}, {0x164u, 0x168u}, {0x504u, 0x508u}, {0x50Cu, 0x510u}};
                    static constexpr uint32_t kByArg[7][2] = {{0u, 0u}, {0x158u, 0x15Cu}, {0x4FCu, 0x500u}, {0x514u, 0x518u}, {0x164u, 0x168u}, {0x504u, 0x508u}, {0x50Cu, 0x510u}};
                    const uint32_t arg = obj().stepArg();
                    uint32_t first, second;
                    if (arg >= 1u && arg <= 6u)
                    {
                        first = rec(kByArg[arg][0]);
                        second = rec(kByArg[arg][1]);
                    }
                    else
                    {
                        const uint32_t r = irandMod(0x11AE74u, 5u);
                        first = rec(kRandom[r][0]);
                        second = rec(kRandom[r][1]);
                    }
                    sound(0xD7u, 0x11AF7Cu);
                    sound(0x123u, 0x11AFA0u);
                    clearCam(0x11AFB0u);
                    call(kHurtAll, 0x11AFBCu, {s(), word(2u)});
                    const uint32_t link = U32(0x678u);
                    if (link != 0u)
                    {
                        this->storeVec(this->localAddress(0u), this->loadVec(link + 0x10u));
                        call(kAtan2, 0x11AFDCu, {}, {this->template local<float>(0u), this->template local<float>(8u)});
                        turnTo(self, fadd(f0(), kPi), 0x11AFFCu);
                    }
                    call(kDropHeld, 0x11B008u, {s()});
                    call(kCatchReset, 0x11B010u, {s()});
                    play(s(), first, second, 2u, 0x11B030u);
                    I32(0x15B0u) = 0;
                    I32(0x15B4u) = 0;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    const auto window = I32(0x15B4u);
                    const uint32_t seen = this->raised(window); // [fr]
                    if (seen != 0u)
                        window = static_cast<int32_t>(seen - 1u);
                    if ((rdU32(kPadBtn) & 0xF0u) != 0u)
                        window = 0xA;
                    if (call(kMoveMotion, 0x11B078u, {s()}) != 0u)
                    {
                        if (static_cast<int32_t>(window) > 0)
                        {
                            obj().phase() = uint8_t{4};
                            obj().mode() = uint8_t{1};
                            obj().step() = uint8_t{0};
                            obj().stepArg() = uint8_t{1};
                        }
                        else
                        {
                            obj().mode() = uint8_t{1};
                            obj().phase() = uint8_t{4};
                            obj().step() = uint8_t{0};
                            obj().stepArg() = uint8_t{0};
                        }
                        return;
                    }
                    nullSpeeds(0x11B0D0u, 0x11B0DCu);
                    if ((obj().seqFlags() & 0x20u) != 0u)
                    {
                        I32(0x15B0u) = 1;
                        if (U8(0x61Eu) != 0u || (rdU32(kPadBtn) & 0xF0u) != 0u)
                        {
                            obj().stepArg() = uint8_t{1};
                            obj().hitFlash() = 5.0f;
                            obj().phase() = uint8_t{6};
                            obj().step() = uint8_t{0};
                            obj().mode() = uint8_t{0};
                        }
                        return;
                    }
                    if (I32(0x15B0u) != 0)
                    {
                        I32(0x15B0u) = 0;
                        call(kHurtSet, 0x11B148u, {s(), word(U32(0x160Cu))});
                        if (obj().hp() <= 0)
                            obj().hp() = int16_t{1};
                        I32(0x160Cu) = 0;
                    }
                    return;
                }
                case 2:
                {
                    uint32_t first, second;
                    if (I32(0x15B4u) != 0)
                    {
                        first = rec(0x51Cu);
                        second = rec(0x520u);
                        setFields(0xAu, 0x17u, 0x2Au, 0x11B19Cu, 0x11B1B8u);
                        U8(0x1684u) = uint8_t{0};
                    }
                    else
                    {
                        first = rec(0x174u);
                        second = rec(0x178u);
                    }
                    play(s(), first, second, 0xAu, 0x11B1F4u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 3:
                    if (call(kMoveMotion, 0x11B208u, {s()}) != 0u)
                        this->setState(0, 0, 0, 0);
                    nullSpeeds(0x11B234u, 0x11B240u);
                    if (call(kHeatSwitch, 0x11B24Cu, {s(), word(1u)}) == 0u)
                        call(kTail, 0x11B25Cu, {s()});
                    break;
                default:
                    break;
                }
            }
        };

        // func_0011B5F8 (cod/0011b5f8.c): the struggle on a hold: face buttons (and the shoulder buttons) run down +0x15B0; Mash Assistic
        // lets a held Circle count (mash_assist::beforeStruggleRead before each press test).
        template <class Env>
        struct Struggle11B5F8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Struggle11B5F8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void beforePadRead()
            {
                if constexpr (Gs<Env>::kReal)
                    mash_assist::beforeStruggleRead(this->env.ram);
            }
            void run()
            {
                switch (obj().step())
                {
                case 0:
                {
                    uint32_t p1, p2;
                    if (irandMask(0x11B660u, 1u) != 0u)
                    {
                        p1 = rec(0x148u);
                        p2 = rec(0x14Cu);
                        sound(0xCFu, 0x11B6A4u);
                    }
                    else
                    {
                        p1 = rec(0x150u);
                        p2 = rec(0x154u);
                        sound(0xD0u, 0x11B6E4u);
                    }
                    clearCam(0x11B6F4u);
                    play(s(), p1, p2, 1u, 0x11B714u);
                    sound(0x8Cu, 0x11B738u);
                    call(kHurtAll, 0x11B744u, {s(), word(0u)});
                    call(kDropHeld, 0x11B74Cu, {s()});
                    call(kCatchReset, 0x11B754u, {s()});
                    I16(0x568u) = int16_t{0xF};
                    I32(0x15B0u) = 0x96;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    call(kMashPrompt, 0x11B778u, {});
                    beforePadRead();
                    if ((rdU32(kPadBtn) & 0xF0u) != 0u)
                        I32(0x15B0u) -= 5;
                    if ((rdU32(kPadBtn) & 0xF00000u) != 0u)
                        I32(0x15B0u) -= 0x14;
                    if (call(kMoveMotion, 0x11B7C4u, {s()}) != 0u)
                        obj().step() = uint8_t{2};
                    if (this->guardLoad(static_cast<int16_t>(I16(0x568u)), 1, 0x568u) != 0) // [fr]
                        this->countDown(I16(0x568u));                                        // [fr]
                    else
                        obj().step() = uint8_t{2};
                    nullSpeeds(0x11B804u, 0x11B810u);
                    break;
                }
                case 2:
                    play(s(), rec(0x49Cu), rec(0x4A0u), 10u, 0x11B844u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                {
                    call(kMashPrompt, 0x11B858u, {});
                    call(kMoveMotion, 0x11B860u, {s()});
                    const uint32_t n = this->raised(U32(0x15B0u)); // [fr]
                    I32(0x15B0u) = static_cast<int32_t>(n - 1u);
                    beforePadRead();
                    if ((rdU32(kPadBtn) & 0xF0u) != 0u)
                        I32(0x15B0u) = static_cast<int32_t>(n - 6u);
                    if ((rdU32(kPadBtn) & 0xF00000u) != 0u)
                        I32(0x15B0u) -= 0x14;
                    if (I32(0x15B0u) <= 0)
                        clearBytes();
                    nullSpeeds(0x11B8D4u, 0x11B8E0u);
                    break;
                }
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // A bite / throw that hurts the held enemy when the motion's marker (seqFlags & 1) comes: the same template in the decomp
        // (cod/0011c348.c, 0011cee8.c), with its own numbers.
        enum class Dmg : uint8_t
        {
            HurtThenLevel, // the enemy hurt, then -0x140 level points, unless the enemy is number 0x23B
            LevelThenHurt, // -0x140 level points, then the enemy hurt
            HurtOnly,      // the enemy hurt (the level points were taken at the start)
        };
        struct Biter
        {
            uint32_t address, size, frame;
            uint32_t ra[19]; // the original's calls in address order, by role: SetActive, SetPlCatched, PlaceAt, GetPlMotion, DropHeld, CatchReset,
                             // AddLevelPoint (start), FaceMotion, MoveMotion, ClearMotionCam, NullRotation, NullSpeed, HurtSet, AddLevelPoint (hit),
                             // SeCall (die), DieDemoStart, AddLevelPoint (die), SeCall (hit), HurtAll
            float x, z, angle;
            uint32_t motion;
            float damage;
            Dmg how;
            bool placeFirst; // PlaceAt / GetPlMotion before the DropHeld / CatchReset
            bool levelAtStart;
            bool armBeforeDrop; // +0x15B0 = 1 is stored before the DropHeld call
        };
        constexpr Biter kBiters[] = {
            {0x11C348u, 0x2C0u, 0x50u, {0x11C394u, 0x11C3A0u, 0x11C408u, 0x11C41Cu, 0x11C42Cu, 0x11C434u, 0u, 0x11C480u, 0x11C488u, 0x11C4A8u, 0x11C4E8u, 0x11C4F4u, 0x11C548u, 0x11C558u, 0x11C594u, 0x11C59Cu, 0x11C5ACu, 0x11C5E0u, 0x11C5ECu},
             -0.5068f, 0.1395f, 0.0f, 6u, 50.0f, Dmg::HurtThenLevel, true, false, true},
            {0x11CEE8u, 0x2B0u, 0x50u, {0x11CF34u, 0x11CF40u, 0x11CFBCu, 0x11CFD0u, 0x11CF64u, 0x11CF6Cu, 0x11CFF0u, 0x11D034u, 0x11D03Cu, 0x11D05Cu, 0x11D09Cu, 0x11D0A8u, 0x11D0ECu, 0u, 0x11D128u, 0x11D130u, 0x11D140u, 0x11D174u, 0x11D180u},
             0.0463999994f, 0.625100017f, kPi, 0xFu, 50.0f, Dmg::HurtOnly, false, true, false},
            {0x121E88u, 0x2B8u, 0x60u, {0x121EC8u, 0x121ED4u, 0x121F50u, 0x121F64u, 0x121F6Cu, 0x121F74u, 0u, 0x121FC8u, 0x121FD0u, 0x121FF0u, 0x122030u, 0x12203Cu, 0x122094u, 0x12206Cu, 0x1220D0u, 0x1220D8u, 0x1220E4u, 0x122118u, 0x122124u},
             -0.416f, -0.4255f, kPi, 0x32u, 30.0f, Dmg::LevelThenHurt, true, false, false},
            {0x122140u, 0x2B8u, 0x60u, {0x122180u, 0x12218Cu, 0x122204u, 0x122218u, 0x122220u, 0x122228u, 0u, 0x12227Cu, 0x122284u, 0x1222A4u, 0x1222E4u, 0x1222F0u, 0x122348u, 0x122320u, 0x122384u, 0x12238Cu, 0x122398u, 0x1223CCu, 0x1223D8u},
             0.0174f, 0.5424f, 0.0f, 0x33u, 30.0f, Dmg::LevelThenHurt, true, false, false},
        };

        // What the held enemy's death / hit does at the end of a throw: hp <= 0 starts the death demo, else the hit sound; then func_0012C348.
        template <class Env>
        struct Finish : Gs<Env>
        {
            GS_USING;
            Finish(Env &e, R5900Context *c, uint32_t frame) : G(e, c, frame) {}
            // the enemy's hurt = its +0x76C x `scale`, as an int
            void hurtEnemy(uint32_t enemy, float scale, uint32_t ra)
            {
                if (enemy != 0u)
                    call(kHurtSet, ra, {s(), word(static_cast<uint32_t>(FPU_CVT_W_S(fmul(rdF(enemy + 0x76Cu), scale))))});
            }
            void dieOrHit(uint32_t raDie, uint32_t raDemo, uint32_t raLevel, uint32_t raHit, uint32_t raHurt)
            {
                if (obj().hp() <= 0)
                {
                    obj().hp() = int16_t{0};
                    sound(0xD6u, raDie);
                    call(kDieDemoStart, raDemo, {word(kSound)});
                    addLevel(-0x3E8, raLevel);
                    obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                }
                else
                    sound(0xD7u, raHit);
                call(kHurtAll, raHurt, {s(), word(2u)});
            }
            // the motion's end: back to the neutral state of mode 1, or the death flag when he is dead
            void endOrDie(uint32_t raCam)
            {
                if (obj().hp() > 0)
                {
                    clearCam(raCam);
                    this->setState(1, 4, 0, 0);
                }
                else
                    this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
            }
        };
#define FINISH_USING                                                                                                                       \
    using F = Finish<Env>;                                                                                                                 \
    using F::obj, F::s, F::call, F::I16, F::I32, F::U32, F::F32, F::rdU32, F::rdI32, F::rdU16, F::rdF, F::clearBytes, F::copyXyz, F::turnTo, F::orFlag, F::placeAt, F::pairMotion, F::addLevel, F::sound, F::follow, F::holdHeader,      \
        F::nullSpeeds, F::clearCam, F::hurtEnemy, F::dieOrHit, F::endOrDie, F::setFields, F::play, F::playRec

        template <class Env>
        struct BiterState : Finish<Env>
        {
            FINISH_USING;
            const Biter &m;
            BiterState(Env &e, R5900Context *c, const Biter &b) : F(e, c, b.frame), m(b) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(m.ra[0], m.ra[1]);
                switch (obj().step())
                {
                case 0:
                {
                    if (!m.placeFirst)
                    {
                        call(kDropHeld, m.ra[4], {s()});
                        call(kCatchReset, m.ra[5], {s()});
                    }
                    this->setLocalVec(0u, m.x, 0.0f, m.z, 1.0f);
                    call(kPlaceAt, m.ra[2], {s(), word(enemy), word(this->localAddress(0u)), word(0u)}, {m.angle});
                    call(kGetPlMotion, m.ra[3], {word(enemy), word(m.motion)}, {0.0f, 0.0f});
                    if (m.armBeforeDrop)
                        I32(0x15B0u) = 1;
                    if (m.placeFirst)
                    {
                        call(kDropHeld, m.ra[4], {s()});
                        call(kCatchReset, m.ra[5], {s()});
                    }
                    if (!m.armBeforeDrop)
                        I32(0x15B0u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    if (m.levelAtStart)
                        addLevel(-0x140, m.ra[6]);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, m.ra[7], {s()});
                    if (call(kMoveMotion, m.ra[8], {s()}) != 0u)
                        endOrDie(m.ra[9]);
                    nullSpeeds(m.ra[10], m.ra[11]);
                    if ((obj().seqFlags() & 1u) != 0u && I32(0x15B0u) != 0)
                    {
                        I32(0x15B0u) = 0;
                        switch (m.how)
                        {
                        case Dmg::HurtThenLevel:
                            if (rdI32(enemy + 0x564u) != 0x23B)
                            {
                                hurtEnemy(enemy, m.damage, m.ra[12]);
                                addLevel(-0x140, m.ra[13]);
                            }
                            break;
                        case Dmg::LevelThenHurt:
                            addLevel(-0x140, m.ra[13]);
                            hurtEnemy(enemy, m.damage, m.ra[12]);
                            break;
                        case Dmg::HurtOnly:
                            hurtEnemy(enemy, m.damage, m.ra[12]);
                            break;
                        }
                        dieOrHit(m.ra[14], m.ra[15], m.ra[16], m.ra[17], m.ra[18]);
                    }
                    break;
                default:
                    break;
                }
            }
        };

        // func_0011D198 (cod/0011d198.c): a throw with two hits, at the markers seqFlags & 1 (hurts, a flinch) and & 2 (hurts, the death / hit).
        template <class Env>
        struct Throw11D198 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Throw11D198(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x11D1E4u, 0x11D1F0u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x11D214u, {s()});
                    call(kCatchReset, 0x11D21Cu, {s()});
                    this->setLocalVec(0u, -0.4165f, 0.0f, 1.1225f, 1.0f);
                    call(kPlaceAt, 0x11D268u, {s(), word(enemy), word(this->localAddress(0u)), word(0u)}, {0.0f});
                    call(kGetPlMotion, 0x11D27Cu, {word(enemy), word(0x10u)}, {0.0f, 0.0f});
                    I16(kFollowLeft) = int16_t{0xF};
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 1;
                    addLevel(-0x140, 0x11D2A0u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x11D2E4u, {s()});
                    if (call(kMoveMotion, 0x11D2ECu, {s()}) != 0u)
                        endOrDie(0x11D30Cu);
                    nullSpeeds(0x11D34Cu, 0x11D358u);
                    if ((obj().seqFlags() & 1u) != 0u)
                    {
                        if (I32(0x15B0u) != 0)
                        {
                            I32(0x15B0u) = 0;
                            hurtEnemy(enemy, 8.0f, 0x11D39Cu);
                            call(kHurtAll, 0x11D3A8u, {s(), word(0u)});
                        }
                    }
                    else
                        I32(0x15B0u) = 1;
                    if ((obj().seqFlags() & 2u) != 0u)
                    {
                        if (I32(0x15B4u) != 0)
                        {
                            I32(0x15B4u) = 0;
                            hurtEnemy(enemy, 16.0f, 0x11D3F8u);
                            dieOrHit(0x11D434u, 0x11D43Cu, 0x11D44Cu, 0x11D480u, 0x11D48Cu);
                        }
                    }
                    else
                        I32(0x15B4u) = 1;
                    break;
                default:
                    break;
                }
            }
        };

        // func_0011BAF8, func_0011BF20 (cod/0011baf8.c, 0011bf20.c): a throw in three parts: the catch (steps 0 / 1), the hit (2 / 3, the damage when
        // the countdown +0x15B0 ends), the finish (4 / 5).
        struct Throw6
        {
            uint32_t address, size;
            uint32_t ra[33]; // the original's calls in address order
            float x, z;
            uint32_t motion; // the pair's three motions: motion, + 1, + 2
            int32_t hitWait; // frames to the hit
            float damage;
        };
        constexpr Throw6 kThrows[] = {
            {0x11BAF8u, 0x428u,
             {0x11BB48u, 0x11BB54u, 0x11BBA4u, 0x11BBF0u, 0x11BC04u, 0x11BC0Cu, 0x11BC14u, 0x11BC68u, 0x11BC70u, 0x11BC98u, 0x11BCA4u, 0x11BCC4u, 0x11BCE0u, 0x11BCE8u, 0x11BD08u, 0x11BD48u, 0x11BD54u,
              0x11BD7Cu, 0x11BDA4u, 0x11BDE0u, 0x11BDE8u, 0x11BDF4u, 0x11BE28u, 0x11BE34u, 0x11BE4Cu, 0x11BE64u, 0x11BE78u, 0x11BE80u, 0x11BE94u, 0x11BEB8u, 0x11BEC4u, 0x11BED0u, 0x11BEF4u},
             -0.167f, 1.0176f, 0u, 0x19, 30.0f},
            {0x11BF20u, 0x428u,
             {0x11BF70u, 0x11BF7Cu, 0x11BFCCu, 0x11C018u, 0x11C02Cu, 0x11C034u, 0x11C03Cu, 0x11C090u, 0x11C098u, 0x11C0C0u, 0x11C0CCu, 0x11C0ECu, 0x11C108u, 0x11C110u, 0x11C130u, 0x11C170u, 0x11C17Cu,
              0x11C1A4u, 0x11C1CCu, 0x11C208u, 0x11C210u, 0x11C21Cu, 0x11C250u, 0x11C25Cu, 0x11C274u, 0x11C28Cu, 0x11C2A0u, 0x11C2A8u, 0x11C2BCu, 0x11C2E0u, 0x11C2ECu, 0x11C2F8u, 0x11C31Cu},
             -0.0437f, 1.227f, 3u, 5, 50.0f},
        };
        template <class Env>
        struct Throw6State : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            const Throw6 &m;
            Throw6State(Env &e, R5900Context *c, const Throw6 &t) : F(e, c, kFrame), m(t) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(m.ra[0], m.ra[1]);
                switch (obj().step())
                {
                case 0:
                    sound(0xCFu, m.ra[2]);
                    this->setLocalVec(0u, m.x, 0.0f, m.z, 1.0f);
                    call(kPlaceAt, m.ra[3], {s(), word(enemy), word(this->localAddress(0u)), word(0u)}, {0.0f});
                    call(kGetPlMotion, m.ra[4], {word(enemy), word(m.motion)}, {0.0f, 0.0f});
                    call(kDropHeld, m.ra[5], {s()});
                    call(kCatchReset, m.ra[6], {s()});
                    I32(0x15B0u) = 0x1E;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, m.ra[7], {s()});
                    if (call(kMoveMotion, m.ra[8], {s()}) != 0u)
                        this->nextStep();
                    nullSpeeds(m.ra[9], m.ra[10]);
                    break;
                case 2:
                    call(kGetPlMotion, m.ra[11], {word(enemy), word(m.motion + 1u)}, {3.0f, 0.0f});
                    I32(0x15B0u) = m.hitWait;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                {
                    call(kFaceMotion, m.ra[12], {s()});
                    if (call(kMoveMotion, m.ra[13], {s()}) != 0u)
                        endOrDie(m.ra[14]);
                    nullSpeeds(m.ra[15], m.ra[16]);
                    const uint32_t n = this->raised(U32(0x15B0u)); // [fr]
                    if (n != 0u)
                    {
                        I32(0x15B0u) = static_cast<int32_t>(n - 1u);
                        if (n - 1u == 0u)
                        {
                            addLevel(-0x140, m.ra[17]);
                            hurtEnemy(enemy, m.damage, m.ra[18]);
                            dieOrHit(m.ra[19], m.ra[20], m.ra[21], m.ra[22], m.ra[23]);
                        }
                    }
                    break;
                }
                case 4:
                    addLevel(100, m.ra[24]);
                    call(kGetPlMotion, m.ra[25], {word(enemy), word(m.motion + 2u)}, {3.0f, 0.0f});
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5:
                    call(kFaceMotion, m.ra[26], {s()});
                    if (call(kMoveMotion, m.ra[27], {s()}) != 0u)
                        this->endState(m.ra[28]);
                    nullSpeeds(m.ra[29], m.ra[30]);
                    if (call(kHeatSwitch, m.ra[31], {s(), word(1u)}) != 0u || (obj().seqFlags() & 0x20u) != 0u)
                        this->endState(m.ra[32]);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_0011C608 (cod/0011c608.c): a throw in four parts (steps 0 / 1 the catch, 2 / 3 the hit, 4 / 5 the death, 6 / 7 the release).
        template <class Env>
        struct Throw11C608 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Throw11C608(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().objFlags() = obj().objFlags() | 0x10000;
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x11C654u, 0x11C660u);
                switch (obj().step())
                {
                case 0:
                    this->placeAt(enemy, -0.0746000037f, 0.637199998f, 0u, 0.0f, 0x11C6D4u);
                    call(kDropHeld, 0x11C6DCu, {s()});
                    call(kCatchReset, 0x11C6E4u, {s()});
                    this->pairMotion(enemy, 7u, 0.0f, 0.0f, 0x11C6F8u);
                    I16(kFollowLeft) = int16_t{0xF};
                    addLevel(-0x140, 0x11C710u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x11C754u, {s()});
                    if (call(kMoveMotion, 0x11C75Cu, {s()}) != 0u)
                        this->nextStep();
                    nullSpeeds(0x11C8E0u, 0x11C8ECu);
                    break;
                case 2:
                    this->placeAt(enemy, -0.0746000037f, 0.637199998f, 0u, 0.0f, 0x11C7C0u);
                    this->pairMotion(enemy, 8u, 0.0f, 0.0f, 0x11C7D4u);
                    I32(0x15B0u) = 5;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                {
                    call(kFaceMotion, 0x11C7F0u, {s()});
                    if (call(kMoveMotion, 0x11C7F8u, {s()}) != 0u)
                        I32(0x15B0u) = 5;
                    const uint32_t n = this->raised(U32(0x15B0u)); // [fr]
                    if (n != 0u)
                    {
                        I32(0x15B0u) = static_cast<int32_t>(n - 1u);
                        if (n - 1u == 0u)
                        {
                            hurtEnemy(enemy, 10.0f, 0x11C840u);
                            call(kHurtAll, 0x11C84Cu, {s(), word(0u)});
                        }
                    }
                    nullSpeeds(0x11C8E0u, 0x11C8ECu);
                    break;
                }
                case 4:
                    this->pairMotion(enemy, 9u, 3.0f, 0.0f, 0x11C86Cu);
                    I32(0x15B0u) = 0x1E;
                    call(kDieDemoStart, 0x11C880u, {word(kSound)});
                    addLevel(-0x3E8, 0x11C890u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5:
                    call(kFaceMotion, 0x11C8A4u, {s()});
                    obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                    if (call(kMoveMotion, 0x11C8B8u, {s()}) != 0u)
                        this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                    nullSpeeds(0x11C8E0u, 0x11C8ECu);
                    break;
                case 6:
                    this->pairMotion(enemy, 0xAu, 3.0f, 0.0f, 0x11C90Cu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 7:
                    call(kFaceMotion, 0x11C920u, {s()});
                    if (call(kMoveMotion, 0x11C928u, {s()}) != 0u)
                        this->endState(0x11C93Cu);
                    nullSpeeds(0x11C960u, 0x11C96Cu);
                    break;
                default:
                    break;
                }
            }
        };

        // func_0011C988 (cod/0011c988.c): a drain: steps 2 / 3 hurt the enemy while the heat gauge is drained (+0x15C0 a frame, halved at 60).
        template <class Env>
        struct Drain11C988 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Drain11C988(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            // The decomp's switch on the game level stores 0.1, 0.2, 0.5, 0.5, 1.0 with no break: every path ends on 1.0.
            void drainRate(uint32_t raLevel)
            {
                call(kGetLevel, raLevel, {word(kCoreSave)});
                F32(0x15C0u) = 1.0f;
            }
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x11C9D8u, 0x11C9E4u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x11CA18u, {s()});
                    call(kCatchReset, 0x11CA20u, {s()});
                    this->placeAt(enemy, -0.0822f, 0.0009f, 0u, 0.0f, 0x11CA6Cu);
                    this->pairMotion(enemy, 0xBu, 0.0f, 0.0f, 0x11CA80u);
                    drainRate(0x11CA88u);
                    addLevel(-0x140, 0x11CB10u);
                    I32(0x15B0u) = 0xA;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    this->addXyz(obj().pos(), enemy + kMove);
                    call(kFaceMotion, 0x11CB4Cu, {s()});
                    if (call(kMoveMotion, 0x11CB54u, {s()}) != 0u)
                        this->nextStep();
                    nullSpeeds(0x11CDF0u, 0x11CDFCu);
                    break;
                case 2:
                    this->placeAt(enemy, -0.0822f, 0.0009f, 0u, 0.0f, 0x11CBB8u);
                    this->pairMotion(enemy, 0xCu, 0.0f, 0.0f, 0x11CBCCu);
                    drainRate(0x11CBD8u);
                    I32(0x15B0u) = 0xA;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                {
                    follow(enemy);
                    call(kFaceMotion, 0x11CCA8u, {s()});
                    call(kMoveMotion, 0x11CCB0u, {s()});
                    call(kSubHeat, 0x11CCC4u, {word(kHeatSys), word(0u)}, {halved(F32(0x15C0u))}); // [fr] tension_drain
                    const uint32_t n = this->exactLoad(0x15B0u);                                 // [fr]
                    if (n != 0u)
                        I32(0x15B0u) = static_cast<int32_t>(n - 1u);
                    else
                    {
                        I32(0x15B0u) = 0xA;
                        if (enemy != 0u)
                        {
                            const float t = rdF(enemy + 0x76Cu);
                            call(kHurtSet, 0x11CCFCu, {s(), word(static_cast<uint32_t>(FPU_CVT_W_S(fadd(t, t))))});
                        }
                        if (obj().hp() <= 0)
                            obj().hp() = int16_t{1};
                    }
                    call(kHurtAll, 0x11CD24u, {s(), word(4u)});
                    nullSpeeds(0x11CDF0u, 0x11CDFCu);
                    break;
                }
                case 4:
                    this->placeAt(enemy, 0.1133f, 0.7251f, 1u, 0.0f, 0x11CD78u);
                    this->pairMotion(enemy, 0xDu, 3.0f, 0.0f, 0x11CD90u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5:
                    call(kFaceMotion, 0x11CDA4u, {s()});
                    obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                    if (call(kMoveMotion, 0x11CDB8u, {s()}) != 0u)
                        this->endState(0x11CDCCu);
                    nullSpeeds(0x11CDF0u, 0x11CDFCu);
                    break;
                case 6:
                    this->placeAt(enemy, -0.1007f, 0.3456f, 1u, 0.0f, 0x11CE50u);
                    this->pairMotion(enemy, 0xEu, 3.0f, 0.0f, 0x11CE68u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 7:
                    call(kFaceMotion, 0x11CE7Cu, {s()});
                    if (call(kMoveMotion, 0x11CE84u, {s()}) != 0u)
                        this->endState(0x11CE98u);
                    nullSpeeds(0x11CEBCu, 0x11CEC8u);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // Throws and bites with hit markers (seqFlags & 1, & 2) in 0x11DA30..0x1205D8 (cod/0011da30.c, 0011de30.c, 0011ecb0.c, 0010fe18.c,
        // 0011f438.c, 001205d8.c).
        template <class Env>
        struct Bite11DA30 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Bite11DA30(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                obj().objFlags() = obj().objFlags() | 0x10000;
                holdHeader(0x11DA84u, 0x11DA90u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x11DAD4u, {s()});
                    call(kCatchReset, 0x11DADCu, {s()});
                    this->placeAt(enemy, -0.1148f, 1.013f, 0u, 0.0f, 0x11DB28u);
                    this->pairMotion(enemy, 0x13u, 0.0f, 0.0f, 0x11DB3Cu);
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    addLevel(-0x140, 0x11DB5Cu);
                    if (enemy != 0u)
                    {
                        hurtEnemy(enemy, 50.0f, 0x11DB84u);
                        if (obj().hp() <= 0)
                            obj().hp() = int16_t{1};
                    }
                    call(kHurtAll, 0x11DB9Cu, {s(), word(0u)});
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x11DBE0u, {s()});
                    if (call(kMoveMotion, 0x11DBE8u, {s()}) != 0u)
                        endOrDie(0x11DC08u);
                    nullSpeeds(0x11DC48u, 0x11DC54u);
                    if ((obj().seqFlags() & 1u) != 0u)
                    {
                        if (I32(0x15B0u) != 0)
                        {
                            I32(0x15B0u) = 0;
                            addLevel(-0x140, 0x11DC84u);
                            hurtEnemy(enemy, 50.0f, 0x11DCACu);
                            dieOrHit(0x11DCE8u, 0x11DCF0u, 0x11DCFCu, 0x11DD30u, 0x11DD3Cu);
                        }
                    }
                    else
                        I32(0x15B0u) = 1;
                    break;
                case 2:
                    this->pairMotion(enemy, 0x14u, 0.0f, 0.0f, 0x11DD60u);
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    addLevel(100, 0x11DD80u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    follow(enemy);
                    call(kFaceMotion, 0x11DDC4u, {s()});
                    if (call(kMoveMotion, 0x11DDCCu, {s()}) != 0u)
                        this->endState(0x11DDE0u);
                    nullSpeeds(0x11DE04u, 0x11DE10u);
                    break;
                default:
                    break;
                }
            }
        };

        template <class Env>
        struct Bite11DE30 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Bite11DE30(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                obj().objFlags() = obj().objFlags() | 0x10000;
                holdHeader(0x11DE84u, 0x11DE90u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x11DED4u, {s()});
                    call(kCatchReset, 0x11DEDCu, {s()});
                    this->placeAt(enemy, 0.1473f, 1.406f, 0u, 0.0f, 0x11DF28u);
                    this->pairMotion(enemy, 0x15u, 0.0f, 0.0f, 0x11DF3Cu);
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 0;
                    I16(kFollowLeft) = int16_t{0x3C};
                    addLevel(-0x140, 0x11DF5Cu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                {
                    follow(enemy);
                    call(kFaceMotion, 0x11DFA0u, {s()});
                    if (call(kMoveMotion, 0x11DFA8u, {s()}) != 0u)
                        endOrDie(0x11DFC8u);
                    nullSpeeds(0x11E008u, 0x11E014u);
                    const int32_t wait = static_cast<int32_t>(this->raised(U32(0x15B4u))); // [fr]
                    if (wait > 0)
                        I32(0x15B4u) = wait - 1;
                    if ((obj().seqFlags() & 1u) != 0u && I32(0x15B4u) <= 0)
                    {
                        I32(0x15B4u) = 5;
                        if (enemy != 0u)
                        {
                            hurtEnemy(enemy, 10.0f, 0x11E06Cu);
                            if (obj().hp() < 2)
                                obj().hp() = int16_t{1};
                        }
                        call(kHurtAll, 0x11E08Cu, {s(), word(2u)});
                    }
                    if ((obj().seqFlags() & 2u) != 0u && I32(0x15B0u) != 0)
                    {
                        I32(0x15B0u) = 0;
                        addLevel(-0x140, 0x11E0BCu);
                        hurtEnemy(enemy, 20.0f, 0x11E0E4u);
                        if (obj().hp() <= 0)
                        {
                            obj().hp() = int16_t{0};
                            call(kDieDemoStart, 0x11E100u, {word(kSound)});
                            addLevel(-0x3E8, 0x11E10Cu);
                            obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                        }
                        call(kHurtAll, 0x11E124u, {s(), word(2u)});
                    }
                    break;
                }
                case 2:
                    this->pairMotion(enemy, 0x16u, 0.0f, 0.0f, 0x11E140u);
                    addLevel(100, 0x11E150u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    call(kFaceMotion, 0x11E164u, {s()});
                    if (call(kMoveMotion, 0x11E16Cu, {s()}) != 0u)
                    {
                        if (obj().hp() <= 0)
                            obj().hp() = int16_t{1};
                        clearCam(0x11E194u, 1u, 0u);
                        this->setState(0, 0, 0, 0);
                    }
                    nullSpeeds(0x11E1B8u, 0x11E1C4u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_0011ECB0 (cod/0011ecb0.c): in rooms 0x203, 0x403, 0x803 and 0x4F the enemy is put at Gene's place and he moves to a point beside it.
        template <class Env>
        struct Bite11ECB0 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0xF0u;
            explicit Bite11ECB0(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                orFlag(kFlags, 0x2000u);
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x11ED14u, 0x11ED20u);
                obj().objFlags() = obj().objFlags() | 0x10000;
                switch (obj().step())
                {
                case 0:
                {
                    call(kDropHeld, 0x11ED50u, {s()});
                    call(kCatchReset, 0x11ED58u, {s()});
                    const uint32_t room = rdU16(0x747A50u);
                    const bool inRoom = enemy != 0u && (room == 0x203u || room == 0x403u || room == 0x803u || room == 0x4Fu);
                    if (inRoom)
                    {
                        constexpr uint32_t kMtx = 0x0u, kOfs = 0x40u, kEnemyPos = 0x50u, kSum = 0x60u, kRot = 0x70u, kWork = 0x80u;
                        this->setLocalVec(kOfs, 0.0f, 0.0f, 0.0f, 1.0f);
                        this->setLocalVec(kEnemyPos, 0.0f, 0.0f, 0.0f, 1.0f);
                        const float y = rdF(U32(0xF0u) + 4u);
                        this->template local<float>(kEnemyPos + 4u) = y;
                        call(kInitRotY, 0x11EDD4u, {word(this->localAddress(kMtx))}, {F32(0x104u)});
                        copyXyz(rdU32(enemy + 0xF0u), this->localAddress(kEnemyPos));
                        this->template local<float>(kOfs) = bitsToFloat(0x3D9096BCu);
                        this->template local<float>(kOfs + 8u) = bitsToFloat(0xC07C5D64u);
                        this->storeVec(this->localAddress(kWork), this->loadVec(this->localAddress(kOfs)));
                        call(kApplyMatrix, 0x11EE3Cu, {word(this->localAddress(kWork)), word(this->localAddress(kMtx)), word(this->localAddress(kWork))});
                        this->storeVec(this->localAddress(kRot), this->loadVec(this->localAddress(kWork)));
                        const uint32_t d2 = rdU32(enemy + 0xF0u);
                        this->storeVec(this->localAddress(kWork), this->loadVec(this->localAddress(kRot)));
                        this->addXyz(this->localAddress(kWork), d2);
                        this->storeVec(this->localAddress(kSum), this->loadVec(this->localAddress(kWork)));
                        copyXyz(U32(0xF0u), this->localAddress(kSum));
                        turnTo(enemy, fadd(F32(0x104u), kPi), 0x11EEB4u);
                    }
                    else
                        this->placeAt(enemy, -0.0706f, 3.9432f, 0u, 0.0f, 0x11EF00u);
                    this->pairMotion(enemy, 0x1Bu, 0.0f, 0.0f, 0x11EF14u);
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 0;
                    I16(kFollowLeft) = int16_t{0x3C};
                    addLevel(-0x140, 0x11EF38u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    call(kFaceMotion, 0x11EF4Cu, {s()});
                    if (call(kMoveMotion, 0x11EF54u, {s()}) != 0u)
                        endOrDie(0x11EF74u);
                    nullSpeeds(0x11EFB4u, 0x11EFC0u);
                    const int32_t wait = static_cast<int32_t>(this->raised(U32(0x15B4u))); // [fr]
                    if (wait > 0)
                        I32(0x15B4u) = wait - 1;
                    if ((obj().seqFlags() & 1u) != 0u && I32(0x15B4u) <= 0)
                    {
                        I32(0x15B4u) = 5;
                        hurtEnemy(enemy, 12.0f, 0x11F018u);
                        call(kHurtAll, 0x11F024u, {s(), word(2u)});
                    }
                    if ((obj().seqFlags() & 2u) != 0u && I32(0x15B0u) != 0)
                    {
                        I32(0x15B0u) = 0;
                        hurtEnemy(enemy, 12.0f, 0x11F068u);
                        if (obj().hp() <= 0)
                        {
                            obj().hp() = int16_t{0};
                            call(kDieDemoStart, 0x11F084u, {word(kSound)});
                            addLevel(-0x3E8, 0x11F094u);
                            obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                        }
                        call(kHurtAll, 0x11F0ACu, {s(), word(2u)});
                    }
                    break;
                }
                default:
                    break;
                }
            }
        };

        // func_0011F0D0 (cod/0010fe18.c): a bite whose hits come at the toggle +0x15B4 (km_fps60_grab_toggle_s0: it flips once a 30 FPS frame).
        template <class Env>
        struct Bite11F0D0 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Bite11F0D0(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x11F124u, 0x11F130u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x11F174u, {s()});
                    call(kCatchReset, 0x11F17Cu, {s()});
                    this->placeAt(enemy, 0.0969f, 0.6003f, 0u, 0.0f, 0x11F1C8u);
                    this->pairMotion(enemy, 0x1Cu, 0.0f, 0.0f, 0x11F1DCu);
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 1;
                    I16(kFollowLeft) = int16_t{0x3C};
                    addLevel(-0x140, 0x11F1FCu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x11F210u, {s()});
                    if (call(kMoveMotion, 0x11F218u, {s()}) != 0u)
                    {
                        if (obj().hp() <= 0)
                            obj().hp() = int16_t{1};
                        this->endState(0x11F240u);
                    }
                    nullSpeeds(0x11F264u, 0x11F270u);
                    if ((obj().seqFlags() & 1u) != 0u && this->toggleLoad(0x15B4u, 4u) != 0u) // [fr]
                    {
                        I32(0x15B4u) = 0;
                        hurtEnemy(enemy, 3.0f, 0x11F2B4u);
                        call(kHurtAll, 0x11F2C0u, {s(), word(2u)});
                    }
                    else
                        I32(0x15B4u) = 1;
                    if ((obj().seqFlags() & 2u) != 0u && I32(0x15B0u) != 0)
                    {
                        I32(0x15B0u) = 0;
                        hurtEnemy(enemy, 8.0f, 0x11F310u);
                        if (obj().hp() <= 0)
                        {
                            obj().hp() = int16_t{1};
                            call(kDieDemoStart, 0x11F330u, {word(kSound)});
                            addLevel(-0x3E8, 0x11F340u);
                            obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                        }
                        call(kHurtAll, 0x11F358u, {s(), word(2u)});
                    }
                    if ((obj().seqFlags() & 0x200u) != 0u && obj().hp() < 9)
                        obj().step() = uint8_t{2};
                    break;
                case 2:
                    this->pairMotion(enemy, 0x1Du, 0.0f, 0.0f, 0x11F394u);
                    obj().hp() = int16_t{0};
                    call(kHurtAll, 0x11F3A4u, {s(), word(2u)});
                    call(kDieDemoStart, 0x11F3B0u, {word(kSound)});
                    addLevel(-0x3E8, 0x11F3C0u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                    call(kFaceMotion, 0x11F3E0u, {s()});
                    if (call(kMoveMotion, 0x11F3E8u, {s()}) != 0u)
                        this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                    nullSpeeds(0x11F410u, 0x11F41Cu);
                    break;
                default:
                    break;
                }
            }
        };

        // func_0011F438 (cod/0011f438.c)
        template <class Env>
        struct Bite11F438 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Bite11F438(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                obj().objFlags() = obj().objFlags() | 0x10000;
                holdHeader(0x11F48Cu, 0x11F498u);
                switch (obj().step())
                {
                case 0:
                    this->placeAt(enemy, 0.0392f, 0.0984f, 0u, 0.0f, 0x11F51Cu);
                    this->pairMotion(enemy, 0x1Eu, 0.0f, 0.0f, 0x11F530u);
                    call(kDropHeld, 0x11F538u, {s()});
                    call(kCatchReset, 0x11F540u, {s()});
                    addLevel(-0x140, 0x11F550u);
                    hurtEnemy(enemy, 20.0f, 0x11F578u);
                    if (obj().hp() <= 0)
                        obj().hp() = int16_t{1};
                    call(kHurtAll, 0x11F590u, {s(), word(0u)});
                    I32(0x15B0u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x11F5E0u, {s()});
                    if (call(kMoveMotion, 0x11F5E8u, {s()}) != 0u)
                        endOrDie(0x11F608u);
                    nullSpeeds(0x11F648u, 0x11F654u);
                    if ((obj().seqFlags() & 1u) != 0u && I32(0x15B0u) != 0)
                    {
                        I32(0x15B0u) = 0;
                        addLevel(-0x140, 0x11F684u);
                        hurtEnemy(enemy, 50.0f, 0x11F6ACu);
                        dieOrHit(0x11F6E8u, 0x11F6F0u, 0x11F6FCu, 0x11F730u, 0x11F73Cu);
                    }
                    break;
                case 2:
                    this->pairMotion(enemy, 0x1Fu, 0.0f, 0.0f, 0x11F758u);
                    I32(0x15B0u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    follow(enemy);
                    call(kFaceMotion, 0x11F7A8u, {s()});
                    if (call(kMoveMotion, 0x11F7B0u, {s()}) != 0u)
                        this->endState(0x11F7C4u);
                    nullSpeeds(0x11F7E8u, 0x11F7F4u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_001205D8 (cod/001205d8.c): like func_0011F0D0 with the toggle on step 1 (km_fps60_grab_toggle_s1), then a death step and a get-up (4 / 5).
        template <class Env>
        struct Bite1205D8 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Bite1205D8(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x120624u, 0x120630u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x120660u, {s()});
                    call(kCatchReset, 0x120668u, {s()});
                    this->placeAt(enemy, -0.1346f, 0.7623f, 0u, 0.0f, 0x1206B4u);
                    this->pairMotion(enemy, 0x23u, 0.0f, 0.0f, 0x1206C8u);
                    I16(kFollowLeft) = int16_t{0x3C};
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 1;
                    addLevel(-0x140, 0x1206ECu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x120700u, {s()});
                    if (call(kMoveMotion, 0x120708u, {s()}) != 0u)
                    {
                        obj().step() = uint8_t{4};
                        if (obj().hp() <= 0)
                            obj().hp() = int16_t{1};
                        clearCam(0x120734u);
                    }
                    nullSpeeds(0x120748u, 0x120754u);
                    if ((obj().seqFlags() & 1u) != 0u && this->toggleLoad(0x15B4u, 4u) != 0u) // [fr]
                    {
                        I32(0x15B4u) = 0;
                        hurtEnemy(enemy, 5.0f, 0x120798u);
                        call(kHurtAll, 0x1207A4u, {s(), word(2u)});
                    }
                    else
                        I32(0x15B4u) = 1;
                    if ((obj().seqFlags() & 2u) != 0u && I32(0x15B0u) != 0)
                    {
                        I32(0x15B0u) = 0;
                        hurtEnemy(enemy, 10.0f, 0x1207F4u);
                        if (obj().hp() <= 0)
                        {
                            obj().hp() = int16_t{1};
                            call(kDieDemoStart, 0x120814u, {word(kSound)});
                            addLevel(-0x3E8, 0x120824u);
                            obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                        }
                        call(kHurtAll, 0x12083Cu, {s(), word(2u)});
                    }
                    if ((obj().seqFlags() & 0x200u) != 0u && obj().hp() < 0xB)
                        obj().step() = uint8_t{2};
                    break;
                case 2:
                    this->pairMotion(enemy, 0x25u, 0.0f, 0.0f, 0x120878u);
                    obj().hp() = int16_t{0};
                    call(kHurtAll, 0x120888u, {s(), word(2u)});
                    addLevel(-0x140, 0x12089Cu);
                    call(kDieDemoStart, 0x1208A8u, {word(kSound)});
                    addLevel(-0x3E8, 0x1208B4u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                    call(kFaceMotion, 0x1208D4u, {s()});
                    if (call(kMoveMotion, 0x1208DCu, {s()}) != 0u)
                        this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                    nullSpeeds(0x120904u, 0x120910u);
                    break;
                case 4:
                    clearCam(0x120928u, 1u, 0u);
                    this->pairMotion(enemy, 0x24u, 0.0f, 0.0f, 0x12093Cu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5:
                    if (call(kMoveMotion, 0x120950u, {s()}) != 0u)
                        clearBytes();
                    nullSpeeds(0x12097Cu, 0x120988u);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_001209A0 (cod/00111210.c): the hold's hurt comes once at the marker seqFlags & 1, after the steps.
        template <class Env>
        struct Bite1209A0 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Bite1209A0(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x1209ECu, 0x1209F8u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x120A1Cu, {s()});
                    call(kCatchReset, 0x120A24u, {s()});
                    hurtEnemy(enemy, 50.0f, 0x120A4Cu);
                    addLevel(-0x140, 0x120A5Cu);
                    this->placeAt(enemy, 0.0631f, 1.1214f, 0u, kPi, 0x120AACu);
                    this->pairMotion(enemy, 0x21u, 0.0f, 0.0f, 0x120AC0u);
                    I32(0x15B0u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x120B14u, {s()});
                    if (call(kMoveMotion, 0x120B1Cu, {s()}) != 0u)
                    {
                        if (obj().hp() <= 0)
                            this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                        else
                        {
                            clearCam(0x120B50u, 1u, 0u);
                            clearBytes();
                        }
                    }
                    nullSpeeds(0x120B74u, 0x120B80u);
                    break;
                default:
                    break;
                }
                if ((obj().seqFlags() & 1u) != 0u && I32(0x15B0u) != 0)
                {
                    call(kHurtAll, 0x120BA4u, {s(), word(2u)});
                    I32(0x15B0u) = 0;
                }
            }
        };

        // func_00120BC0 (cod/00120bc0.c): the hurt and the sound come at the start.
        template <class Env>
        struct Bite120BC0 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Bite120BC0(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                obj().objFlags() = obj().objFlags() | 0x10000;
                holdHeader(0x120C0Cu, 0x120C18u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x120C3Cu, {s()});
                    call(kCatchReset, 0x120C44u, {s()});
                    hurtEnemy(enemy, 30.0f, 0x120C6Cu);
                    addLevel(-0x140, 0x120C7Cu);
                    this->placeAt(enemy, 0.0273f, 1.369f, 0u, 0.0f, 0x120CC8u);
                    this->pairMotion(enemy, 0x22u, 0.0f, 0.0f, 0x120CDCu);
                    if (obj().hp() <= 0)
                    {
                        sound(0xD6u, 0x120D0Cu);
                        call(kHurtAll, 0x120D18u, {s(), word(2u)});
                    }
                    else
                    {
                        sound(0xD7u, 0x120D44u);
                        call(kHurtAll, 0x120D50u, {s(), word(2u)});
                    }
                    I32(0x15B0u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x120D74u, {s()});
                    if (call(kMoveMotion, 0x120D7Cu, {s()}) != 0u)
                        endOrDie(0x120DB0u);
                    nullSpeeds(0x120DDCu, 0x120DE8u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_00120E00 (cod/00120e00.c): a throw in four parts (steps 0 / 1 the catch, 2 / 3 the hits at the toggle +0x15B4, 4 / 5 the death countdown,
        // 6 / 7 the release).
        template <class Env>
        struct Throw120E00 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Throw120E00(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x120E4Cu, 0x120E58u);
                switch (obj().step())
                {
                case 0:
                    sound(0xCFu, 0x120EA8u);
                    hurtEnemy(enemy, 30.0f, 0x120ED0u);
                    this->placeAt(enemy, -0.07f, 1.0074f, 0u, 0.0f, 0x120F1Cu);
                    this->pairMotion(enemy, 0x28u, 0.0f, 0.0f, 0x120F30u);
                    call(kDropHeld, 0x120F38u, {s()});
                    call(kCatchReset, 0x120F40u, {s()});
                    addLevel(-0x140, 0x120F50u);
                    I32(0x15B0u) = 0x1E;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x120FA4u, {s()});
                    if (call(kMoveMotion, 0x120FACu, {s()}) != 0u)
                        this->nextStep();
                    nullSpeeds(0x1211B4u, 0x1211C0u);
                    break;
                case 2:
                    this->placeAt(enemy, -0.07f, 0.4842f, 1u, 0.0f, 0x12101Cu);
                    this->pairMotion(enemy, 0x29u, 0.0f, 0.0f, 0x121030u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    call(kFaceMotion, 0x12104Cu, {s()});
                    call(kMoveMotion, 0x121054u, {s()});
                    nullSpeeds(0x121060u, 0x12106Cu);
                    if ((obj().seqFlags() & 1u) != 0u && this->toggleLoad(0x15B4u, 4u) != 0u) // [fr]
                    {
                        I32(0x15B4u) = 0;
                        hurtEnemy(enemy, 30.0f, 0x1210B0u);
                    }
                    else
                        I32(0x15B4u) = 1;
                    break;
                case 4:
                    this->placeAt(enemy, -0.066f, 0.488f, 1u, 0.0f, 0x12110Cu);
                    this->pairMotion(enemy, 0x2Bu, 0.0f, 0.0f, 0x121120u);
                    I32(0x15B0u) = 0x28;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5:
                {
                    call(kFaceMotion, 0x12113Cu, {s()});
                    const uint32_t n = this->raised(U32(0x15B0u)); // [fr]
                    if (n != 0u)
                    {
                        I32(0x15B0u) = static_cast<int32_t>(n - 1u);
                        if (static_cast<int32_t>(n - 1u) <= 0)
                        {
                            obj().hp() = int16_t{0};
                            call(kDieDemoStart, 0x121160u, {word(kSound)});
                            addLevel(-0x3E8, 0x121170u);
                            obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                            call(kHurtAll, 0x121188u, {s(), word(2u)});
                            this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                        }
                    }
                    call(kMoveMotion, 0x1211A8u, {s()});
                    nullSpeeds(0x1211B4u, 0x1211C0u);
                    break;
                }
                case 6:
                    this->placeAt(enemy, -0.066f, 0.488f, 1u, 0.0f, 0x121214u);
                    this->pairMotion(enemy, 0x2Au, 0.0f, 0.0f, 0x121228u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 7:
                    call(kFaceMotion, 0x12123Cu, {s()});
                    if (call(kMoveMotion, 0x121244u, {s()}) != 0u)
                        this->endState(0x121258u);
                    nullSpeeds(0x12127Cu, 0x121288u);
                    if (call(kHeatSwitch, 0x121294u, {s(), word(1u)}) != 0u)
                        this->endState(0x1212A8u);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_001212D0 (cod/001212d0.c): a hold with two hit markers (seqFlags & 1, & 2), each hurting once.
        template <class Env>
        struct Hold1212D0 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Hold1212D0(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x12131Cu, 0x121328u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x12134Cu, {s()});
                    call(kCatchReset, 0x121354u, {s()});
                    this->placeAt(enemy, -0.2378f, 1.5403f, 0u, 0.0f, 0x1213A0u);
                    this->pairMotion(enemy, 0x2Cu, 0.0f, 0.0f, 0x1213B4u);
                    I32(0x15B0u) = 1;
                    I32(0x15B4u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    hurtEnemy(enemy, 15.0f, 0x1213ECu);
                    call(kHurtAll, 0x1213F8u, {s(), word(2u)});
                    addLevel(-0x140, 0x121408u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x12144Cu, {s()});
                    if (call(kMoveMotion, 0x121454u, {s()}) != 0u)
                        this->endOrDie(0x121474u);
                    nullSpeeds(0x1214B4u, 0x1214C0u);
                    if ((obj().seqFlags() & 1u) != 0u)
                    {
                        if (I32(0x15B0u) != 0)
                        {
                            I32(0x15B0u) = 0;
                            hurtEnemy(enemy, 15.0f, 0x121504u);
                            call(kHurtAll, 0x121510u, {s(), word(2u)});
                        }
                    }
                    else
                        I32(0x15B0u) = 1;
                    if ((obj().seqFlags() & 2u) != 0u)
                    {
                        if (I32(0x15B4u) != 0)
                        {
                            I32(0x15B4u) = 0;
                            hurtEnemy(enemy, 20.0f, 0x121560u);
                            if (obj().hp() <= 0)
                            {
                                obj().hp() = int16_t{0};
                                call(kDieDemoStart, 0x12157Cu, {word(kSound)});
                                addLevel(-0x3E8, 0x12158Cu);
                                obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                            }
                            call(kHurtAll, 0x1215A4u, {s(), word(2u)});
                        }
                    }
                    else
                        I32(0x15B4u) = 1;
                    break;
                default:
                    break;
                }
            }
        };

        // func_001215C8 (cod/00114e28.c): a hold that ends with the motion; the heat switch may cut it short after any step.
        template <class Env>
        struct Hold1215C8 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Hold1215C8(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x121614u, 0x121620u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x121644u, {s()});
                    call(kCatchReset, 0x12164Cu, {s()});
                    this->placeAt(enemy, -0.2571f, 1.6413f, 0u, 0.0f, 0x121698u);
                    this->pairMotion(enemy, 0x2Du, 0.0f, 0.0f, 0x1216ACu);
                    I32(0x15B0u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    addLevel(0x64, 0x1216CCu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x121710u, {s()});
                    if (call(kMoveMotion, 0x121718u, {s()}) != 0u)
                        this->endState(0x12172Cu);
                    nullSpeeds(0x121750u, 0x12175Cu);
                    break;
                default:
                    break;
                }
                if (call(kHeatSwitch, 0x121768u, {s(), word(1u)}) != 0u)
                    clearCam(0x12177Cu);
            }
        };

        // func_00121798 (cod/00102150.c): a hold in two parts (steps 0-1, then 2-3), the enemy put on Gene's position at the start.
        template <class Env>
        struct Hold121798 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Hold121798(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x1217ECu, 0x1217F8u);
                switch (obj().step())
                {
                case 0:
                {
                    call(kDropHeld, 0x12183Cu, {s()});
                    call(kCatchReset, 0x121844u, {s()});
                    const uint32_t p = U32(0xF0u);
                    this->wrF(p, 0.0f);
                    this->wrF(p + 8u, 0.0f);
                    if (enemy != 0u)
                        copyXyz(rdU32(enemy + 0xF0u), p);
                    this->placeAt(enemy, -0.128133342f, 0.870266676f, 0u, 0.0f, 0x1218CCu);
                    this->pairMotion(enemy, 0x2Eu, 0.0f, 0.0f, 0x1218E0u);
                    I32(0x15B0u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x121904u, {s()});
                    if (call(kMoveMotion, 0x12190Cu, {s()}) != 0u)
                        this->endOrDie(0x12192Cu);
                    nullSpeeds(0x12196Cu, 0x121978u);
                    if ((obj().seqFlags() & 1u) != 0u)
                    {
                        if (I32(0x15B0u) != 0)
                        {
                            I32(0x15B0u) = 0;
                            addLevel(-0x140, 0x1219A8u);
                            hurtEnemy(enemy, 100.0f, 0x1219D0u);
                            if (obj().hp() <= 0)
                            {
                                obj().hp() = int16_t{0};
                                call(kDieDemoStart, 0x1219ECu, {word(kSound)});
                                addLevel(-0x3E8, 0x1219F8u);
                                obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                            }
                            call(kHurtAll, 0x121A10u, {s(), word(2u)});
                        }
                    }
                    else
                        I32(0x15B0u) = 1;
                    break;
                case 2:
                    this->pairMotion(enemy, 0x2Fu, 0.0f, 0.0f, 0x121A34u);
                    I32(0x15B0u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    call(kFaceMotion, 0x121A54u, {s()});
                    if (call(kMoveMotion, 0x121A5Cu, {s()}) != 0u)
                        this->endState(0x121A70u);
                    nullSpeeds(0x121A94u, 0x121AA0u);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_00121AC0 (cod/00121ac0.c): a hold in two parts (steps 0-1, hurt at the marker; steps 2-3, a finish with the heat switch).
        template <class Env>
        struct Hold121AC0 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Hold121AC0(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x121B04u, 0x121B10u);
                obj().objFlags() = obj().objFlags() | 0x10000;
                switch (obj().step())
                {
                case 0:
                    this->placeAt(enemy, 0.124f, 0.871f, 0u, 0.0f, 0x121BA4u);
                    this->pairMotion(enemy, 0x30u, 0.0f, 0.0f, 0x121BB8u);
                    call(kDropHeld, 0x121BC0u, {s()});
                    call(kCatchReset, 0x121BC8u, {s()});
                    I32(0x15B0u) = 1;
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x121C18u, {s()});
                    if (call(kMoveMotion, 0x121C20u, {s()}) != 0u)
                        this->endOrDie(0x121C40u);
                    nullSpeeds(0x121C80u, 0x121C8Cu);
                    if ((obj().seqFlags() & 1u) != 0u && I32(0x15B0u) != 0)
                    {
                        I32(0x15B0u) = 0;
                        addLevel(-0x140, 0x121CBCu);
                        hurtEnemy(enemy, 30.0f, 0x121CE4u);
                        dieOrHit(0x121D20u, 0x121D28u, 0x121D34u, 0x121D68u, 0x121D74u);
                    }
                    break;
                case 2:
                    this->placeAt(enemy, -0.016f, 0.208f, 0u, 0.0f, 0x121DC8u);
                    this->pairMotion(enemy, 0x31u, 0.0f, 0.0f, 0x121DDCu);
                    addLevel(0x64, 0x121DECu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    call(kFaceMotion, 0x121E00u, {s()});
                    if (call(kMoveMotion, 0x121E08u, {s()}) != 0u)
                        this->endState(0x121E1Cu);
                    nullSpeeds(0x121E40u, 0x121E4Cu);
                    if (call(kHeatSwitch, 0x121E58u, {s(), word(1u)}) != 0u)
                        clearCam(0x121E6Cu);
                    break;
                default:
                    break;
                }
            }
        };

        // func_001223F8 (cod/001223f8.c): a hold in four parts (steps 0-1, 2-3, 4-5, 6-7); the last two keep the motion-flag bit 8 set.
        template <class Env>
        struct Hold1223F8 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Hold1223F8(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x122434u, 0x122440u);
                obj().objFlags() = obj().objFlags() | 0x10000;
                switch (obj().step())
                {
                case 0:
                    this->placeAt(enemy, -0.284f, 0.587f, 0u, 0.0f, 0x1224C4u);
                    call(kDropHeld, 0x1224CCu, {s()});
                    call(kCatchReset, 0x1224D4u, {s()});
                    this->pairMotion(enemy, 0x34u, 0.0f, 0.0f, 0x1224E8u);
                    I16(kFollowLeft) = int16_t{0xF};
                    addLevel(-0x140, 0x122500u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x122544u, {s()});
                    if (call(kMoveMotion, 0x12254Cu, {s()}) != 0u)
                        this->nextStep();
                    nullSpeeds(0x1227D0u, 0x1227DCu);
                    break;
                case 2:
                    this->placeAt(enemy, -0.17f, 0.414f, 1u, 0.0f, 0x1225B0u);
                    this->pairMotion(enemy, 0x35u, 0.0f, 0.0f, 0x1225C4u);
                    I32(0x15B0u) = 5;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    call(kFaceMotion, 0x1225E0u, {s()});
                    if (call(kMoveMotion, 0x1225E8u, {s()}) != 0u)
                        I32(0x15B0u) = 5;
                    if ((obj().seqFlags() & 1u) != 0u)
                    {
                        if (I32(0x15B0u) != 0)
                        {
                            I32(0x15B0u) = 0;
                            hurtEnemy(enemy, 30.0f, 0x122638u);
                            call(kHurtAll, 0x122644u, {s(), word(0u)});
                        }
                    }
                    else
                        I32(0x15B0u) = 1;
                    nullSpeeds(0x1227D0u, 0x1227DCu);
                    break;
                case 4:
                    this->placeAt(enemy, -0.18f, 0.4f, 1u, 0.0f, 0x1226A0u);
                    this->pairMotion(enemy, 0x36u, 3.0f, 0.0f, 0x1226B8u);
                    I32(0x15B0u) = 0x1E;
                    if (obj().hp() <= 0)
                    {
                        obj().hp() = int16_t{0};
                        sound(0xD6u, 0x1226F8u);
                        call(kDieDemoStart, 0x122700u, {word(kSound)});
                        addLevel(-0x3E8, 0x122710u);
                        obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                    }
                    else
                        sound(0xD7u, 0x122748u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5:
                    call(kFaceMotion, 0x12275Cu, {s()});
                    obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                    if (call(kMoveMotion, 0x122770u, {s()}) != 0u)
                        this->endOrDie(0x122790u);
                    nullSpeeds(0x1227D0u, 0x1227DCu);
                    break;
                case 6:
                    this->placeAt(enemy, -0.17f, 0.414f, 1u, 0.0f, 0x122830u);
                    this->pairMotion(enemy, 0x37u, 3.0f, 0.0f, 0x122848u);
                    I32(0x15B0u) = 0x1E;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 7:
                    call(kFaceMotion, 0x122864u, {s()});
                    obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                    if (call(kMoveMotion, 0x122878u, {s()}) != 0u)
                        this->endState(0x12288Cu);
                    nullSpeeds(0x1228B0u, 0x1228BCu);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_001228D8 (cod/0010fe18.c): a short hold: the enemy's motion started with cEma2_startPlayerMotion (func_00289610).
        template <class Env>
        struct Hold1228D8 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            static constexpr uint32_t kStartPlayerMotion = 0x289610u;
            explicit Hold1228D8(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x122914u, 0x122920u);
                switch (obj().step())
                {
                case 0:
                    this->placeAt(enemy, 0.5174f, 0.5303f, 0u, 0.0f, 0x122988u);
                    call(kStartPlayerMotion, 0x12299Cu, {word(enemy), word(0u)}, {0.0f, 0.0f});
                    I16(kFollowLeft) = int16_t{0xF};
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    follow(enemy);
                    call(kFaceMotion, 0x1229E8u, {s()});
                    if (call(kMoveMotion, 0x1229F0u, {s()}) != 0u)
                        this->endState(0x122A04u);
                    nullSpeeds(0x122A28u, 0x122A34u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_00122A50 (cod/00122a50.c): four motions of the enemy one after the other (0x54-0x57); the compiler shares the code of steps 0 / 2 / 4
        // and of steps 1 / 3 / 5, so they share their return addresses.
        template <class Env>
        struct Hold122A50 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Hold122A50(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                const uint32_t enemy = U32(kCaught);
                holdHeader(0x122A90u, 0x122AA0u);
                this->slotWait(0x122AACu);
                orFlag(kFlags, 0x80000u);
                switch (obj().step())
                {
                case 0:
                    call(kDropHeld, 0x122AECu, {s()});
                    call(kCatchReset, 0x122AF4u, {s()});
                    if (enemy != 0u)
                    {
                        copyXyz(rdU32(enemy + 0xF0u), U32(0xF0u));
                        this->wrF(enemy + 0x104u, F32(0x104u));
                    }
                    this->pairMotion(enemy, 0x54u, 0.0f, 0.0f, 0x122B60u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                case 3:
                case 5:
                    shared(0x122B74u, 0x122B7Cu, 0x122BA4u, 0x122BB0u);
                    break;
                case 2:
                case 4:
                    this->pairMotion(enemy, obj().step() == 2u ? 0x55u : 0x56u, 0.0f, 0.0f, 0x122B60u);
                    this->nextStepInto(); // [fr]
                    shared(0x122B74u, 0x122B7Cu, 0x122BA4u, 0x122BB0u);
                    break;
                case 6:
                    this->pairMotion(enemy, 0x57u, 0.0f, 0.0f, 0x122BCCu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 7:
                    call(kFaceMotion, 0x122BE0u, {s()});
                    if (call(kMoveMotion, 0x122BE8u, {s()}) != 0u)
                        this->endState(0x122BFCu);
                    nullSpeeds(0x122C20u, 0x122C2Cu);
                    break;
                default:
                    break;
                }
            }
            void shared(uint32_t raFace, uint32_t raMove, uint32_t raRot, uint32_t raSpeed)
            {
                call(kFaceMotion, raFace, {s()});
                if (call(kMoveMotion, raMove, {s()}) != 0u)
                    this->nextStep();
                nullSpeeds(raRot, raSpeed);
            }
        };

        // func_00122D18 (cod/00103170.c): the death scene: the heat-bar / hit stops, the motion runs for at most 0x82 frames, then the death flag.
        template <class Env>
        struct Death122D18 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Death122D18(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 30.0f;
                switch (obj().step())
                {
                case 0:
                {
                    const uint32_t first = this->rec(0x16Cu);
                    const uint32_t second = this->rec(0x170u);
                    sound(0xD6u, 0x122DA4u);
                    call(kDieDemoStart, 0x122DACu, {word(kSound)});
                    addLevel(-1000, 0x122DBCu);
                    call(kHurtAll, 0x122DC8u, {s(), word(3u)});
                    play(s(), first, second, 2u, 0x122DE8u);
                    I32(0x15B0u) = 0x82;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    call(kFaceMotion, 0x122E04u, {s()});
                    const uint32_t n = this->exactLoad(0x15B0u); // [fr]
                    if (n != 0u)
                        I32(0x15B0u) = static_cast<int32_t>(n - 1u);
                    else
                        this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                    if (call(kMoveMotion, 0x122E30u, {s()}) != 0u)
                    {
                        this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                        this->nextStep();
                    }
                    nullSpeeds(0x122E64u, 0x122E70u);
                    break;
                }
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_00122E90 (cod/00122e90.c): a death scene whose motion is picked by the byte +0x2F7 (or by irand() % 5 for 0 and anything above 6).
        struct DeathPick
        {
            uint32_t first, second;
        };
        constexpr DeathPick kDeathByArg[7] = {{0u, 0u}, {0x158u, 0x15Cu}, {0x4FCu, 0x500u}, {0x514u, 0x518u}, {0x164u, 0x168u}, {0x504u, 0x508u}, {0x50Cu, 0x510u}};
        constexpr DeathPick kDeathByRandom[5] = {{0x158u, 0x15Cu}, {0x4FCu, 0x500u}, {0x164u, 0x168u}, {0x504u, 0x508u}, {0x50Cu, 0x510u}};

        template <class Env>
        struct Death122E90 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit Death122E90(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 30.0f;
                switch (obj().step())
                {
                case 0:
                {
                    sound(0xD6u, 0x122F00u);
                    sound(0x123u, 0x122F24u);
                    call(kHurtAll, 0x122F30u, {s(), word(3u)});
                    call(kDieDemoStart, 0x122F38u, {word(kSound)});
                    addLevel(-1000, 0x122F48u);
                    const uint32_t arg = this->U8(0x2F7u);
                    const DeathPick pick = (arg >= 1u && arg < 7u) ? kDeathByArg[arg] : kDeathByRandom[this->irandMod(0x122F78u, 5u)];
                    const uint32_t first = this->rec(pick.first);
                    const uint32_t second = this->rec(pick.second);
                    const uint32_t link = U32(0x678u);
                    if (link != 0u)
                    {
                        this->storeVec(this->localAddress(0u), this->loadVec(link + 0x10u));
                        call(kAtan2, 0x123074u, {}, {this->template local<float>(0u), this->template local<float>(8u)});
                        turnTo(this->self, fadd(this->f0(), kPi), 0x123094u);
                    }
                    play(s(), first, second, 2u, 0x1230B8u);
                    I32(0x15B0u) = 0x28;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    call(kFaceMotion, 0x1230D4u, {s()});
                    const uint32_t n = this->exactLoad(0x15B0u); // [fr]
                    if (n != 0u)
                        I32(0x15B0u) = static_cast<int32_t>(n - 1u);
                    else
                        this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                    if (call(kMoveMotion, 0x123100u, {s()}) != 0u)
                    {
                        this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                        this->nextStep();
                    }
                    nullSpeeds(0x123134u, 0x123140u);
                    break;
                }
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_00123460 (cod/00123460.c): Gene's per-frame state of the God Hand (heat) mode: the held paper is kicked off, the heat gauge drains,
        // the effect of the mode (+0x5F2) follows the heat level and the costume, and the speed is reset.
        template <class Env>
        struct Heat123460 : Finish<Env>
        {
            FINISH_USING;
            static constexpr uint32_t kFrame = 0x50u;
            static constexpr uint32_t kKickOff = 0x1CF6E0u, kClearPaper = 0x1FC138u, kSetHeatGage = 0x2A9C58u, kGetGodItemNum = 0x1FABB0u,
                                      kAddGodItem = 0x1FAB50u, kGetHeatLv = 0x2A9BC0u, kKillEffect = 0x306200u, kGetCostume = 0x1FC0A8u,
                                      kGetPlayer = 0x2DB6B0u, kSetEffect = 0x306528u, kSetMotionStep = 0x158288u, kSpecialFlags = 0x747A2Cu,
                                      kDrainRate = 0x3BD4A0u, kHeatOn = kHeatSys + 0x10u;
            explicit Heat123460(Env &e, R5900Context *c) : F(e, c, kFrame) {}
            // SetEffect(0, id, owner, 0, 3, -1)
            void effect(uint32_t id, uint32_t owner, uint32_t ra)
            {
                call(kSetEffect, ra, {word(0u), word(id), word(owner), word(0u), word(3u), word(0xFFFFFFFFu)});
            }
            void run()
            {
                float rate = rdF(kDrainRate);
                const uint32_t paper = U32(0x6A8u);
                if (paper != 0u && (U32(kFlags) & 0x20u) == 0u)
                {
                    call(kKickOff, 0x1234A4u, {word(paper)});
                    U32(0x6A8u) = 0u;
                    call(kClearPaper, 0x1234B4u, {word(kCoreSave)});
                }
                const uint8_t mode = this->template field<uint8_t>(0x2F4u);
                if (mode == 5u || mode == 6u)
                    return;
                if ((rdU32(kSpecialFlags) & 0x80000u) != 0u)
                {
                    call(kSetHeatGage, 0x1234ECu, {word(kHeatSys)}, {rdF(kHeatSys)});
                    if (call(kGetGodItemNum, 0x1234FCu, {word(kCoreSave)}) < 3u)
                        call(kAddGodItem, 0x123510u, {word(kCoreSave), word(1u)});
                }
                const uint32_t flags = U32(kFlags);
                if (this->template mem<uint8_t>(kHeatOn) != 0u && (flags & 0x200u) == 0u)
                {
                    if ((flags & 0x80000u) != 0u)
                        rate = fmul(rate, 0.25f);
                    // [fr] tension_drain: the speed rate halved at 60 before the product
                    call(kSubHeat, 0x123558u, {word(kHeatSys), word(1u)}, {fmul(rate, halved(F32(0x5A8u)))});
                }
                if ((U32(kFlags) & 0x20u) != 0u)
                {
                    if (call(kGetHeatLv, 0x123570u, {word(kHeatSys)}) == 0u)
                    {
                        if (this->U16(0x5F2u) != 0u)
                        {
                            call(kKillEffect, 0x12358Cu, {s(), word(3u), word(2u)});
                            this->U16(0x5F2u) = uint16_t{0};
                        }
                    }
                    else if (this->U16(0x5F2u) != 1u)
                    {
                        call(kKillEffect, 0x1235ACu, {s(), word(3u), word(2u)});
                        this->U16(0x5F2u) = uint16_t{1};
                        const uint32_t costume = call(kGetCostume, 0x1235BCu, {word(kCoreSave)});
                        if (costume < 8u && (costume & 1u) != 0u)
                            effect(0x73u, call(kGetPlayer, 0x123608u, {}), 0x12367Cu);
                        else
                            effect(0x25u, call(kGetPlayer, 0x1235ECu, {}), 0x12367Cu);
                    }
                }
                else if (this->U16(0x5F2u) != 3u)
                {
                    this->U16(0x5F2u) = uint16_t{3};
                    const uint32_t costume = call(kGetCostume, 0x123634u, {word(kCoreSave)});
                    if (costume < 8u && (costume & 1u) != 0u)
                        effect(0x72u, call(kGetPlayer, 0x12368Cu, {}), 0x1236ACu);
                    else
                        effect(0x21u, this->self, 0x12367Cu);
                }
                F32(0x5DCu) = 1.0f;
                F32(0x5A8u) = 1.0f;
                call(kSetMotionStep, 0x1236C8u, {s()}, {1.0f});
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // cEm00_updateSlotCooldown (cod/00126820.c): Gene's slot cooldown (+0x1658): counted down while no slot key is held;
        // at 0 the move is stopped; key 0x10 stops it and takes the first free slot (2), key 0x80 takes it (1).
        template <class Env>
        struct SlotCooldown126820 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x20u;
            static constexpr uint32_t kFirstFreeSlot = 0x1268B0u;
            explicit SlotCooldown126820(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                const uint32_t keys = rdU32(kPadBtn);
                if ((keys & 0x90u) == 0u)
                {
                    const uint32_t n = this->raised(U32(0x1658u)); // [fr]
                    if (n != 0u)
                        I32(0x1658u) = static_cast<int32_t>(n - 1u);
                    else
                        call(kStopMove, 0x12685Cu, {s()});
                }
                else if ((keys & 0x10u) != 0u)
                {
                    call(kStopMove, 0x126878u, {s()});
                    call(kFirstFreeSlot, 0x126884u, {s(), word(2u)});
                }
                else if ((keys & 0x80u) != 0u)
                    call(kFirstFreeSlot, 0x12689Cu, {s(), word(1u)});
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        template <class Env, template <class> class S>
        bool plain(Env &env, R5900Context *ctx)
        {
            S<Env> h(env, ctx);
            if (!h.enter(kObjectSize, S<Env>::kFrame))
                return false;
            h.run();
            return h.leave();
        }
        template <class Env, int M>
        bool finisher(Env &env, R5900Context *ctx)
        {
            FinisherState<Env> h(env, ctx, kFinishers[M]);
            if (!h.enter(kObjectSize, FinisherState<Env>::kFrame))
                return false;
            h.run();
            return h.leave();
        }
        template <class Env, int M>
        bool biter(Env &env, R5900Context *ctx)
        {
            BiterState<Env> h(env, ctx, kBiters[M]);
            if (!h.enter(kObjectSize, kBiters[M].frame))
                return false;
            h.run();
            return h.leave();
        }
        template <class Env, int M>
        bool throw6(Env &env, R5900Context *ctx)
        {
            Throw6State<Env> h(env, ctx, kThrows[M]);
            if (!h.enter(kObjectSize, Throw6State<Env>::kFrame))
                return false;
            h.run();
            return h.leave();
        }
        template <bool (*Real)(RealEnv &, R5900Context *), bool (*Shadow)(ShadowEnv &, R5900Context *)>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(handlerNative(name, address, size, "gene_states", true, &guest::onFiber<Real>, Shadow));
        }
        template <int M>
        void addFinisher(const char *name)
        {
            add<&finisher<RealEnv, M>, &finisher<ShadowEnv, M>>(name, kFinishers[M].address, kFinishers[M].size);
        }
        template <int M>
        void addBiter(const char *name)
        {
            add<&biter<RealEnv, M>, &biter<ShadowEnv, M>>(name, kBiters[M].address, kBiters[M].size);
        }
        template <int M>
        void addThrow(const char *name)
        {
            add<&throw6<RealEnv, M>, &throw6<ShadowEnv, M>>(name, kThrows[M].address, kThrows[M].size);
        }
        template <template <class> class S>
        void addPlain(const char *name, uint32_t address, uint32_t size)
        {
            add<&plain<RealEnv, S>, &plain<ShadowEnv, S>>(name, address, size);
        }
    }

    // Family "gene_states" (KAMITE_NATIVE_GENE_STATES=0 / KAMITE_NATIVE_OFF=gene_states: the recompiled functions with their hooks).
    void registerStatesANatives()
    {
        addPlain<Return160A0>("func_001160A0", 0x1160A0u, 0x140u);
        addPlain<Play161E0>("UpdateAttackState2F6_1161E0", 0x1161E0u, 0xE0u);
        addFinisher<0>("func_00117600");
        addFinisher<1>("func_001177F8");
        addFinisher<2>("func_00117F78");
        addPlain<Hold11A060>("func_0011A060", 0x11A060u, 0x260u);
        addPlain<Hold11A2C0>("func_0011A2C0", 0x11A2C0u, 0x270u);
        addPlain<Pick11A530>("func_0011A530", 0x11A530u, 0x130u);
        addPlain<Chain11A660>("func_0011A660", 0x11A660u, 0x1C0u);
        addPlain<Flinch11A8F8>("func_0011A8F8", 0x11A8F8u, 0x1A8u);
        addPlain<Flinch11AAA0>("func_0011AAA0", 0x11AAA0u, 0x1E0u);
        addPlain<Flinch11AC80>("func_0011AC80", 0x11AC80u, 0x158u);
        addPlain<Escape11ADD8>("func_0011ADD8", 0x11ADD8u, 0x4A8u);
        addPlain<Pad11B280>("func_0011B280", 0x11B280u, 0x168u);
        addPlain<FaceLink>("cEm00_stepFaceLinkTarget", 0x11B3E8u, 0x210u);
        addPlain<Struggle11B5F8>("func_0011B5F8", 0x11B5F8u, 0x308u);
        addPlain<Flinch11B900>("func_0011B900", 0x11B900u, 0x1F8u);
        addBiter<0>("func_0011C348");
        addBiter<1>("func_0011CEE8");
        addBiter<2>("func_00121E88");
        addBiter<3>("func_00122140");
        addPlain<Throw11D198>("func_0011D198", 0x11D198u, 0x318u);
        addThrow<0>("func_0011BAF8");
        addThrow<1>("func_0011BF20");
        addPlain<Throw11C608>("func_0011C608", 0x11C608u, 0x380u);
        addPlain<Drain11C988>("func_0011C988", 0x11C988u, 0x560u);
        addPlain<Bite11DA30>("func_0011DA30", 0x11DA30u, 0x400u);
        addPlain<Bite11DE30>("func_0011DE30", 0x11DE30u, 0x3B0u);
        addPlain<Bite11ECB0>("func_0011ECB0", 0x11ECB0u, 0x420u);
        addPlain<Bite11F0D0>("func_0011F0D0", 0x11F0D0u, 0x368u);
        addPlain<Bite11F438>("func_0011F438", 0x11F438u, 0x3D8u);
        addPlain<Bite1205D8>("func_001205D8", 0x1205D8u, 0x3C8u);
        addPlain<Bite1209A0>("func_001209A0", 0x1209A0u, 0x220u);
        addPlain<Bite120BC0>("func_00120BC0", 0x120BC0u, 0x240u);
        addPlain<Throw120E00>("func_00120E00", 0x120E00u, 0x4D0u);
        addPlain<Hold1212D0>("func_001212D0", 0x1212D0u, 0x2F8u);
        addPlain<Hold1215C8>("func_001215C8", 0x1215C8u, 0x1D0u);
        addPlain<Hold121798>("func_00121798", 0x121798u, 0x328u);
        addPlain<Hold121AC0>("func_00121AC0", 0x121AC0u, 0x3C8u);
        addPlain<Hold1223F8>("func_001223F8", 0x1223F8u, 0x4E0u);
        addPlain<Hold1228D8>("func_001228D8", 0x1228D8u, 0x178u);
        addPlain<Hold122A50>("func_00122A50", 0x122A50u, 0x1F8u);
        addPlain<Death122D18>("func_00122D18", 0x122D18u, 0x178u);
        addPlain<Death122E90>("func_00122E90", 0x122E90u, 0x2D0u);
        addPlain<Heat123460>("func_00123460", 0x123460u, 0x288u);
        addPlain<SlotCooldown126820>("cEm00_updateSlotCooldown", 0x126820u, 0x90u);
    }
}
