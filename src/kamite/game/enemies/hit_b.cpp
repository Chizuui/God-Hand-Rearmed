// Enemies' hit reactions, mode 1 (the decomp's src/cod/*.c), native, family "em_hits". Each handler runs one step of its phase
// once a game update (cEm00_dispatch.cpp's mode 1 calls it).
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing; at k > 1 they are the fps60 hooks the recompiled functions
// had (recomp/kamite.toml): the step stores the step hold reads (km_fps60_step_ft_*), the exact countdown loads (km_fps60_em_cd_*).

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees besides enemy_handler.h's (the decomp's names).
        constexpr uint32_t kBlendFrames = 0x276468u; // Obj0000_Get_Byte_17C3_NZ_2_276468(self): the blend frames
        constexpr uint32_t kHeld = 0x26F1D8u;        // func_0026F1D8(self)
        constexpr uint32_t kRecoverHeld = 0x270C78u; // func_00270C78(self)
        constexpr uint32_t kRecover = 0x2705D8u;     // func_002705D8(self)
        constexpr uint32_t kDieCheck = 0x25FE30u;    // func_0025FE30(self, 0x01000000, 0)
        constexpr uint32_t kGetUp = 0x274FE8u;       // func_00274FE8(self)
        constexpr uint32_t kSubReset = 0x27DCD0u;    // Obj0000_Set_Bytes_2F4_2F7_2F5_2F6_27DCD0(sub, 0)
        constexpr uint32_t kHurtOff = 0x2726F8u;     // func_002726F8(self)
        constexpr uint32_t kCollActive = 0x1FD668u;  // cDamageUnit_SetDamageCollActive(unit, 0)
        constexpr uint32_t kRelease6EC = 0x26B1E8u;  // ReleaseField6ECByTag564_26B1E8(self)
        constexpr uint32_t kFlagsDying = 0x800000u;  // flags1644
        constexpr float kHitFlash = 3.0f;

        template <class Env>
        struct HitB : Enemy<Env>
        {
            using E = Enemy<Env>;
            using E::E;

            // mode 2 (dying) phase 2 (a check says so) or 3 (flags1644 0x800000): the hand-over of a knocked-down enemy's last step
            void die(uint32_t raCheck)
            {
                uint8_t phase = 3u;
                if ((static_cast<uint32_t>(this->em().flags1644()) & kFlagsDying) == 0u)
                {
                    this->call(kDieCheck, raCheck, {this->s(), word(0x01000000u), word(0u)});
                    phase = 2u;
                }
                this->setState(2u, phase, 0u, 0u);
            }
            // the blend frames of the motion about to start
            uint32_t blendFrames(uint32_t ra)
            {
                this->call(kBlendFrames, ra, {this->s()});
                return ee::u32(this->ctx, ee::v0) & 0xFFFFu;
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_00257E90: the wait. Steps 0 / 1 play the wait motion for 5 or 30..119 frames, steps 2 / 3 the end motion and
        // the hand-over (sound 0x8C when func_0026F1D8 says so).
        template <class Env>
        struct Wait : HitB<Env>
        {
            using E = HitB<Env>;
            using E::E;

            // the pair's two records: seqFlags & 0x200 picks the first
            void startMotion3(uint32_t first, uint32_t second, uint32_t raBlend, uint32_t raStart)
            {
                const uint32_t nb = this->blendFrames(raBlend);
                const bool alt = (this->em().seqFlags() & 0x200u) != 0u;
                const uint32_t recA = this->record(alt ? first : first + 8u);
                const uint32_t recB = this->record(alt ? second : second + 8u);
                E::startMotion(raStart, recA, recB, 3u, 0.0f, nb);
            }
            void addNull(uint32_t raRotation, uint32_t raSpeed) { this->nullSpeeds(raRotation, raSpeed); }

            void run()
            {
                const auto em = this->em();
                switch (em.step())
                {
                case 0:
                    startMotion3(0x1CE8u, 0x1CECu, 0x257EECu, 0x257F34u);
                    if (this->irand(0x257F3Cu) & 1u)
                        em.timerA() = 5;
                    else
                        em.timerA() = static_cast<int32_t>(this->irand(0x257F58u) % 90u + 30u);
                    this->nextStepInto(); // [fr] step_ft_s0_v0 0x257F7C
                    [[fallthrough]];
                case 1:
                {
                    this->moveMotion(0x257F88u);
                    const int32_t t = static_cast<int32_t>(this->exactLoad(view::cEm00Layout::timerA)); // [fr] em_cd_s0_5f0
                    if (t > 0)
                        em.timerA() = t - 1;
                    else
                        em.step() = uint8_t{2};
                    addNull(0x257FB8u, 0x257FC4u);
                    break;
                }
                case 2:
                    startMotion3(0x1D40u, 0x1D44u, 0x257FD4u, 0x25801Cu);
                    this->nextStepInto(); // [fr] step_ft_s0_v0 0x258024
                    [[fallthrough]];
                case 3:
                    if (this->moveMotion(0x258030u))
                    {
                        if (this->call(kHeld, 0x258040u, {this->s()}) != 0u)
                        {
                            this->sound(0x25806Cu, 0u, 0x8Cu);
                            this->call(kRecoverHeld, 0x258074u, {this->s()});
                        }
                        else
                            this->call(kRecover, 0x258084u, {this->s()});
                    }
                    addNull(0x258098u, 0x2580A4u);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_00257560: a knocked-down enemy's drop. Step 0 plays the fall motion (picked by the enemy number), sets hp to
        // 0 and the sounds; step 1 waits for the motion's end, then dies (mode 2) or gets up.
        // kStartGroup: jump table 0x442250 (emNo 0x205..0x279; out of range: group 0). The groups' record pairs: a random
        // bit picks the odd or even pair (irand's return address 0 = none called; the pair 0 / 0 = group 3's, below).
        struct Pair
        {
            uint32_t raIrand, oddA, oddB, evenA, evenB;
        };
        constexpr Pair kPairs[11] = {
            {0x25760Cu, 0x340u, 0x344u, 0x338u, 0x33Cu},     // 0 (default)
            {0x257638u, 0xACCu, 0xAD0u, 0xAD4u, 0xAD8u},     // 1
            {0x257664u, 0x31A4u, 0x31A8u, 0x31A4u, 0x31A8u}, // 2: 0x260 (both the same)
            {0u, 0x33B0u, 0x33B4u, 0x33B0u, 0x33B4u},        // 3: 0x264 (also resets the sub object)
            {0u, 0x3988u, 0x398Cu, 0x3988u, 0x398Cu},        // 4: 0x265
            {0x2576D0u, 0x1768u, 0x176Cu, 0x1760u, 0x1764u}, // 5
            {0x2576FCu, 0x1768u, 0x176Cu, 0x1760u, 0x1764u}, // 6: 0x209, 0x21F (5's pairs)
            {0x257728u, 0xF0Cu, 0xF10u, 0xF14u, 0xF18u},     // 7
            {0u, 0x1D08u, 0x1D0Cu, 0x1D08u, 0x1D0Cu},        // 8
            {0u, 0x2E4Cu, 0x2E50u, 0x2E4Cu, 0x2E50u},        // 9
            {0x257774u, 0x1340u, 0x1344u, 0x1338u, 0x133Cu}, // 10
        };
        // kStartGroup: jump table 0x442250, emNo 0x205..0x279; out of range: group 0 (target 0x257604)
        constexpr uint8_t kStartGroup[0x75] = {5, 5, 5, 5, 6, 1, 1, 1, 1, 1, 7, 7, 7, 0, 0, 0, 0, 0, 0, 1, 0, 10, 10, 10, 10, 10, 6, 8, 8, 8, 9, 5, 10, 7, 0, 0, 0, 0, 0, 10, 10, 10, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 1, 1, 1, 10, 10, 0, 0, 10, 10, 10, 1, 1, 1, 10, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 2, 0, 0, 0, 3, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 7, 7, 7, 7, 0, 0, 0, 1, 1};

        template <class Env>
        struct Drop : HitB<Env>
        {
            using E = HitB<Env>;
            using E::E;

            void run()
            {
                const auto em = this->em();
                // s4 = the damage unit: a virtual call through the vtable's entry at +0xB0 (delta, function)
                this->callEntry(em.vtable() + 0xB0u, 0x257598u);
                const uint64_t unit = ee::u64(this->ctx, ee::v0);
                em.hitFlash() = kHitFlash;
                switch (em.step())
                {
                case 0:
                {
                    this->call(kRelease6EC, 0x2575CCu, {this->s()}); // the original's ra for it is 0x2575CC
                    const uint32_t nb = this->blendFrames(0x2575D4u);
                    const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x205u;
                    const uint32_t group = no < 0x75u ? kStartGroup[no] : 0u;
                    const Pair &pair = kPairs[group];
                    bool odd = true;
                    if (pair.raIrand != 0u)
                        odd = (this->irand(pair.raIrand) & 1u) != 0u;
                    const uint32_t a = odd ? pair.oddA : pair.evenA, b = odd ? pair.oddB : pair.evenB;
                    const uint32_t recA = this->record(a), recB = this->record(b);
                    if (group == 3u)
                    {
                        const int32_t sub = em.subA();
                        if (sub != 0)
                            this->call(kSubReset, 0x2576B0u, {word(static_cast<uint32_t>(sub)), word(0u)});
                    }
                    E::startMotion(0x2577BCu, recA, recB, 5u, 0.0f, nb);
                    this->sound(0x2577F4u, 1u, static_cast<uint32_t>(static_cast<int16_t>(this->call(fn::kSeBase, 0x2577CCu, {this->s()}))));
                    this->sound(0x257818u, 0u, 0x112u);
                    if (em.slowFlinch() == 0u)
                    {
                        const int16_t limit = em.hpMax();
                        em.hp() = limit > 0 ? int16_t{0} : limit;
                    }
                    if (em.hp() <= 0)
                    {
                        this->call(kHurtOff, 0x257854u, {this->s()});
                        if (em.hp() <= 0)
                            this->call(kCollActive, 0x25786Cu, {Arg{unit}, word(0u)});
                    }
                    this->nextStepInto(); // [fr] step_ft_s2_v0 0x257874
                    [[fallthrough]];
                }
                case 1:
                    em.hitFlash() = kHitFlash;
                    em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
                    if (this->moveMotion(0x257898u))
                    {
                        if (em.hp() <= 0)
                            this->die(0x2578E0u);
                        else
                            this->call(kGetUp, 0x257900u, {this->s()});
                    }
                    else
                        this->nullSpeeds(0x257918u, 0x257924u);
                    break;
                default:
                    break;
                }
            }
        };

        // ---------------------------------------------------------------------------------------------------------------
        // func_00257948: a hit reaction's motion. Step 0 picks the pair by the enemy number and starts it (n = 10), step 1
        // plays it and hands over (held: func_00270C78, else func_002705D8). Every call also runs the tail: two flags set by
        // the enemy number, and the callbacks of seqFlags bits 0x10.
        constexpr uint32_t kStoreParams = 0x2609A8u; // StoreMotionParamsBoth_2609A8(self, 0x1E, 0x1B, 0x37, -1, 0)
        constexpr uint32_t kMotionPost = 0x26F120u;  // func_0026F120(self)
        constexpr uint32_t kBodyFlag = 0x260B30u;    // func_00260B30(self)
        constexpr uint32_t kSeqCallback = 0x262AA8u; // func_00262AA8(self)
        constexpr uint32_t kFlagsEm = 0x800000u;     // emFlags |= for 0x250, 0x251, 0x260

        // kClass257948: jump table 0x442430, emNo 0x202..0x27e; out of range: group 0 (groups by target: 0=0x2579c0, 1=0x257a04, 2=0x257a2c, 3=0x257ac4, 4=0x257b0c, 5=0x257b9c, 6=0x257bc4, 7=0x257bec, 8=0x257c14, 9=0x257c3c, 10=0x257c64, 11=0x257c8c, 12=0x257cb4, 13=0x257cdc, 14=0x257d04)
        constexpr uint8_t kClass257948[0x7d] = {1, 1, 0, 8, 8, 8, 8, 10, 3, 3, 3, 3, 3, 11, 11, 11, 0, 0, 0, 0, 1, 0, 3, 0, 14, 14, 14, 14, 14, 10, 12, 12, 12, 13, 8, 14, 11, 0, 0, 1, 1, 0, 14, 14, 14, 14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 3, 3, 3, 14, 14, 0, 1, 14, 14, 14, 3, 4, 4, 14, 0, 0, 0, 2, 0, 0, 0, 14, 0, 0, 0, 0, 0, 5, 0, 0, 0, 6, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 11, 11, 11, 11, 0, 0, 0, 3, 3, 0, 0, 0, 0, 2};
        // The pack's record offsets of each group, {seqFlags & 0x200 set, clear}. Groups 0 and 2 pick by func_0026F1D8 (below); 3 and 4
        // take the second pair of the set side by a random bit.
        constexpr uint32_t kPairOffsets257948[15][2][2] = {
            {{0x358u, 0x35Cu}, {0x360u, 0x364u}},     {{0x7A4u, 0x7A8u}, {0x7ACu, 0x7B0u}},     {{0x2B98u, 0x2B9Cu}, {0x360u, 0x364u}},
            {{0xB04u, 0xB08u}, {0xB0Cu, 0xB10u}},     {{0xB04u, 0xB08u}, {0xB0Cu, 0xB10u}},     {{0xB04u, 0xB08u}, {0xB0Cu, 0xB10u}},
            {{0x326Cu, 0x3270u}, {0x326Cu, 0x3270u}}, {{0x3724u, 0x3728u}, {0x3724u, 0x3728u}}, {{0x1788u, 0x178Cu}, {0x1790u, 0x1794u}},
            {{0x3ADCu, 0x3AE0u}, {0x3AE4u, 0x3AE8u}}, {{0x1788u, 0x178Cu}, {0x1790u, 0x1794u}}, {{0xF34u, 0xF38u}, {0xF3Cu, 0xF40u}},
            {{0x1D40u, 0x1D44u}, {0x1D48u, 0x1D4Cu}}, {{0x2E7Cu, 0x2E80u}, {0x2E7Cu, 0x2E80u}}, {{0x1360u, 0x1364u}, {0x1368u, 0x136Cu}}};
        // the pair a random bit leaves when clear (groups 3 and 4, seqFlags & 0x200 set)
        constexpr uint32_t kPairRandom257948[2] = {0xB14u, 0xB18u};

        template <class Env>
        struct Recover : HitB<Env>
        {
            using E = HitB<Env>;
            using E::E;

            void run()
            {
                const auto em = this->em();
                switch (em.step())
                {
                case 0:
                    start();
                    this->nextStepInto(); // [fr] step_ft_s3_v1 0x257D98
                    [[fallthrough]];
                case 1:
                    if (this->moveMotion(0x257DA4u))
                    {
                        if (this->call(kHeld, 0x257DB4u, {this->s()}) != 0u)
                            this->call(kRecoverHeld, 0x257DC4u, {this->s()});
                        else
                            this->call(kRecover, 0x257DD4u, {this->s()});
                    }
                    this->nullSpeeds(0x257DE8u, 0x257DF4u);
                    break;
                default:
                    break;
                }
                if (em.emNo() == 0x256 || em.emNo() == 0x27E)
                    this->call(kBodyFlag, 0x257E14u, {this->s()});
                if ((em.seqFlags() & 8u) != 0u && (em.emNo() == 0x250 || em.emNo() == 0x251 || em.emNo() == 0x260)) // reloaded after the call
                    em.emFlags() = em.emFlags() | static_cast<int32_t>(kFlagsEm);
                if ((em.seqFlags() & 0x10u) != 0u)
                    this->call(kSeqCallback, 0x257E6Cu, {this->s()});
            }

            void start()
            {
                const auto em = this->em();
                const uint32_t nb = this->blendFrames(0x257990u);
                const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x202u;
                const uint32_t group = no < 0x7Du ? kClass257948[no] : 0u;
                const bool set = (em.seqFlags() & 0x200u) != 0u;
                uint32_t a = kPairOffsets257948[group][set ? 0 : 1][0], b = kPairOffsets257948[group][set ? 0 : 1][1];
                switch (group)
                {
                case 0: // the first pair of a held enemy, else the one after it
                    if (set && this->call(kHeld, 0x2579D8u, {this->s()}) == 0u)
                        a = 0x368u, b = 0x36Cu;
                    break;
                case 2: // 0x256, 0x27E
                {
                    const bool held = this->call(kHeld, set ? 0x257A44u : 0x257A7Cu, {this->s()}) != 0u;
                    if (!held)
                    {
                        if (set)
                            a = 0x2BA0u, b = 0x2BA4u;
                        else
                            a = 0x262Cu, b = 0x2630u;
                        this->call(kStoreParams, 0x257AB0u, {this->s(), word(0x1Eu), word(0x1Bu), word(0x37u), word(0xFFFFFFFFu), word(0u)});
                    }
                    break;
                }
                case 3:
                    if (set && (this->irand(0x257ADCu) & 1u) == 0u)
                        a = kPairRandom257948[0], b = kPairRandom257948[1];
                    break;
                case 4:
                    if (set && (this->irand(0x257B24u) & 1u) == 0u)
                        a = kPairRandom257948[0], b = kPairRandom257948[1];
                    this->sound(0x257B94u, 1u, static_cast<uint32_t>(static_cast<int16_t>(this->call(fn::kSeBase, 0x257B68u, {this->s()}) + 0x23u)));
                    break;
                default:
                    break;
                }
                uint32_t recA = this->record(a), recB = this->record(b);
                if (this->template field<uint32_t>(0x6ECu) != 0u)
                {
                    const bool again = (em.seqFlags() & 0x200u) != 0u; // read again
                    recA = this->record(again ? 0x7A4u : 0x7ACu);
                    recB = this->record(again ? 0x7A8u : 0x7B0u);
                }
                E::startMotion(0x257D88u, recA, recB, 10u, 0.0f, nb);
                this->call(kMotionPost, 0x257D90u, {this->s()});
            }
        };

        template <class Env>
        bool recover(Env &env, R5900Context *ctx)
        {
            Recover<Env> h(env, ctx, 0x70u);
            if (!h.enter(view::cEm00Layout::size, 0x70u))
                return false;
            h.run();
            return h.leave();
        }

        // ---------------------------------------------------------------------------------------------------------------
        // func_00253DE8: the flinch. Step 0 now and then lets go of the held handle, turns toward the attacker and plays the flinch
        // motion of the side that was hit; step 1 plays it, then ends (hp <= 0), starts the aim or, on the counter frame, may
        // start a counter attack (game level 2 up).
        constexpr uint32_t kInitRender = 0x2A8608u;  // InitRenderStruct_2A8608(self, 0x58, 0x2F | 0x30, 0, 2, 0)
        constexpr uint32_t kStartAim = 0x274E98u;    // cEm00_startHitUnitAim(self)
        constexpr uint32_t kGameLevel = 0x1FA010u;   // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kCoreSave = 0x569B70u;    // D_00569B70
        constexpr uint32_t kFlagsArmor = 0x1000u;    // emFlags |= (EMFLAG_ARMOR), every call
        constexpr uint32_t kFlagsGetUp = 0x100000u;  // emFlags2
        constexpr uint32_t kSeqCounter = 0x8u, kSeqFall = 0x10u; // seqFlags: the counter frame, the fall frame
        constexpr uint32_t kPhaseCounter = 0x14u;

        // kRelease253DE8: jump table 0x440230, emNo 0x227..0x25a; out of range: group 0 (groups by target: 0=0x253e6c, 1=0x253e88)
        // group 0 may let go of the handle (irand() & 3 == 0), group 1 never
        constexpr uint8_t kRelease253DE8[0x34] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
        // kClass253DE8: jump table 0x440300 (and 0x4404e0: the same groups), emNo 0x205..0x279; out of range: group 0 (groups by target: 0=0x253f04, 1=0x253f14, 2=0x253f24, 3=0x253f7c, 4=0x253f8c, 5=0x253f9c, 6=0x253fac, 7=0x253fbc, 8=0x253fcc, 9=0x253fdc, 10=0x253fec, 11=0x253ffc)
        constexpr uint8_t kClass253DE8[0x75] = {7, 7, 7, 7, 8, 1, 1, 1, 1, 1, 6, 6, 6, 0, 0, 0, 0, 0, 0, 1, 0, 11, 11, 11, 11, 11, 8, 9, 9, 9, 10, 7, 11, 6, 0, 0, 0, 0, 0, 11, 11, 11, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 1, 1, 1, 11, 11, 0, 0, 11, 11, 11, 1, 2, 2, 11, 0, 0, 0, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 6, 6, 6, 6, 0, 0, 0, 1, 1};
        // the pack's record offsets of each group, by side (0: stepArg ^ 17C3 == 0, 1: the other)
        constexpr uint32_t kPairOffsets253DE8[2][12][2] = {
            {{0x5E0u, 0x5E4u},   {0xABCu, 0xAC0u},   {0xABCu, 0xAC0u},   {0xABCu, 0xAC0u},   {0x3300u, 0x3304u}, {0x3818u, 0x381Cu},
             {0xEFCu, 0xF00u},   {0x1750u, 0x1754u}, {0x1750u, 0x1754u}, {0x5E0u, 0x5E4u},   {0x2E4Cu, 0x2E50u}, {0x1328u, 0x132Cu}},
            {{0x5E8u, 0x5ECu},   {0xAC4u, 0xAC8u},   {0xAC4u, 0xAC8u},   {0xAC4u, 0xAC8u},   {0x3300u, 0x3304u}, {0x3818u, 0x381Cu},
             {0xF04u, 0xF08u},   {0x1758u, 0x175Cu}, {0x1758u, 0x175Cu}, {0x5E8u, 0x5ECu},   {0x2E4Cu, 0x2E50u}, {0x1330u, 0x1334u}}};

        template <class Env>
        struct Flinch : HitB<Env>
        {
            using E = HitB<Env>;
            using E::E;

            // hp <= 0: get up (phase 2), stay down (3) or, when func_0025FE30 doesn't take over, fall (1)
            void endDown(uint32_t raCheck)
            {
                const auto em = this->em();
                uint8_t phase;
                if ((em.emFlags2() & kFlagsGetUp) != 0u)
                    phase = 2u;
                else if ((static_cast<uint32_t>(em.flags1644()) & kFlagsDying) != 0u)
                    phase = 3u;
                else
                    phase = this->call(kDieCheck, raCheck, {this->s(), word(0x01000000u), word(0u)}) != 0u ? 2u : 1u;
                this->setState(2u, phase, 0u, 0u);
            }

            void start()
            {
                const auto em = this->em();
                if (this->template field<uint32_t>(0x6ECu) != 0u)
                {
                    const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x227u;
                    if ((no < 0x34u ? kRelease253DE8[no] : 0u) == 0u && (this->irand(0x253E74u) & 3u) == 0u)
                        this->call(kRelease6EC, 0x253E88u, {this->s()});
                }
                this->template field<uint32_t>(0x1710u) = 0u;
                const uint32_t hit = this->template field<uint32_t>(0x698u);
                if (hit != 0u)
                {
                    const uint32_t attacker = this->template mem<uint32_t>(hit + 0x34u);
                    if (attacker != 0u)
                        this->call(fn::kSetTgtTurn, 0x253EB8u, {this->s(), word(this->template mem<uint32_t>(attacker + 0xF0u))}, {bitsToFloat(0x40490FDBu)});
                }
                uint32_t side = em.stepArg();
                if (this->template field<uint8_t>(0x17C3u) != 0u)
                    side ^= 1u;
                const uint32_t nb = this->blendFrames(0x253ED0u);
                const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x205u;
                const uint32_t group = no < 0x75u ? kClass253DE8[no] : 0u;
                const uint32_t *offsets = kPairOffsets253DE8[side != 0u ? 1 : 0][group];
                const uint32_t recA = this->record(offsets[0]), recB = this->record(offsets[1]);
                if (group == 2u)
                    this->sound(side != 0u ? 0x2540F0u : 0x253F74u, 1u,
                                static_cast<uint32_t>(static_cast<int16_t>(this->call(fn::kSeBase, side != 0u ? 0x2540C4u : 0x253F48u, {this->s()}) + 0x23u)));
                E::startMotion(side != 0u ? 0x2541ACu : 0x254030u, recA, recB, 5u, 0.0f, nb);
                this->call(kInitRender, side != 0u ? 0x2541C8u : 0x25404Cu,
                           {this->s(), word(0x58u), word(side != 0u ? 0x30u : 0x2Fu), word(0u), word(2u), word(0u)});
                this->sound(0x254200u, 1u, static_cast<uint32_t>(static_cast<int16_t>(this->call(fn::kSeBase, 0x2541D8u, {this->s()}))));
                em.timerA() = 1;
                this->nextStepInto(); // [fr] step_ft_s1_v1 0x254210
            }

            void run()
            {
                const auto em = this->em();
                em.emFlags() = em.emFlags() | static_cast<int32_t>(kFlagsArmor);
                switch (em.step())
                {
                case 0:
                    start();
                    [[fallthrough]];
                case 1:
                    if (this->moveMotion(0x25421Cu))
                    {
                        if (em.hp() <= 0)
                        {
                            endDown(0x25426Cu);
                            return;
                        }
                        if (this->call(kStartAim, 0x254284u, {this->s()}) != 0u)
                            return;
                        this->call(kGetUp, 0x254294u, {this->s()});
                    }
                    this->nullSpeeds(0x2542A8u, 0x2542B4u);
                    if ((em.seqFlags() & kSeqFall) != 0u && em.hp() <= 0)
                    {
                        endDown(0x254310u);
                        return;
                    }
                    if ((em.seqFlags() & kSeqCounter) != 0u && em.timerA() != 0 && this->call(kHeld, 0x254364u, {this->s()}) == 0u && em.hp() > 0)
                    {
                        em.timerA() = 0;
                        bool counter = false;
                        if (static_cast<int32_t>(this->call(kGameLevel, 0x254388u, {word(kCoreSave)})) >= 2)
                        {
                            const uint8_t chance = em.counterChance();
                            if (chance == 1u)
                                counter = (this->irand(0x2543C8u) & 1u) != 0u;
                            else if (chance == 2u)
                                counter = this->irand(0x2543DCu) % 3u != 0u;
                        }
                        if (em.hp() <= 0)
                            counter = false;
                        if (counter)
                        {
                            em.hitFlash() = 5.0f;
                            this->setState(1u, static_cast<uint8_t>(kPhaseCounter), 0u, 0u);
                        }
                    }
                    break;
                default:
                    break;
                }
            }
        };

        template <class Env>
        bool flinch(Env &env, R5900Context *ctx)
        {
            Flinch<Env> h(env, ctx, 0x70u);
            if (!h.enter(view::cEm00Layout::size, 0x70u))
                return false;
            h.run();
            return h.leave();
        }

        // ---------------------------------------------------------------------------------------------------------------
        // func_002557F8: the launch. Step 0 starts the launch motion, turns the enemy and picks a spot; step 1 flies the arc (rises
        // while vy > 0, then falls until the floor line is reached); step 2 starts the landing motion; step 3 plays it and turns toward
        // the player until timerA runs out.
        constexpr uint32_t kChkLine = 0x131E10u;       // ChkLine(a, b, out, 0, kind, flags, 0, 0, five more on the stack)
        constexpr uint32_t kReleaseHold = 0x26ECD0u;   // func_0026ECD0(self, 0)
        constexpr uint32_t kHeldCheck = 0x2740D8u;     // func_002740D8(self)
        constexpr uint32_t kFRand1_1 = 0x31D020u;      // fRand1_1(): -1..1 in f0
        constexpr uint32_t kAdjustTheta = 0x1F7D48u;   // Adjust_theta(rot): in f0
        constexpr uint32_t kSolidFlags = 0x262750u;    // func_00262750(self, 4)
        constexpr uint32_t kEffectParts = 0x306900u;   // SetEffectParts(0x58, 2, self, 0, f12..f14 = 0, f15 = 1, -1)
        constexpr uint32_t kPlayer = 0x2DB6B0u;        // Getplayer()

        // kClass2557F8: jump table 0x441390 (and 0x441580: the same groups), emNo 0x205..0x27e; out of range: group 0 (groups by target: 0=0x2558e4, 1=0x2558f4, 2=0x255904, 3=0x255914, 4=0x255924, 5=0x255934, 6=0x255944, 7=0x255954, 8=0x255964, 9=0x255974, 10=0x255984, 11=0x255994)
        constexpr uint8_t kClass2557F8[0x7a] = {7, 7, 7, 7, 8, 3, 3, 3, 3, 3, 2, 2, 2, 0, 0, 0, 0, 0, 0, 3, 0, 11, 11, 11, 11, 11, 8, 9, 9, 9, 10, 7, 11, 2, 0, 0, 0, 0, 0, 11, 11, 11, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 3, 3, 3, 11, 11, 0, 0, 11, 11, 11, 3, 3, 3, 11, 0, 0, 0, 1, 0, 0, 0, 11, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 0, 0, 0, 3, 3, 0, 0, 0, 0, 1};
        // the pack's record offsets of each group: {step 0's pair, step 2's pair}
        constexpr uint32_t kPairOffsets2557F8[12][2][2] = {
            {{0x5D0u, 0x5D4u}, {0x5D8u, 0x5DCu}},     {{0x2BF4u, 0x2BF8u}, {0x2BFCu, 0x2C00u}}, {{0xEC4u, 0xEC8u}, {0xECCu, 0xED0u}},
            {{0xA84u, 0xA88u}, {0xA8Cu, 0xA90u}},     {{0xA84u, 0xA88u}, {0xA8Cu, 0xA90u}},     {{0x3300u, 0x3304u}, {0x3300u, 0x3304u}},
            {{0x3818u, 0x381Cu}, {0x3818u, 0x381Cu}}, {{0x1728u, 0x172Cu}, {0x1730u, 0x1734u}}, {{0x1728u, 0x172Cu}, {0x1730u, 0x1734u}},
            {{0x1D10u, 0x1D14u}, {0x5D8u, 0x5DCu}},   {{0x2D38u, 0x2D3Cu}, {0x2D38u, 0x2D3Cu}}, {{0x12F0u, 0x12F4u}, {0x12F8u, 0x12FCu}}};

        // The jumps and launches share the frame's vectors and the line check.
        template <class Env>
        struct Arc : HitB<Env>
        {
            using E = HitB<Env>;
            using E::E;

            // the frame's vectors: a and b (the position at entry), c and d (the line's hit point)
            static constexpr uint32_t kA = 0x30u, kB = 0x40u, kC = 0x50u, kD = 0x60u;
            static constexpr uint32_t kVy = 0x5C4u; // the vertical speed (home.y)

            // a = b = the position (lqc2 / sqc2), c = (0, 0, 0, 1)
            void enterVectors()
            {
                this->storeVec(this->localAddress(kA), this->loadVec(this->em().pos()));
                this->storeVec(this->localAddress(kB), this->loadVec(this->em().pos()));
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
            }

            // ChkLine(a, b, out, 0, kind, flags, 0, 0, 0, 0, 0, 0, 1): the stack words are the frame's first five slots
            uint32_t chkLine(uint32_t ra, uint32_t out, uint32_t kind, uint32_t flags, bool swapped = false)
            {
                for (const uint32_t o : {0x00u, 0x08u, 0x10u, 0x18u})
                    this->template local<uint32_t>(o) = 0u;
                this->template local<uint32_t>(0x20u) = 1u;
                return this->call(kChkLine, ra,
                                  {word(this->localAddress(swapped ? kB : kA)), word(this->localAddress(swapped ? kA : kB)),
                                   word(this->localAddress(out)), word(0u), word(kind), word(flags), word(0u), word(0u)});
            }
        };

        template <class Env>
        struct Launch : Arc<Env>
        {
            using E = Arc<Env>;
            using E::E;
            using E::kA, E::kB, E::kC, E::kD, E::kVy;
            static constexpr float kGravity = 0.0260000005f; // 0x3CD4FDF4

            // y += vy (the rise) and vy -= g (the fall): the hooks' forms at k > 1 (km_fps60_launch_rise / km_fps60_launch_fall)
            static float rise(float y, float vy, float g) { return rate::k() == 1u ? fadd(y, vy) : y + vy * rate::perUpdate() + g * rate::arcTerm(); } // [fr]
            static float fall(float vy, float g) { return rate::k() == 1u ? fsub(vy, g) : vy - g * rate::perUpdate(); }                     // [fr]

            // the records of the enemy number's group: step 0's pair (which = 0) or step 2's (1)
            void records(uint32_t which, uint32_t &recA, uint32_t &recB) const
            {
                const uint32_t no = static_cast<uint32_t>(this->em().emNo()) - 0x205u;
                const uint32_t group = no < 0x7Au ? kClass2557F8[no] : 0u;
                recA = this->record(kPairOffsets2557F8[group][which][0]);
                recB = this->record(kPairOffsets2557F8[group][which][1]);
            }

            void start()
            {
                const auto em = this->em();
                this->template field<uint32_t>(0x1710u) = 0u;
                this->template field<float>(kVy) = bitsToFloat(0x3E6F9DB2u);
                if (this->call(kHeldCheck, 0x25588Cu, {this->s()}) != 0u)
                    this->template field<uint8_t>(0x17C3u) = (this->irand(0x25589Cu) & 1u) != 0u ? uint8_t{1} : uint8_t{0};
                const uint32_t nb = this->blendFrames(0x2558B4u);
                uint32_t recA, recB;
                records(0u, recA, recB);
                E::startMotion(0x2559BCu, recA, recB, 3u, 0.0f, nb);
                this->sound(0x2559F8u, 1u, static_cast<uint32_t>(static_cast<int16_t>(this->call(fn::kSeBase, 0x2559CCu, {this->s()}) + 4u)));
                this->sound(0x255A1Cu, 0u, 0xF6u);
                em.hitFlash() = 10.0f;
                this->template field<int32_t>(0x16E8u) = static_cast<int32_t>(static_cast<uint32_t>(this->template field<int32_t>(0x16E8u)) + 0x3E7u);
                this->call(kReleaseHold, 0x255A40u, {this->s(), word(0u)});
                em.timerA() = 0;
                const uint32_t hit = this->template field<uint32_t>(0x698u);
                if (hit != 0u)
                {
                    const uint32_t attacker = this->template mem<uint32_t>(hit + 0x34u);
                    if (attacker != 0u)
                    {
                        em.timerA() = 10;
                        const uint32_t from = this->template mem<uint32_t>(attacker + 0xF0u);
                        if (from != this->self + 0x5D0u) // the attacker's position into the goal
                            for (uint32_t k = 0; k < 12u; k += 4u)
                                this->template field<uint32_t>(0x5D0u + k) = this->template mem<uint32_t>(from + k);
                    }
                }
                this->call(kFRand1_1, 0x255A8Cu, {});
                const float turned = fadd(this->template field<float>(0x104u), fmul(this->f0(), bitsToFloat(0x3F060A92u)));
                this->template field<float>(0x104u) = turned;
                this->call(kAdjustTheta, 0x255AB0u, {}, {turned});
                this->template field<float>(0x104u) = this->f0();
                this->nextStepInto(); // [fr] step_ft_s1_v0 0x255ABC
            }

            // the arc: y += vy, vy -= g, then the line from the entry position down (falling) or up (rising)
            void fly()
            {
                const auto em = this->em();
                em.emFlags() = em.emFlags() | 0x10000;
                uint32_t pos = em.pos();
                const float g = kGravity;
                this->template mem<float>(pos + 4u) = rise(this->template mem<float>(pos + 4u), this->template field<float>(kVy), g);
                const float vy = fall(this->template field<float>(kVy), g);
                this->template field<float>(kVy) = vy;
                if (fle(vy, 0.0f))
                {
                    const float a = fadd(this->template local<float>(kA + 4u), 0.5f);
                    this->template local<float>(kA + 4u) = a;
                    this->template local<float>(kB + 4u) = fsub(this->template mem<float>(em.pos() + 4u), 10.0f);
                    if (this->chkLine(0x255B74u, kC, 2u, 0x400u) == 1u)
                    {
                        const float hitY = this->template local<float>(kC + 4u);
                        const float limit = fadd(hitY, bitsToFloat(0x3DCCCCCDu));
                        pos = em.pos();
                        if (fle(this->template mem<float>(pos + 4u), limit))
                        {
                            this->template mem<float>(pos + 4u) = hitY;
                            em.step() = uint8_t{2};
                        }
                    }
                }
                else
                {
                    this->setLocalVec(kD, 0.0f, 0.0f, 0.0f, 1.0f);
                    this->template local<float>(kB + 4u) = fadd(this->template mem<float>(em.pos() + 4u), 10.0f);
                    if (this->chkLine(0x255C10u, kD, 7u, 0u) == 1u)
                    {
                        const float ceiling = fsub(this->template local<float>(kD + 4u), bitsToFloat(0x3FC00000u));
                        pos = em.pos();
                        if (flt(ceiling, this->template mem<float>(pos + 4u)))
                        {
                            this->template mem<float>(pos + 4u) = ceiling;
                            this->template field<float>(kVy) = 0.0f;
                        }
                    }
                }
                em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
                this->moveMotion(0x255C64u);
                this->template field<float>(0x338u) = fmul(em.speedRate(), bitsToFloat(0xBE23D70Au));
                this->nullSpeeds(0x255C88u, 0x255C94u);
                this->call(kSolidFlags, 0x255CA0u, {this->s(), word(4u)});
            }

            void land()
            {
                const auto em = this->em();
                const uint32_t nb = this->blendFrames(0x255CB0u);
                uint32_t recA, recB;
                records(1u, recA, recB);
                E::startMotion(0x255DBCu, recA, recB, 0u, 0.0f, nb);
                this->call(kEffectParts, 0x255DE8u, {word(0x58u), word(2u), this->s(), word(0u), word(0xFFFFFFFFu)}, {0.0f, 0.0f, 0.0f, 1.0f});
                em.timerA() = 10;
                this->nextStepInto(); // [fr] step_ft_s1_v1 0x255DF8
            }

            // false: the call is over (the original returns)
            bool wait()
            {
                const auto em = this->em();
                if (this->moveMotion(0x255E04u))
                {
                    if (this->call(kStartAim, 0x255E14u, {this->s()}) != 0u)
                        return false;
                    this->call(kRecover, 0x255E24u, {this->s()});
                }
                this->nullSpeeds(0x255E38u, 0x255E44u);
                const uint32_t player = this->call(kPlayer, 0x255E4Cu, {});
                this->turnTo(0x255E6Cu, this->template mem<uint32_t>(player + 0xF0u), bitsToFloat(0x3E490FDBu));
                const int32_t n = static_cast<int32_t>(this->exactLoad(view::cEm00Layout::timerA)); // [fr] em_cd_s1_5f0
                if (n != 0)
                {
                    em.timerA() = static_cast<int32_t>(static_cast<uint32_t>(n) - 1u);
                    return true;
                }
                if (this->call(kStartAim, 0x255E88u, {this->s()}) != 0u)
                    return false;
                this->call(kSeqCallback, 0x255E98u, {this->s()});
                return true;
            }

            void run()
            {
                const auto em = this->em();
                this->enterVectors();
                em.emFlags() = em.emFlags() | 0x1000;
                switch (em.step())
                {
                case 0:
                    start();
                    fly();
                    break;
                case 1:
                    fly();
                    break;
                case 2:
                    land();
                    wait();
                    break;
                case 3:
                    wait();
                    break;
                default:
                    break;
                }
            }
        };

        template <class Env>
        bool launch(Env &env, R5900Context *ctx)
        {
            Launch<Env> h(env, ctx, 0xB0u);
            if (!h.enter(view::cEm00Layout::size, 0xB0u))
                return false;
            h.run();
            return h.leave();
        }

        // ---------------------------------------------------------------------------------------------------------------
        // cEm00_stepLeapAndLand (0x255EB0): the jump. Step 0 starts the jump motion and the turn toward the attacker, step 1 flies
        // (gravity, the floor line) until the motion has ended and the floor is reached, step 2 starts the fall motion with a speed
        // by the enemy number, step 3 falls until the floor line is hit, then the next state is picked by the game level.
        constexpr uint32_t kPad = 0x747A2Cu;     // D_00747A2C: the pad (+0x10 buttons, +0x24 a code)
        constexpr uint32_t kFlagLow = 0x5CB010u; // D_005CB010

        // kRelease255EB0 is kRelease253DE8 (jump table 0x441770, the same groups)
        // kStart255EB0: jump table 0x441840, emNo 0x205..0x279; out of range: group 0 (groups by target: 0=0x256010, 1=0x256024, 2=0x256038, 3=0x25604c, 4=0x2560a8, 5=0x2560bc, 6=0x2560d0, 7=0x2560e4, 8=0x2560f8, 9=0x25610c, 10=0x256120, 11=0x256134)
        constexpr uint8_t kStart255EB0[0x75] = {7, 7, 7, 7, 8, 2, 2, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0, 0, 0, 2, 0, 11, 11, 11, 11, 11, 8, 9, 9, 9, 10, 7, 11, 1, 0, 0, 0, 0, 0, 11, 11, 11, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 2, 2, 2, 11, 11, 0, 0, 11, 11, 11, 2, 3, 3, 11, 0, 0, 0, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 2, 2};
        // kSpeed255EB0: jump table 0x441a20, emNo 0x20a..0x279; out of range: group 3 (groups by target: 0=0x2563cc, 1=0x2563e0, 2=0x256428, 3=0x256454)
        constexpr uint8_t kSpeed255EB0[0x70] = {2, 2, 2, 2, 2, 0, 0, 0, 3, 3, 3, 3, 3, 3, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 0, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 2, 1, 1, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2, 3, 3, 3, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 0, 0, 0, 0, 0, 3, 3, 3, 2, 2};
        // kFall255EB0: jump table 0x441be0, emNo 0x205..0x279; out of range: group 0 (groups by target: 0=0x25648c, 1=0x25649c, 2=0x2564ac, 3=0x2564bc, 4=0x2564cc, 5=0x2564dc, 6=0x2564ec, 7=0x2564fc, 8=0x25650c, 9=0x25651c, 10=0x25652c)
        constexpr uint8_t kFall255EB0[0x75] = {6, 6, 6, 6, 7, 2, 2, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0, 0, 0, 2, 0, 10, 10, 10, 10, 10, 7, 8, 8, 8, 9, 6, 10, 1, 0, 0, 0, 0, 0, 10, 10, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 2, 2, 2, 10, 10, 0, 0, 10, 10, 10, 2, 2, 2, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 2, 2};
        // kLand255EB0: jump table 0x441dc0, emNo 0x20a..0x279; out of range: group 1 (groups by target: 0=0x256708, 1=0x256838)
        constexpr uint8_t kLand255EB0[0x70] = {0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0};
        // the pack's record offsets of each group: step 0's pair (kStart255EB0), step 2's pair (kFall255EB0)
        constexpr uint32_t kStartOffsets255EB0[12][2] = {{0x628u, 0x62Cu},   {0xF74u, 0xF78u},   {0xB4Cu, 0xB50u},   {0xB4Cu, 0xB50u},
                                                         {0xB4Cu, 0xB50u},   {0x326Cu, 0x3270u}, {0x3818u, 0x381Cu}, {0x17C0u, 0x17C4u},
                                                         {0x17C0u, 0x17C4u}, {0x628u, 0x62Cu},   {0x2E34u, 0x2E38u}, {0x13A0u, 0x13A4u}};
        constexpr uint32_t kFallOffsets255EB0[11][2] = {{0x630u, 0x634u},   {0xF7Cu, 0xF80u},   {0xB54u, 0xB58u},   {0xB54u, 0xB58u},
                                                        {0x326Cu, 0x3270u}, {0x3818u, 0x381Cu}, {0x17C8u, 0x17CCu}, {0x17C8u, 0x17CCu},
                                                        {0x630u, 0x634u},   {0x2EA4u, 0x2EA8u}, {0x13A8u, 0x13ACu}};

        template <class Env>
        struct Leap : Arc<Env>
        {
            using E = Arc<Env>;
            using E::E;
            using E::kA, E::kB, E::kC, E::kD, E::kVy;

            // vy = after; at k > 1 the y step is corrected to the 30 FPS arc (km_fps60_air_step_f2_s2 / _f0_s2 on the vy store)
            void storeVy(float after)
            {
                const auto em = this->em();
                if (rate::k() == 1u)
                {
                    this->template field<float>(kVy) = after;
                    return;
                }
                const float before = this->template field<float>(kVy); // [fr]
                const float rate = em.speedRate();
                this->template field<float>(kVy) = after;
                const uint32_t pos = em.pos();
                if (pos != 0u)
                {
                    float y = this->template mem<float>(pos + 4u);
                    y += (before - after) * rate * (rate::updates() - 1.0f) * 0.5f; // x (k - 1) / 2
                    this->template mem<float>(pos + 4u) = y;
                }
            }

            // timerA counts down; while it runs the enemy turns toward its goal (posB)
            void countdownTurn(uint32_t raTurn)
            {
                const auto em = this->em();
                const int32_t n = static_cast<int32_t>(this->exactLoad(view::cEm00Layout::timerA)); // [fr] em_cd_s2_5f0
                if (n != 0)
                {
                    em.timerA() = static_cast<int32_t>(static_cast<uint32_t>(n) - 1u);
                    this->turnTo(raTurn, this->self + 0x5D0u, bitsToFloat(0x3EC90FDBu));
                }
            }

            // step 0
            void start()
            {
                const auto em = this->em();
                if (this->template field<uint32_t>(0x6ECu) != 0u)
                {
                    const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x227u;
                    if ((no < 0x34u ? kRelease253DE8[no] : 0u) == 0u && (this->irand(0x255F80u) & 3u) == 0u)
                        this->call(kRelease6EC, 0x255F94u, {this->s()});
                }
                this->template field<float>(kVy) = bitsToFloat(0xBEC7AE15u);
                this->template field<uint32_t>(0x1710u) = 0u;
                if (this->call(kHeldCheck, 0x255FB0u, {this->s()}) != 0u)
                    this->template field<uint8_t>(0x17C3u) = (this->irand(0x255FC0u) & 1u) != 0u ? uint8_t{1} : uint8_t{0};
                const uint32_t nb = this->blendFrames(0x255FE0u);
                const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x205u;
                const uint32_t group = no < 0x75u ? kStart255EB0[no] : 0u;
                const uint32_t recA = this->record(kStartOffsets255EB0[group][0]), recB = this->record(kStartOffsets255EB0[group][1]);
                if (group == 3u)
                    this->sound(0x2560A0u, 1u, static_cast<uint32_t>(static_cast<int16_t>(this->call(fn::kSeBase, 0x256074u, {this->s()}) + 0x23u)));
                E::startMotion(0x256170u, recA, recB, 3u, 0.0f, nb);
                this->sound(0x2561A0u, 1u, static_cast<uint32_t>(static_cast<int16_t>(this->call(fn::kSeBase, 0x256178u, {this->s()}))));
                em.timerA() = 0;
                const uint32_t hit = this->template field<uint32_t>(0x698u);
                if (hit != 0u)
                {
                    const uint32_t attacker = this->template mem<uint32_t>(hit + 0x34u);
                    if (attacker != 0u)
                    {
                        em.timerA() = 10;
                        const uint32_t from = this->template mem<uint32_t>(attacker + 0xF0u);
                        if (from != this->self + 0x5D0u) // the attacker's position into the goal
                            for (uint32_t k = 0; k < 12u; k += 4u)
                                this->template field<uint32_t>(0x5D0u + k) = this->template mem<uint32_t>(from + k);
                    }
                }
                em.timerB() = 0;
                this->nextStepInto(); // [fr] step_ft_s2_v0 0x2561F0
            }

            // step 1: the rise with the gravity of 0.013 a frame, until the floor (timerB bit 2) and the motion's end (bit 1)
            void rise()
            {
                const auto em = this->em();
                countdownTurn(0x256224u);
                const float vy1 = this->template field<float>(kVy);
                const float rate1 = em.speedRate();
                uint32_t pos = em.pos();
                this->template mem<float>(pos + 4u) = fadd(this->template mem<float>(pos + 4u), fmul(vy1, rate1));
                const float rate2 = em.speedRate();
                const float a = fadd(this->template local<float>(kA + 4u), bitsToFloat(0x3F000000u));
                const float vy2 = this->template field<float>(kVy);
                const float drop = fmul(rate2, bitsToFloat(0x3C54FDF4u));
                pos = em.pos();
                this->template local<float>(kA + 4u) = a;
                storeVy(fsub(vy2, drop));
                this->template local<float>(kB + 4u) = fsub(this->template mem<float>(pos + 4u), bitsToFloat(0x41200000u));
                if (this->chkLine(0x2562C8u, kC, 2u, 0x400u) == 1u)
                {
                    const float hitY = this->template local<float>(kC + 4u);
                    const float limit = fadd(hitY, bitsToFloat(0x3C23D70Au));
                    pos = em.pos();
                    if (fle(this->template mem<float>(pos + 4u), limit))
                    {
                        this->template mem<float>(pos + 4u) = hitY;
                        em.timerB() = em.timerB() | 2;
                    }
                }
                em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
                if (this->moveMotion(0x256320u))
                    em.timerB() = em.timerB() | 1;
                this->nullSpeeds(0x256348u, 0x256354u);
                if (em.timerB() == 3)
                    this->nextStep();
            }

            // step 2: the fall's start speed by the enemy number, then its motion
            void crest()
            {
                const auto em = this->em();
                this->template field<uint32_t>(0x1710u) = 0u;
                this->template field<float>(kVy) = em.stepArg() != 0u ? bitsToFloat(0x3E54FDF4u) : bitsToFloat(0x3E1FBE77u);
                const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x20Au;
                const uint32_t speed = no < 0x70u ? kSpeed255EB0[no] : 3u;
                if (speed == 0u)
                    this->template field<float>(kVy) = fmul(this->template field<float>(kVy), bitsToFloat(0x3F8CCCCDu));
                else if (speed == 1u || speed == 2u)
                {
                    if (speed == 1u)
                    {
                        const uint32_t buttons = this->template mem<uint32_t>(kPad + 0x10u);
                        if ((buttons & 0x8000u) != 0u || (buttons & 0x4000u) != 0u)
                            if (this->template mem<uint16_t>(kPad + 0x24u) == 0x45u)
                                this->template field<float>(kVy) = bitsToFloat(0x3DDFA440u);
                    }
                    if (this->template mem<uint8_t>(kFlagLow) == 0u)
                        this->template field<float>(kVy) = fmul(this->template field<float>(kVy), bitsToFloat(0x3F4CCCCDu));
                }
                const uint32_t nb = this->blendFrames(0x25645Cu);
                const uint32_t group = [&] {
                    const uint32_t n = static_cast<uint32_t>(em.emNo()) - 0x205u;
                    return n < 0x75u ? kFall255EB0[n] : 0u;
                }();
                const uint32_t recA = this->record(kFallOffsets255EB0[group][0]), recB = this->record(kFallOffsets255EB0[group][1]);
                E::startMotion(0x256560u, recA, recB, 0u, 0.0f, nb);
                this->nextStepInto(); // [fr] step_ft_s2_v0 0x256568
            }

            // after landing: at the higher game levels the enemy may jump again (phase 8 step 4)
            void landed()
            {
                const auto em = this->em();
                this->setState(1u, 8u, 2u, 0u);
                const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x20Au;
                if ((no < 0x70u ? kLand255EB0[no] : 1u) != 0u)
                    return;
                const int32_t level = static_cast<int32_t>(this->call(kGameLevel, 0x256714u, {word(kCoreSave)}));
                bool again;
                if (level < 5)
                    again = level >= 2 && this->irand(0x256750u) % 3u == 0u;
                else
                    again = level == 5;
                if (again && em.hp() > 0 && this->call(kHeld, 0x256780u, {this->s()}) == 0u)
                    this->setState(1u, 8u, 4u, 0u);
            }

            // step 3: the fall; the floor line from the entry position down while vy <= 0, a ceiling line up while it is rising
            void fall()
            {
                const auto em = this->em();
                countdownTurn(0x25659Cu);
                if ((em.seqFlags() & 4u) != 0u)
                {
                    const float rate1 = em.speedRate();
                    const float vy1 = this->template field<float>(kVy);
                    uint32_t pos = em.pos();
                    this->template mem<float>(pos + 4u) = fadd(this->template mem<float>(pos + 4u), fmul(vy1, rate1));
                    const float vy2 = this->template field<float>(kVy);
                    const float rate2 = em.speedRate();
                    const float g = fle(vy2, 0.0f) ? bitsToFloat(0x3BFF9725u) : bitsToFloat(0x3C54FDF4u);
                    storeVy(fsub(vy2, fmul(rate2, g)));
                    if (fle(this->template field<float>(kVy), 0.0f))
                    {
                        this->template local<float>(kA + 4u) = fadd(this->template local<float>(kA + 4u), bitsToFloat(0x3F000000u));
                        pos = em.pos();
                        this->template local<float>(kB + 4u) = fsub(this->template mem<float>(pos + 4u), bitsToFloat(0x41200000u));
                        if (this->chkLine(0x256690u, kC, 2u, 0x400u) == 1u)
                        {
                            const float hitY = this->template local<float>(kC + 4u);
                            const float limit = fadd(hitY, bitsToFloat(0x3C23D70Au));
                            pos = em.pos();
                            if (fle(this->template mem<float>(pos + 4u), limit))
                            {
                                this->template mem<float>(pos + 4u) = hitY;
                                landed();
                            }
                        }
                    }
                    else
                    {
                        this->setLocalVec(kD, 0.0f, 0.0f, 0.0f, 1.0f);
                        pos = em.pos();
                        this->template local<float>(kB + 4u) = fadd(this->template mem<float>(pos + 4u), bitsToFloat(0x41200000u));
                        if (this->chkLine(0x256800u, kD, 7u, 0u) == 1u)
                        {
                            const float ceiling = fsub(this->template local<float>(kD + 4u), bitsToFloat(0x3FC00000u));
                            pos = em.pos();
                            if (flt(ceiling, this->template mem<float>(pos + 4u)))
                            {
                                this->template mem<float>(pos + 4u) = ceiling;
                                this->template field<float>(kVy) = 0.0f;
                            }
                        }
                    }
                }
                em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
                this->moveMotion(0x256854u);
                this->nullSpeeds(0x256860u, 0x25686Cu);
            }

            void run()
            {
                const auto em = this->em();
                this->enterVectors();
                em.emFlags() = em.emFlags() | 0x10000;
                switch (em.step())
                {
                case 0:
                    start();
                    rise();
                    break;
                case 1:
                    rise();
                    break;
                case 2:
                    crest();
                    fall();
                    break;
                case 3:
                    fall();
                    break;
                default:
                    break;
                }
            }
        };

        template <class Env>
        bool leap(Env &env, R5900Context *ctx)
        {
            Leap<Env> h(env, ctx, 0xF0u);
            if (!h.enter(view::cEm00Layout::size, 0xF0u))
                return false;
            h.run();
            return h.leave();
        }

        // ---------------------------------------------------------------------------------------------------------------
        // func_00252070: the blown-away enemy. Step 0 turns him around, picks the motion by the enemy number (a random pair),
        // starts it with the sounds and the throw vector; step 1 flies the body along that vector until timerA is out, then
        // hands over; steps 2 and 3 slide it back to where it started over 30 (60 at 60 FPS) updates.
        constexpr uint32_t kTurnDest = 0x2DA038u;    // Turn_dest(from pos, f12 rot, to pos, f13 step): the turn needed, in f0
        constexpr uint32_t kSetEffectPos = 0x306838u; // SetEffectPos(effect, kind, 0, pos, f12 = 1, -1)
        constexpr uint32_t kSubSet = 0x27DCB8u;      // Obj0000_Set_Bytes_2F4_2F7_2F5_2F6_27DCB8(sub, n)
        constexpr uint32_t kAnimForward = 0x27EA50u; // ForwardAnimParamPairByIndex_27EA50(0x744, n)
        constexpr uint32_t kBodyHeld = 0x273D30u;    // func_00273D30(self)
        constexpr uint32_t kBodyDown = 0x273630u;    // func_00273630(self)
        constexpr uint32_t kDeadFlag = 0x28FB38u;    // cEmBase_checkDeadFlag(self)
        constexpr uint32_t kAddKill = 0x1FBE40u;     // cCoreSave_addKillEmNum(&D_00569B70)
        constexpr uint32_t kKillMark = 0x28FB08u;    // func_0028FB08(self)

        // kClass252070: jump table 0x43fcd0, emNo 0x205..0x27e; out of range: group 0 (groups by target: 0=0x2521f4, 1=0x252284, 2=0x2522e4, 3=0x252344, 4=0x2523d4, 5=0x252464, 6=0x2524c4, 7=0x252584, 8=0x25263c, 9=0x25269c, 10=0x2526fc, 11=0x25278c, 12=0x25281c, 13=0x2528ac)
        constexpr uint8_t kClass252070[0x7a] = {8, 8, 8, 8, 9, 4, 4, 4, 4, 4, 3, 3, 3, 0, 0, 1, 1, 0, 0, 4, 0, 12, 12, 12, 12, 12, 9, 10, 10, 10, 11, 8, 12, 3, 0, 0, 0, 0, 0, 12, 12, 12, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 4, 4, 4, 12, 12, 0, 0, 12, 12, 12, 4, 4, 4, 12, 0, 0, 0, 2, 0, 0, 0, 12, 0, 0, 0, 0, 0, 5, 0, 0, 0, 6, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 3, 3, 3, 13, 13, 0, 4, 4, 0, 0, 0, 0, 0};
        // Each group: irand()'s return address and its modulus (3 or 5), the pack's record pairs by the result. Group 7 (0x265) picks
        // by hand (below); the pairs of group 6 (0x264) also start the sub object's motion with the result.
        struct BlowGroup
        {
            uint32_t raIrand, mod;
            uint32_t pairs[5][2];
        };
        constexpr BlowGroup kBlowGroups[14] = {
            {0x2521FCu, 5u, {{0x310u, 0x314u}, {0x318u, 0x31Cu}, {0x320u, 0x324u}, {0x328u, 0x32Cu}, {0x330u, 0x334u}}},              // 0 (default, 0x27E)
            {0x25228Cu, 3u, {{0x1B68u, 0x1B6Cu}, {0x1B70u, 0x1B74u}, {0x1B78u, 0x1B7Cu}}},                                           // 1: 0x214, 0x215
            {0x2522ECu, 3u, {{0x2C04u, 0x2C08u}, {0x2C0Cu, 0x2C10u}, {0x2C14u, 0x2C18u}}},                                           // 2: 0x256
            {0x25234Cu, 5u, {{0xED4u, 0xED8u}, {0xEDCu, 0xEE0u}, {0xEE4u, 0xEE8u}, {0xEECu, 0xEF0u}, {0xEF4u, 0xEF8u}}},              // 3
            {0x2523DCu, 5u, {{0xA94u, 0xA98u}, {0xA9Cu, 0xAA0u}, {0xAA4u, 0xAA8u}, {0xAACu, 0xAB0u}, {0xAB4u, 0xAB8u}}},              // 4
            {0x25246Cu, 3u, {{0x318Cu, 0x3190u}, {0x3194u, 0x3198u}, {0x3194u, 0x31A0u}}},                                           // 5: 0x260
            {0x2524CCu, 3u, {{0x3368u, 0x336Cu}, {0x3370u, 0x3374u}, {0x3378u, 0x337Cu}}},                                           // 6: 0x264
            {0u, 0u, {}},                                                                                                              // 7: 0x265
            {0x252644u, 3u, {{0x1738u, 0x173Cu}, {0x1740u, 0x1744u}, {0x1748u, 0x174Cu}}},                                           // 8
            {0x2526A4u, 3u, {{0x1738u, 0x173Cu}, {0x1740u, 0x1744u}, {0x1748u, 0x174Cu}}},                                           // 9: 0x209, 0x21F
            {0x252704u, 5u, {{0x1D18u, 0x1D1Cu}, {0x1D20u, 0x1D24u}, {0x1D28u, 0x1D2Cu}, {0x1D30u, 0x1D34u}, {0x1D38u, 0x1D3Cu}}},    // 10
            {0x252794u, 5u, {{0x2EBCu, 0x2EC0u}, {0x2EBCu, 0x2EC0u}, {0x2EBCu, 0x2EC0u}, {0x2EBCu, 0x2EC0u}, {0x2EBCu, 0x2EC0u}}},    // 11: 0x223
            {0x252824u, 5u, {{0x1300u, 0x1304u}, {0x1308u, 0x130Cu}, {0x1310u, 0x1314u}, {0x1318u, 0x131Cu}, {0x1320u, 0x1324u}}},    // 12
            {0x2528B4u, 3u, {{0x23C0u, 0x23C4u}, {0x23C8u, 0x23CCu}, {0x23D0u, 0x23D4u}}}};                                          // 13: 0x275, 0x276
        constexpr uint32_t kSubSetRa[3] = {0x252524u, 0x252550u, 0x25257Cu}; // group 6's sub object calls
        constexpr uint32_t kHeldPair[2] = {0x3790u, 0x3798u};                // group 7 with emFlags2 & 0x20000000

        template <class Env>
        struct Blow : Arc<Env>
        {
            using E = Arc<Env>;
            using E::E;
            using E::kA, E::kB, E::kC;

            static __m128 mask() { return _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)); }
            // v.xyz = v.xyz * k, w kept (vmulx.xyz)
            static __m128 mulXyz(__m128 v, float k) { return PS2_VBLEND(v, PS2_VMUL(v, _mm_set1_ps(k)), mask()); }
            // a.xyz - b.xyz, a.w kept (vsub.xyz)
            static __m128 subXyz(__m128 a, __m128 b) { return PS2_VBLEND(a, PS2_VSUB(a, b), mask()); }
            // dst.xyz = the three words at `from` (cVec_copy3: raw bits, w kept)
            void copy3(uint32_t dst, uint32_t from) const
            {
                for (uint32_t k = 0; k < 12u; k += 4u)
                    this->template mem<uint32_t>(dst + k) = this->template mem<uint32_t>(from + k);
            }
            void zeroFrame(uint32_t offset) const { this->setLocalVec(offset, 0.0f, 0.0f, 0.0f, 1.0f); }
            void effectPos(uint32_t ra, uint32_t effect, uint32_t kind, uint32_t at) { this->call(kSetEffectPos, ra, {word(effect), word(kind), word(0u), word(at), word(0xFFFFFFFFu)}, {1.0f}); }

            // the record pair of the group (and what the group's pick starts besides)
            void pickMotion(uint32_t &recA, uint32_t &recB)
            {
                const auto em = this->em();
                const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x205u;
                const uint32_t group = no < 0x7Au ? kClass252070[no] : 0u;
                uint32_t a, b;
                if (group == 7u)
                {
                    if ((em.emFlags2() & 0x20000000u) != 0u)
                    {
                        const uint32_t i = (this->irand(0x2525A0u) & 1u) == 1u ? 1u : 0u;
                        a = kHeldPair[i], b = kHeldPair[i] + 4u;
                    }
                    else
                    {
                        const bool odd = (this->irand(0x2525D8u) & 1u) != 0u;
                        const uint32_t anim = this->template field<uint32_t>(0x744u);
                        a = odd ? 0x3780u : 0x3788u, b = a + 4u;
                        recA = this->record(a), recB = this->record(b);
                        if (anim != 0)
                            this->call(kAnimForward, odd ? 0x252608u : 0x252634u, {word(anim), word(odd ? 0x30u : 0x31u)});
                        return;
                    }
                }
                else
                {
                    const BlowGroup &g = kBlowGroups[group];
                    const uint32_t r = this->irand(g.raIrand) % g.mod;
                    a = g.pairs[r][0], b = g.pairs[r][1];
                    if (group == 6u)
                    {
                        const uint32_t sub = static_cast<uint32_t>(em.subA());
                        recA = this->record(a), recB = this->record(b);
                        if (sub != 0u)
                            this->call(kSubSet, kSubSetRa[r], {word(sub), word(r)});
                        return;
                    }
                }
                recA = this->record(a), recB = this->record(b);
            }

            void start()
            {
                const auto em = this->em();
                this->call(kRelease6EC, 0x2520F4u, {this->s()});
                const uint32_t hit = this->template field<uint32_t>(0x698u);
                this->template field<uint32_t>(0x1710u) = 0u;
                if (hit != 0u)
                {
                    const uint32_t tgt = this->template mem<uint32_t>(hit + 0x34u);
                    em.stepArg() = uint8_t{0};
                    if (tgt != 0u)
                    {
                        const float pi = bitsToFloat(0x40490FDBu);
                        this->call(kTurnDest, 0x25212Cu, {word(em.pos()), word(this->template mem<uint32_t>(tgt + 0xF0u))}, {this->template field<float>(0x104u), pi});
                        float d = this->f0();
                        if (flt(d, 0.0f))
                            d = -d;
                        if (this->call(kPlayer, 0x25214Cu, {}) == tgt)
                        {
                            const uint32_t player = this->call(kPlayer, 0x25215Cu, {});
                            this->call(kAdjustTheta, 0x252168u, {}, {fadd(this->template mem<float>(player + 0x104u), pi)});
                            this->template field<float>(0x104u) = this->f0();
                        }
                        else
                            this->call(fn::kSetTgtTurn, 0x25217Cu, {this->s(), word(this->template mem<uint32_t>(tgt + 0xF0u))}, {pi});
                        if (flt(bitsToFloat(0x3FC90FDBu), d))
                        {
                            const float yaw = this->template field<float>(0x104u);
                            em.stepArg() = uint8_t{1};
                            this->call(kAdjustTheta, 0x2521B8u, {}, {fadd(yaw, pi)});
                            this->template field<float>(0x104u) = this->f0();
                        }
                    }
                }
                const uint32_t nb = this->blendFrames(0x2521C4u);
                uint32_t recA, recB;
                pickMotion(recA, recB);
                E::startMotion(0x252934u, recA, recB, 5u, 0.0f, nb);
                const float z = em.stepArg() != 0u ? bitsToFloat(0x3FC00000u) : bitsToFloat(0xBFC00000u);
                this->template field<float>(0x5C4u) = 0.0f;
                this->template field<float>(0x5C8u) = z;
                this->template field<float>(0x5CCu) = bitsToFloat(0x3F800000u);
                this->template field<float>(0x5C0u) = 0.0f;
                em.timerB() = 0;
                this->template field<float>(0x5C4u) = bitsToFloat(0x3F400000u);
                em.timerA() = 0x28;
                this->sound(0x2529BCu, 1u, static_cast<uint32_t>(static_cast<int16_t>(this->call(fn::kSeBase, 0x252990u, {this->s()}) + 0xCu)));
                const int32_t no = em.emNo();
                const bool crash = no == 0x226 || (no >= 0x20F && no < 0x212) || (no >= 0x270 && no < 0x275);
                if (!crash)
                {
                    this->sound(0x252A28u, 0u, 0x2Bu);
                    this->sound(0x252A4Cu, 0u, 0x2Eu);
                }
                else
                    this->sound(0x252A78u, 1u, 0x1Eu);
                this->call(kInitRender, 0x252A94u, {this->s(), word(0x58u), word(8u), word(0u), word(2u), word(0u)});
                const uint32_t from = em.pos();
                if (from != this->self + 0x5D0u)
                    copy3(this->self + 0x5D0u, from);
                if (em.hp() <= 0 && (em.emFlags2() & 0x1000u) == 0u)
                {
                    this->call(kBodyHeld, 0x252AE0u, {this->s()});
                    if (em.emNo() != 0x21F || (em.emFlags2() & 0x100000u) == 0u)
                    {
                        this->call(kBodyDown, 0x252B08u, {this->s()});
                        if (this->call(kDeadFlag, 0x252B10u, {this->s()}) == 0u && em.entryNo() != 0xFFu)
                        {
                            this->call(kAddKill, 0x252B30u, {word(kCoreSave)});
                            this->call(kKillMark, 0x252B38u, {this->s()});
                        }
                    }
                }
                this->nextStepInto(); // [fr] step_ft_s2_v0 0x252B40
            }

            // the line check from the old position (posA) to the body, with the effect where it hits
            void groundCheck(bool swapped, uint32_t raLine, uint32_t raEffect)
            {
                const auto em = this->em();
                zeroFrame(kA);
                zeroFrame(kB);
                zeroFrame(kC);
                copy3(this->localAddress(kA), this->self + 0x490u);
                copy3(this->localAddress(kB), em.pos());
                this->template local<float>(kA + 4u) = fadd(this->template local<float>(kA + 4u), 1.0f);
                this->template local<float>(kB + 4u) = fadd(this->template local<float>(kB + 4u), 1.0f);
                if (this->chkLine(raLine, kC, 7u, 0x1A4u, swapped) == 1u)
                    effectPos(raEffect, 0u, 0x10u, this->localAddress(kC));
            }

            // step 1: the body flies along the throw vector (home x speedRate) until timerA is out
            void fly()
            {
                const auto em = this->em();
                em.emFlags() = em.emFlags() | 0x10000;
                this->moveMotion(0x252B5Cu);
                const float rate = em.speedRate();
                this->storeVec(this->localAddress(kB), this->loadVec(this->self + 0x5C0u));
                this->storeVec(this->localAddress(kB), mulXyz(this->loadVec(this->localAddress(kB)), rate));
                this->storeVec(this->localAddress(kA), this->loadVec(this->localAddress(kB)));
                copy3(this->self + 0x330u, this->localAddress(kA));
                this->nullSpeeds(0x252BC8u, 0x252BD4u);
                const int32_t t = em.timerA();
                const int32_t left = this->held() ? t : static_cast<int32_t>(static_cast<uint32_t>(t) - 1u); // [fr] countdown_self 0x252BD8
                em.timerA() = left;
                if (left <= 0)
                {
                    zeroFrame(kA);
                    copy3(this->localAddress(kA), em.pos());
                    this->template local<float>(kA + 4u) = fadd(this->template local<float>(kA + 4u), 1.0f);
                    effectPos(0x252C34u, 0x58u, 9u, this->localAddress(kA));
                    this->template field<uint32_t>(0x24Cu) = 0u;
                    this->sound(0x252C64u, 0u, 0x2Cu);
                    this->sound(0x252C88u, 0u, 0x35u);
                    this->sound(0x252CACu, 0u, 0xDAu);
                    if ((static_cast<uint32_t>(em.flags1644()) & kFlagsDying) != 0u || em.hp() > 0 || (em.emFlags2() & 0x1000u) != 0u)
                    {
                        this->nextStep();
                        return;
                    }
                    this->setState(2u, 2u, 0u, 1u);
                }
                groundCheck(false, 0x252DB4u, 0x252DD4u);
                em.hitFlash() = 3.0f;
                this->call(kSolidFlags, 0x252DECu, {this->s(), word(1u)});
            }

            // step 2: the throw vector back to where the body started, over `timer` updates
            void crest()
            {
                const auto em = this->em();
                this->template field<float>(0x600u) = rate::perFrame(0x41F00000u, 0x42700000u, rate::Per::Mul); // [fr] const 0x252DF4 (lui 0x4270 at 60)
                zeroFrame(kB);
                this->storeVec(this->localAddress(kB), subXyz(this->loadVec(this->self + 0x5D0u), this->loadVec(em.pos())));
                this->storeVec(this->localAddress(kA), this->loadVec(this->localAddress(kB)));
                copy3(this->self + 0x5E0u, this->localAddress(kA));
                const float k = FPU_DIV_S(1.0f, this->template field<float>(0x600u));
                this->storeVec(this->self + 0x5E0u, mulXyz(this->loadVec(this->self + 0x5E0u), k));
                this->nextStepInto(); // [fr] step_ft_s2_v0 0x252E7C
            }

            void slide()
            {
                const auto em = this->em();
                em.emFlags() = em.emFlags() | 0x20000 | 0x10000;
                em.hitFlash() = 3.0f;
                this->addXyz(em.pos(), this->self + 0x5E0u);
                groundCheck(true, 0x252F70u, 0x252F94u);
                const float timer = fsub(this->template field<float>(0x600u), 1.0f);
                this->template field<float>(0x600u) = timer;
                if (fle(timer, 0.0f))
                {
                    const int32_t no = em.emNo();
                    if (em.hp() <= 0 && (no == 0x260 || no == 0x264 || no == 0x265))
                    {
                        this->setState(2u, 0u, 0u, 0u);
                        return;
                    }
                    this->setState(1u, 8u, 2u, 0u);
                }
            }

            void run()
            {
                const auto em = this->em();
                em.emFlags() = em.emFlags() | 0x21020;
                switch (em.step())
                {
                case 0:
                    start();
                    fly();
                    break;
                case 1:
                    fly();
                    break;
                case 2:
                    crest();
                    slide();
                    break;
                case 3:
                    slide();
                    break;
                default:
                    break;
                }
            }
        };

        template <class Env>
        bool blow(Env &env, R5900Context *ctx)
        {
            Blow<Env> h(env, ctx, 0xD0u);
            if (!h.enter(view::cEm00Layout::size, 0xD0u))
                return false;
            h.run();
            return h.leave();
        }

        template <class Env>
        bool drop(Env &env, R5900Context *ctx)
        {
            Drop<Env> h(env, ctx, 0x70u);
            if (!h.enter(view::cEm00Layout::size, 0x70u))
                return false;
            h.run();
            return h.leave();
        }

        template <class Env>
        bool wait(Env &env, R5900Context *ctx)
        {
            Wait<Env> h(env, ctx, 0x30u);
            if (!h.enter(view::cEm00Layout::size, 0x30u))
                return false;
            h.run();
            return h.leave();
        }
    }

    // Family "em_hits": the hit reactions' step handlers (KAMITE_NATIVE_OFF=em_hits: the recompiled functions with their hooks).
    void registerHitBNatives()
    {
        kamite::native::registerFunction(handlerNative("func_00257560", 0x257560u, 0x3E8u, "em_hits", true,
                                                       &guest::onFiber<&drop<RealEnv>>, &drop<ShadowEnv>));
        kamite::native::registerFunction(handlerNative("func_00257E90", 0x257E90u, 0x228u, "em_hits", true,
                                                       &guest::onFiber<&wait<RealEnv>>, &wait<ShadowEnv>));
        kamite::native::registerFunction(handlerNative("func_00252070", 0x252070u, 0xFD8u, "em_hits", true,
                                                       &guest::onFiber<&blow<RealEnv>>, &blow<ShadowEnv>));
        kamite::native::registerFunction(handlerNative("cEm00_stepLeapAndLand", 0x255EB0u, 0x9E8u, "em_hits", true,
                                                       &guest::onFiber<&leap<RealEnv>>, &leap<ShadowEnv>));
        kamite::native::registerFunction(handlerNative("func_002557F8", 0x2557F8u, 0x6B8u, "em_hits", true,
                                                       &guest::onFiber<&launch<RealEnv>>, &launch<ShadowEnv>));
        kamite::native::registerFunction(handlerNative("func_00253DE8", 0x253DE8u, 0x668u, "em_hits", true,
                                                       &guest::onFiber<&flinch<RealEnv>>, &flinch<ShadowEnv>));
        kamite::native::registerFunction(handlerNative("func_00257948", 0x257948u, 0x548u, "em_hits", true,
                                                       &guest::onFiber<&recover<RealEnv>>, &recover<ShadowEnv>));
    }
}
