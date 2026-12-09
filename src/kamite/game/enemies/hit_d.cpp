// The enemies' mode 1 get-ups and the states they are held in by Gene, native (family "em_hits"): one game update a call, one
// step a call of the step byte (+0x2F6); each function is the original with its 60 FPS patches (recomp/kamite.toml): [fr]
// marks what depends on the frame rate. At k = 1 (30 FPS) every [fr] line is the decomp's plain line.
//
// Callees are recompiled guest code (kGuestCalls: a fiber); each call states the original's return address.

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names).
        constexpr uint32_t kBlendFrames = 0x276468u;  // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kSubStateD = 0x2814E8u;    // Obj2810_SetState_D_a1(sub0, arg)
        constexpr uint32_t kSubMode10 = 0x2833C0u;    // SetBytes2F4Mode10_2833C0(sub, arg)
        constexpr uint32_t kFaceAttacker = 0x26F120u; // func_0026F120(self)
        constexpr uint32_t kHeld = 0x26F1D8u;         // func_0026F1D8(self)
        constexpr uint32_t kRecoverHeld = 0x270C78u;  // func_00270C78(self)
        constexpr uint32_t kRecover = 0x2705D8u;      // func_002705D8(self)
        constexpr uint32_t kAtan2 = 0x1F8180u;        // capVu0Atan2(y, x)
        constexpr uint32_t kTurnDir = 0x2DA1F8u;      // Turn_dest_dir(from, to, limit)
        constexpr uint32_t kSubStateE = 0x281458u;    // Obj2810_SetState_E_a1(sub0, arg)
        constexpr uint32_t kSubMode11 = 0x283360u;    // SetBytes2F4Mode11_283360(sub, arg)
        constexpr uint32_t kSubStateE1 = 0x281470u;   // func_00281470(sub0, arg)
        constexpr uint32_t kSubMode = 0x283378u;      // func_00283378(sub, arg)
        constexpr uint32_t kSubClear = 0x283170u;     // ClearBytes2F4To2F7_283170(sub)

        constexpr uint32_t kGetPlayer = 0x2DB6B0u;    // Getplayer()
        constexpr uint32_t kSetActive = 0x1351D8u;    // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kSetMotionStep = 0x158288u; // SetMotionStep(self, f12)
        constexpr uint32_t kReleaseField = 0x26B1E8u; // ReleaseField6ECByTag564_26B1E8(self)
        constexpr uint32_t kAddHeat = 0x2A9978u;      // cHeatSys_AddHeatGage(&D_005CB000, 0, f12)
        constexpr uint32_t kCollision = 0x462FC0u;    // D_00462FC0
        constexpr uint32_t kHeatSys = 0x5CB000u;      // D_005CB000

        constexpr uint32_t kPiBits = 0x40490FDBu;     // 3.1415927f

        template <class Env>
        struct HitD : Enemy<Env>
        {
            using H = Handler<Env>;
            using E = Enemy<Env>;
            HitD(Env &e, R5900Context *c, uint32_t frameSize) : E(e, c, frameSize) {}

            uint32_t gene = 0; // Getplayer()

            // The held states' start: Getplayer(), the enemy's collision switched off, the hit flash on.
            void begin(uint32_t raPlayer, uint32_t raActive)
            {
                gene = this->call(kGetPlayer, raPlayer, {});
                this->call(kSetActive, raActive, {word(kCollision), this->s(), word(0u)});
                this->em().hitFlash() = 3.0f;
            }
            // pos.xyz += Gene's move this frame (+0x550)
            void moveWithGene() { this->addXyz(this->em().pos(), gene + 0x550u); }
            // Gene's pos.y - (scale.y - 1) * 0.1, while the motion's flag 8 is off (the enemy hangs at Gene's height)
            // The same without the scale term: the enemy's pos.y = Gene's pos.y (func_0025C830); the flag and the flash are set with it
            void sitOnGene()
            {
                const auto em = this->em();
                em.hitFlash() = 3.0f;
                em.emFlags() = em.emFlags() | 0x10000;
                this->template mem<float>(em.pos() + 4u) = this->template mem<float>(this->template mem<uint32_t>(gene + 0xF0u) + 4u);
            }
            void followHeight(bool always = false)
            {
                const auto em = this->em();
                if (!always && (em.seqFlags() & 8u) != 0u)
                    return;
                em.emFlags() = em.emFlags() | 0x10000;
                const float drop = fmul(fsub(em.scale().y(), 1.0f), bitsToFloat(0x3DCCCCCDu));
                const float geneY = this->template mem<float>(this->template mem<uint32_t>(gene + 0xF0u) + 4u);
                this->template mem<float>(em.pos() + 4u) = fsub(geneY, drop);
            }
            // The motion's end: dead (mode 2 phase 3 when flags1644 has 0x800000, which ends the update; else phase 2) or recovered.
            // True: the update ends here.
            bool endOfMotion(uint32_t raDie, uint32_t raRecover)
            {
                const auto em = this->em();
                if (em.hp() > 0)
                    this->call(0x274FE8u, raRecover, {this->s()}); // func_00274FE8(self)
                else if ((em.flags1644() & 0x800000) != 0)
                {
                    this->setState(2, 3, 0, 0);
                    return true;
                }
                else
                {
                    this->call(0x25FE30u, raDie, {this->s(), word(0x1000000u), word(0u)}); // func_0025FE30(self, 0x1000000, 0)
                    this->setState(2, 2, 0, 0);
                }
                return false;
            }
            // cHeatSys_AddHeatGage(&D_005CB000, 0, 10.0f)
            void addHeat(uint32_t ra, float amount = 10.0f) { this->call(kAddHeat, ra, {word(kHeatSys), word(0u)}, {amount}); }
            // Gene's speed rate goes to SetMotionStep, the enemy keeps half of it at 60 [fr] (km_fps60_grab_rate_copy)
            void followRate(uint32_t raPlayer, uint32_t raStep)
            {
                gene = this->call(kGetPlayer, raPlayer, {});
                const float rate = this->template mem<float>(gene + 0x5A8u);
                this->em().speedRate() = rate::k() == 1u ? rate : rate * rate::perUpdate(); // [fr]
                this->call(kSetMotionStep, raStep, {this->s()}, {rate});
            }
            // the enemy's virtual hit (vtable entry +0xA8): (damage, Gene, 1, 0)
            void hit(uint32_t ra, uint32_t damage, uint32_t a3 = 1u)
            {
                this->callEntry(this->em().vtable() + 0xA8u, ra, {word(damage), word(gene), word(a3), word(0u)});
            }
        };

        // ---- func_0025B5A8 (step 0: a random one of two motions, step 1: wait for its end, then recover) ----
        template <class Env>
        bool func25B5A8(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x30u);
            if (!h.enter(0x1870u, 0x30u))
                return false;
            const auto em = h.em();
            const uint32_t step = em.step();
            if (step == 0u)
            {
                const uint32_t blend = h.call(kBlendFrames, 0x25B5E0u, {h.s()}) & 0xFFFFu;
                em.stepArg() = static_cast<uint8_t>(h.irand(0x25B5E8u) & 1u);
                const uint32_t arg = em.stepArg();
                const uint32_t a = h.record(arg != 0u ? 0x3DF4u : 0x3DECu), b = h.record(arg != 0u ? 0x3DF8u : 0x3DF0u);
                em.emFlags() = static_cast<int32_t>(static_cast<uint32_t>(em.emFlags()) & 0xFEFFFFFFu);
                h.startMotion(0x25B648u, a, b, 2u, 0.0f, blend);
                if (em.sub0() != 0)
                    h.call(kSubStateD, 0x25B65Cu, {word(static_cast<uint32_t>(em.sub0())), word(em.stepArg())});
                if (em.sub1() != 0)
                    h.call(kSubMode10, 0x25B670u, {word(static_cast<uint32_t>(em.sub1())), word(em.stepArg())});
                if (em.sub2() != 0)
                    h.call(kSubMode10, 0x25B684u, {word(static_cast<uint32_t>(em.sub2())), word(em.stepArg())});
                h.nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (h.moveMotion(0x25B698u))
                {
                    h.call(kFaceAttacker, 0x25B6A8u, {h.s()});
                    if (h.call(kHeld, 0x25B6B0u, {h.s()}) != 0u)
                        h.call(kRecoverHeld, 0x25B6C0u, {h.s()});
                    else
                        h.call(kRecover, 0x25B6D0u, {h.s()});
                }
            }
            return h.leave();
        }

        // ---- func_0025B6E8 (step 0: the get-up motion for the side Gene's holder is on, step 1: wait for its end) ----
        // stepArg 2 is "pick by the holder's direction": 2 = to the left, 3 = to the right, 4 = in front, 5 = behind.
        template <class Env>
        bool func25B6E8(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x50u);
            if (!h.enter(0x1870u, 0x50u))
                return false;
            const auto em = h.em();
            const uint32_t step = em.step();
            if (step == 0u)
            {
                float limit = bitsToFloat(kPiBits); // f20
                float turn = 0.0f;                  // f1
                const uint32_t blend = h.call(kBlendFrames, 0x25B734u, {h.s()}) & 0xFFFFu;
                const uint32_t holder = h.template field<uint32_t>(0x698u);
                if (holder != 0u && h.template mem<uint32_t>(holder + 0x34u) != 0u)
                {
                    // the holder's vector (+0x10) through the stack: lqc2 / sqc2, vf4 left holding it
                    const kamite::native::Vec4 v = ee::read128(env, h.ram((holder + 0x10u) & ~15u, 16u));
                    ee::setVf(ctx, 4, v);
                    ee::write128(env, h.frame.spRam, v);
                    const float x = h.template local<float>(0u), z = h.template local<float>(8u);
                    h.call(kAtan2, 0x25B768u, {}, {x, z});
                    const float at = h.f0();
                    h.call(kTurnDir, 0x25B778u, {}, {em.rot().y(), at, limit});
                    turn = h.f0();
                    limit = flt(turn, 0.0f) ? bitsToFloat(floatToBits(turn) ^ 0x80000000u) : turn; // |turn|
                }
                if (em.stepArg() == 2u)
                {
                    em.stepArg() = flt(turn, 0.0f) ? uint8_t{2} : uint8_t{3};
                    if (flt(limit, bitsToFloat(0x3F490FDBu))) // pi / 4
                        em.stepArg() = uint8_t{4};
                    if (flt(bitsToFloat(0x4016CBE4u), limit)) // 3 pi / 4
                        em.stepArg() = uint8_t{5};
                }
                // jump table 0x4439A0: stepArg 0 and out of range 0x3DC4, 1 0x3DBC, 2 .. 5 0x3DCC, 0x3DD4, 0x3DDC, 0x3DE4 (each + 4)
                static constexpr uint16_t kRecords[6] = {0x3DC4u, 0x3DBCu, 0x3DCCu, 0x3DD4u, 0x3DDCu, 0x3DE4u};
                const uint32_t arg = em.stepArg();
                const uint32_t at = arg < 6u ? kRecords[arg] : kRecords[0];
                const uint32_t a = h.record(at), b = h.record(at + 4u);
                if (arg >= 2u && arg < 6u)
                    em.emFlags() = static_cast<int32_t>(static_cast<uint32_t>(em.emFlags()) & 0xFEFFFFFFu);
                h.startMotion(0x25B908u, a, b, 2u, 0.0f, blend);
                if (em.sub0() != 0)
                    h.call(kSubStateE, 0x25B91Cu, {word(static_cast<uint32_t>(em.sub0())), word(em.stepArg())});
                if (em.sub1() != 0)
                    h.call(kSubMode11, 0x25B930u, {word(static_cast<uint32_t>(em.sub1())), word(em.stepArg())});
                if (em.sub2() != 0)
                    h.call(kSubClear, 0x25B944u, {word(static_cast<uint32_t>(em.sub2()))});
                h.nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (h.moveMotion(0x25B958u))
                {
                    if (em.stepArg() >= 2u)
                    {
                        h.call(kFaceAttacker, 0x25B978u, {h.s()});
                        if (h.call(kHeld, 0x25B980u, {h.s()}) != 0u)
                        {
                            h.call(kRecoverHeld, 0x25B990u, {h.s()});
                            return h.leave();
                        }
                    }
                    h.call(kRecover, 0x25B9A0u, {h.s()});
                }
            }
            if (fle(view::raw<float>(em, 0x176Cu), 0.0f))
                h.setState(0, 0xA5u, 2, 0);
            return h.leave();
        }

        // ---- func_0025C010 (held and hit: step 0 starts the motion, step 1 follows Gene for 15 frames, hits once, ends with the motion) ----
        template <class Env>
        bool func25C010(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x40u);
            if (!h.enter(0x1870u, 0x40u))
                return false;
            const auto em = h.em();
            h.begin(0x25C02Cu, 0x25C044u);
            const uint32_t step = em.step();
            if (step == 0u)
            {
                h.call(kReleaseField, 0x25C074u, {h.s()});
                h.startMotion(0x25C0A0u, h.record(0x1074u), h.record(0x1078u), 0u, 0.0f, 0u);
                em.timerA() = 0x2A;
                h.template field<int16_t>(0x56Eu) = int16_t{15};
                h.nextStepInto(); // [fr]
                h.template field<uint32_t>(0x16ECu) = 0u;
            }
            if (step <= 1u)
            {
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                const uint32_t a = h.raised(static_cast<uint32_t>(em.timerA())); // [fr] em_cd_s0_5f0_post
                if (a != 0u)
                {
                    const int32_t t = static_cast<int32_t>(a - 1u);
                    em.timerA() = t;
                    if (t <= 0)
                    {
                        h.hit(0x25C124u, 0x32u);
                        h.addHeat(0x25C13Cu);
                    }
                }
                if (h.moveMotion(0x25C144u))
                {
                    if (em.hp() > 0)
                        h.setState(1, 0x16, 2, 0);
                    else
                        h.setState(2, 4, 0, 0);
                }
                h.nullSpeeds(0x25C19Cu, 0x25C1A8u);
            }
            em.seqFlags() = static_cast<uint16_t>(em.seqFlags() | 0x400u);
            return h.leave();
        }

        // ---- func_0025C5D8 (held and hit for 100: follows Gene's height, the hit once the motion's flag 2 is set) ----
        // step 0: start the motion; step 1: follow Gene for 30 frames; at the motion's end: dead (hp <= 0) or recovered.
        template <class Env>
        bool func25C5D8(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x40u);
            if (!h.enter(0x1870u, 0x40u))
                return false;
            const auto em = h.em();
            h.begin(0x25C5F4u, 0x25C60Cu);
            const uint32_t step = em.step();
            if (step == 0u)
            {
                h.call(kReleaseField, 0x25C63Cu, {h.s()});
                h.startMotion(0x25C668u, h.record(0x3BFCu), h.record(0x3C00u), 0u, 0.0f, 0u);
                em.timerA() = 0x2A;
                em.timerB() = 1;
                h.template field<int16_t>(0x56Eu) = int16_t{0x1E};
                h.nextStepInto(); // [fr]
                h.template field<uint32_t>(0x16ECu) = 0u;
            }
            if (step <= 1u)
            {
                h.followHeight();
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                if ((em.seqFlags() & 2u) != 0u && em.timerB() != 0)
                {
                    em.timerB() = 0;
                    h.hit(0x25C750u, 0x64u);
                    h.addHeat(0x25C768u);
                }
                if (h.moveMotion(0x25C770u) && h.endOfMotion(0x25C7BCu, 0x25C7DCu))
                    return h.leave();
                h.nullSpeeds(0x25C7F0u, 0x25C7FCu);
            }
            if ((em.seqFlags() & 1u) != 0u)
                h.call(0x262750u, 0x25C814u, {h.s(), word(0u)}); // func_00262750(self, 0)
            return h.leave();
        }

        // ---- func_0025BCC0 (held and hit for 50: the hit comes first and decides which motion plays) ----
        // step 0: the hit, then the dying motion if it killed (hp restored; +0x568 remembers), else the hurt motion; step 1: as
        // func_0025C5D8, and the second hit sets hp 0 when it was a killing one. Every 0x3E8 frames (+0x56A) a held enemy may
        // grab again: phase 0x4D.
        template <class Env>
        bool func25BCC0(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x50u);
            if (!h.enter(0x1870u, 0x50u))
                return false;
            const auto em = h.em();
            h.begin(0x25BCE0u, 0x25BCF8u);
            const uint32_t step = em.step();
            if (step == 0u)
            {
                h.call(kReleaseField, 0x25BD28u, {h.s()});
                const int16_t saved = em.hp();
                h.hit(0x25BD50u, 0x32u);
                if (em.hp() > 0)
                {
                    h.startMotion(0x25BDB8u, h.record(0x528u), h.record(0x52Cu), 0u, 0.0f, 0u);
                    h.template field<int16_t>(0x568u) = int16_t{0};
                }
                else
                {
                    h.startMotion(0x25BD84u, h.record(0x530u), h.record(0x534u), 0u, 0.0f, 0u);
                    h.template field<int16_t>(0x568u) = int16_t{1};
                }
                em.hp() = saved;
                em.timerA() = 0x2A;
                em.timerB() = 1;
                h.template field<int16_t>(0x56Eu) = int16_t{0x1E};
                h.template field<int16_t>(0x56Au) = int16_t{15};
                h.nextStepInto(); // [fr]
                h.template field<uint32_t>(0x16ECu) = 0u;
            }
            if (step <= 1u)
            {
                h.followHeight();
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                if ((em.seqFlags() & 2u) != 0u && em.timerB() != 0)
                {
                    em.timerB() = 0;
                    h.hit(0x25BEB0u, 0x32u);
                    if (h.template field<int16_t>(0x568u) != 0)
                        em.hp() = int16_t{0};
                    h.addHeat(0x25BED4u);
                }
                if (h.moveMotion(0x25BEDCu) && h.endOfMotion(0x25BF28u, 0x25BF48u))
                    return h.leave();
                h.nullSpeeds(0x25BF5Cu, 0x25BF68u);
                const auto wait = h.template field<int16_t>(0x56Au);
                if (h.guardLoad(static_cast<int16_t>(wait), 1, 0x56Au) != 0) // [fr] cd_guard_s0_56a
                    h.countDown(wait);                                      // [fr]
                else
                {
                    wait = int16_t{0x3E7};
                    if (h.template field<uint8_t>(0x186Bu) >= 5u && em.stepArg() == 1u && (h.irand(0x25BFACu) & 1u) != 0u)
                    {
                        h.setState(0, 0x4D, 0, em.stepArg());
                        h.call(0x129718u, 0x25BFDCu, {word(h.gene), h.s(), word(2u)}); // func_00129718(Gene, self, 2)
                    }
                }
            }
            if ((em.seqFlags() & 1u) != 0u)
                h.call(0x262750u, 0x25BFF4u, {h.s(), word(0u)}); // func_00262750(self, 0)
            return h.leave();
        }

        // ---- cEm00_stepGetUp (0x25B9F0: down and getting up: steps 0 / 2 start a get-up motion, steps 1 / 3 wait for its end) ----
        // Step 0 is the fall-down version (flags cleared, +0x5B4 += 0x32); step 1 may hand over to step 5 or end in mode 1 phase 0xF.
        template <class Env>
        bool stepGetUp(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x40u);
            if (!h.enter(0x1870u, 0x40u))
                return false;
            const auto em = h.em();
            h.gene = h.call(kGetPlayer, 0x25BA10u, {});
            const uint32_t step = em.step();
            // the get-up start: the motion from the pack's records, the sub objects told `arg`, a hit pending (+0x568), the attacker faced
            const auto start = [&](uint32_t offA, uint32_t offB, uint32_t raBlend, uint32_t raMotion, const uint32_t (&raSub)[3], uint32_t raFace, uint32_t arg, bool step0)
            {
                const uint32_t blend = h.call(kBlendFrames, raBlend, {h.s()}) & 0xFFFFu;
                const uint32_t a = h.record(offA), b = h.record(offB);
                if (step0)
                    em.emFlags() = static_cast<int32_t>(static_cast<uint32_t>(em.emFlags()) & 0xFEFFFFFFu);
                h.template field<uint32_t>(0x16F4u) = 0u; // neckYaw
                h.startMotion(raMotion, a, b, 2u, bitsToFloat(h.template field<uint32_t>(0x16F4u)), blend);
                if (em.sub0() != 0)
                    h.call(kSubStateE1, raSub[0], {word(static_cast<uint32_t>(em.sub0())), word(arg)});
                if (em.sub1() != 0)
                    h.call(kSubMode, raSub[1], {word(static_cast<uint32_t>(em.sub1())), word(arg)});
                if (em.sub2() != 0)
                    h.call(kSubMode, raSub[2], {word(static_cast<uint32_t>(em.sub2())), word(arg)});
                h.template field<int16_t>(0x568u) = int16_t{1};
                if (step0)
                    h.template field<uint32_t>(0x5B4u) = h.template field<uint32_t>(0x5B4u) + 0x32u;
                h.call(kFaceAttacker, raFace, {h.s()});
                h.nextStepInto(); // [fr]
            };
            if (step == 0u)
            {
                static constexpr uint32_t kSubs[3] = {0x25BAB0u, 0x25BAC4u, 0x25BAD8u};
                start(0x3E34u, 0x3E38u, 0x25BA58u, 0x25BA9Cu, kSubs, 0x25BAF0u, 0u, true);
            }
            if (step <= 1u)
            {
                em.hitFlash() = 3.0f;
                if (flt(0.0f, h.template field<float>(0x17CCu)))
                    h.template field<float>(0x17CCu) = 150.0f;
                if (h.moveMotion(0x25BB34u))
                {
                    h.setState(1, 0xF, 4, 0);
                    if (em.hp() < 2)
                        em.hp() = int16_t{0};
                }
                if ((em.seqFlags() & 0x10u) != 0u && em.hp() >= 2 && h.call(kHeld, 0x25BB8Cu, {h.s()}) == 0u)
                    h.nextStep();
            }
            else if (step == 2u || step == 3u)
            {
                if (step == 2u)
                {
                    static constexpr uint32_t kSubs[3] = {0x25BBF0u, 0x25BC04u, 0x25BC18u};
                    start(0x3E3Cu, 0x3E40u, 0x25BBACu, 0x25BBDCu, kSubs, 0x25BC24u, 1u, false);
                }
                em.hitFlash() = 3.0f;
                if (h.moveMotion(0x25BC44u))
                    h.call(kRecover, 0x25BC54u, {h.s()});
            }
            if ((em.seqFlags() & 1u) != 0u && h.template field<int16_t>(0x568u) != 0)
            {
                h.template field<int16_t>(0x568u) = int16_t{0};
                h.hit(0x25BC94u, 0xC8u, 0u);
                if (em.hp() <= 0)
                    em.hp() = int16_t{1};
            }
            return h.leave();
        }

        // ---- func_0025C1D0 (held, pummelled to the ground: 6 steps) ----
        // Steps 0 / 1 and 2 / 3: a motion following Gene's height and move (the second ends with a hit and takes Gene's step);
        // steps 4 / 5: the last blow, timed by the motion's flag 1. Gene's speed rate drives the enemy's.
        template <class Env>
        bool func25C1D0(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x40u);
            if (!h.enter(0x1870u, 0x40u))
                return false;
            const auto em = h.em();
            h.followRate(0x25C1ECu, 0x25C204u);
            em.hitFlash() = 3.0f;
            h.call(kSetActive, 0x25C224u, {word(kCollision), h.s(), word(0u)});
            const uint32_t step = em.step();
            if (step == 0u)
            {
                h.call(kReleaseField, 0x25C254u, {h.s()});
                h.startMotion(0x25C280u, h.record(0xC98u), h.record(0xC9Cu), 0u, 0.0f, 0u);
                h.template field<uint32_t>(0x16ECu) = 0u;
                h.nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                h.followHeight(true);
                h.moveWithGene();
                if (h.moveMotion(0x25C2F4u))
                    h.nextStep();
                h.nullSpeeds(0x25C310u, 0x25C31Cu);
            }
            else if (step == 2u || step == 3u)
            {
                if (step == 2u)
                {
                    h.call(kReleaseField, 0x25C32Cu, {h.s()});
                    h.startMotion(0x25C358u, h.record(0xCA0u), h.record(0xCA4u), 0u, 0.0f, 0u);
                    h.nextStepInto(); // [fr]
                }
                h.followHeight(true);
                h.moveWithGene();
                if (h.moveMotion(0x25C3C8u))
                {
                    h.hit(0x25C3F0u, 8u);
                    h.addHeat(0x25C408u, 0.5f);
                }
                h.nullSpeeds(0x25C414u, 0x25C420u);
                em.step() = static_cast<uint8_t>(h.template mem<uint8_t>(h.gene + 0x2F6u)); // the enemy's step is Gene's
            }
            else if (step == 4u || step == 5u)
            {
                if (step == 4u)
                {
                    h.call(kReleaseField, 0x25C434u, {h.s()});
                    h.startMotion(0x25C460u, h.record(0xCA8u), h.record(0xCACu), 0u, 0.0f, 0u);
                    em.timerA() = 1;
                    h.template field<int16_t>(0x56Eu) = int16_t{15};
                    h.nextStepInto(); // [fr]
                }
                h.followHeight();
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                if ((em.seqFlags() & 1u) != 0u && em.timerA() != 0)
                {
                    em.timerA() = 0;
                    h.hit(0x25C53Cu, 0x14u);
                    h.addHeat(0x25C554u, 1.0f);
                }
                if (h.moveMotion(0x25C55Cu))
                {
                    if (em.hp() > 0)
                        h.call(0x274FE8u, 0x25C59Cu, {h.s()}); // func_00274FE8(self)
                    else
                    {
                        h.call(0x25FE30u, 0x25C57Cu, {h.s(), word(0x1000000u), word(0u)}); // func_0025FE30(self, 0x1000000, 0)
                        h.setState(2, 2, 0, 0);
                        return h.leave();
                    }
                }
                h.nullSpeeds(0x25C5B0u, 0x25C5BCu);
            }
            return h.leave();
        }

        // ---- func_0025CCC0 (held, a flurry: 6 steps; two blows timed by the motion's flags 1 and 2 after the step switch) ----
        // Steps 0 / 1, 2 / 3 as func_0025C1D0's first two pairs (without a hit at the end); steps 4 / 5 play the last motion and
        // hand the enemy back to mode 1 phase 0x23. +0x770 (a float) is lifted to 10 when it is between 0 and 10.
        template <class Env>
        bool func25CCC0(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x40u);
            if (!h.enter(0x1870u, 0x40u))
                return false;
            const auto em = h.em();
            h.followRate(0x25CCDCu, 0x25CCF4u);
            em.hitFlash() = 3.0f;
            h.call(kSetActive, 0x25CD14u, {word(kCollision), h.s(), word(0u)});
            const auto lift = h.template field<float>(0x770u);
            const float t = lift;
            if (flt(0.0f, t) && flt(t, 10.0f))
                lift = 10.0f;
            const uint32_t step = em.step();
            if (step == 0u)
            {
                h.call(kReleaseField, 0x25CD7Cu, {h.s()});
                h.startMotion(0x25CDA8u, h.record(0x14C0u), h.record(0x14C4u), 0u, 0.0f, 0u);
                em.timerB() = 1;
                h.template field<uint32_t>(0x16ECu) = 0u;
                h.nextStepInto(); // [fr]
                em.timerA() = 1;
            }
            if (step <= 1u)
            {
                h.followHeight(true);
                h.moveWithGene();
                if (h.moveMotion(0x25CE28u))
                    h.nextStep();
                h.nullSpeeds(0x25CE44u, 0x25CE50u);
            }
            else if (step == 2u || step == 3u)
            {
                if (step == 2u)
                {
                    h.startMotion(0x25CE84u, h.record(0x14C8u), h.record(0x14CCu), 0u, 0.0f, 0u);
                    h.nextStepInto(); // [fr]
                }
                h.followHeight(true);
                h.moveWithGene();
                h.moveMotion(0x25CEF4u);
                h.nullSpeeds(0x25CF00u, 0x25CF0Cu);
                em.step() = static_cast<uint8_t>(h.template mem<uint8_t>(h.gene + 0x2F6u)); // the enemy's step is Gene's
            }
            else if (step == 4u || step == 5u)
            {
                if (step == 4u)
                {
                    h.startMotion(0x25CF44u, h.record(0x14D0u), h.record(0x14D4u), 0u, 0.0f, 0u);
                    h.nextStepInto(); // [fr]
                }
                h.followHeight(true);
                if (h.moveMotion(0x25CF9Cu))
                {
                    h.setState(1, 0x23, 0, 0);
                    return h.leave();
                }
                h.nullSpeeds(0x25CFC8u, 0x25CFD4u);
            }
            // the blows: once each time the motion's flag rises
            if ((em.seqFlags() & 1u) != 0u)
            {
                if (em.timerA() != 0)
                {
                    em.timerA() = 0;
                    h.hit(0x25D014u, 6u);
                    h.addHeat(0x25D02Cu, 0.5f);
                }
            }
            else
                em.timerA() = 1;
            if ((em.seqFlags() & 2u) != 0u && em.timerB() != 0)
            {
                em.timerB() = 0;
                h.hit(0x25D078u, 0x14u);
                h.addHeat(0x25D090u, 1.0f);
            }
            else
                em.timerB() = 1;
            return h.leave();
        }

        // ---- func_0025C830 (held, 8 steps: the grab's pull-down, a hit, the blow, then the throw-off) ----
        // Steps 0 / 1 and 2 / 3 as in func_0025C1D0; steps 4 / 5: the blow (+0x5F0 once for the motion's flag 1), ends when the
        // motion's flag 0x10 is up with hp left: Gene and the enemy both go to step 6; steps 6 / 7: the last motion and recovery.
        template <class Env>
        bool func25C830(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x40u);
            if (!h.enter(0x1870u, 0x40u))
                return false;
            const auto em = h.em();
            h.followRate(0x25C84Cu, 0x25C864u);
            h.call(kSetActive, 0x25C878u, {word(kCollision), h.s(), word(0u)});
            const uint32_t step = em.step();
            // the dead end of the last two motions: the die check, then mode 2 phase 2
            const auto die = [&](uint32_t ra)
            {
                h.call(0x25FE30u, ra, {h.s(), word(0x1000000u), word(0u)}); // func_0025FE30(self, 0x1000000, 0)
                h.setState(2, 2, 0, 0);
            };
            if (step == 0u)
            {
                h.call(kReleaseField, 0x25C8A8u, {h.s()});
                h.startMotion(0x25C8D4u, h.record(0x1820u), h.record(0x1824u), 0u, 0.0f, 0u);
                h.template field<uint32_t>(0x16ECu) = 0u;
                h.nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                h.sitOnGene();
                h.moveWithGene();
                if (h.moveMotion(0x25C930u))
                    h.nextStep();
                h.nullSpeeds(0x25C958u, 0x25C964u);
            }
            else if (step == 2u || step == 3u)
            {
                if (step == 2u)
                {
                    h.call(kReleaseField, 0x25C974u, {h.s()});
                    h.startMotion(0x25C9A0u, h.record(0x1828u), h.record(0x182Cu), 0u, 0.0f, 0u);
                    h.nextStepInto(); // [fr]
                }
                h.sitOnGene();
                h.moveWithGene();
                if (h.moveMotion(0x25C9F8u))
                {
                    h.hit(0x25CA20u, 8u);
                    h.addHeat(0x25CA38u, 1.0f);
                }
                h.nullSpeeds(0x25CA4Cu, 0x25CA58u);
                em.step() = static_cast<uint8_t>(h.template mem<uint8_t>(h.gene + 0x2F6u)); // the enemy's step is Gene's
            }
            else if (step == 4u || step == 5u)
            {
                if (step == 4u)
                {
                    h.startMotion(0x25CA90u, h.record(0x1838u), h.record(0x183Cu), 0u, 0.0f, 0u);
                    em.timerA() = 1;
                    h.template field<int16_t>(0x56Eu) = int16_t{15};
                    h.nextStepInto(); // [fr]
                }
                h.sitOnGene();
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                if (h.moveMotion(0x25CB0Cu))
                {
                    if (em.hp() <= 0)
                    {
                        die(0x25CC64u);
                        return h.leave();
                    }
                    h.call(kRecover, 0x25CB28u, {h.s()});
                }
                h.nullSpeeds(0x25CB3Cu, 0x25CB48u);
                if ((em.seqFlags() & 1u) != 0u && em.timerA() != 0)
                {
                    em.timerA() = 0;
                    h.hit(0x25CB88u, 0x14u);
                    h.addHeat(0x25CB9Cu, 1.0f);
                }
                if ((em.seqFlags() & 0x10u) != 0u && em.hp() > 0)
                {
                    h.template mem<uint8_t>(h.gene + 0x2F6u) = uint8_t{6};
                    em.step() = uint8_t{6};
                }
            }
            else if (step == 6u || step == 7u)
            {
                if (step == 6u)
                {
                    h.startMotion(0x25CBF0u, h.record(0x1830u), h.record(0x1834u), 0u, 0.0f, 0u);
                    h.template field<int16_t>(0x56Eu) = int16_t{15};
                    em.hitFlash() = 15.0f;
                    h.nextStepInto(); // [fr]
                }
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                if (h.moveMotion(0x25CC44u))
                {
                    if (em.hp() > 0)
                        h.call(kRecover, 0x25CC84u, {h.s()});
                    else
                    {
                        die(0x25CC64u);
                        return h.leave();
                    }
                }
                h.nullSpeeds(0x25CC98u, 0x25CCA4u);
            }
            return h.leave();
        }

        // ---- func_0025B158 (knocked back: loses 100 hp, lies a random while, flies back along a random drift, stands up) ----
        // step 0: the knock-back motion, -100 hp (dead enemies go down at its end), the hit-bit cycle in +0x16D4 (+0x17BE counts
        // 0 / 1 / 2) and a random wait in +0x600; step 1: wait it out; step 2: the fly-back motion (a third one from game level 3)
        // with a random drift (+0x580); step 3: drift while the hit flash lasts, back to idle when Gene is near; steps 4 / 5: recover.
        constexpr uint32_t kGameLevel = 0x1FA010u;  // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kCoreSave = 0x569B70u;   // D_00569B70
        constexpr uint32_t kSetDown = 0x273D30u;    // func_00273D30(self)
        constexpr uint32_t kRand = 0x31D020u;       // fRand1_1(): -1 .. 1

        template <class Env>
        bool func25B158(Env &env, R5900Context *ctx)
        {
            HitD<Env> h(env, ctx, 0x70u);
            if (!h.enter(0x1870u, 0x70u))
                return false;
            const auto em = h.em();
            em.objFlags() = em.objFlags() | 0x10000;
            const uint32_t step = em.step();
            if (step == 0u)
            {
                h.startMotion(0x25B1E0u, h.record(0x2374u), h.record(0x2378u), 0u, 0.0f, 0u);
                h.template field<float>(0x17CCu) = 0.0f;
                h.template field<uint32_t>(0x17A8u) = 0u;
                h.template field<uint32_t>(0x5B4u) = 0u;
                const int16_t left = static_cast<int16_t>(static_cast<uint32_t>(static_cast<uint16_t>(em.hp())) - 100u);
                em.hp() = left;
                if (left <= 0)
                    em.hp() = int16_t{0};
                // the hit bit cycles 0 -> 0x80 -> 0x100 -> none (0x280 / 0x300 for enemy 0x276)
                const uint32_t count = (static_cast<uint32_t>(h.template field<uint8_t>(0x17BEu)) + 1u) & 0xFFu;
                h.template field<uint8_t>(0x17BEu) = static_cast<uint8_t>(count);
                const uint32_t flags = em.emFlags2() & 0xFFFEFC7Fu;
                em.emFlags2() = flags;
                const uint32_t kind = count % 3u;
                h.template field<uint8_t>(0x17BEu) = static_cast<uint8_t>(kind);
                if (kind == 1u)
                {
                    em.emFlags2() = flags | 0x80u;
                    if (em.emNo() == 0x276)
                        em.emFlags2() = flags | 0x280u;
                }
                else if (kind == 2u)
                {
                    em.emFlags2() = flags | 0x100u;
                    if (em.emNo() == 0x276)
                        em.emFlags2() = flags | 0x300u;
                }
                h.template field<uint8_t>(0x1869u) = uint8_t{4};
                h.call(kRand, 0x25B2B0u, {});
                const float r = h.f0();
                h.nextStepInto(); // [fr]
                em.timer() = fadd(fmul(r, 45.0f), 45.0f);
            }
            if (step <= 1u)
            {
                h.template field<uint8_t>(0x617u) = uint8_t{1};
                em.hitFlash() = 3.0f;
                em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
                if (h.moveMotion(0x25B2F8u) && em.hp() <= 0)
                {
                    h.call(kSetDown, 0x25B314u, {h.s()});
                    h.setState(2, 2, 0, 1);
                    return h.leave();
                }
                h.nullSpeeds(0x25B344u, 0x25B350u);
                const float t = fsub(em.timer(), em.speedRate());
                em.timer() = t;
                if (fle(t, 0.0f) && em.hp() > 0)
                    h.nextStep();
            }
            else if (step == 2u || step == 3u)
            {
                if (step == 2u)
                {
                    const uint32_t a = h.record(0x237Cu);
                    uint32_t b = h.record(0x2380u);
                    if (static_cast<int32_t>(h.call(kGameLevel, 0x25B3ACu, {word(kCoreSave)})) >= 3)
                        b = h.record(0x2384u);
                    h.startMotion(0x25B3E8u, a, b, 0u, 0.0f, 0u);
                    h.call(kRand, 0x25B3FCu, {});
                    const float x = fmul(h.f0(), bitsToFloat(0x3E4CCCCDu)); // 0.2
                    h.template field<float>(0x584u) = 0.0f;
                    h.template field<float>(0x580u) = x;
                    h.call(kRand, 0x25B40Cu, {});
                    h.template field<float>(0x588u) = fmul(h.f0(), bitsToFloat(0x3E4CCCCDu));
                    em.hitFlash() = 50.0f;
                    h.nextStepInto(); // [fr]
                }
                if (flt(0.0f, em.hitFlash()))
                {
                    h.template field<uint8_t>(0x617u) = uint8_t{1};
                    // pos.xyz += drift.xyz x the speed rate (vmulx.xyz through the frame at sp + 0x10, copied to sp + 0)
                    const __m128 drift = h.loadVec(h.self + 0x580u);
                    const __m128 scaled = PS2_VBLEND(drift, PS2_VMUL(drift, _mm_set1_ps(em.speedRate())), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)));
                    h.storeVec(h.localAddress(0x10u), scaled);
                    h.storeVec(h.localAddress(0u), scaled);
                    h.addXyz(em.pos(), h.localAddress(0u));
                }
                if (h.moveMotion(0x25B498u))
                {
                    if (flt(h.template field<float>(0x618u), bitsToFloat(0x40C80000u))) // 6.25: Gene is near
                    {
                        em.hitFlash() = 5.0f;
                        h.setState(0, 0xA, 0, 0);
                        return h.leave();
                    }
                    h.nextStep();
                }
                h.nullSpeeds(0x25B500u, 0x25B50Cu);
            }
            else if (step == 4u || step == 5u)
            {
                if (step == 4u)
                {
                    h.startMotion(0x25B540u, h.record(0x2388u), h.record(0x238Cu), 0u, 0.0f, 0u);
                    h.nextStepInto(); // [fr]
                }
                if (h.moveMotion(0x25B554u))
                    h.call(kRecover, 0x25B564u, {h.s()});
                h.nullSpeeds(0x25B578u, 0x25B584u);
            }
            return h.leave();
        }

        void add(const char *name, uint32_t address, uint32_t size, bool (*real)(RealEnv &, R5900Context *), bool (*shadow)(ShadowEnv &, R5900Context *))
        {
            kamite::native::registerFunction(handlerNative(name, address, size, "em_hits", true, real, shadow));
        }
    }

    void registerHitDNatives()
    {
        add("func_0025B5A8", 0x25B5A8u, 0x140u, &guest::onFiber<&func25B5A8<RealEnv>>, &func25B5A8<ShadowEnv>);
        add("func_0025C010", 0x25C010u, 0x1C0u, &guest::onFiber<&func25C010<RealEnv>>, &func25C010<ShadowEnv>);
        add("func_0025C5D8", 0x25C5D8u, 0x258u, &guest::onFiber<&func25C5D8<RealEnv>>, &func25C5D8<ShadowEnv>);
        add("func_0025BCC0", 0x25BCC0u, 0x350u, &guest::onFiber<&func25BCC0<RealEnv>>, &func25BCC0<ShadowEnv>);
        add("cEm00_stepGetUp", 0x25B9F0u, 0x2D0u, &guest::onFiber<&stepGetUp<RealEnv>>, &stepGetUp<ShadowEnv>);
        add("func_0025C1D0", 0x25C1D0u, 0x408u, &guest::onFiber<&func25C1D0<RealEnv>>, &func25C1D0<ShadowEnv>);
        add("func_0025CCC0", 0x25CCC0u, 0x3F8u, &guest::onFiber<&func25CCC0<RealEnv>>, &func25CCC0<ShadowEnv>);
        add("func_0025C830", 0x25C830u, 0x490u, &guest::onFiber<&func25C830<RealEnv>>, &func25C830<ShadowEnv>);
        add("func_0025B158", 0x25B158u, 0x450u, &guest::onFiber<&func25B158<RealEnv>>, &func25B158<ShadowEnv>);
        add("func_0025B6E8", 0x25B6E8u, 0x308u, &guest::onFiber<&func25B6E8<RealEnv>>, &func25B6E8<ShadowEnv>);
    }
}
