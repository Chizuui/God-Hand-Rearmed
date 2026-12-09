// Gene's other mash moves, native (Native 60 FPS, family "gene_mash"; claude/native-60-map.md "Gene's mash moves"): mode 0
//   phase 55  func_001162C0   room 700's pit: Gene spins the enemy he holds; the meter picks the speed of the spin
//   phase 17  func_0010F720   the rush punch: rounds of punches while the player keeps hitting a face button
// The same meter as mash_moves.cpp: `since` counts the frames from the last press, a press before the level's limit raises the
// level, one after it lowers it, and with no press for 10 frames (then every 5) the level drops.
//
// Not here: phases 59 (Stinger, func_001179C8) and 62 (Spanking, func_00118690). Their hit spark reads a toggle through
// km_fps60_spark_toggle_s1 (frame_patches.cpp toggleLoad), which keeps its notes in a host-side table.
//
// Frame-rate lines are marked [fr] (kamite/game/handler.h has each rule and the hook it stands for). At 30 they are the decomp's.

#include "kamite/game/handler.h"
#include "kamite/mash_assist.h"

#include <cmath>

namespace kamite::game::gene
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names).
        constexpr uint32_t kSetActive = 0x1351D8u;    // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kSetPlCatched = 0x2930F0u; // cEmManage_SetPlCatched(&D_005864F0)
        constexpr uint32_t kSetSlotWait = 0x292030u;  // cEmManage_SetSlotWait(&D_005864F0, 2)
        constexpr uint32_t kDropHeld = 0x12AC28u;     // CallWithAndClearField698_12AC28(self)
        constexpr uint32_t kCatchReset = 0x12B928u;   // func_0012B928(self)
        constexpr uint32_t kPlayMotion = 0x2A8578u;   // func_002A8578(self, start, end, blend, f12 0.0, 0, 0)
        constexpr uint32_t kMoveMotion = 0x157C18u;   // moveMotion(self): nonzero at the motion's end
        constexpr uint32_t kFaceMotion = 0x124EC0u;   // func_00124EC0(self)
        constexpr uint32_t kSeCall = 0x2CBA48u;       // cSnd_SeCall_2CBA48(&D_005FEE00, bank, id, owner, 0, 0, 0, 0)
        constexpr uint32_t kTurnDest = 0x2DA038u;     // Turn_dest(from, f12 heading, to, f13 step): the turn to make
        constexpr uint32_t kAdjustTheta = 0x1F7D48u;  // Adjust_theta(f12)
        constexpr uint32_t kMashPrompt = 0x2DB7A8u;   // func_002DB7A8()
        constexpr uint32_t kSetMotionStep = 0x158288u;  // SetMotionStep(self, f12)
        constexpr uint32_t kMagnitudeSqXZ = 0x1F7EB0u;  // capVu0MagnitudeSqXZ(a, b)
        constexpr uint32_t kMagnitudeXZ = 0x1F7E80u;    // capVu0MagnitudeXZ(a, b)
        constexpr uint32_t kDieDemoStart = 0x2CA718u;   // cSnd_DieDemoStart(&D_005FEE00)
        constexpr uint32_t kHurtAll = 0x12C348u;        // func_0012C348(self, 2)
        constexpr uint32_t kClearMotionCam = 0x124F60u; // pl00_clearMotionCam(self, a, b)
        constexpr uint32_t kNullRotation = 0x14F9F0u;   // cObjBase_addNullSpeed_Rotation(self, f12)
        constexpr uint32_t kNullSpeed = 0x14F928u;      // cObjBase_addNullSpeed(self, f12)
        constexpr uint32_t kSetFieldsA = 0x10A408u;     // Obj0000_Set_Fields_1668_1660_1670_1678_1680_10A408(self, n, 0x1A, 0x2B, 0, 0xA)
        constexpr uint32_t kSetFieldsB = 0x10A420u;     // Obj0000_Set_Fields_166C_1664_1674_167C_Short_1682_10A420(self, n, 0x1A, 0x2B, 0, 0xA)
        constexpr uint32_t kLookSpeed = 0x124E68u;      // InvokeVirtualAtField214AndForward_124E68(self, f12)
        constexpr uint32_t kIsDownedEnemy = 0x124FD8u;  // cGameObj_isDownedEnemy(self, target)
        constexpr uint32_t kTail = 0x10A438u;           // func_0010A438(self)
        constexpr uint32_t kHeatSwitch = 0x123938u;     // func_00123938(self, 1): nonzero ends the state

        constexpr uint32_t kCollision = 0x462FC0u, kEmManage = 0x5864F0u, kSound = 0x5FEE00u;
        constexpr uint32_t kPadBtn = GameWork::address(GameWork::kPadBtn); // the buttons pressed this frame
        constexpr uint32_t kFlagsWord = 0x747A24u;                         // D_00747A24
        constexpr uint32_t kFaceButtons = 0xF0u;
        constexpr uint32_t kObjectSize = 0x1688u;

        // Gene's fields (pl00; the decomp's unkNNN).
        constexpr uint32_t kHeld = 0x640u;                 // the enemy he holds (rush punch)
        constexpr uint32_t kLookTimer = 0x648u;            // byte
        constexpr uint32_t kTimer = 0x568u;                // short
        constexpr uint32_t kSince = 0x15B0u, kLevel = 0x15B4u, kDropWait = 0x15B8u;
        constexpr uint32_t kFlags = 0x15F4u;
        constexpr uint32_t kShoutLeft = 0x15BCu;           // frames to the shout (rush punch)
        constexpr uint32_t kLungeSpeed = 0x1588u;          // float

        // [fr] Gene's rate or a per-frame step, halved at 60 (km_fps60_gene_rate_half, km_fps60_half_f21).
        float halved(float x) { return rate::k() > 1u ? x * rate::perUpdate() : x; } // 1 / k

        // ---------------------------------------------------------------------------------------------------------------
        // Room 700's pit (phase 55). Steps: 0 / 1 turn toward the target and walk back, 2 / 3 the mash loop (the level picks
        // the speed rate), 4 / 5 the pit swallows the enemy (hp 0), 6 / 7 the escape.
        template <class Env>
        struct Pit : Handler<Env>
        {
            using H = Handler<Env>;
            using H::obj, H::s, H::self, H::env, H::call, H::f0;

            explicit Pit(Env &e, R5900Context *c) : H(e, c, 0x60u) {}

            void sound(uint32_t id, uint32_t ra) { call(kSeCall, ra, {word(kSound), word(2u), word(id), s(), word(0u), word(0u), word(0u), word(0u)}); }
            // func_002A8578 with the pack's record at `first` / `second`
            void play(uint32_t first, uint32_t second, uint32_t ra)
            {
                const uint32_t pack = this->template field<uint32_t>(0x304u);
                const uint32_t start = this->template mem<uint32_t>(pack + first) + pack, end = this->template mem<uint32_t>(pack + second) + pack;
                call(kPlayMotion, ra, {s(), word(start), word(end), word(0u), word(0u), word(0u)}, {0.0f});
            }
            // heading += Turn_dest(...), then Adjust_theta (stored before and after it)
            void turn(uint32_t raTurn, uint32_t raAdjust)
            {
                const float step = fmul(halved(obj().speedRate()), bitsToFloat(0x3EC90FDBu)); // [fr] rate x 22.5 degrees
                call(kTurnDest, raTurn, {word(self + 0x580u), word(obj().pos())}, {obj().rot().y(), step});
                const float y = fadd(obj().rot().y(), f0());
                obj().rot().y() = y;
                call(kAdjustTheta, raAdjust, {}, {y});
                obj().rot().y() = f0();
            }

            void catchStep() // step 0
            {
                call(kDropHeld, 0x11635Cu, {s()});
                call(kCatchReset, 0x116364u, {s()});
                play(0x8E0u, 0x8E4u, 0x116390u);
                call(kMoveMotion, 0x116398u, {s()});
                sound(0xF5u, 0x1163C0u);
                this->nextStepInto(); // [fr]
            }
            void walkBack() // step 1
            {
                turn(0x1163F0u, 0x116404u);
                call(kFaceMotion, 0x116410u, {s()});
                if (call(kMoveMotion, 0x116418u, {s()}) != 0u)
                    this->nextStep();
                call(kNullRotation, 0x116440u, {s()}, {1.0f});
                obj().nullSpeed().z() = rate::perFrame(0xBDCCCCCDu, 0xBD4CCCCDu, rate::Per::Div); // [fr] -0.1 a frame, -0.05 at 60
                call(kNullSpeed, 0x11645Cu, {s()}, {1.0f});
            }
            void startLoop() // step 2
            {
                play(0x8E8u, 0x8ECu, 0x116490u);
                this->template field<int16_t>(kTimer) = int16_t{10};
                this->template field<float>(0x15C0u) = 30.0f; // the pull's time
                this->nextStepInto(); // [fr]
                this->template field<int32_t>(kSince) = 0;
                this->template field<int32_t>(kLevel) = 0;
                this->template field<int32_t>(kDropWait) = 0;
            }
            void meter()
            {
                static constexpr int32_t kLimit[8] = {9, 8, 7, 6, 5, 4, 3, 2};
                const auto dropWait = this->template field<int32_t>(kDropWait);
                const auto since = this->template field<int32_t>(kSince);
                const auto level = this->template field<int32_t>(kLevel);
                if (dropWait != 0)
                    this->countDown(dropWait); // [fr]
                this->countUp(since);          // [fr]
                if constexpr (H::kReal)
                    mash_assist::beforeMoveRead(env.ram); // Mash Assistic: Circle held counts as presses
                if ((this->template mem<uint32_t>(kPadBtn) & kFaceButtons) != 0u)
                {
                    const uint32_t l = static_cast<uint32_t>(static_cast<int32_t>(level));
                    const int32_t limit = l < 8u ? kLimit[l] : 9;
                    if (static_cast<int32_t>(since) < limit)
                        level += 1;
                    if (limit < static_cast<int32_t>(since))
                        level -= 1;
                    if (static_cast<int32_t>(level) < 0)
                        level = 0;
                    if (static_cast<int32_t>(level) >= 8)
                        level = 7;
                    since = 0;
                    dropWait = 10;
                }
                else if (static_cast<int32_t>(dropWait) <= 0)
                {
                    dropWait = 5;
                    level -= 1;
                    if (static_cast<int32_t>(level) < 0)
                        level = 0;
                }
                static constexpr uint32_t kRate[8] = {0x3F800000u, 0x3F99999Au, 0x3FB33333u, 0x3FCCCCCDu, 0x3FE66666u, 0x40000000u, 0x400CCCCDu, 0x40200000u};
                const uint32_t l = static_cast<uint32_t>(static_cast<int32_t>(level));
                obj().speedRate() = bitsToFloat(l < 8u ? kRate[l] : kRate[0]);
            }
            void loop() // step 3
            {
                call(kMashPrompt, 0x1164C4u, {});
                meter();
                call(kSetMotionStep, 0x1166B0u, {s()}, {obj().speedRate()});
                // the null speed z: (rate - 1.5) x 0.1, not backwards while the target is within 0.3
                float push = fmul(fsub(obj().speedRate(), 1.5f), bitsToFloat(0x3DCCCCCDu));
                call(kMagnitudeSqXZ, 0x1166E0u, {word(obj().pos()), word(self + 0x580u)});
                if (flt(f0(), bitsToFloat(0x3DB851ECu)) && flt(push, 0.0f))
                    push = 0.0f;
                turn(0x116748u, 0x11675Cu);
                call(kFaceMotion, 0x116768u, {s()});
                call(kMoveMotion, 0x116770u, {s()});
                call(kNullRotation, 0x11677Cu, {s()}, {1.0f});
                obj().nullSpeed().z() = halved(push); // [fr]
                call(kNullSpeed, 0x11678Cu, {s()}, {1.0f});
                const auto pull = this->template field<float>(0x15C0u);
                if (flt(0.0f, pull))
                    pull = fsub(pull, halved(obj().speedRate())); // [fr] the time runs by the rate
                call(kMagnitudeSqXZ, 0x1167B8u, {word(obj().pos()), word(self + 0x580u)});
                const float gap = f0();
                if (flt(gap, 0.25f) && fle(this->template field<float>(0x15C0u), 0.0f))
                {
                    obj().step() = uint8_t{4};
                    return;
                }
                const float reach = this->template field<float>(0x598u); // unk590.z
                if (flt(fmul(reach, reach), gap))
                {
                    obj().step() = uint8_t{6};
                    return;
                }
                const auto timer = this->template field<int16_t>(kTimer);
                this->countDown(timer); // [fr]
                if (timer <= 0)
                {
                    timer = int16_t{10};
                    sound(0xF6u, 0x116858u);
                }
            }
            void swallow() // step 4
            {
                play(0x8F8u, 0x8FCu, 0x11688Cu);
                call(kDieDemoStart, 0x11689Cu, {word(kSound)});
                call(kHurtAll, 0x1168A8u, {s(), word(2u)});
                sound(0xF7u, 0x1168CCu);
                this->nextStepInto(); // [fr]
            }
            void swallowed() // step 5
            {
                obj().motionFlags() = static_cast<uint16_t>(obj().motionFlags() | 8u);
                if (call(kMoveMotion, 0x1168ECu, {s()}) != 0u)
                {
                    obj().hp() = int16_t{0};
                    this->template mem<uint32_t>(kFlagsWord) = this->template mem<uint32_t>(kFlagsWord) | 8u;
                }
                call(kNullRotation, 0x116918u, {s()}, {1.0f});
                call(kNullSpeed, 0x116924u, {s()}, {1.0f});
            }
            void escape() // step 6
            {
                play(0x8F0u, 0x8F4u, 0x116958u);
                this->nextStepInto(); // [fr]
            }
            void escaped() // step 7
            {
                if (call(kMoveMotion, 0x11696Cu, {s()}) != 0u)
                {
                    call(kClearMotionCam, 0x116980u, {s(), word(1u), word(0u)});
                    this->setState(0, 0, 0, 0);
                }
                call(kNullRotation, 0x1169A4u, {s()}, {1.0f});
                call(kNullSpeed, 0x1169B0u, {s()}, {1.0f});
            }

            void run()
            {
                obj().hitFlash() = 30.0f;
                call(kSetSlotWait, 0x116304u, {word(kEmManage), word(2u)});
                call(kSetPlCatched, 0x11630Cu, {word(kEmManage)});
                this->template field<uint32_t>(kFlags) = this->template field<uint32_t>(kFlags) | 0x200u;
                call(kSetActive, 0x11632Cu, {word(kCollision), s(), word(0u)});
                switch (obj().step())
                {
                case 0:
                    catchStep();
                    [[fallthrough]];
                case 1:
                    return walkBack();
                case 2:
                    startLoop();
                    [[fallthrough]];
                case 3:
                    return loop();
                case 4:
                    swallow();
                    [[fallthrough]];
                case 5:
                    return swallowed();
                case 6:
                    escape();
                    [[fallthrough]];
                case 7:
                    return escaped();
                default:
                    return;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // The rush punch (phase 17). Steps: 0 / 1 the first round with a lunge toward the held enemy, 2 / 3 a round (the level
        // picks the motion), 4 / 5 the finish. Every update after the step: the level, then the shout 90 frames in.
        template <class Env>
        struct Rush : Handler<Env>
        {
            using H = Handler<Env>;
            using H::obj, H::s, H::self, H::env, H::call, H::f0;

            explicit Rush(Env &e, R5900Context *c) : H(e, c, 0x40u) {}

            // func_002A8578(self, base + start, base + end, 3, 0.0, 0, 0)
            void play(uint32_t start, uint32_t end, uint32_t ra)
            {
                call(kPlayMotion, ra, {s(), word(start), word(end), word(3u), word(0u), word(0u)}, {0.0f});
            }
            void clearCombo()
            {
                this->template field<int16_t>(0x5E0u) = int16_t{0}; // comboSlot, comboSet
                this->template field<int16_t>(0x5E2u) = int16_t{0};
            }
            // the held enemy's position through its virtual getPos (entry {delta, index, function} at vtable + 0x68)
            uint32_t positionOf(uint32_t target, uint32_t ra)
            {
                const uint32_t vtable = this->template mem<uint32_t>(target + 0x214u);
                const int32_t delta = this->template mem<int16_t>(vtable + 0x68u);
                const uint32_t function = this->template mem<uint32_t>(vtable + 0x6Cu);
                ee::setLow64(this->ctx, ee::a0, word(target + static_cast<uint32_t>(delta)).v);
                env.callGuest(this->ctx, function, kamite::native::Ra{ra}, true, 1, 0);
                return ee::u32(this->ctx, ee::v0);
            }
            void setFields(uint32_t n, uint32_t raA, uint32_t raB)
            {
                call(kSetFieldsA, raA, {s(), word(n), word(0x1Au), word(0x2Bu), word(0u), word(0xAu)});
                call(kSetFieldsB, raB, {s(), word(n), word(0x1Au), word(0x2Bu), word(0u), word(0xAu)});
            }

            void lungeStart() // step 0
            {
                clearCombo();
                const float five = bitsToFloat(0x40A00000u);
                call(kSetFieldsA, 0x10F7A0u, {s(), word(static_cast<uint32_t>(FPU_CVT_W_S(fmul(this->template field<float>(0x600u), five)))), word(0x1Au), word(0x2Bu), word(0u), word(0xAu)});
                call(kSetFieldsB, 0x10F7C8u, {s(), word(static_cast<uint32_t>(FPU_CVT_W_S(fmul(this->template field<float>(0x600u), five)))), word(0x1Au), word(0x2Bu), word(0u), word(0xAu)});
                this->template field<uint8_t>(0x1684u) = uint8_t{0};
                const uint32_t pack = this->template field<uint32_t>(0x304u);
                play(this->template mem<uint32_t>(pack + 0x1E0u) + pack, this->template mem<uint32_t>(pack + 0x1E4u) + pack, 0x10F7F8u);
                const uint32_t held = this->template field<uint32_t>(kHeld);
                this->template field<int32_t>(kSince) = 0;
                this->template field<int32_t>(kLevel) = 0;
                this->template field<int32_t>(kDropWait) = 0;
                this->template field<float>(kLungeSpeed) = 0.0f;
                if (held != 0u)
                {
                    const uint32_t pos = obj().pos();
                    const uint32_t there = positionOf(held, 0x10F828u);
                    call(kMagnitudeXZ, 0x10F834u, {word(pos), word(there)});
                    const float dist = fsub(f0(), 0.5f);
                    if (flt(0.0f, dist) && flt(dist, 2.5f)) // 0.15 of the distance past 0.5 when it is under 2.5
                        this->template field<float>(kLungeSpeed) = fmul(dist, bitsToFloat(0x3E19999Au));
                }
                this->template field<int32_t>(kShoutLeft) = 90;
                this->nextStepInto(); // [fr]
            }
            void lungeRound() // step 1
            {
                call(kMashPrompt, 0x10F8A4u, {});
                if (this->template field<uint32_t>(kHeld) != 0u)
                    this->template field<uint8_t>(kLookTimer) = uint8_t{30};
                call(kLookSpeed, 0x10F8C8u, {s()}, {bitsToFloat(0x3E060A92u)});
                if (call(kMoveMotion, 0x10F8D0u, {s()}) != 0u)
                {
                    const uint32_t held = this->template field<uint32_t>(kHeld);
                    uint8_t next = 4;
                    if (held != 0u && static_cast<int32_t>(this->template field<int32_t>(kDropWait)) > 0 && call(kIsDownedEnemy, 0x10F8F8u, {s(), word(held)}) != 0u)
                        next = 2;
                    obj().step() = next;
                }
                // the lunge: null speed z += v, v x= 0.9 a frame
                const float v = this->template field<float>(kLungeSpeed), z = obj().nullSpeed().z();
                const float damp = bitsToFloat(0x3F666666u);
                const float nextZ = rate::k() > 1u ? z + v / rate::geomSum(rate::root(damp)) : fadd(z, v); // [fr] km_fps60_lunge_add_f1f1f0
                const uint32_t held = this->template field<uint32_t>(kHeld);
                const float nextV = rate::k() > 1u ? v * rate::root(damp) : fmul(v, damp);          // [fr] km_fps60_mul_root_f0f0f2
                obj().nullSpeed().z() = nextZ;
                this->template field<float>(kLungeSpeed) = nextV;
                if (held != 0u)
                {
                    const uint32_t pos = obj().pos();
                    const uint32_t there = positionOf(held, 0x10F94Cu);
                    call(kMagnitudeSqXZ, 0x10F958u, {word(pos), word(there)});
                    if (flt(f0(), bitsToFloat(0x3F23D70Bu)))
                        this->template field<uint32_t>(0x338u) = 0u; // within 0.8: the null speed z stops
                }
                call(kNullRotation, 0x10F98Cu, {s()}, {1.0f});
                call(kNullSpeed, 0x10F998u, {s()}, {1.0f});
            }
            void roundStart() // step 2
            {
                clearCombo();
                setFields(5u, 0x10F9C4u, 0x10F9E0u);
                this->template field<uint8_t>(0x1684u) = uint8_t{0};
                // the motion records by the level (0 and out of range: the first)
                const uint32_t level = this->template field<uint32_t>(kLevel);
                const uint32_t n = level < 6u ? level : 0u;
                uint32_t startAt = 0x1E8u, endAt = 0x1ECu + 4u * n;
                if (this->template field<uint8_t>(0x61Fu) != 0u)
                {
                    // rotated further than a quarter turn: the second set
                    const bool back = flt(bitsToFloat(0x3FC90FDBu), this->template field<float>(0x608u));
                    startAt = back ? 0x254u : 0x238u;
                    endAt = (back ? 0x258u : 0x23Cu) + 4u * n;
                }
                const uint32_t pack = this->template field<uint32_t>(0x304u);
                const uint32_t start = this->template mem<uint32_t>(pack + startAt) + pack, end = this->template mem<uint32_t>(pack + endAt) + pack;
                play(start, end, 0x10FB58u);
                this->nextStepInto(); // [fr]
            }
            void round() // step 3
            {
                call(kMashPrompt, 0x10FB6Cu, {});
                call(kFaceMotion, 0x10FB74u, {s()});
                if (this->template field<uint32_t>(kHeld) != 0u)
                    this->template field<uint8_t>(kLookTimer) = uint8_t{30};
                call(kLookSpeed, 0x10FB98u, {s()}, {bitsToFloat(0x3E060A92u)});
                if (call(kMoveMotion, 0x10FBA0u, {s()}) != 0u)
                {
                    obj().step() = static_cast<int32_t>(this->template field<int32_t>(kDropWait)) > 0 ? uint8_t{2} : uint8_t{4};
                    const uint32_t held = this->template field<uint32_t>(kHeld);
                    if (held == 0u || call(kIsDownedEnemy, 0x10FBD0u, {s(), word(held)}) == 0u)
                        obj().step() = uint8_t{4};
                }
                obj().seqFlags() = static_cast<uint16_t>(obj().seqFlags() | 0x40u);
            }
            void finishStart() // step 4
            {
                call(kClearMotionCam, 0x10FC00u, {s(), word(0u), word(0u)});
                const uint32_t pack = this->template field<uint32_t>(0x304u);
                play(this->template mem<uint32_t>(pack + 0x204u) + pack, this->template mem<uint32_t>(pack + 0x208u) + pack, 0x10FC2Cu);
                this->template field<int32_t>(kShoutLeft) = 0;
                this->nextStepInto(); // [fr]
            }
            void finish() // step 5
            {
                if (call(kMoveMotion, 0x10FC44u, {s()}) != 0u)
                    this->setState(0, 0, 0, 0);
                call(kNullRotation, 0x10FC70u, {s()}, {1.0f});
                call(kNullSpeed, 0x10FC7Cu, {s()}, {1.0f});
            }

            // after every step: the meter, the heat switch (it ends the state), the shout
            void tail()
            {
                static constexpr int32_t kLimit[6] = {999, 6, 5, 4, 3, 2};
                call(kTail, 0x10FC84u, {s()});
                const auto dropWait = this->template field<int32_t>(kDropWait);
                const auto since = this->template field<int32_t>(kSince);
                const auto level = this->template field<int32_t>(kLevel);
                if (dropWait != 0)
                    this->countDown(dropWait); // [fr]
                this->countUp(since);          // [fr]
                if constexpr (H::kReal)
                    mash_assist::beforeMoveRead(env.ram); // Mash Assistic: Circle held counts as presses
                if ((this->template mem<uint32_t>(kPadBtn) & kFaceButtons) != 0u)
                {
                    const uint32_t l = static_cast<uint32_t>(static_cast<int32_t>(level));
                    const int32_t limit = l < 6u ? kLimit[l] : 999;
                    if (static_cast<int32_t>(since) < limit)
                        level += 1;
                    if (limit < static_cast<int32_t>(since))
                        level -= 1;
                    if (static_cast<int32_t>(level) < 0)
                        level = 0;
                    if (static_cast<int32_t>(level) >= 6)
                        level = 5;
                    since = 0;
                    dropWait = 10;
                }
                else if (static_cast<int32_t>(dropWait) <= 0)
                {
                    dropWait = 5;
                    level -= 1;
                    if (static_cast<int32_t>(level) < 0)
                        level = 0;
                }
                if (call(kHeatSwitch, 0x10FDA0u, {s(), word(1u)}) != 0u)
                {
                    call(kClearMotionCam, 0x10FDB4u, {s(), word(0u), word(0u)});
                    return;
                }
                const uint32_t left = this->raised(this->template field<uint32_t>(kShoutLeft)); // [fr]
                if (left != 0u)
                {
                    this->template field<uint32_t>(kShoutLeft) = left - 1u;
                    if (left - 1u == 0u)
                        call(kSeCall, 0x10FDF8u, {word(kSound), word(0u), word(0xDAu), s(), word(0u), word(0u), word(0u), word(0u)});
                }
            }

            void run()
            {
                switch (obj().step())
                {
                case 0:
                    lungeStart();
                    [[fallthrough]];
                case 1:
                    lungeRound();
                    break;
                case 2:
                    roundStart();
                    [[fallthrough]];
                case 3:
                    round();
                    break;
                case 4:
                    finishStart();
                    [[fallthrough]];
                case 5:
                    finish();
                    break;
                default:
                    break;
                }
                tail();
            }
        };

        template <class Env>
        bool pit(Env &env, R5900Context *ctx)
        {
            Pit<Env> h(env, ctx);
            if (!h.enter(kObjectSize, 0x60u))
                return false;
            h.run();
            return h.leave();
        }
        template <class Env>
        bool rush(Env &env, R5900Context *ctx)
        {
            Rush<Env> h(env, ctx);
            if (!h.enter(kObjectSize, 0x40u))
                return false;
            h.run();
            return h.leave();
        }
        template <bool (*Real)(RealEnv &, R5900Context *), bool (*Shadow)(ShadowEnv &, R5900Context *)>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(handlerNative(name, address, size, "gene_mash", true, &guest::onFiber<Real>, Shadow));
        }
    }

    // Family "gene_mash" (KAMITE_NATIVE_GENE_MASH=0 / KAMITE_NATIVE_OFF=gene_mash: the recompiled functions with their hooks).
    void registerMashMoreNatives()
    {
        add<&pit<RealEnv>, &pit<ShadowEnv>>("func_001162C0", 0x1162C0u, 0x718u);
        add<&rush<RealEnv>, &rush<ShadowEnv>>("func_0010F720", 0x10F720u, 0x6F8u);
    }
}
