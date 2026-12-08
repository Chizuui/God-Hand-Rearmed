// Gene's state handlers, second batch, native (Native 60 FPS, family "gene_states"): the weapon, throw and hold states of mode /
// phase tables in 0x110000..0x116000 (the decomp's src/cod/*.c, named below). Every function is a step switch whose cases run on
// into the next one; the step stores that do are marked nextStepInto() (the step hold).
//
// Frame-rate lines are marked [fr] (kamite/game/handler.h has each rule and the hook it stands for). At 30 they are the decomp's.

#include "kamite/game/handler.h"

#include <cmath>
#include <iterator>

namespace kamite::game::gene
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names).
        constexpr uint32_t kIsPlaying = 0x10B2E8u;     // func_0010B2E8(self, 0)
        constexpr uint32_t kDamageHeld = 0x12B2E0u;    // WeaponCarrier_damageHeldWeapon(self, damage)
        constexpr uint32_t kSeCall = 0x2CBA48u;        // cSnd_SeCall_2CBA48(&D_005FEE00, bank, id, owner, 0, 0, 0, 0)
        constexpr uint32_t kCatchTarget = 0x124540u;   // pl00_catchTarget(self, kind)
        constexpr uint32_t kSetFieldsA = 0x10A408u;    // Obj0000_Set_Fields_1668_1660_1670_1678_1680_10A408(self, n, a, b, 0, d)
        constexpr uint32_t kSetFieldsB = 0x10A420u;    // Obj0000_Set_Fields_166C_1664_1674_167C_Short_1682_10A420(self, n, a, b, 0, d)
        constexpr uint32_t kPlayMotion = 0x2A8578u;    // func_002A8578(obj, start, end, blend, f12 0.0, 0, 0)
        constexpr uint32_t kLookSpeed = 0x124E68u;     // InvokeVirtualAtField214AndForward_124E68(self, f12)
        constexpr uint32_t kMoveMotion = 0x157C18u;    // moveMotion(self): nonzero at the motion's end
        constexpr uint32_t kMagnitudeSqXZ = 0x1F7EB0u; // capVu0MagnitudeSqXZ(a, b)
        constexpr uint32_t kNullRotation = 0x14F9F0u;  // cObjBase_addNullSpeed_Rotation(self, f12)
        constexpr uint32_t kNullSpeed = 0x14F928u;     // cObjBase_addNullSpeed(self, f12)
        constexpr uint32_t kTail = 0x10A438u;          // func_0010A438(self)
        constexpr uint32_t kHeatSwitch = 0x123938u;    // func_00123938(self, 1): nonzero ends the state
        constexpr uint32_t kClearTarget = 0x124E58u;   // Obj0000_Clear_Fields_640_648_124E58(self)
        constexpr uint32_t kFaceMotion = 0x124EC0u;    // func_00124EC0(self)
        constexpr uint32_t kClearMotionCam = 0x124F60u; // pl00_clearMotionCam(self, a, b)
        constexpr uint32_t kAddLevelPoint = 0x1FA280u; // cCoreSave_addGameLevelPoint(&D_00569B70, n)
        constexpr uint32_t kSetSpeedRate = 0x292F38u;  // cEmManage_SetSpeedRate(&D_005864F0, f12)
        constexpr uint32_t kDropHeld = 0x12AC28u;      // CallWithAndClearField698_12AC28(self)
        constexpr uint32_t kCatchReset = 0x12B928u;    // func_0012B928(self)
        constexpr uint32_t kSetHeatMode = 0x2A9CC8u;   // cHeatSys_SetHeatMode(&D_005CB000, mode)
        constexpr uint32_t kTakeAction = 0x12B618u;    // func_0012B618(self)
        constexpr uint32_t kSeStop = 0x2CBBA0u;        // cSnd_SeStop(&D_005FEE00, handle)
        constexpr uint32_t kUseGodItem = 0x1FAC00u;    // cCoreSave_useGodItem(&D_00569B70)
        constexpr uint32_t kBigHitEffWait = 0x292EF0u; // cEmManage_SetBigHitEffWait(&D_005864F0, 2)
        constexpr uint32_t kSetPlCatched = 0x2930F0u;  // cEmManage_SetPlCatched(&D_005864F0)
        constexpr uint32_t kSetSlotWait = 0x292030u;   // cEmManage_SetSlotWait(&D_005864F0, 2)
        constexpr uint32_t kGodStart = 0x129578u;      // func_00129578(self)
        constexpr uint32_t kGodEnd = 0x129630u;        // func_00129630(self)
        constexpr uint32_t kSetActive = 0x1351D8u;     // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kItemEffect = 0x12BC00u;    // func_0012BC00(self, id, n)
        constexpr uint32_t kGetCostume = 0x1FC0A8u;    // cCoreSave_getCostumeNo(&D_00569B70)

        constexpr uint32_t kEmManage = 0x5864F0u, kCoreSave = 0x569B70u, kHeatSys = 0x5CB000u, kSound = 0x5FEE00u, kCollision = 0x462FC0u;
        constexpr uint32_t kObjectSize = 0x1688u;

        // Gene's fields (pl00; the decomp's unkNNN).
        constexpr uint32_t kPack = 0x304u;     // the motion pack
        constexpr uint32_t kHeld = 0x640u;     // the object he holds
        constexpr uint32_t kLookTimer = 0x648u; // byte: 0x14 while he holds
        constexpr uint32_t kPartner = 0x698u;  // sub698
        constexpr uint32_t kSince = 0x15B0u;
        constexpr uint32_t kFlags = 0x15F4u;
        constexpr uint32_t kSoundHandle = 0x161Cu; // the item's sound

        // Common steps of a Gene state.
        template <class Env>
        struct Gs : Handler<Env>
        {
            using H = Handler<Env>;
            using H::obj, H::s, H::self, H::env, H::call, H::f0;

            Gs(Env &e, R5900Context *c, uint32_t frame) : H(e, c, frame) {}

            view::Field<Env, uint8_t> U8(uint32_t o) const { return this->template field<uint8_t>(o); }
            view::Field<Env, int16_t> I16(uint32_t o) const { return this->template field<int16_t>(o); }
            view::Field<Env, uint32_t> U32(uint32_t o) const { return this->template field<uint32_t>(o); }
            view::Field<Env, int32_t> I32(uint32_t o) const { return this->template field<int32_t>(o); }
            view::Field<Env, float> F32(uint32_t o) const { return this->template field<float>(o); }
            uint32_t rdU32(uint32_t a) const { return this->template mem<uint32_t>(a); }
            uint32_t rdU16(uint32_t a) const { return this->template mem<uint16_t>(a); }
            void wrU32(uint32_t a, uint32_t v) const { this->template mem<uint32_t>(a) = v; }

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
            void clearCombo() const
            {
                I16(0x5E0u) = int16_t{0}; // comboSlot, comboSet
                I16(0x5E2u) = int16_t{0};
            }
            void setFields(uint32_t n, uint32_t a, uint32_t b, uint32_t d, uint32_t raA, uint32_t raB)
            {
                call(kSetFieldsA, raA, {s(), word(n), word(a), word(b), word(0u), word(d)});
                call(kSetFieldsB, raB, {s(), word(n), word(a), word(b), word(0u), word(d)});
            }
            void nullSpeeds(uint32_t raRotation, uint32_t raSpeed)
            {
                call(kNullRotation, raRotation, {s()}, {1.0f});
                call(kNullSpeed, raSpeed, {s()}, {1.0f});
            }
            void lookSpeed(uint32_t ra) { call(kLookSpeed, ra, {s()}, {bitsToFloat(0x3E490FDBu)}); }
            void clearCam(uint32_t ra, uint32_t a = 0u, uint32_t b = 0u) { call(kClearMotionCam, ra, {s(), word(a), word(b)}); }
            void addLevel(int32_t n, uint32_t ra) { call(kAddLevelPoint, ra, {word(kCoreSave), word(static_cast<uint32_t>(n))}); }
            void sound(uint32_t id, uint32_t ra) { call(kSeCall, ra, {word(kSound), word(0u), word(id), s(), word(0u), word(0u), word(0u), word(0u)}); }
            // the bytes mode / phase / step / stepArg, written one by one as the decomp does
            void clearBytes() const
            {
                U8(0x2F4u) = uint8_t{0};
                U8(0x2F5u) = uint8_t{0};
                U8(0x2F6u) = uint8_t{0};
                U8(0x2F7u) = uint8_t{0};
            }
            void orFlag(uint32_t offset, uint32_t bits) const { U32(offset) = U32(offset) | bits; }
            // CVEC_PUT: d.xyz = s.xyz (nothing when they are the same vector)
            void copyXyz(uint32_t d, uint32_t from) const
            {
                if (d != from)
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        wrU32(d + i, rdU32(from + i));
            }
            // ---- the god-item moves ----
            // the head: slot wait, the catch (raCatched 0: none), the big-hit wait; the flag
            void godHead(float hit, uint32_t raSlot, uint32_t raCatched, uint32_t raBig)
            {
                obj().hitFlash() = hit;
                call(kSetSlotWait, raSlot, {word(kEmManage), word(2u)});
                if (raCatched != 0u)
                    call(kSetPlCatched, raCatched, {word(kEmManage)});
                call(kBigHitEffWait, raBig, {word(kEmManage), word(2u)});
                orFlag(kFlags, 0x200u);
            }
            // after the first frame, once, while the item's motion plays (func_0010B2E8): true the one time
            bool godGate(uint32_t raPlaying)
            {
                if (obj().step() == 0u || U8(0x649u) != 0u || call(kIsPlaying, raPlaying, {s(), word(1u)}) == 0u)
                    return false;
                U8(0x649u) = uint8_t{1};
                return true;
            }
            void useItem(uint32_t ra) { call(kUseGodItem, ra, {word(kCoreSave)}); }
            // the motion's end: func_00129630, the camera, the state cleared
            void godEnd(uint32_t raEnd, uint32_t raCam, uint32_t camA)
            {
                call(kGodEnd, raEnd, {s()});
                clearCam(raCam, camA, 0u);
            }
            void slowTime(uint32_t ra, float rate) { call(kSetSpeedRate, ra, {word(kEmManage)}, {rate}); }
            // the item's sound stops and its two flags go
            void soundStop(uint32_t ra)
            {
                const uint32_t handle = U32(kSoundHandle);
                call(kSeStop, ra, {word(kSound), word(handle)});
                U32(kSoundHandle) = 0u;
                this->template mem<uint32_t>(kSound + 0xB0u) = this->template mem<uint32_t>(kSound + 0xB0u) & 0xFFBFFFFFu;
                this->template mem<uint32_t>(kSound + 0xACu) = this->template mem<uint32_t>(kSound + 0xACu) & 0xFFBFFFFFu;
            }
            // the end of the move: the heat switch ends it, or the next frame is marked
            void godFinish(uint32_t raHeat, uint32_t raEnd, uint32_t raCam, uint32_t camA)
            {
                if (call(kHeatSwitch, raHeat, {s(), word(1u)}) != 0u)
                    godEnd(raEnd, raCam, camA);
                else
                    marked();
            }
            void marked() const
            {
                obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 0x800u);
                F32(0x674u) = 0.05f;
            }
            bool seq(uint32_t mask) const { return (obj().seqFlags() & mask) != 0u; }
            void itemEffect(uint32_t id, uint32_t n, uint32_t ra) { call(kItemEffect, ra, {s(), word(id), word(n)}); }
            // the held object's getPos (vtable entry 13) against his position: the nearer one stops his slide
            void stopNear(uint32_t held, uint32_t raVirt, uint32_t raMag, float& dist)
            {
                const uint32_t vt = rdU32(held + 0x214u);
                const uint32_t pos = obj().pos();
                const uint32_t there = virt(held, vt + 0x68u, raVirt);
                call(kMagnitudeSqXZ, raMag, {word(pos), word(there)});
                dist = f0();
                if (flt(dist, bitsToFloat(0x3F9AE148u)))
                {
                    U32(0x330u) = 0u;
                    U32(0x338u) = 0u;
                }
            }
            // a virtual call through a g++ 2.x entry {delta, index, function} at `entry`, on `object`
            uint32_t virt(uint32_t object, uint32_t entry, uint32_t ra)
            {
                const int32_t delta = this->template mem<int16_t>(entry);
                const uint32_t target = this->template mem<uint32_t>(entry + 4u);
                ee::setLow64(this->ctx, ee::a0, word(object + static_cast<uint32_t>(delta)).v);
                env.callGuest(this->ctx, target, kamite::native::Ra{ra}, true, 1, 0);
                return ee::u32(this->ctx, ee::v0);
            }
        };

#define GS_USING                                                                                                                         \
    using G = Gs<Env>;                                                                                                                   \
    using G::obj, G::s, G::self, G::call, G::U8, G::I16, G::U32, G::I32, G::F32, G::rdU32, G::rdU16, G::wrU32, G::pack, G::rec, G::play, \
        G::clearCombo, G::setFields, G::nullSpeeds, G::lookSpeed, G::clearCam, G::addLevel, G::sound, G::clearBytes, G::orFlag, G::virt, G::f0, G::godHead, G::godGate, G::useItem, G::godEnd, G::slowTime, G::soundStop, G::godFinish, G::marked, G::seq,\
        G::itemEffect, G::stopNear, G::copyXyz


        // ---------------------------------------------------------------------------------------------------------------
        // func_001101A8 (cod/001101a8.c): the swing of the held weapon. The weapon in +0x698 takes damage while a slot is busy; step 0 picks
        // the motions and the swing fields by the weapon's actorId and the side (stepArg).
        struct Swing
        {
            uint8_t n, a, b;
            uint16_t d;
            uint16_t motB;    // the pack record of the second motion (0: the one picked first stays)
            uint32_t raA, raB; // the original's two calls
        };
        // [stepArg][arm]: 0 the default and 0x361, 1 0x362, 2 0x3A8, 3 0x3AD / 0x3AE / 0x3B4, 4 0x363, 5 0x380, 6 0x3B7, 7 0x368, 8 0x379,
        // 9 0x3AF, 10 0x375 / 0x377 / 0x378, 11 0x3AA / 0x3AB, 12 0x36D, 13 0x37B / 0x390 / 0x3A9 (its own code at stepArg 1)
        constexpr Swing kSwings[2][14] = {
            {{0x14, 0x1F, 0x32, 0x111, 0x3B8, 0x11037Cu, 0x1108C4u}, {0xF, 0x1F, 0x32, 0x112, 0x3BC, 0x1103B4u, 0x11090Cu},
             {0x1E, 0x1F, 0x32, 0x112, 0x3BC, 0x1103ECu, 0x11090Cu}, {0x1E, 0x1F, 0x32, 0x112, 0x3BC, 0x110424u, 0x11090Cu},
             {0x19, 0x1F, 0x32, 0x11D, 0x3B8, 0x11045Cu, 0x110954u}, {4, 0x1F, 0x32, 0xEA, 0x3B8, 0x110494u, 0x11084Cu},
             {0x14, 0x1F, 0x32, 0x11D, 0x3B8, 0x1104CCu, 0x110954u}, {0x1E, 0x1F, 0x32, 0x111, 0x3B8, 0x110504u, 0x1108C4u},
             {0x1E, 0x1F, 0x34, 0x112, 0x3B8, 0x11053Cu, 0x11090Cu}, {1, 0x1F, 0x32, 0x11D, 0x3B8, 0x110574u, 0x110954u},
             {0x32, 0x1F, 0x32, 0xF0, 0, 0x1105A4u, 0x1109C0u}, {0x14, 0x21, 0x32, 0xF0, 0, 0x1105D4u, 0x1109C0u},
             {0x32, 0x21, 0x32, 0xF0, 0, 0x110604u, 0x1109C0u}, {0xF, 0x1F, 0x32, 0x112, 0x3BC, 0x1103B4u, 0x11090Cu}},
            {{0x28, 0x20, 0x33, 0x111, 0x3C4, 0x1106F0u, 0x1108C4u}, {0x1E, 0x20, 0x33, 0x112, 0x3C8, 0x110720u, 0x11090Cu},
             {0x3C, 0x20, 0x33, 0x112, 0x3C8, 0x110790u, 0x11090Cu}, {0x3C, 0x20, 0x33, 0x112, 0x3C8, 0x1107C8u, 0x11090Cu},
             {0x32, 0x20, 0x33, 0x11D, 0x3C4, 0x110800u, 0x110954u}, {8, 0x20, 0x33, 0xEA, 0x3C4, 0x110830u, 0x11084Cu},
             {0x28, 0x20, 0x33, 0x11D, 0x3C4, 0x110878u, 0x110954u}, {0x3C, 0x20, 0x33, 0x111, 0x3C4, 0x1108A8u, 0x1108C4u},
             {0x3C, 0x20, 0x35, 0x112, 0x3C4, 0x1108F0u, 0x11090Cu}, {2, 0x20, 0x33, 0x11D, 0x3C4, 0x110938u, 0x110954u},
             {0x64, 0x20, 0x33, 0xF0, 0, 0x110978u, 0x1109C0u}, {0x28, 0x22, 0x33, 0xF0, 0, 0x1109A4u, 0x1109C0u},
             {0x64, 0x22, 0x33, 0xF0, 0, 0x1109E4u, 0x110A00u}, {0x1E, 0x20, 0x33, 0x112, 0x3C8, 0x110758u, 0x11090Cu}}};

        template <class Env>
        struct Swing1101A8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Swing1101A8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            static uint32_t arm(uint32_t id, bool second)
            {
                switch (id)
                {
                case 0x362: return 1;
                case 0x37B: case 0x390: case 0x3A9: return second ? 13u : 1u;
                case 0x3A8: return 2;
                case 0x3AD: case 0x3AE: case 0x3B4: return 3;
                case 0x363: return 4;
                case 0x380: return 5;
                case 0x3B7: return 6;
                case 0x368: return 7;
                case 0x379: return 8;
                case 0x3AF: return 9;
                case 0x375: case 0x377: case 0x378: return 10;
                case 0x3AA: case 0x3AB: return 11;
                case 0x36D: return 12;
                default: return 0;
                }
            }
            void run()
            {
                if (call(kIsPlaying, 0x1101CCu, {s(), word(0u)}) != 0u && U32(kPartner) != 0u)
                {
                    if (U8(0x2F7u) == 1u)
                        call(kDamageHeld, 0x110210u, {s(), word(15u)});
                    else
                        call(kDamageHeld, 0x110200u, {s(), word(10u)});
                    const uint32_t partner = U32(kPartner);
                    if (partner != 0u)
                    {
                        const uint32_t id = rdU16(partner + 0x2FEu);
                        if (id == 0x363u || id == 0x3B7u)
                            sound(0x137u, 0x11025Cu);
                    }
                }
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    call(kCatchTarget, 0x11028Cu, {s(), word(0u)});
                    const bool second = U8(0x2F7u) == 1u;
                    U8(0x1684u) = uint8_t{0};
                    const uint32_t p = pack();
                    // the first pair, by the actorId (a null partner reads the low RAM, as the original does)
                    const uint32_t id = rdU16(U32(kPartner) + 0x2FEu);
                    uint32_t offA = second ? 0x3C0u : 0x3B4u, offB = offA + 4u;
                    if (id == 0x377u || id == 0x378u)
                    {
                        offA = second ? 0x914u : 0x90Cu;
                        offB = offA + 4u;
                    }
                    else if (id == 0x36Du || id == 0x3AAu || id == 0x3ABu)
                    {
                        offA = second ? 0x92Cu : 0x924u;
                        offB = offA + 4u;
                    }
                    const uint32_t motA = rdU32(p + offA) + p;
                    uint32_t motB = rdU32(p + offB) + p;
                    const uint32_t partner = U32(kPartner);
                    if (partner != 0u)
                    {
                        const Swing &w = kSwings[second ? 1 : 0][arm(rdU16(partner + 0x2FEu), second)];
                        if (w.motB != 0u)
                            motB = rdU32(p + w.motB) + p;
                        call(kSetFieldsA, w.raA, {s(), word(w.n), word(w.a), word(w.b), word(0u), word(w.d)});
                        call(kSetFieldsB, w.raB, {s(), word(w.n), word(w.a), word(w.b), word(0u), word(w.d)});
                    }
                    play(s(), motA, motB, 3u, 0x110A20u);
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    if (U32(kHeld) != 0u)
                        U8(kLookTimer) = uint8_t{0x14};
                    lookSpeed(0x110A58u);
                    if (call(kMoveMotion, 0x110A60u, {s()}) != 0u)
                        this->setState(0, 0, 0, 0);
                    const uint32_t held = U32(kHeld);
                    if (held != 0u)
                    {
                        const uint32_t vt = rdU32(held + 0x214u);
                        const uint32_t pos = obj().pos();
                        const uint32_t there = virt(held, vt + 0x68u, 0x110A9Cu);
                        call(kMagnitudeSqXZ, 0x110AA8u, {word(pos), word(there)});
                        if (flt(f0(), bitsToFloat(0x3F9AE148u)))
                        {
                            U32(0x330u) = 0u;
                            U32(0x338u) = 0u;
                        }
                    }
                    nullSpeeds(0x110AE4u, 0x110AF0u);
                    break;
                }
                default:
                    break;
                }
                call(kTail, 0x110AF8u, {s()});
                call(kHeatSwitch, 0x110B04u, {s(), word(1u)});
            }
        };

        // func_00110E98 (cod/00102a80.c): a take-weapon hold with a motion for the enemy on top (+0x6A0).
        template <class Env>
        struct Take110E98 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Take110E98(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                orFlag(kFlags, 0x100000u);
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kCatchTarget, 0x110EECu, {s(), word(4u)});
                    if (U32(0x6A0u) != 0u)
                    {
                        const uint32_t who = U32(0x6A0u);
                        play(word(who), rec(0x37Cu), rec(0x398u), 3u, 0x110F1Cu);
                    }
                    play(s(), rec(0x364u), rec(0x368u), 3u, 0x110F48u);
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    if (U32(kHeld) != 0u)
                        U8(kLookTimer) = uint8_t{0x14};
                    lookSpeed(0x110F80u);
                    if (call(kMoveMotion, 0x110F88u, {s()}) != 0u)
                    {
                        call(kClearTarget, 0x110F98u, {s()});
                        this->setState(0, 0, 0, 0);
                    }
                    nullSpeeds(0x110FBCu, 0x110FC8u);
                    break;
                default:
                    break;
                }
                if ((obj().seqFlags() & 1u) != 0u)
                    call(kTakeAction, 0x110FE0u, {s()});
                if (call(kHeatSwitch, 0x110FECu, {s(), word(1u)}) != 0u)
                    call(kClearTarget, 0x110FFCu, {s()});
            }
        };

        // func_00111010 (cod/00111010.c): a move that plays one of two pack motions (stepArg) and runs it out.
        template <class Env>
        struct Move111010 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Move111010(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 3.0f;
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    call(kClearTarget, 0x111064u, {s()});
                    uint32_t p1, p2;
                    if (U8(0x2F7u) != 0u)
                    {
                        p1 = rec(0x4BCu);
                        p2 = rec(0x4C0u);
                        setFields(0x32u, 0x26u, 0x1Du, 0x123u, 0x11109Cu, 0x1110B8u);
                    }
                    else
                    {
                        p1 = rec(0x494u);
                        p2 = rec(0x498u);
                        setFields(0x32u, 0x25u, 0x1Du, 0x123u, 0x1110ECu, 0x111108u);
                    }
                    U8(0x1684u) = uint8_t{0};
                    play(s(), p1, p2, 0u, 0x11112Cu);
                    addLevel(100, 0x11113Cu);
                    obj().hitFlash() = 15.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x11115Cu, {s()});
                    if (call(kMoveMotion, 0x111164u, {s()}) != 0u)
                    {
                        clearCam(0x111178u, 1u, 0u);
                        clearBytes();
                    }
                    nullSpeeds(0x11119Cu, 0x1111A8u);
                    break;
                default:
                    break;
                }
                call(kTail, 0x1111B0u, {s()});
                if ((obj().seqFlags() & 0x100u) != 0u)
                    call(kSetSpeedRate, 0x1111D4u, {word(kEmManage)}, {0.05f});
                if (call(kHeatSwitch, 0x1111E0u, {s(), word(1u)}) != 0u)
                    clearCam(0x1111F4u, 1u, 0u);
            }
        };

        // func_00114120 (cod/00111010.c): the heat-mode finisher; its last frame may switch the heat mode on.
        template <class Env>
        struct Heat114120 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Heat114120(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 15.0f;
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    call(kClearTarget, 0x114174u, {s()});
                    const uint32_t p1 = rec(0x10u), p2 = rec(0x14u);
                    setFields(5u, 0x17u, 0x2Au, 0xAu, 0x1141A4u, 0x1141C0u);
                    U8(0x1684u) = uint8_t{1};
                    play(s(), p1, p2, 3u, 0x1141E8u);
                    call(kCatchReset, 0x1141F0u, {s()});
                    call(kDropHeld, 0x1141F8u, {s()});
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (call(kMoveMotion, 0x11420Cu, {s()}) != 0u)
                        clearBytes();
                    nullSpeeds(0x114238u, 0x114244u);
                    break;
                default:
                    break;
                }
                if ((obj().seqFlags() & 1u) != 0u)
                {
                    if (this->template mem<uint8_t>(kHeatSys + 0x10u) == 0u)
                    {
                        call(kSetHeatMode, 0x11426Cu, {word(kHeatSys), word(1u)});
                        U32(kFlags) = (U32(kFlags) | 0x10u) & ~0x20u;
                        call(kDropHeld, 0x114288u, {s()});
                        call(kCatchReset, 0x114290u, {s()});
                    }
                }
                call(kTail, 0x114298u, {s()});
                if (call(kHeatSwitch, 0x1142A4u, {s(), word(1u)}) == 0u)
                {
                    obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 0x800u);
                    F32(0x674u) = 0.05f;
                }
            }
        };

        // func_001142E0 (cod/00111210.c): the heat finisher that switches the heat mode off at its end.
        template <class Env>
        struct Heat1142E0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Heat1142E0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 15.0f;
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kClearTarget, 0x11432Cu, {s()});
                    play(s(), rec(0x18u), rec(0x1Cu), 3u, 0x114358u);
                    setFields(5u, 0x17u, 0x2Au, 0xAu, 0x114374u, 0x114390u);
                    U8(0x1684u) = uint8_t{1};
                    obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 1u);
                    call(kTail, 0x1143ACu, {s()});
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    if (call(kMoveMotion, 0x1143C0u, {s()}) != 0u)
                        clearBytes();
                    nullSpeeds(0x1143ECu, 0x1143F8u);
                    break;
                default:
                    break;
                }
                if (call(kHeatSwitch, 0x114404u, {s(), word(1u)}) != 0u)
                    return;
                if ((obj().seqFlags() & 1u) != 0u)
                    U32(kFlags) = (U32(kFlags) & ~0x10u) | 0x20u;
                obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 0x800u);
                F32(0x674u) = 0.05f;
            }
        };

        // The god-item moves (func_00111210, func_001114B0, func_001125A0: cod/00111210.c, 001114b0.c): the sound of the item stops at the
        // motion's key frame; the heat switch ends them or slows time.
        struct GodItem
        {
            uint32_t address, size;
            float hit;
            uint32_t n[2], a[2], b[2], d[2]; // the swing fields: the first call's, the second's
            uint32_t recStart, recEnd;
            bool playFirst;   // the pack motion is played before func_00129578
            float rateStart, rateKey;
            bool stopSound;   // the key frame stops the item's sound
            uint32_t camA;    // pl00_clearMotionCam(self, camA, 0)
            // the original's calls in address order: SetSlotWait, SetPlCatched, SetBigHitEffWait, IsPlaying, UseGodItem x2, ClearTarget, SetFieldsA, SetFieldsB,
            // the two of play / func_00129578, SetSpeedRate, FaceMotion, MoveMotion, func_00129630, ClearMotionCam, NullRotation, NullSpeed, Tail, SetSpeedRate,
            // SeStop, HeatSwitch, func_00129630, ClearMotionCam
            uint32_t ra[24];
        };
        constexpr GodItem kGodItems[] = {
            {0x111210u, 0x2A0u, 30.0f, {0x190, 0x190}, {0xF, 0xF}, {0x1E, 0x1E}, {0x123, 0x123}, 0x19C, 0x1A0, true, 0.1f, 0.1f, true, 0u,
             {0x111250u, 0x111258u, 0x111264u, 0x111290u, 0x1112ACu, 0x1112B4u, 0x1112D8u, 0x1112FCu, 0x111318u, 0x11134Cu, 0x111354u, 0x111368u, 0x11137Cu,
              0x111384u, 0x111394u, 0x1113A4u, 0x1113C8u, 0x1113D4u, 0x1113DCu, 0x111400u, 0x111420u, 0x111450u, 0x111460u, 0x111470u}},
            {0x1114B0u, 0x2A0u, 30.0f, {0x2BC, 0x2BC}, {0x10, 0x10}, {0x1E, 0x1E}, {0x123, 0x123}, 0x614, 0x618, true, 0.2f, 0.05f, true, 0u,
             {0x1114F0u, 0x1114F8u, 0x111504u, 0x111530u, 0x11154Cu, 0x111554u, 0x111578u, 0x11159Cu, 0x1115B8u, 0x1115ECu, 0x1115F4u, 0x111608u, 0x11161Cu,
              0x111624u, 0x111634u, 0x111644u, 0x111668u, 0x111674u, 0x11167Cu, 0x1116A0u, 0x1116C0u, 0x1116F0u, 0x111700u, 0x111710u}},
            {0x1125A0u, 0x258u, 30.0f, {0x14, 0x50}, {0x1D, 0xF}, {0x23, 0x1E}, {0xA, 0x123}, 0x2C0, 0x2C4, false, 0.1f, 0.1f, false, 1u,
             {0x1125E0u, 0x1125E8u, 0x1125F4u, 0x112620u, 0x11263Cu, 0x112644u, 0x112668u, 0x11268Cu, 0x1126A8u, 0x1126B8u, 0x1126E4u, 0x1126F8u, 0x11270Cu,
              0x112714u, 0x112724u, 0x112734u, 0x112758u, 0x112764u, 0x11276Cu, 0x112790u, 0u, 0x11279Cu, 0x1127ACu, 0x1127BCu}},
        };
        template <class Env>
        struct GodItemState : Gs<Env>
        {
            GS_USING;
            const GodItem &m;
            static constexpr uint32_t kFrame = 0x50u;
            GodItemState(Env &e, R5900Context *c, const GodItem &g) : G(e, c, kFrame), m(g) {}
            void run()
            {
                obj().hitFlash() = m.hit;
                call(kSetSlotWait, m.ra[0], {word(kEmManage), word(2u)});
                call(kSetPlCatched, m.ra[1], {word(kEmManage)});
                call(kBigHitEffWait, m.ra[2], {word(kEmManage), word(2u)});
                orFlag(kFlags, 0x200u);
                if (obj().step() != 0u && U8(0x649u) == 0u && call(kIsPlaying, m.ra[3], {s(), word(1u)}) != 0u)
                {
                    U8(0x649u) = uint8_t{1};
                    call(kUseGodItem, m.ra[4], {word(kCoreSave)});
                    call(kUseGodItem, m.ra[5], {word(kCoreSave)});
                }
                switch (obj().step())
                {
                case 0:
                    call(kClearTarget, m.ra[6], {s()});
                    clearCombo();
                    call(kSetFieldsA, m.ra[7], {s(), word(m.n[0]), word(m.a[0]), word(m.b[0]), word(0u), word(m.d[0])});
                    call(kSetFieldsB, m.ra[8], {s(), word(m.n[1]), word(m.a[1]), word(m.b[1]), word(0u), word(m.d[1])});
                    if (m.playFirst)
                    {
                        const uint32_t p = pack();
                        U8(0x1684u) = uint8_t{1};
                        play(s(), rdU32(p + m.recStart) + p, rdU32(p + m.recEnd) + p, 3u, m.ra[9]);
                        call(kGodStart, m.ra[10], {s()});
                    }
                    else
                    {
                        U8(0x1684u) = uint8_t{1};
                        call(kGodStart, m.ra[9], {s()});
                        const uint32_t p = pack();
                        play(s(), rdU32(p + m.recStart) + p, rdU32(p + m.recEnd) + p, 3u, m.ra[10]);
                    }
                    call(kSetSpeedRate, m.ra[11], {word(kEmManage)}, {m.rateStart});
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, m.ra[12], {s()});
                    if (call(kMoveMotion, m.ra[13], {s()}) != 0u)
                    {
                        call(kGodEnd, m.ra[14], {s()});
                        clearCam(m.ra[15], m.camA, 0u);
                        clearBytes();
                    }
                    nullSpeeds(m.ra[16], m.ra[17]);
                    break;
                default:
                    break;
                }
                call(kTail, m.ra[18], {s()});
                if ((obj().seqFlags() & 0x100u) != 0u)
                    call(kSetSpeedRate, m.ra[19], {word(kEmManage)}, {m.rateKey});
                if (m.stopSound && (obj().seqFlags() & 1u) != 0u)
                {
                    const uint32_t handle = U32(kSoundHandle);
                    call(kSeStop, m.ra[20], {word(kSound), word(handle)});
                    U32(kSoundHandle) = 0u;
                    this->template mem<uint32_t>(kSound + 0xB0u) = this->template mem<uint32_t>(kSound + 0xB0u) & 0xFFBFFFFFu;
                    this->template mem<uint32_t>(kSound + 0xACu) = this->template mem<uint32_t>(kSound + 0xACu) & 0xFFBFFFFFu;
                }
                if (call(kHeatSwitch, m.ra[21], {s(), word(1u)}) != 0u)
                {
                    call(kGodEnd, m.ra[22], {s()});
                    clearCam(m.ra[23], m.camA, 0u);
                }
                else
                {
                    obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 0x800u);
                    F32(0x674u) = 0.05f;
                }
            }
        };

        // The god-item moves that run the item's own motion with the solid switched off (func_00111750 cod/00111750.c, func_00111A20).
        template <class Env>
        struct God111750 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit God111750(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x111790u, 0x111798u, 0x1117A4u);
                if (this->godGate(0x1117D0u))
                    this->useItem(0x1117E8u);
                switch (obj().step())
                {
                case 0:
                    call(kClearTarget, 0x11180Cu, {s()});
                    clearCombo();
                    setFields(0x82u, 0x11u, 0x1Fu, 0x123u, 0x111830u, 0x11184Cu);
                    U8(0x1684u) = uint8_t{1};
                    play(s(), rec(0x1C0u), rec(0x1C4u), 3u, 0x111880u);
                    call(kGodStart, 0x111888u, {s()});
                    this->slowTime(0x11189Cu, 0.1f);
                    call(kLookSpeed, 0x1118B0u, {s()}, {3.14159274f});
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x1118CCu, {s()});
                    if (this->seq(0x100u))
                        call(kSetActive, 0x1118ECu, {word(kCollision), s(), word(0u)});
                    if (call(kMoveMotion, 0x1118F4u, {s()}) != 0u)
                    {
                        this->godEnd(0x111904u, 0x111914u, 0u);
                        clearBytes();
                    }
                    nullSpeeds(0x111938u, 0x111944u);
                    break;
                default:
                    break;
                }
                call(kTail, 0x11194Cu, {s()});
                if (this->seq(0x100u))
                    this->slowTime(0x111970u, 0.1f);
                if (this->seq(1u))
                    this->soundStop(0x111990u);
                this->godFinish(0x1119C0u, 0x1119D0u, 0x1119E0u, 0u);
            }
        };

        template <class Env>
        struct God111A20 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit God111A20(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x111A60u, 0x111A68u, 0x111A74u);
                if (this->godGate(0x111AA0u))
                    this->useItem(0x111AB8u);
                switch (obj().step())
                {
                case 0:
                {
                    call(kClearTarget, 0x111ADCu, {s()});
                    clearCombo();
                    uint32_t p1, p2;
                    if (U8(0x2F7u) != 0u)
                    {
                        if (this->template mem<uint32_t>(0x747A0Cu) != 0u)
                        {
                            call(kSetFieldsA, 0x111B14u, {s(), word(0x64u), word(0x15u), word(0x21u), word(0u), word(0x123u)});
                            call(kSetFieldsB, 0x111B30u, {s(), word(0x32u), word(0x15u), word(0x21u), word(0u), word(0x123u)});
                        }
                        else
                        {
                            setFields(0x3Cu, 0x15u, 0x21u, 0x123u, 0x111B54u, 0x111B70u);
                        }
                        p1 = rec(0x20Cu);
                        p2 = rec(0x214u);
                    }
                    else
                    {
                        setFields(0x23u, 0x15u, 0x21u, 0x123u, 0x111B9Cu, 0x111BB8u);
                        p1 = rec(0x20Cu);
                        p2 = rec(0x210u);
                    }
                    U8(0x1684u) = uint8_t{1};
                    play(s(), p1, p2, 3u, 0x111BECu);
                    call(kGodStart, 0x111BF4u, {s()});
                    this->slowTime(0x111C08u, 0.1f);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    call(kFaceMotion, 0x111C1Cu, {s()});
                    if (this->seq(0x100u))
                        call(kSetActive, 0x111C3Cu, {word(kCollision), s(), word(0u)});
                    if (call(kMoveMotion, 0x111C44u, {s()}) != 0u)
                    {
                        this->godEnd(0x111C54u, 0x111C64u, 0u);
                        clearBytes();
                    }
                    if (this->seq(0x100u))
                    {
                        const uint32_t held = U32(kHeld);
                        if (held != 0u)
                        {
                            float dist = 0.0f;
                            this->stopNear(held, 0x111CA8u, 0x111CB4u, dist);
                        }
                    }
                    nullSpeeds(0x111CF0u, 0x111CFCu);
                    break;
                }
                default:
                    break;
                }
                call(kTail, 0x111D04u, {s()});
                if (this->seq(0x100u))
                    this->slowTime(0x111D28u, 0.05f);
                if (this->seq(3u))
                    this->soundStop(0x111D48u);
                this->godFinish(0x111D78u, 0x111D88u, 0x111D98u, 0u);
            }
        };

        // func_00111DD8, func_001120A8 (cod/00111dd8.c, 001120a8.c): the item moves that spend items at the start and fire an effect at the key frame.
        template <class Env>
        struct God111DD8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit God111DD8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x111E1Cu, 0x111E24u, 0x111E30u);
                switch (obj().step())
                {
                case 0:
                    call(kClearTarget, 0x111E60u, {s()});
                    clearCombo();
                    U8(0x1684u) = uint8_t{1};
                    call(kGodStart, 0x111E78u, {s()});
                    this->useItem(0x111E88u);
                    this->useItem(0x111E90u);
                    this->useItem(0x111E98u);
                    play(s(), rec(0x20u), rec(0x24u), 3u, 0x111EC4u);
                    this->slowTime(0x111ED8u, 0.1f);
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x111EF4u, {s()});
                    if (call(kMoveMotion, 0x111EFCu, {s()}) != 0u)
                    {
                        this->godEnd(0x111F0Cu, 0x111F1Cu, 1u);
                        clearBytes();
                    }
                    nullSpeeds(0x111F40u, 0x111F4Cu);
                    break;
                default:
                    break;
                }
                if (this->seq(1u) && U32(kSince) != 0u)
                {
                    U32(kSince) = 0u;
                    // by the costume's number: 1, 3, 5, 7 fire two effects
                    const uint32_t costume = call(kGetCostume, 0x111F74u, {word(kCoreSave)});
                    if (costume == 1u || costume == 3u || costume == 5u || costume == 7u)
                    {
                        this->itemEffect(0x2Au, 0u, 0x111FC4u);
                        this->itemEffect(0x2Bu, 0u, 0x111FD4u);
                    }
                    else
                        this->itemEffect(0x29u, 0u, 0x111FACu);
                }
                if (this->seq(0x100u))
                    this->slowTime(0x111FF8u, 0.1f);
                if (this->seq(1u))
                    this->soundStop(0x112018u);
                this->godFinish(0x112048u, 0x112058u, 0x112068u, 1u);
            }
        };

        template <class Env>
        struct God1120A8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit God1120A8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x1120ECu, 0x1120F4u, 0x112100u);
                switch (obj().step())
                {
                case 0:
                    call(kClearTarget, 0x112130u, {s()});
                    clearCombo();
                    U8(0x1684u) = uint8_t{1};
                    call(kGodStart, 0x112148u, {s()});
                    this->useItem(0x112158u);
                    this->useItem(0x112160u);
                    play(s(), rec(0x870u), rec(0x874u), 3u, 0x11218Cu);
                    this->slowTime(0x1121A0u, 0.1f);
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x1121BCu, {s()});
                    if (call(kMoveMotion, 0x1121C4u, {s()}) != 0u)
                    {
                        this->godEnd(0x1121D4u, 0x1121E4u, 1u);
                        clearBytes();
                    }
                    nullSpeeds(0x112208u, 0x112214u);
                    break;
                default:
                    break;
                }
                if (this->seq(1u) && U32(kSince) != 0u)
                {
                    U32(kSince) = 0u;
                    this->itemEffect(0x2Fu, 0u, 0x112240u);
                }
                if (this->seq(0x100u))
                    this->slowTime(0x112264u, 0.05f);
                if (this->seq(1u))
                    this->soundStop(0x112284u);
                this->godFinish(0x1122B4u, 0x1122C4u, 0x1122D4u, 1u);
            }
        };

        // func_00112318, func_001127F8, func_00112A48 (cod/0010f1f0.c, 00111a20.c): item moves with their own swing fields.
        template <class Env>
        struct God112318 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit God112318(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x112358u, 0u, 0x112364u);
                if (this->godGate(0x112390u))
                    this->useItem(0x1123A8u);
                switch (obj().step())
                {
                case 0:
                    call(kClearTarget, 0x1123CCu, {s()});
                    clearCombo();
                    setFields(0x32u, 0x16u, 0x22u, 0xAu, 0x1123F0u, 0x11240Cu);
                    U8(0x1684u) = uint8_t{1};
                    call(kGodStart, 0x11241Cu, {s()});
                    play(s(), rec(0x218u), rec(0x21Cu), 3u, 0x112448u);
                    this->slowTime(0x11245Cu, 0.1f);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x112470u, {s()});
                    if (call(kMoveMotion, 0x112478u, {s()}) != 0u)
                    {
                        this->godEnd(0x112488u, 0x112498u, 1u);
                        clearBytes();
                    }
                    nullSpeeds(0x1124BCu, 0x1124C8u);
                    break;
                default:
                    break;
                }
                call(kTail, 0x1124D0u, {s()});
                if (this->seq(0x100u))
                    this->slowTime(0x1124F4u, 0.1f);
                if (this->seq(1u))
                    this->soundStop(0x112514u);
                this->godFinish(0x112544u, 0x112554u, 0x112564u, 1u);
            }
        };

        template <class Env>
        struct God1127F8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit God1127F8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x112838u, 0x112840u, 0x11284Cu);
                switch (obj().step())
                {
                case 0:
                    call(kClearTarget, 0x11287Cu, {s()});
                    clearCombo();
                    setFields(0x8Cu, 0x1Eu, 0x25u, 0x123u, 0x1128A0u, 0x1128BCu);
                    U8(0x1684u) = uint8_t{1};
                    this->useItem(0x1128D0u);
                    call(kGodStart, 0x1128D8u, {s()});
                    play(s(), rec(0x4A4u), rec(0x4A8u), 3u, 0x112904u);
                    this->slowTime(0x112918u, 0.1f);
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x112934u, {s()});
                    if (call(kMoveMotion, 0x11293Cu, {s()}) != 0u)
                    {
                        this->godEnd(0x11294Cu, 0x11295Cu, 1u);
                        clearBytes();
                    }
                    nullSpeeds(0x112980u, 0x11298Cu);
                    break;
                default:
                    break;
                }
                call(kTail, 0x112994u, {s()});
                if (this->seq(0x100u))
                    this->slowTime(0x1129B8u, 0.1f);
                if (this->seq(1u) && U32(kSince) != 0u)
                {
                    U32(kSince) = 0u;
                    this->itemEffect(0x2Eu, 0u, 0x1129E0u);
                }
                this->godFinish(0x1129ECu, 0x1129FCu, 0x112A0Cu, 1u);
            }
        };

        template <class Env>
        struct God112A48 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit God112A48(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x112A88u, 0x112A90u, 0x112A9Cu);
                switch (obj().step())
                {
                case 0:
                {
                    call(kClearTarget, 0x112ACCu, {s()});
                    clearCombo();
                    U8(0x1684u) = uint8_t{1};
                    call(kGodStart, 0x112AE4u, {s()});
                    this->useItem(0x112AF0u);
                    const bool second = U8(0x2F7u) != 0u;
                    const uint32_t p1 = rec(0x450u), p2 = rec(second ? 0x458u : 0x454u);
                    play(s(), p1, p2, 3u, 0x112B30u);
                    this->slowTime(0x112B44u, 0.1f);
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x112B60u, {s()});
                    if (call(kMoveMotion, 0x112B68u, {s()}) != 0u)
                    {
                        this->godEnd(0x112B78u, 0x112B88u, 1u);
                        clearBytes();
                    }
                    nullSpeeds(0x112BACu, 0x112BB8u);
                    break;
                default:
                    break;
                }
                if (this->seq(1u) && U32(kSince) != 0u)
                {
                    U32(kSince) = 0u;
                    if (U8(0x2F7u) != 0u)
                    {
                        this->itemEffect(0x2Du, 0u, 0x112BF0u);
                        this->itemEffect(0x2Du, 1u, 0x112C00u);
                        this->itemEffect(0x2Du, 2u, 0x112C10u);
                    }
                    else
                        this->itemEffect(0x2Cu, 0u, 0x112C28u);
                }
                if (this->seq(0x100u))
                    this->slowTime(0x112C4Cu, 0.1f);
                this->godFinish(0x112C58u, 0x112C68u, 0x112C78u, 1u);
            }
        };

        // func_00113228, func_001134C8 (cod/00113228.c, 001134c8.c): item moves that hold the held object to account at the key frame.
        template <class Env>
        struct God113228 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit God113228(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x113268u, 0x113270u, 0x11327Cu);
                if (this->godGate(0x1132A8u))
                    this->useItem(0x1132C0u);
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    setFields(0xC8u, 0x14u, 0x26u, 0x123u, 0x113300u, 0x11331Cu);
                    U8(0x1684u) = uint8_t{1};
                    call(kGodStart, 0x11332Cu, {s()});
                    play(s(), rec(0x60Cu), rec(0x610u), 3u, 0x113358u);
                    this->slowTime(0x11336Cu, 0.1f);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                {
                    call(kFaceMotion, 0x113380u, {s()});
                    if (call(kMoveMotion, 0x113388u, {s()}) != 0u)
                    {
                        this->godEnd(0x113398u, 0x1133A8u, 1u);
                        clearBytes();
                    }
                    const uint32_t held = U32(kHeld);
                    if (held != 0u)
                    {
                        float dist = 0.0f;
                        this->stopNear(held, 0x1133DCu, 0x1133E8u, dist);
                    }
                    nullSpeeds(0x113424u, 0x113430u);
                    break;
                }
                default:
                    break;
                }
                call(kTail, 0x113438u, {s()});
                if (this->seq(0x100u))
                    this->slowTime(0x11345Cu, 0.1f);
                this->godFinish(0x113468u, 0x113478u, 0x113488u, 1u);
            }
        };

        constexpr uint32_t kStrcmp = 0x3A5678u;      // strcmp(a, b)
        constexpr uint32_t kHeldOwner = 0x27A128u;   // Obj0000_Get_Field_1580_27A128(object)
        constexpr uint32_t kNameTable = 0x41C208u;   // D_0041C208: the name the held object is compared with
        template <class Env>
        struct God1134C8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit God1134C8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x113508u, 0x113510u, 0x11351Cu);
                if (this->godGate(0x113548u))
                    this->useItem(0x113560u);
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    setFields(0x50u, 6u, 0x28u, 0x123u, 0x1135A0u, 0x1135BCu);
                    U8(0x1684u) = uint8_t{1};
                    call(kGodStart, 0x1135CCu, {s()});
                    play(s(), rec(0x8A8u), rec(0x8ACu), 3u, 0x1135F8u);
                    this->slowTime(0x11360Cu, 0.1f);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x113620u, {s()});
                    if (call(kMoveMotion, 0x113628u, {s()}) != 0u)
                    {
                        this->godEnd(0x113638u, 0x113648u, 1u);
                        clearBytes();
                    }
                    if (this->seq(0x200u))
                    {
                        uint32_t who = U32(kHeld);
                        if (who != 0u)
                        {
                            const uint32_t name = rdU32(who + 0x4ACu);
                            if (call(kStrcmp, 0x113684u, {word(kNameTable), word(name)}) == 0u)
                            {
                                const uint32_t again = U32(kHeld);
                                who = call(kHeldOwner, 0x113694u, {word(again)});
                            }
                            this->template mem<uint8_t>(who + 0x2F4u) = uint8_t{1};
                            this->template mem<uint8_t>(who + 0x2F5u) = uint8_t{6};
                            this->template mem<uint8_t>(who + 0x2F6u) = uint8_t{0};
                            this->template mem<uint8_t>(who + 0x2F7u) = uint8_t{0};
                        }
                    }
                    nullSpeeds(0x1136C4u, 0x1136D0u);
                    break;
                default:
                    break;
                }
                call(kTail, 0x1136D8u, {s()});
                if (this->seq(0x100u))
                    this->slowTime(0x1136FCu, 0.1f);
                this->godFinish(0x113708u, 0x113718u, 0x113728u, 1u);
            }
        };

        // func_00113768, func_00113A20 (cod/00113768.c, 00113a20.c): item moves with the solid off; the key frame fills the heat gauge (113768) or
        // the item heals (113A20).
        constexpr uint32_t kAddHeat = 0x2A9978u; // cHeatSys_AddHeatGage(&D_005CB000, force 1, f12 heat)
        template <class Env>
        struct God113768 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit God113768(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x1137A8u, 0x1137B0u, 0x1137BCu);
                switch (obj().step())
                {
                case 0:
                {
                    call(kClearTarget, 0x1137ECu, {s()});
                    clearCombo();
                    call(kGodStart, 0x1137FCu, {s()});
                    setFields(5u, 0x17u, 0x2Au, 0xAu, 0x113818u, 0x113834u);
                    U8(0x1684u) = uint8_t{1};
                    uint32_t p1, p2;
                    if (U8(0x2F7u) != 0u)
                    {
                        this->useItem(0x113854u);
                        this->useItem(0x11385Cu);
                        p1 = rec(0x70u);
                        p2 = rec(0x78u);
                    }
                    else
                    {
                        this->useItem(0x113878u);
                        p1 = rec(0x70u);
                        p2 = rec(0x74u);
                    }
                    play(s(), p1, p2, 3u, 0x1138A4u);
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x1138C0u, {s()});
                    if (this->seq(0x100u))
                        call(kSetActive, 0x1138E0u, {word(kCollision), s(), word(0u)});
                    if (call(kMoveMotion, 0x1138E8u, {s()}) != 0u)
                    {
                        this->godEnd(0x1138F8u, 0x113908u, 0u);
                        clearBytes();
                    }
                    nullSpeeds(0x11392Cu, 0x113938u);
                    break;
                default:
                    break;
                }
                if (this->seq(1u) && U32(kSince) != 0u)
                {
                    U32(kSince) = 0u;
                    if (U8(0x2F7u) != 0u)
                        call(kAddHeat, 0x113978u, {word(kHeatSys), word(1u)}, {80.0f});
                    else
                        call(kAddHeat, 0x113998u, {word(kHeatSys), word(1u)}, {30.0f});
                }
                call(kTail, 0x1139A0u, {s()});
                if (call(kHeatSwitch, 0x1139ACu, {s(), word(1u)}) != 0u)
                    this->godEnd(0x1139BCu, 0x1139CCu, 0u);
                else
                {
                    this->slowTime(0x1139E8u, 0.1f);
                    this->marked();
                }
            }
        };

        template <class Env>
        struct God113A20 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit God113A20(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                this->godHead(30.0f, 0x113A64u, 0x113A6Cu, 0x113A78u);
                switch (obj().step())
                {
                case 0:
                {
                    call(kClearTarget, 0x113AA8u, {s()});
                    clearCombo();
                    call(kGodStart, 0x113AB8u, {s()});
                    setFields(5u, 0x17u, 0x2Au, 0xAu, 0x113AD4u, 0x113AF0u);
                    U8(0x1684u) = uint8_t{1};
                    obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 1u);
                    call(kTail, 0x113B0Cu, {s()});
                    const bool second = U8(0x2F7u) != 0u;
                    const uint32_t p1 = rec(0x294u), p2 = rec(second ? 0x29Cu : 0x298u);
                    play(s(), p1, p2, 3u, 0x113B4Cu);
                    int32_t heal;
                    if (U8(0x2F7u) != 0u)
                    {
                        heal = obj().hpMax();
                        this->useItem(0x113B68u);
                        this->useItem(0x113B70u);
                        this->useItem(0x113B78u);
                    }
                    else
                    {
                        heal = FPU_CVT_W_S(fmul(static_cast<float>(static_cast<int32_t>(obj().hpMax())), 0.3f));
                        this->useItem(0x113BB4u);
                        this->useItem(0x113BBCu);
                    }
                    const int32_t sum = static_cast<int32_t>(static_cast<uint16_t>(obj().hp())) + heal;
                    obj().hp() = static_cast<int16_t>(sum);
                    if (static_cast<int32_t>(obj().hpMax()) < static_cast<int32_t>(static_cast<int16_t>(sum)))
                        obj().hp() = static_cast<int16_t>(obj().hpMax());
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x113BF8u, {s()});
                    if (this->seq(0x100u))
                        call(kSetActive, 0x113C18u, {word(kCollision), s(), word(0u)});
                    if (call(kMoveMotion, 0x113C20u, {s()}) != 0u)
                    {
                        this->godEnd(0x113C30u, 0x113C40u, 0u);
                        clearBytes();
                    }
                    nullSpeeds(0x113C64u, 0x113C70u);
                    break;
                default:
                    break;
                }
                if (call(kHeatSwitch, 0x113C7Cu, {s(), word(1u)}) != 0u)
                    this->godEnd(0x113C8Cu, 0x113C9Cu, 0u);
                else
                {
                    this->slowTime(0x113CB8u, 0.1f);
                    this->marked();
                }
            }
        };

        // func_00113CF8 (cod/00113cf8.c): Dead Pan. Gene waits 13 frames while the pan's effect starts (step 1), then is hit (step 2).
        constexpr uint32_t kSpawnEffect = 0x129BA0u; // Owner_spawnEffect(self)
        template <class Env>
        struct DeadPan113CF8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x60u;
            explicit DeadPan113CF8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 30.0f;
                call(kSetSlotWait, 0x113D40u, {word(kEmManage), word(2u)});
                call(kSetPlCatched, 0x113D48u, {word(kEmManage)});
                call(kBigHitEffWait, 0x113D54u, {word(kEmManage), word(2u)});
                orFlag(kFlags, 0x200u);
                switch (obj().step())
                {
                case 0:
                {
                    call(kSpawnEffect, 0x113DA4u, {s()});
                    clearCam(0x113DB4u);
                    call(kClearTarget, 0x113DBCu, {s()});
                    clearCombo();
                    const uint32_t p = pack();
                    call(kPlayMotion, 0x113DF4u, {s(), word(rdU32(p + 0x220u) + p), word(rdU32(p + 0x224u) + p), word(3u), word(0u), word(0u)}, {21.0f});
                    U32(kSince) = 0xDu;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    call(kMoveMotion, 0x113E10u, {s()});
                    const uint32_t n = this->exactLoad(kSince); // [fr]
                    if (n != 0u)
                        U32(kSince) = n - 1u;
                    else
                        obj().step() = uint8_t{2};
                    nullSpeeds(0x113E40u, 0x113E4Cu);
                    this->slowTime(0x113E60u, 0.1f);
                    break;
                }
                case 2:
                {
                    call(kClearTarget, 0x113E70u, {s()});
                    clearCombo();
                    const uint32_t p = pack();
                    play(s(), rdU32(p + 0x380u) + p, rdU32(p + 0x384u) + p, 0u, 0x113EA4u);
                    obj().hp() = static_cast<int16_t>(obj().hp() - 10);
                    if (obj().hp() < 2)
                        obj().hp() = int16_t{1};
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 3:
                    call(kFaceMotion, 0x113ED8u, {s()});
                    if (call(kMoveMotion, 0x113EE0u, {s()}) != 0u)
                    {
                        clearCam(0x113EF4u);
                        clearBytes();
                    }
                    nullSpeeds(0x113F18u, 0x113F24u);
                    if (call(kHeatSwitch, 0x113F30u, {s(), word(1u)}) != 0u)
                        clearCam(0x113F44u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_00113F68 (cod/00113f68.c): the item move that resets the game level at the key frame.
        constexpr uint32_t kSetPlSorry = 0x293110u;  // cEmManage_SetPlSorry(&D_005864F0)
        constexpr uint32_t kSetGameLevel = 0x1FA148u; // cCoreSave_setGameLevel(&D_00569B70, n)
        template <class Env>
        struct God113F68 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit God113F68(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 30.0f;
                call(kSetSlotWait, 0x113FA8u, {word(kEmManage), word(2u)});
                call(kSetPlCatched, 0x113FB0u, {word(kEmManage)});
                call(kBigHitEffWait, 0x113FBCu, {word(kEmManage), word(2u)});
                switch (obj().step())
                {
                case 0:
                    call(kClearTarget, 0x113FE0u, {s()});
                    clearCombo();
                    call(kGodStart, 0x113FF0u, {s()});
                    this->useItem(0x113FFCu);
                    play(s(), rec(0x604u), rec(0x608u), 3u, 0x114028u);
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x114044u, {s()});
                    if (this->seq(0x200u))
                        call(kSetPlSorry, 0x11405Cu, {word(kEmManage)});
                    if (call(kMoveMotion, 0x114064u, {s()}) != 0u)
                    {
                        clearCam(0x114078u);
                        clearBytes();
                    }
                    nullSpeeds(0x11409Cu, 0x1140A8u);
                    break;
                default:
                    break;
                }
                if (this->seq(1u) && U32(kSince) != 0u)
                {
                    U32(kSince) = 0u;
                    call(kSetGameLevel, 0x1140D4u, {word(kCoreSave), word(0u)});
                }
                if (call(kHeatSwitch, 0x1140E0u, {s(), word(1u)}) != 0u)
                    this->godEnd(0x1140F0u, 0x114100u, 0u);
            }
        };

        // func_00114460 (cod/00113f68.c): a random motion; at its key frame the enemies in front of Gene are angered (the heat and level go up).
        constexpr uint32_t kIrand = 0x31CFE0u;        // irand()
        constexpr uint32_t kSetEmAnger = 0x291B90u;   // cEmManage_SetEmAnger(&D_005864F0, pos[4], f12 yaw, f13 15.0, f14 0.5236): nonzero when one was
        constexpr uint32_t kGetLevel = 0x1FA010u;     // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kAddHeatGage = 0x2A9978u;  // cHeatSys_AddHeatGage(&D_005CB000, force, f12 heat)
        template <class Env>
        struct Anger114460 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Anger114460(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    const bool first = (call(kIrand, 0x1144A0u, {}) & 1u) != 0u;
                    const uint32_t p1 = rec(first ? 0x230u : 0x8A0u), p2 = rec(first ? 0x234u : 0x8A4u);
                    play(s(), p1, p2, 3u, 0x1144E0u);
                    I16(0x568u) = int16_t{1};
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (call(kMoveMotion, 0x1144FCu, {s()}) != 0u)
                        this->setState(0, 0, 0, 0);
                    nullSpeeds(0x114528u, 0x114534u);
                    if (this->seq(1u) && I16(0x568u) != 0)
                    {
                        I16(0x568u) = int16_t{0};
                        const uint32_t at = this->localAddress(0u);
                        this->storeVec(at, this->loadVec(obj().pos()));
                        const float yaw = F32(0x104u);
                        if (call(kSetEmAnger, 0x114588u, {word(kEmManage), word(at)}, {yaw, 15.0f, bitsToFloat(0x3F060A92u)}) != 0u)
                        {
                            if (call(kGetLevel, 0x11459Cu, {word(kCoreSave)}) != 5u)
                            {
                                call(kAddHeatGage, 0x1145BCu, {word(kHeatSys), word(0u)}, {12.0f});
                                addLevel(0xFA, 0x1145C8u);
                            }
                            else
                                call(kAddHeatGage, 0x1145E4u, {word(kHeatSys), word(0u)}, {6.0f});
                        }
                    }
                    break;
                default:
                    break;
                }
                call(kHeatSwitch, 0x1145F0u, {s(), word(1u)});
            }
        };

        // func_00114AC0 (cod/00114ac0.c): Gene walks to the point in +0x580 and stops when he stalls or is near it.
        constexpr uint32_t kSetTgtTurn = 0x2A7498u; // cGameObj_SetTgtTurn(self, target, f12 speed)
        template <class Env>
        struct Walk114AC0 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Walk114AC0(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    play(s(), rec(0x48u), rec(0x4Cu), 3u, 0x114B2Cu);
                    call(kSetTgtTurn, 0x114B44u, {s(), word(self + 0x580u)}, {3.14159274f});
                    I32(0x15B4u) = 0;
                    U32(0x1598u) = 0x47C34FF3u; // 99999.9
                    U32(0x1590u) = 0x47C34FF3u;
                    U32(0x1594u) = 0x47C34FF3u;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                {
                    this->template field<uint16_t>(0x434u) = static_cast<uint16_t>(this->template field<uint16_t>(0x434u) | 8u);
                    call(kMoveMotion, 0x114B88u, {s()});
                    call(kMagnitudeSqXZ, 0x114B94u, {word(self + 0x1590u), word(self + 0x490u)});
                    const float d = f0();
                    const float half = fmul(F32(0x1588u), 0.5f);
                    if (flt(d, fmul(half, half)))
                    {
                        const int32_t n = I32(0x15B4u) + 1;
                        I32(0x15B4u) = n;
                        if (n >= 2)
                            clearBytes();
                    }
                    else
                        I32(0x15B4u) = 0;
                    F32(0x1590u) = F32(0x490u);
                    F32(0x1594u) = F32(0x494u);
                    F32(0x1598u) = F32(0x498u);
                    const uint32_t pos = obj().pos();
                    call(kMagnitudeSqXZ, 0x114C0Cu, {word(pos), word(self + 0x580u)});
                    if (flt(f0(), 4.0f))
                        clearBytes();
                    U32(0x330u) = 0u;
                    U32(0x334u) = 0u;
                    F32(0x338u) = 2.0f;
                    nullSpeeds(0x114C8Cu, 0x114C98u);
                    break;
                }
                default:
                    break;
                }
            }
        };

        // func_00114CB8 (cod/00114cb8.c): a motion with a sound; at the key frame with nothing in +0x698, func_0012A8D8 runs.
        constexpr uint32_t kStopMove = 0x1268F0u;  // func_001268F0(self)
        constexpr uint32_t kStopMove2 = 0x126770u; // func_00126770(self)
        constexpr uint32_t kKeyAction = 0x12A8D8u; // func_0012A8D8(self)
        template <class Env>
        struct Sound114CB8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Sound114CB8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kStopMove, 0x114D00u, {s()});
                    call(kClearTarget, 0x114D08u, {s()});
                    call(kStopMove2, 0x114D10u, {s()});
                    clearCam(0x114D20u);
                    sound(0x29u, 0x114D5Cu);
                    play(s(), rec(0x3D8u), rec(0x3DCu), 3u, 0x114D7Cu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    lookSpeed(0x114D9Cu);
                    if (call(kMoveMotion, 0x114DA4u, {s()}) != 0u)
                        clearBytes();
                    nullSpeeds(0x114DD0u, 0x114DDCu);
                    break;
                default:
                    break;
                }
                if (this->seq(1u) && U32(kPartner) == 0u)
                    call(kKeyAction, 0x114E00u, {s()});
                call(kHeatSwitch, 0x114E0Cu, {s(), word(1u)});
            }
        };

        // func_00110B20 (cod/00110b20.c): Gene takes the weapon of the partner in +0x698 (a 0x390 partner keeps its own: a new 0x37C is made).
        constexpr uint32_t kGetWeapon = 0x1D0C10u;     // GetField_68C_1D0C10(partner): the weapon it holds
        constexpr uint32_t kDropWeapon = 0x1D0C18u;    // Obj0000_Set_Field_68C_Zero_1D0C18(partner)
        constexpr uint32_t kCreateObj = 0x30FA98u;     // CreateObj(id, 0xFFFF)
        constexpr uint32_t kSetParent = 0x1CF160u;     // cOmWeapon_setParent(weapon, parent, 2, &pos, &rot)
        constexpr uint32_t kTakeWeapon = 0x12AFE8u;    // func_0012AFE8(self, weapon)
        constexpr uint32_t kNoWeapon = 0x12AC98u;      // func_0012AC98(self)
        constexpr uint32_t kSetEffect = 0x306528u;     // SetEffect(0, id, owner, 0, -1, 0xFFFFFFFF)
        template <class Env>
        struct Take110B20 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x70u;
            explicit Take110B20(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            // the partner's actorId, 0 with none
            uint32_t partnerId() const
            {
                const uint32_t partner = U32(kPartner);
                return partner != 0u ? rdU16(partner + 0x2FEu) : 0u;
            }
            void run()
            {
                orFlag(kFlags, 0x100000u);
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    call(kCatchTarget, 0x110B7Cu, {s(), word(4u)});
                    if (partnerId() == 0x3AFu)
                        call(kClearTarget, 0x110BA0u, {s()});
                    const uint32_t p = pack();
                    uint32_t start = rdU32(p + 0x3CCu) + p, end = rdU32(p + 0x3D0u) + p;
                    const uint32_t id = partnerId();
                    if (U32(kPartner) != 0u)
                    {
                        switch (id)
                        {
                        case 0x36D: case 0x377: case 0x378: case 0x3AA: case 0x3AB:
                            start = rec(0x91Cu);
                            end = rec(0x920u);
                            break;
                        case 0x37B: case 0x390:
                        {
                            const uint32_t partner = U32(kPartner);
                            if (call(kGetWeapon, 0x110C1Cu, {word(partner)}) != 0u)
                            {
                                start = rec(0x934u);
                                end = rec(0x938u);
                                U8(0x2F7u) = uint8_t{1};
                            }
                            break;
                        }
                        case 0x3AF:
                            start = rdU32(p + 0x8C0u) + p;
                            end = rdU32(p + 0x8C4u) + p;
                            break;
                        default:
                            break;
                        }
                    }
                    play(s(), start, end, 3u, 0x110C70u);
                    U32(kSince) = 1u;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (U32(kHeld) != 0u)
                        U8(kLookTimer) = uint8_t{0x14};
                    lookSpeed(0x110CA8u);
                    if (call(kMoveMotion, 0x110CB0u, {s()}) != 0u)
                    {
                        call(kClearTarget, 0x110CC0u, {s()});
                        this->setState(0, 0, 0, 0);
                    }
                    nullSpeeds(0x110CE4u, 0x110CF0u);
                    break;
                default:
                    break;
                }
                if (this->seq(1u) && U32(kSince) != 0u)
                {
                    U32(kSince) = 0u;
                    const uint32_t weapon = call(kGetWeapon, 0x110D18u, {word(U32(kPartner))});
                    if (weapon != 0u)
                    {
                        bool effect = true;
                        if (partnerId() == 0x390u)
                        {
                            const uint32_t w = call(kCreateObj, 0x110D3Cu, {word(0x37Cu), word(0xFFFFu)});
                            if (w != 0u)
                            {
                                this->setLocalVec(0u, 0.0f, 0.0f, 0.0f, 1.0f); // heldPos, heldRot
                                this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                                virt(w, rdU32(w + 0x214u) + 0x40u, 0x110D64u);
                                const uint32_t pos = U32(0xF0u);
                                this->copyXyz(rdU32(w + 0xF0u), pos);
                                this->copyXyz(w + 0x490u, U32(0xF0u));
                                wrU32(w + 0x100u, 0u);
                                wrU32(w + 0x104u, 0u);
                                wrU32(w + 0x108u, 0u);
                                const uint32_t partner = U32(kPartner);
                                call(kSetParent, 0x110DF4u, {word(w), word(partner), word(2u), word(this->localAddress(0u)), word(this->localAddress(0x10u))});
                                call(kTakeWeapon, 0x110E00u, {s(), word(w)});
                            }
                            else
                                effect = false;
                        }
                        else
                        {
                            call(kTakeWeapon, 0x110E10u, {s(), word(weapon)});
                            call(kDropWeapon, 0x110E18u, {word(U32(kPartner))});
                        }
                        if (effect)
                        {
                            const uint32_t partner = U32(kPartner);
                            call(kSetEffect, 0x110E38u, {word(0u), word(0x67u), word(partner), word(0u), word(0xFFFFFFFFu), word(0xFFFFFFFFu)});
                        }
                    }
                    else
                        call(kNoWeapon, 0x110E48u, {s()});
                }
                if (U8(0x2F7u) != 0u)
                    orFlag(kFlags, 0x1000000u);
                if (call(kHeatSwitch, 0x110E6Cu, {s(), word(1u)}) != 0u)
                    call(kClearTarget, 0x110E7Cu, {s()});
            }
        };

        // func_00114E28 (cod/00114e28.c): the same motion and sound as func_00114CB8; the key frame makes a 0x3AF object where Gene stands.
        template <class Env>
        struct Make114E28 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Make114E28(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kStopMove, 0x114E70u, {s()});
                    call(kClearTarget, 0x114E78u, {s()});
                    call(kStopMove2, 0x114E80u, {s()});
                    clearCam(0x114E90u);
                    sound(0x29u, 0x114ECCu);
                    play(s(), rec(0x3D8u), rec(0x3DCu), 3u, 0x114EECu);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    lookSpeed(0x114F0Cu);
                    if (call(kMoveMotion, 0x114F14u, {s()}) != 0u)
                        clearBytes();
                    nullSpeeds(0x114F40u, 0x114F4Cu);
                    break;
                default:
                    break;
                }
                if (this->seq(1u) && U32(kPartner) == 0u)
                {
                    const uint32_t made = call(kCreateObj, 0x114F70u, {word(0x3AFu), word(0xFFFFu)});
                    U32(kPartner) = made;
                    if (made != 0u)
                    {
                        virt(made, rdU32(made + 0x214u) + 0x40u, 0x114F90u);
                        this->copyXyz(rdU32(U32(kPartner) + 0xF0u), U32(0xF0u));
                        const uint32_t there = U32(kPartner);
                        this->copyXyz(there + 0x490u, U32(0xF0u));
                        const uint32_t again = U32(kPartner);
                        wrU32(again + 0x100u, 0u);
                        wrU32(again + 0x108u, 0u);
                        wrU32(again + 0x104u, 0u);
                        call(kKeyAction, 0x115004u, {s()});
                    }
                }
                call(kHeatSwitch, 0x115010u, {s(), word(1u)});
            }
        };

        // func_00115F60 (cod/00115f60.c): Gene is put back at the saved spot (+0x660 / +0x668, facing +0x670) and plays a motion to its end.
        template <class Env>
        struct Back115F60 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Back115F60(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kStopMove, 0x115FACu, {s()});
                    call(kClearTarget, 0x115FB4u, {s()});
                    wrU32(U32(0xF0u), U32(0x660u));
                    wrU32(U32(0xF0u) + 8u, U32(0x668u));
                    this->copyXyz(self + 0x490u, U32(0xF0u));
                    U32(0x104u) = U32(0x670u);
                    play(s(), rec(0x8B8u), rec(0x8BCu), 0u, 0x116028u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x11603Cu, {s()});
                    if (call(kMoveMotion, 0x116044u, {s()}) != 0u)
                    {
                        clearCam(0x116058u, 1u, 0u);
                        this->setState(0, 0, 0, 0);
                    }
                    nullSpeeds(0x11607Cu, 0x116088u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_001156D8 (cod/001120a8.c): Gene is put back at the saved spot, plays one motion, then another from there.
        template <class Env>
        struct Slide1156D8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x30u;
            explicit Slide1156D8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void run()
            {
                obj().hitFlash() = 5.0f;
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kStopMove, 0x115744u, {s()});
                    call(kClearTarget, 0x11574Cu, {s()});
                    U32(0x104u) = U32(0x670u);
                    play(s(), rec(0x4C4u), rec(0x4C8u), 0u, 0x115780u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x115794u, {s()});
                    orFlag(kFlags, 0x80u);
                    call(kSetActive, 0x1157B4u, {word(kCollision), s(), word(0u)});
                    if (call(kMoveMotion, 0x1157BCu, {s()}) != 0u)
                        obj().step() = uint8_t{2};
                    nullSpeeds(0x1157DCu, 0x1157E8u);
                    break;
                case 2:
                    this->copyXyz(U32(0xF0u), self + 0x660u);
                    this->copyXyz(self + 0x490u, U32(0xF0u));
                    U32(0x104u) = U32(0x670u);
                    play(s(), rec(0x4D4u), rec(0x4D8u), 0u, 0x115874u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    call(kFaceMotion, 0x115888u, {s()});
                    if (call(kMoveMotion, 0x115890u, {s()}) != 0u)
                    {
                        clearCam(0x1158A4u, 1u, 0u);
                        this->setState(0, 0, 0, 0);
                    }
                    nullSpeeds(0x1158C8u, 0x1158D4u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_001158E8, func_00115C00 (cod/001158e8.c, 00115c00.c): Gene falls from a saved spot: a line down to the floor (ChkLine) ends step 1, and a
        // landing motion follows. The frame holds the line's two ends and its hit (three vectors, vf0 = 0, 0, 0, 1).
        constexpr uint32_t kChkLine = 0x131E10u;       // ChkLine(a, b, out, 0, kind, flags, 0, 0, five more on the stack)
        constexpr uint32_t kEffectParts = 0x306900u;   // SetEffectParts(0, id, owner, 0, f12..f15, -1)
        constexpr uint32_t kFlagsWord = 0x747A24u;     // D_00747A24
        constexpr uint32_t kDieDemoStart = 0x2CA718u;  // cSnd_DieDemoStart(&D_005FEE00)
        constexpr uint32_t kHurtAll = 0x12C348u;       // func_0012C348(self, n)
        template <class Env>
        struct Fall : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0xB0u;
            static constexpr uint32_t kA = 0x30u, kB = 0x40u, kC = 0x50u; // the frame's vectors
            explicit Fall(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            void startFrame()
            {
                this->setLocalVec(kA, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
            }
            // ChkLine(a, b, c, 0, 2, 0, 0, 0, 0, 0, 0, 0, 1): the stack words are the frame's first five slots
            uint32_t chkLine(uint32_t ra)
            {
                for (const uint32_t o : {0x00u, 0x08u, 0x10u, 0x18u})
                    this->template local<uint32_t>(o) = 0u;
                this->template local<uint32_t>(0x20u) = 1u;
                return call(kChkLine, ra,
                            {word(this->localAddress(kA)), word(this->localAddress(kB)), word(this->localAddress(kC)), word(0u), word(2u), word(0u), word(0u), word(0u)});
            }
            // the frame's vector at `to` = the xyz at `from`
            void intoFrame(uint32_t to, uint32_t from) const
            {
                for (uint32_t i = 0; i < 12u; i += 4u)
                    this->template local<uint32_t>(to + i) = rdU32(from + i);
            }
            float frameY(uint32_t v) const { return this->template local<float>(v + 4u); }
            void landing(uint32_t recA, uint32_t raEffect, uint32_t raPlay)
            {
                const uint32_t p = pack();
                const uint32_t p1 = rdU32(p + recA) + p, p2 = rdU32(p + recA + 4u) + p;
                call(kEffectParts, raEffect, {word(0u), word(0x2Du), s(), word(0u), word(0xFFFFFFFFu)}, {0.0f, 0.0f, 0.0f, 1.0f});
                play(s(), p1, p2, 0u, raPlay);
                this->nextStepInto(); // [fr]
            }
        };

        template <class Env>
        struct Fall1158E8 : Fall<Env>
        {
            using F = Fall<Env>;
            GS_USING;
            using F::kFrame, F::startFrame, F::chkLine, F::intoFrame, F::frameY, F::landing;
            explicit Fall1158E8(Env &e, R5900Context *c) : F(e, c) {}
            void run()
            {
                startFrame();
                obj().hitFlash() = 5.0f;
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kStopMove, 0x11596Cu, {s()});
                    call(kClearTarget, 0x115974u, {s()});
                    wrU32(U32(0xF0u), U32(0x660u));
                    wrU32(U32(0xF0u) + 8u, U32(0x668u));
                    this->copyXyz(self + 0x490u, U32(0xF0u));
                    U32(0x104u) = U32(0x670u);
                    play(s(), rec(0x4CCu), rec(0x4D0u), 0u, 0x1159E8u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x1159FCu, {s()});
                    orFlag(kFlags, 0x80u);
                    call(kSetActive, 0x115A1Cu, {word(kCollision), s(), word(0u)});
                    if (call(kMoveMotion, 0x115A24u, {s()}) != 0u)
                        obj().step() = uint8_t{2};
                    F32(0x338u) = fadd(F32(0x338u), F32(0x338u));
                    nullSpeeds(0x115A50u, 0x115A5Cu);
                    if (this->seq(0x10u))
                    {
                        intoFrame(F::kA, self + 0x490u);
                        intoFrame(F::kB, U32(0xF0u));
                        this->template local<float>(F::kA + 4u) = fadd(frameY(F::kA), 0.5f);
                        if (chkLine(0x115B00u) == 1u)
                        {
                            wrU32(U32(0xF0u) + 4u, this->template local<uint32_t>(F::kC + 4u));
                            obj().step() = uint8_t{2};
                        }
                    }
                    break;
                case 2:
                    landing(0x4D4u, 0x115B64u, 0x115B84u);
                    [[fallthrough]];
                case 3:
                    call(kFaceMotion, 0x115B98u, {s()});
                    if (call(kMoveMotion, 0x115BA0u, {s()}) != 0u)
                    {
                        clearCam(0x115BB4u, 1u, 0u);
                        this->setState(0, 0, 0, 0);
                    }
                    nullSpeeds(0x115BD8u, 0x115BE4u);
                    break;
                default:
                    break;
                }
            }
        };

        template <class Env>
        struct Fall115C00 : Fall<Env>
        {
            using F = Fall<Env>;
            GS_USING;
            using F::kFrame, F::startFrame, F::chkLine, F::intoFrame, F::frameY, F::landing;
            explicit Fall115C00(Env &e, R5900Context *c) : F(e, c) {}
            void run()
            {
                startFrame();
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                switch (obj().step())
                {
                case 0:
                    clearCombo();
                    call(kStopMove, 0x115C94u, {s()});
                    call(kClearTarget, 0x115C9Cu, {s()});
                    U32(0x104u) = U32(0x670u);
                    play(s(), rec(0x8B0u), rec(0x8B4u), 0u, 0x115CD0u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x115CE4u, {s()});
                    orFlag(kFlags, 0x2080u);
                    call(kSetActive, 0x115D08u, {word(kCollision), s(), word(0u)});
                    this->template field<uint16_t>(0x434u) = static_cast<uint16_t>(this->template field<uint16_t>(0x434u) | 8u);
                    if (call(kMoveMotion, 0x115D1Cu, {s()}) != 0u)
                        wrU32(kFlagsWord, rdU32(kFlagsWord) | 8u);
                    nullSpeeds(0x115D44u, 0x115D50u);
                    if (this->seq(0x10u))
                    {
                        intoFrame(F::kA, U32(0xF0u));
                        intoFrame(F::kB, U32(0xF0u));
                        this->template local<float>(F::kA + 4u) = fadd(frameY(F::kA), 0.5f);
                        this->template local<float>(F::kB + 4u) = fsub(frameY(F::kB), 1.0f);
                        if (chkLine(0x115DFCu) == 1u)
                        {
                            wrU32(U32(0xF0u) + 4u, this->template local<uint32_t>(F::kC + 4u));
                            obj().step() = uint8_t{2};
                            U32(kFlags) = U32(kFlags) & ~0x80u & ~0x2000u;
                            call(kSetActive, 0x115E40u, {word(kCollision), s(), word(1u)});
                            obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() & 0xFFFBu);
                        }
                    }
                    if (this->seq(1u))
                    {
                        obj().hp() = int16_t{0};
                        call(kDieDemoStart, 0x115E68u, {word(kSound)});
                        call(kHurtAll, 0x115E74u, {s(), word(2u)});
                    }
                    break;
                case 2:
                    landing(0x8D0u, 0x115EC0u, 0x115EE0u);
                    [[fallthrough]];
                case 3:
                    call(kFaceMotion, 0x115EF4u, {s()});
                    if (call(kMoveMotion, 0x115EFCu, {s()}) != 0u)
                    {
                        clearCam(0x115F10u, 1u, 0u);
                        this->setState(0, 0, 0, 0);
                    }
                    nullSpeeds(0x115F34u, 0x115F40u);
                    break;
                default:
                    break;
                }
            }
        };

        // func_00115030 (cod/00115030.c): Gene is put behind the weapon in +0x69C (it becomes +0x698), which is turned to face as he does; both play
        // a motion. The frame holds a rotation matrix (0x00) and a direction (0x40).
        constexpr uint32_t kInitRotY = 0x147988u;     // MtxInitRotY(mtx, f12 yaw)
        constexpr uint32_t kApplyMatrix = 0x30A2B0u;  // sceVu0ApplyMatrix(out, mtx, in)
        constexpr uint32_t kResetHold = 0x1CF340u;    // cOmWeapon_resetHold(weapon)
        template <class Env>
        struct Behind115030 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0xA0u;
            explicit Behind115030(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            // the weapon's position and rotation = Gene's
            void sameAsGene()
            {
                const uint32_t partner = U32(kPartner);
                this->copyXyz(rdU32(partner + 0xF0u), U32(0xF0u));
                const uint32_t again = U32(kPartner);
                this->copyXyz(again + 0x100u, self + 0x100u);
            }
            void run()
            {
                obj().hitFlash() = 5.0f;
                call(kSetSlotWait, 0x11506Cu, {word(kEmManage), word(2u)});
                call(kSetPlCatched, 0x115074u, {word(kEmManage)});
                call(kSetActive, 0x115088u, {word(kCollision), s(), word(0u)});
                switch (obj().step())
                {
                case 0:
                {
                    clearCombo();
                    call(kStopMove, 0x1150B4u, {s()});
                    call(kClearTarget, 0x1150BCu, {s()});
                    const uint32_t p = pack();
                    const uint32_t p1 = rdU32(p + 0x8C8u) + p, p2 = rdU32(p + 0x8CCu) + p;
                    const uint32_t weapon = U32(0x69Cu);
                    U32(kPartner) = weapon;
                    if (weapon != 0u)
                    {
                        const uint32_t dir = this->localAddress(0x40u);
                        this->setLocalVec(0x40u, 0.0f, 0.0f, 0.0f, 1.0f);
                        const float yaw = F32(0x104u);
                        call(kInitRotY, 0x1150ECu, {word(this->localAddress(0u))}, {yaw});
                        this->template local<float>(0x40u) = 0.0f;
                        this->template local<float>(0x48u) = -1.0f;
                        this->template local<float>(0x44u) = 0.0f;
                        call(kApplyMatrix, 0x115110u, {word(dir), word(this->localAddress(0u)), word(dir)});
                        this->template mem<float>(U32(0xF0u)) = fadd(this->template mem<float>(rdU32(U32(kPartner) + 0xF0u)), this->template local<float>(0x40u));
                        this->template mem<float>(U32(0xF0u) + 8u) =
                            fadd(this->template mem<float>(rdU32(U32(kPartner) + 0xF0u) + 8u), this->template local<float>(0x48u));
                        call(kResetHold, 0x115150u, {word(U32(kPartner))});
                        sameAsGene();
                        const uint32_t q = pack();
                        play(word(U32(kPartner)), rdU32(q + 0x900u) + q, 0u, 0u, 0x1151D0u);
                    }
                    play(s(), p1, p2, 0u, 0x1151F0u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    call(kFaceMotion, 0x115204u, {s()});
                    if (U32(kPartner) != 0u)
                        sameAsGene();
                    lookSpeed(0x115278u);
                    if (call(kMoveMotion, 0x115280u, {s()}) != 0u)
                    {
                        clearCam(0x115294u);
                        call(kKeyAction, 0x11529Cu, {s()});
                        this->setState(0, 0, 0, 0);
                    }
                    nullSpeeds(0x1152C0u, 0x1152CCu);
                    break;
                default:
                    break;
                }
                if (call(kHeatSwitch, 0x1152D8u, {s(), word(1u)}) != 0u)
                {
                    clearCam(0x1152ECu);
                    call(kKeyAction, 0x1152F4u, {s()});
                }
            }
        };
        // The catch (the decomp's func_00115310): holds the enemies, aims at the one in front of him, turns toward it.
        constexpr uint32_t kSetMotionStep = 0x158288u;  // SetMotionStep(self, f12)
        constexpr uint32_t kSearchTarget = 0x291010u;   // func_00291010(&D_005864F0, &pos, 0, 0, 0, f12 yaw, f13 range, f14 angle)
        constexpr uint32_t kTurnDest = 0x2DA038u;       // Turn_dest(from, f12 angle, to, f13 limit): the turn, in f0
        constexpr uint32_t kAdjustTheta = 0x1F7D48u;    // Adjust_theta(f12): the angle wrapped
        constexpr uint32_t kAttachThrown = 0x12B5C0u;   // cOm_attachThrown(self)
        constexpr uint32_t kSetCollByName = 0x1331B8u;  // cCollisionScroll_SetCollEnableByName(&D_005CAE50, name, on)
        constexpr uint32_t kCollisionScroll = 0x5CAE50u;
        template <class Env>
        struct Catch115310 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x70u;
            explicit Catch115310(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            // the weapon's pack motion and the collision of its partner, then his own motion; a / b are the pack offsets
            void catchMotions(uint32_t partnerA, uint32_t partnerB, uint32_t selfA, uint32_t selfB, uint32_t raAttach, uint32_t raPartner,
                              uint32_t raColl, uint32_t raSelf)
            {
                call(kAttachThrown, raAttach, {s()});
                const uint32_t partner = U32(0x6A0u);
                if (partner != 0u)
                {
                    play(word(partner), rec(partnerA), rec(partnerB), 0u, raPartner);
                    const uint32_t again = U32(0x6A0u);
                    const uint64_t name = this->template mem<uint64_t>(again + 0x540u);
                    call(kSetCollByName, raColl, {word(kCollisionScroll), Arg{name}, word(0u)});
                }
                play(s(), rec(selfA), rec(selfB), 0u, raSelf);
            }
            void run()
            {
                obj().hitFlash() = 5.0f;
                call(kSetSlotWait, 0x115350u, {word(kEmManage), word(2u)});
                call(kSetPlCatched, 0x115358u, {word(kEmManage)});
                F32(0x5DCu) = 1.25f;
                F32(0x5A8u) = 1.25f;
                call(kSetMotionStep, 0x115374u, {s()}, {1.25f});
                const uint32_t step = obj().step();
                if (step > 1u)
                    return;
                if (step == 0u)
                {
                    clearCombo();
                    bool back = false;
                    call(kStopMove, 0x1153A8u, {s()});
                    call(kClearTarget, 0x1153B0u, {s()});
                    const uint32_t aim = self + 0x580u;
                    F32(0x580u) = 0.0f;
                    F32(0x584u) = 0.0f;
                    F32(0x588u) = 1.0f;
                    call(kApplyMatrix, 0x1153D4u, {word(aim), word(self + 0x80u), word(aim)});
                    const uint32_t pos = this->localAddress(0u);
                    // lqc2 vf4 / sqc2: the quadword goes through vf4
                    const kamite::native::Vec4 here = ee::read128(this->env, this->ram((U32(0xF0u)) & ~15u, 16u));
                    ee::setVf(this->ctx, 4, here);
                    ee::write128(this->env, this->frame.spRam, here);
                    const float yaw = F32(0x104u);
                    const uint32_t target = call(kSearchTarget, 0x115414u, {word(kEmManage), word(pos), word(0u), word(0u), word(0u)},
                                                 {yaw, 40.0f, bitsToFloat(0x40490FDBu)});
                    U32(kHeld) = target;
                    if (target != 0u)
                    {
                        const uint32_t vt = rdU32(target + 0x214u);
                        const uint32_t at = virt(target, vt + 0x68u, 0x115434u);
                        this->copyXyz(aim, at);
                        const uint32_t held = U32(kHeld);
                        const uint32_t from = U32(0xF0u);
                        const uint32_t vt2 = rdU32(held + 0x214u);
                        const uint32_t there = virt(held, vt2 + 0x68u, 0x115470u);
                        const float yaw2 = F32(0x104u);
                        call(kTurnDest, 0x115484u, {word(from), word(there)}, {yaw2, bitsToFloat(0x40490FDBu)});
                        const float off = f0();
                        const float mag = flt(off, 0.0f) ? -off : off;
                        if (flt(bitsToFloat(0x4016CBE4u), mag))
                            back = true;
                    }
                    F32(0x15C0u) = F32(0x104u);
                    if (back)
                    {
                        catchMotions(0x378u, 0x394u, 0x35Cu, 0x360u, 0x1154D8u, 0x115508u, 0x115520u, 0x11554Cu);
                        const float sum = fadd(F32(0x104u), bitsToFloat(0x40490FDBu));
                        F32(0x15C0u) = sum;
                        call(kAdjustTheta, 0x115570u, {}, {sum});
                        F32(0x15C0u) = f0();
                    }
                    else
                        catchMotions(0x6E8u, 0x6ECu, 0x6E0u, 0x6E4u, 0x115580u, 0x1155B0u, 0x1155C8u, 0x1155F4u);
                    call(kClearTarget, 0x1155FCu, {s()});
                    this->nextStepInto(); // [fr]
                }
                call(kFaceMotion, 0x115610u, {s()});
                if (seq(0x10u))
                {
                    const uint32_t from = U32(0xF0u);
                    const float scale = F32(0x15C0u);
                    // [fr] 12.86 degrees an update at 60 (0x115624)
                    const float limit = rate::k() > 1u ? bitsToFloat(0x3DE5C8FAu) : bitsToFloat(0x3E65C8FAu);
                    call(kTurnDest, 0x115638u, {word(from), word(self + 0x580u)}, {scale, limit});
                    const float turn = f0();
                    const float s2 = fadd(F32(0x15C0u), turn);
                    F32(0x15C0u) = s2;
                    call(kAdjustTheta, 0x115650u, {}, {s2});
                    F32(0x15C0u) = f0();
                    const float r2 = fadd(F32(0x104u), turn);
                    F32(0x104u) = r2;
                    call(kAdjustTheta, 0x115668u, {}, {r2});
                    F32(0x104u) = f0();
                }
                if (call(kMoveMotion, 0x115674u, {s()}) != 0u)
                {
                    clearCam(0x115688u, 1u, 0u);
                    clearBytes();
                }
                nullSpeeds(0x1156ACu, 0x1156B8u);
            }
        };
        // The roulette finisher (cod/00112cb8.c): the god item once, then one of six moves by stepArg; the heat switch ends it.
        template <class Env>
        struct Roulette112CB8 : Gs<Env>
        {
            GS_USING;
            static constexpr uint32_t kFrame = 0x50u;
            explicit Roulette112CB8(Env &e, R5900Context *c) : G(e, c, kFrame) {}
            static constexpr uint32_t kLanguage = 0x747A0Cu; // D_007474A0.language
            // the motion, then the two field calls of the move; raA the first call's site, raB the second's
            void move(uint32_t startRec, uint32_t endRec, uint32_t n1, uint32_t a, uint32_t b, uint32_t n2, uint32_t c, uint32_t d, uint32_t raPlay, uint32_t raA, uint32_t raB)
            {
                play(s(), rec(startRec), rec(endRec), 3u, raPlay);
                call(kSetFieldsA, raA, {s(), word(n1), word(a), word(b), word(0u), word(0x123u)});
                call(kSetFieldsB, raB, {s(), word(n2), word(c), word(d), word(0u), word(0x123u)});
            }
            void run()
            {
                this->godHead(30.0f, 0x112CF8u, 0x112D00u, 0x112D0Cu);
                if (this->godGate(0x112D38u))
                {
                    // retail's table: 0 and 6.. two calls; 1..4 one (112D98); 5 one (112DAC)
                    const uint32_t arg = U8(0x2F7u);
                    if (arg >= 6u || arg == 0u)
                    {
                        this->useItem(0x112D7Cu);
                        this->useItem(0x112D98u);
                    }
                    else if (arg == 5u)
                        this->useItem(0x112DACu);
                    else
                        this->useItem(0x112D98u);
                }
                const uint32_t step = U8(0x2F6u);
                if (step == 0u)
                {
                    clearCombo();
                    const uint32_t arg = U8(0x2F7u);
                    switch (arg)
                    {
                    default:
                    case 0:
                        move(0x314u, 0x31Cu, 0xE1u, 0xAu, 0x23u, 0xE1u, 0xDu, 0x1Du, 0x112E24u, 0x112E40u, 0x112FDCu);
                        break;
                    case 1:
                        move(0x7F0u, 0x7F4u, 0x2Du, 0xAu, 0x23u, 0x2Du, 0xDu, 0x1Du, 0x112E78u, 0x112E94u, 0x112FDCu);
                        break;
                    case 2:
                        move(0x7F8u, 0x7FCu, 0x3Cu, 0xAu, 0x23u, 0x64u, 0xDu, 0x1Du, 0x112ECCu, 0x112EE8u, 0x112FDCu);
                        break;
                    case 3:
                    {
                        play(s(), rec(0x818u), rec(0x81Cu), 3u, 0x112F20u);
                        // [language] the two timings: the sites differ with the branch
                        const uint32_t language = rdU32(kLanguage);
                        if (language != 0u)
                        {
                            call(kSetFieldsA, 0x112F48u, {s(), word(0x2Du), word(0xAu), word(0x24u), word(0u), word(0x123u)});
                            call(kSetFieldsB, 0x112FDCu, {s(), word(0x32u), word(0xDu), word(0x1Du), word(0u), word(0x123u)});
                        }
                        else
                        {
                            call(kSetFieldsA, 0x112F6Cu, {s(), word(0x32u), word(0xAu), word(0x24u), word(0u), word(0x123u)});
                            call(kSetFieldsB, 0x112FDCu, {s(), word(0x46u), word(0xDu), word(0x1Du), word(0u), word(0x123u)});
                        }
                        break;
                    }
                    case 4:
                        move(0x820u, 0x824u, 0x28u, 0xAu, 0x23u, 0x50u, 0xDu, 0x1Du, 0x112FA4u, 0x112FC0u, 0x112FDCu);
                        break;
                    case 5:
                        call(kClearTarget, 0x112FECu, {s()});
                        move(0x828u, 0x82Cu, 0xA0u, 0xEu, 0x27u, 0xA0u, 0xEu, 0x27u, 0x113018u, 0x113034u, 0x113050u);
                        break;
                    }
                    U8(0x1684u) = uint8_t{1};
                    call(kGodStart, 0x113060u, {s()});
                    this->slowTime(0x113074u, 0.1f);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    call(kFaceMotion, 0x113088u, {s()});
                    if (call(kMoveMotion, 0x113090u, {s()}) != 0u)
                    {
                        this->godEnd(0x1130A0u, 0x1130B0u, 1u);
                        clearBytes();
                    }
                    const uint32_t held = U32(kHeld);
                    if (held != 0u)
                    {
                        float dist = 0.0f;
                        this->stopNear(held, 0x1130E4u, 0x1130F0u, dist);
                        if (flt(dist, bitsToFloat(0x41100000u)))
                            lookSpeed(0x11314Cu);
                    }
                    nullSpeeds(0x113160u, 0x11316Cu);
                }
                call(kTail, 0x113174u, {s()});
                if (this->seq(0x100u))
                {
                    if (U8(0x2F7u) == 4u)
                        this->slowTime(0x1131A4u, bitsToFloat(0x3CA3D70Au));
                    else
                        this->slowTime(0x1131C0u, bitsToFloat(0x3D4CCCCDu));
                }
                this->godFinish(0x1131CCu, 0x1131DCu, 0x1131ECu, 1u);
            }
        };
        // ==FUNCS==

        template <class Env, template <class> class S>
        bool plain(Env &env, R5900Context *ctx)
        {
            S<Env> h(env, ctx);
            if (!h.enter(kObjectSize, S<Env>::kFrame))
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
        template <class Env, int M>
        bool godItem(Env &env, R5900Context *ctx)
        {
            GodItemState<Env> h(env, ctx, kGodItems[M]);
            if (!h.enter(kObjectSize, GodItemState<Env>::kFrame))
                return false;
            h.run();
            return h.leave();
        }
        template <int M>
        void addGodItem(const char *name)
        {
            add<&godItem<RealEnv, M>, &godItem<ShadowEnv, M>>(name, kGodItems[M].address, kGodItems[M].size);
        }
        // ==TEMPLATES==
    }

    // Family "gene_states" (KAMITE_NATIVE_GENE_STATES=0 / KAMITE_NATIVE_OFF=gene_states: the recompiled functions with their hooks).
    void registerStatesBNatives()
    {
        addPlain<Swing1101A8>("func_001101A8", 0x1101A8u, 0x978u);
        addPlain<Take110E98>("func_00110E98", 0x110E98u, 0x178u);
        addPlain<Move111010>("func_00111010", 0x111010u, 0x200u);
        addPlain<Heat114120>("func_00114120", 0x114120u, 0x1C0u);
        addPlain<Heat1142E0>("func_001142E0", 0x1142E0u, 0x180u);
        addGodItem<0>("func_00111210");
        addGodItem<1>("func_001114B0");
        addGodItem<2>("func_001125A0");
        addPlain<God111750>("func_00111750", 0x111750u, 0x2D0u);
        addPlain<God111A20>("func_00111A20", 0x111A20u, 0x3B8u);
        addPlain<God111DD8>("func_00111DD8", 0x111DD8u, 0x2D0u);
        addPlain<God1120A8>("func_001120A8", 0x1120A8u, 0x270u);
        addPlain<God112318>("func_00112318", 0x112318u, 0x288u);
        addPlain<God1127F8>("func_001127F8", 0x1127F8u, 0x250u);
        addPlain<God112A48>("func_00112A48", 0x112A48u, 0x270u);
        addPlain<God113228>("func_00113228", 0x113228u, 0x2A0u);
        addPlain<God1134C8>("func_001134C8", 0x1134C8u, 0x2A0u);
        addPlain<God113768>("func_00113768", 0x113768u, 0x2B8u);
        addPlain<God113A20>("func_00113A20", 0x113A20u, 0x2D8u);
        addPlain<DeadPan113CF8>("func_00113CF8", 0x113CF8u, 0x270u);
        addPlain<God113F68>("func_00113F68", 0x113F68u, 0x1B8u);
        addPlain<Anger114460>("func_00114460", 0x114460u, 0x1A8u);
        addPlain<Walk114AC0>("func_00114AC0", 0x114AC0u, 0x1F8u);
        addPlain<Sound114CB8>("func_00114CB8", 0x114CB8u, 0x170u);
        addPlain<Take110B20>("func_00110B20", 0x110B20u, 0x378u);
        addPlain<Make114E28>("func_00114E28", 0x114E28u, 0x208u);
        addPlain<Back115F60>("func_00115F60", 0x115F60u, 0x140u);
        addPlain<Slide1156D8>("func_001156D8", 0x1156D8u, 0x210u);
        addPlain<Fall1158E8>("func_001158E8", 0x1158E8u, 0x318u);
        addPlain<Fall115C00>("func_00115C00", 0x115C00u, 0x360u);
        addPlain<Behind115030>("func_00115030", 0x115030u, 0x2E0u);
        addPlain<Catch115310>("func_00115310", 0x115310u, 0x3C8u);
        addPlain<Roulette112CB8>("func_00112CB8", 0x112CB8u, 0x570u);
        // ==REGISTER==
    }
}
