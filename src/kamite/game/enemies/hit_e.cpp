// The held and dying enemies' mode 1 / mode 2 handlers, native (family "em_hits"): what an enemy does while Gene holds it
// (mode 1 phases the grabs and mash moves put it in) and its deaths (mode 2). One game update a call, one step a call
// of the step byte (+0x2F6); each function is the original with its 60 FPS patches (recomp/kamite.toml): [fr] marks the
// steps that depend on the frame rate. At k = 1 (30 FPS) every [fr] line is the decomp's plain line.
//
// Callees are recompiled guest code (kGuestCalls: a fiber); each call states the original's return address.

#include "kamite/game/enemies/enemy_handler.h"

#include <cmath>

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kGetPlayer = 0x2DB6B0u;       // Getplayer()
        constexpr uint32_t kSetMotionStep = 0x158288u;   // SetMotionStep(self, f12)
        constexpr uint32_t kSetActive = 0x1351D8u;       // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kSubMotion = 0x27DC50u;       // func_0027DC50(sub, n)
        constexpr uint32_t kRecover = 0x2705D8u;         // func_002705D8(self)
        constexpr uint32_t kCollision = 0x462FC0u;
        constexpr uint32_t kSetDamageActive = 0x1FD668u; // cDamageUnit_SetDamageCollActive(dmg, 0)
        constexpr uint32_t kRelease = 0x26B1E8u;         // ReleaseField6ECByTag564_26B1E8(self)
        constexpr uint32_t kForwardAnim = 0x27EA50u;     // ForwardAnimParamPairByIndex_27EA50(sub, n)
        constexpr uint32_t kRand11 = 0x31D020u;          // fRand1_1()
        constexpr uint32_t kRand01 = 0x31D000u;          // fRand0_1()
        constexpr uint32_t kApplyMatrix = 0x30A2B0u;     // sceVu0ApplyMatrix(out, mtx, in)
        constexpr uint32_t kSetEffectPos = 0x306838u;    // SetEffectPos(kind, id, 0, &pos, f12 scale, -1)
        constexpr uint32_t kHeatAdd = 0x2A9978u;         // cHeatSys_AddHeatGage(&D_005CB000, 0, f12)
        constexpr uint32_t kHeatSys = 0x5CB000u;
        constexpr uint32_t kSub0 = 0x281560u;            // func_00281560(sub0, n)
        constexpr uint32_t kSub12 = 0x283438u;           // func_00283438(sub, n)
        constexpr uint32_t kHitUnitAim = 0x274E98u;      // cEm00_startHitUnitAim(self)
        constexpr uint32_t kAimNext = 0x274FE8u;         // func_00274FE8(self)
        constexpr uint32_t kHitCheck = 0x262750u;        // func_00262750(self, 0)
        constexpr uint32_t kWallTest = 0x271EB0u;        // func_00271EB0(self): the charge's wall / hit test
        constexpr uint32_t kByte17C3 = 0x276468u;        // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kInitRender = 0x2A8608u;      // InitRenderStruct_2A8608(self, 0x58, a, 0, 2, 0)
        constexpr uint32_t kPrepare = 0x2740D8u;         // func_002740D8(self)
        constexpr uint32_t kSetEffect = 0x306528u;       // SetEffect(0x58, 0x9F, self, &param, -1, -1)
        constexpr uint32_t kSubBytes = 0x27DCD0u;        // Obj0000_Set_Bytes_2F4_2F7_2F5_2F6_27DCD0(sub, n)
        constexpr uint32_t kKillEffect = 0x306200u;      // KillEffect(self, 1, 2)
        constexpr uint32_t kStopAnim = 0x2A8718u;        // func_002A8718(self)
        constexpr uint32_t kStoreMotion = 0x2609A8u;     // StoreMotionParamsBoth_2609A8(self, 0x1E, 0x1B, 0x52, 0, 0x123)
        constexpr uint32_t kMotionFinish = 0x260B30u;    // func_00260B30(self)
        constexpr uint32_t kDeathCount = 0x273D30u;      // func_00273D30(self)
        constexpr uint32_t kBodyGone = 0x273630u;        // func_00273630(self)
        constexpr uint32_t kDeadFlag = 0x28FB38u;        // cEmBase_checkDeadFlag(self)
        constexpr uint32_t kAddKill = 0x1FBE40u;         // cCoreSave_addKillEmNum(&D_00569B70)
        constexpr uint32_t kKillSave = 0x569B70u;
        constexpr uint32_t kKillNote = 0x28FB08u;        // func_0028FB08(self)
        constexpr uint32_t kSetFall = 0x1CF4A8u;         // cOmWeapon_setFall(weapon)
        constexpr uint32_t kEmManage = 0x5864F0u;        // D_005864F0
        constexpr uint32_t kEmTest = 0x292F18u;          // func_00292F18(&D_005864F0)
        constexpr uint32_t kEmDone = 0x2949C8u;          // func_002949C8(&D_005864F0)
        constexpr uint32_t kEmRelease = 0x290770u;       // cEmManage_ReleaseEm(&D_005864F0, self)
        constexpr uint32_t kWait = 0x568u;               // short: the frames a death waits

        template <class Env>
        struct HitE : Enemy<Env>
        {
            using H = Handler<Env>;
            using E = Enemy<Env>;
            HitE(Env &e, R5900Context *c, uint32_t frameSize) : E(e, c, frameSize) {}

            uint32_t gene = 0; // Getplayer()

            // The held phases' start (mode 1 phases 36..39): Gene's speed rate goes to the enemy and SetMotionStep,
            // and the enemy's collision is switched off.
            void followRate(uint32_t raPlayer, uint32_t raStep, uint32_t raActive)
            {
                copyRate(raPlayer, raStep);
                collisionOff(raActive);
            }
            void copyRate(uint32_t raPlayer, uint32_t raStep)
            {
                gene = this->call(kGetPlayer, raPlayer, {});
                const float rate = this->template mem<float>(gene + 0x5A8u);
                this->em().speedRate() = rate::k() == 1u ? rate : rate * rate::perUpdate(); // [fr] km_fps60_grab_rate_copy: the enemy keeps half
                this->call(kSetMotionStep, raStep, {this->s()}, {rate});
            }
            void collisionOff(uint32_t raActive) { this->call(kSetActive, raActive, {word(kCollision), this->s(), word(0u)}); }
            // ReleaseField6ECByTag564_26B1E8(self), then the motion pair at the pack's offsets (blend 0, from frame 0)
            void releaseAndStart(uint32_t raRelease, uint32_t raMotion, uint32_t offA, uint32_t offB)
            {
                this->call(kRelease, raRelease, {this->s()});
                this->startMotion(raMotion, this->record(offA), this->record(offB), 0u, 0.0f, 0u);
            }
            // sub = the object at +0x744: if (sub != 0) ForwardAnimParamPairByIndex_27EA50(sub, n)
            void forwardAnim(uint32_t ra, uint32_t n)
            {
                const uint32_t sub = this->template field<uint32_t>(0x744u);
                if (sub != 0u)
                    this->call(kForwardAnim, ra, {word(sub), word(n)});
            }
            // The spark: SetEffectPos(0, 0x4F, 0, p, 1.0, -1) at a random point near Gene or a part: p = a vector in the frame
            // at `local`, x = fRand1_1() * 0.1, y = fRand1_1() * 0.1 + y0, z = fRand0_1() * 0.1 + z0, turned by the matrix of
            // `mtxOwner` (+0x80). ra: the return addresses of the three random calls, ApplyMatrix and SetEffectPos.
            struct SparkRa
            {
                uint32_t rand0, rand1, rand2, apply, effect;
            };
            void spark(uint32_t local, const SparkRa &ra, uint32_t mtxOwner, float y0, float z0)
            {
                const float tenth = bitsToFloat(0x3DCCCCCDu); // 0.1f
                const uint32_t p = this->localAddress(local);
                this->setLocalVec(local, 0.0f, 0.0f, 0.0f, 1.0f); // VU0_SQC2_VF0
                this->call(kRand11, ra.rand0, {});
                this->template local<float>(local) = fmul(this->f0(), tenth);
                this->call(kRand11, ra.rand1, {});
                this->template local<float>(local + 4u) = fadd(fmul(this->f0(), tenth), y0);
                this->call(kRand01, ra.rand2, {});
                this->template local<float>(local + 8u) = fadd(fmul(this->f0(), tenth), z0);
                this->call(kApplyMatrix, ra.apply, {word(p), word(mtxOwner + 0x80u), word(p)});
                this->call(kSetEffectPos, ra.effect, {word(0u), word(0x4Fu), word(0u), word(p), word(0xFFFFFFFFu)}, {1.0f});
            }
            // the sub-objects +0x748 / +0x74C / +0x750 (0 = none): func_00281560(sub0, n), func_00283438(sub1, n), func_00283438(sub2, n)
            void subs(uint32_t ra0, uint32_t ra1, uint32_t ra2, uint32_t n)
            {
                const uint32_t s0 = this->template field<uint32_t>(0x748u);
                if (s0 != 0u)
                    this->call(kSub0, ra0, {word(s0), word(n)});
                const uint32_t s1 = this->template field<uint32_t>(0x74Cu);
                if (s1 != 0u)
                    this->call(kSub12, ra1, {word(s1), word(n)});
                const uint32_t s2 = this->template field<uint32_t>(0x750u);
                if (s2 != 0u)
                    this->call(kSub12, ra2, {word(s2), word(n)});
            }
            // hit(self + delta, damage, Gene, 0, 0) through the vtable entry at +0xA8
            void hit(uint32_t ra, uint32_t damage)
            {
                this->callEntry(this->em().vtable() + 0xA8u, ra, {word(damage), word(gene), word(0u), word(0u)});
            }
            void heat(uint32_t ra, float amount) { this->call(kHeatAdd, ra, {word(kHeatSys), word(0u)}, {amount}); }
            // The effect parameter block at sp (what SetEffect reads), in the original's store order; +0x40 = the size at +0x114.
            void effectBlock()
            {
                for (uint32_t i = 0; i < 16u; i += 4u)
                    this->template local<float>(i) = 1.0f;
                this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<float>(0x30u) = 1.0f;
                this->template local<float>(0x3Cu) = 1.0f;
                this->template local<float>(0x34u) = 1.0f;
                this->template local<float>(0x38u) = 1.0f;
                this->template local<float>(0x40u) = 1.0f;
                this->template local<uint8_t>(0x4Cu) = uint8_t{0xFF};
                this->template local<uint8_t>(0x4Fu) = uint8_t{0xFF};
                this->template local<uint32_t>(0x44u) = 0u;
                this->template local<uint32_t>(0x48u) = 0u;
                this->template local<uint8_t>(0x4Du) = uint8_t{0};
                this->template local<uint8_t>(0x4Eu) = uint8_t{0};
                this->template local<uint32_t>(0x50u) = 0u;
                this->setLocalVec(0x60u, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t size = this->template mem<uint32_t>(this->self + 0x114u);
                this->template local<uint16_t>(0x70u) = uint16_t{0};
                this->template local<uint32_t>(0x40u) = size;
                this->template local<uint16_t>(0x72u) = uint16_t{0};
                this->template local<uint8_t>(0x74u) = uint8_t{0};
                this->template local<uint32_t>(0x78u) = 0u;
            }
            // seCall(1, (short)(GetSeqSEBase(self) + add)): the sound of the kind's death
            void seqSound(uint32_t raBase, uint32_t raSound, uint32_t add)
            {
                const uint32_t base = this->call(fn::kSeBase, raBase, {this->s()});
                this->sound(raSound, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + add))));
            }
            // the kinds 0x207 / 0x240 / 0x249 / 0x24A / 0x24E: the effect on the body, and a second sound (emNo read again)
            void kindEffect(uint32_t raEffect, uint32_t raBase, uint32_t raSound)
            {
                const uint32_t kind = static_cast<uint32_t>(this->em().emNo());
                if (kind == 0x207u || kind == 0x240u || kind == 0x249u || kind == 0x24Au || kind == 0x24Eu)
                {
                    this->call(kSetEffect, raEffect, {word(0x58u), word(0x9Fu), this->s(), word(this->localAddress(0u)), word(0xFFFFFFFFu), word(0xFFFFFFFFu)});
                    seqSound(raBase, raSound, 0x22u);
                }
            }
            // the motion's end: mode 2 phase 3 (phase 2 without flag +0x1644 bit 0x800000); otherwise the speeds
            void deathWait(uint32_t raMove, uint32_t raRot, uint32_t raNull)
            {
                if (this->moveMotion(raMove))
                {
                    if ((static_cast<uint32_t>(this->template field<uint32_t>(0x1644u)) & 0x800000u) != 0u)
                        this->setState(2, 3, 0, 0);
                    else
                        this->setState(2, 2, 0, 0);
                }
                else
                    this->nullSpeeds(raRot, raNull);
            }
            // pos.xyz += Gene's move this frame (+0x550)
            void moveWithGene() { this->addXyz(this->em().pos(), gene + 0x550u); }
            // sub = the object at +0x740: if (sub != 0) func_0027DC50(sub, n)
            void subMotion(uint32_t ra, uint32_t n)
            {
                const uint32_t sub = static_cast<uint32_t>(static_cast<int32_t>(this->em().subA()));
                if (sub != 0u)
                    this->call(kSubMotion, ra, {word(sub), word(n)});
            }
        };

        // ---- func_0025FCF8 (mode 2 phase 4, 2 steps) ----
        // step 0: start the motion, no damage volume, a sound; step 1: wait for the motion's end, then mode 2 phase 2 step 0.
        template <class Env>
        bool func25FCF8(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x40u);
            if (!h.enter(0x1870u, 0x40u))
                return false;
            const auto em = h.em();
            // dmg = (vtable->entry at +0xB0)(self + delta): the damage unit; kept as v0 holds it
            h.callEntry(em.vtable() + 0xB0u, 0x25FD24u);
            const Arg dmg{ee::u64(ctx, ee::v0)};
            const uint32_t step = em.step();
            if (step == 0u)
            {
                const uint32_t nb = h.call(0x276468u, 0x25FD4Cu, {h.s()}) & 0xFFFFu; // Obj0000_Get_Byte_17C3_NZ_2_276468
                const uint32_t rec = h.record(0x108Cu);
                h.startMotion(0x25FD74u, rec, rec, 3u, 0.0f, nb);
                h.call(kSetDamageActive, 0x25FD80u, {dmg, word(0u)});
                const uint32_t base = h.call(fn::kSeBase, 0x25FD90u, {h.s()});
                h.sound(0x25FDBCu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 8u))));
                h.nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (h.moveMotion(0x25FDD0u))
                    h.setState(2, 2, 0, 0);
                else
                    h.nullSpeeds(0x25FE00u, 0x25FE0Cu);
            }
            em.seqFlags() = static_cast<uint16_t>(em.seqFlags() | 0x400u);
            return h.leave();
        }

        // ---- func_0025FA18 (mode 2 phase 3, 4 steps) ----
        // Two kinds of death, each a setup step and a wait step (0 / 1, 2 / 3); step 3 also points the parts camera at the
        // enemy. The wait steps count +0x568 down and then hand over to mode 2 phase 2.
        // kStartAtTwo: jump table 0x443EA0, emNo 0x21A..0x25A, the group that sets step 2 on entry.
        constexpr uint32_t kStartAtTwo[] = {0x21Au, 0x21Bu, 0x21Du, 0x21Eu, 0x225u, 0x22Cu, 0x22Du, 0x22Eu, 0x22Fu, 0x248u, 0x249u, 0x24Cu, 0x24Du, 0x24Eu, 0x25Au};

        constexpr uint32_t kDieCheck = 0x25FE30u;        // func_0025FE30(self, 0x400000, 1)
        constexpr uint32_t kPartsCamera = 0x138E38u;     // cCamManager_setPartsCamera(&D_00463050, 0)
        constexpr uint32_t kSetParts = 0x139B68u;        // cPartsCamera_SetParts(&D_00463050 + 0x920, self, a2, a3)
        constexpr uint32_t kClearMotionCam = 0x124F60u;  // pl00_clearMotionCam(gene, 0, 1)
        constexpr uint32_t kCamManager = 0x463050u;

        template <class Env>
        bool func25FA18(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x70u);
            if (!h.enter(0x1870u, 0x70u))
                return false;
            const auto em = h.em();
            h.call(kGetPlayer, 0x25FA3Cu, {});
            const Arg gene{ee::u64(ctx, ee::v0)};
            h.callEntry(em.vtable() + 0xB0u, 0x25FA54u);
            const Arg dmg{ee::u64(ctx, ee::v0)};
            em.hitFlash() = 3.0f;
            if (em.step() == 0u)
            {
                const uint32_t no = static_cast<uint32_t>(em.emNo());
                for (const uint32_t n : kStartAtTwo)
                    if (n == no)
                        em.step() = uint8_t{2};
            }
            const uint32_t step = em.step();
            // steps 0 and 2: the setup (the pack's motion records, no damage volume, +0x568 frames to wait)
            const auto setup = [&](uint32_t offA, uint32_t offB, uint32_t raMotion, uint32_t raDie, uint32_t raDamage, int16_t wait)
            {
                h.startMotion(raMotion, h.record(offA), h.record(offB), 0u, 0.0f, 0u);
                em.seqFlags() = static_cast<uint16_t>(em.seqFlags() & 0xFDFFu);
                h.template field<uint8_t>(0x617u) = uint8_t{1};
                h.call(kDieCheck, raDie, {h.s(), word(0x400000u), word(1u)});
                h.call(kSetDamageActive, raDamage, {dmg, word(0u)});
                h.template field<int16_t>(kWait) = wait;
                h.nextStepInto(); // [fr]
            };
            // the wait: the motion plays (flag +0x8), then the counter runs down; at its end: mode 2 phase 2 step 0
            const auto wait = [&](uint32_t raMove, uint32_t raRot, uint32_t raSpeed, bool step3)
            {
                em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
                h.call(fn::kMoveMotion, raMove, {h.s()});
                h.nullSpeeds(raRot, raSpeed);
                const auto left = h.template field<int16_t>(kWait);
                // [fr] only step 3's test reads through the guard (the original's step 1 has no hook on its lh)
                const int32_t seen = step3 ? h.guardLoad(static_cast<int16_t>(left), 1, kWait) : static_cast<int32_t>(static_cast<int16_t>(left));
                if (seen != 0)
                    h.countDown(left); // [fr]
                else
                {
                    if (step3)
                        h.call(kClearMotionCam, 0x25FCC0u, {gene, word(0u), word(1u)});
                    h.setState(2, 2, 0, 0);
                }
            };
            if (step == 0u)
            {
                setup(0x444u, 0x448u, 0x25FB08u, 0x25FB28u, 0x25FB34u, 0xDD);
                wait(0x25FB64u, 0x25FB70u, 0x25FB7Cu, false);
            }
            else if (step == 1u)
                wait(0x25FB64u, 0x25FB70u, 0x25FB7Cu, false);
            else if (step == 2u || step == 3u)
            {
                if (step == 2u)
                    setup(0x153Cu, 0x1540u, 0x25FBBCu, 0x25FBDCu, 0x25FBE8u, 0x11D);
                h.call(kPartsCamera, 0x25FC10u, {word(kCamManager), word(0u)});
                const uint32_t parts = em.partNum();
                const uint32_t kids = em.children();
                const uint32_t a2 = 0x1Bu < parts ? static_cast<uint32_t>(h.template mem<uint32_t>(kids + 0x6Cu)) : 0u;
                const uint32_t a3 = 0x1Cu < parts ? static_cast<uint32_t>(h.template mem<uint32_t>(kids + 0x70u)) : 0u;
                h.call(kSetParts, 0x25FC6Cu, {word(kCamManager + 0x920u), h.s(), word(a2), word(a3)});
                wait(0x25FC80u, 0x25FC8Cu, 0x25FC98u, true);
            }
            return h.leave();
        }

        // ---- func_0025DB70 (mode 1 phase 37: Gene holds the enemy, 8 steps) ----
        // Gene's mash move drives the enemy: steps 0..3 the catch and the loop (the enemy's step follows Gene's), 4 / 5 the
        // finish (the enemy goes on with Gene's move for 15 updates; dead: mode 2 phase 2), 6 / 7 the recovery.
        template <class Env>
        bool func25DB70(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x40u);
            if (!h.enter(0x1870u, 0x40u))
                return false;
            const auto em = h.em();
            h.followRate(0x25DB8Cu, 0x25DBA4u, 0x25DBB8u);
            const uint32_t step = em.step();
            if (step < 4u)
            {
                if (step == 0u)
                {
                    h.startMotion(0x25DC0Cu, h.record(0x33ECu), h.record(0x33F0u), 0u, 0.0f, 0u);
                    h.subMotion(0x25DC20u, 0u);
                    h.template field<uint32_t>(0x16ECu) = 0u;
                    h.template field<int16_t>(0x56Au) = int16_t{0};
                    h.nextStepInto(); // [fr]
                }
                else if (step == 2u)
                {
                    h.subMotion(0x25DC48u, 1u);
                    h.nextStepInto(); // [fr]
                }
                em.hitFlash() = 3.0f;
                h.moveWithGene();
                h.moveMotion(0x25DC88u);
                h.nullSpeeds(0x25DC94u, 0x25DCA0u);
                em.step() = static_cast<uint8_t>(h.template mem<uint8_t>(h.gene + 0x2F6u)); // the enemy's step is Gene's
            }
            else if (step < 6u)
            {
                if (step == 4u)
                {
                    h.subMotion(0x25DCC0u, 2u);
                    h.template field<int16_t>(0x56Eu) = int16_t{15};
                    h.nextStepInto(); // [fr]
                }
                em.hitFlash() = 3.0f;
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                h.moveMotion(0x25DD14u);
                if (em.step() != static_cast<uint8_t>(h.template mem<uint8_t>(h.gene + 0x2F6u)))
                {
                    if (em.hp() > 0)
                        em.step() = uint8_t{6};
                    else
                    {
                        em.hp() = int16_t{0};
                        h.setState(2, 2, 0, 0);
                    }
                }
                h.nullSpeeds(0x25DD64u, 0x25DD70u);
            }
            else if (step < 8u)
            {
                if (step == 6u)
                {
                    h.startMotion(0x25DDA4u, h.record(0x3390u), h.record(0x3394u), 3u, 0.0f, 0u);
                    h.subMotion(0x25DDB8u, 3u);
                    h.template field<int16_t>(0x56Eu) = int16_t{15};
                    h.nextStepInto(); // [fr]
                }
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                    em.hitFlash() = 3.0f;
                }
                if (h.moveMotion(0x25DE10u))
                    h.call(kRecover, 0x25DE20u, {h.s()});
                h.nullSpeeds(0x25DE34u, 0x25DE40u);
            }
            return h.leave();
        }

        // ---- cEm_heldByPlayerPhase (mode 1 phase 36 as the grab moves use it, 6 steps) ----
        // The enemy copies Gene's motion step and rides his move. 0 / 1 the catch, 2 / 3 the loop (the enemy's step follows
        // Gene's; +0x600 counts the motion's ends), 4 / 5 the finish (15 updates of his move, the spark, the hit for 20 x
        // +0x600, heat, then mode 1 phase 4).
        template <class Env>
        bool funcHeldByPlayer(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x70u);
            if (!h.enter(0x1870u, 0x70u))
                return false;
            const auto em = h.em();
            h.copyRate(0x25DE78u, 0x25DE90u);
            em.hitFlash() = 3.0f;
            h.collisionOff(0x25DEB0u);
            const uint32_t step = em.step();
            if (step < 2u)
            {
                if (step == 0u)
                {
                    h.releaseAndStart(0x25DEE0u, 0x25DF0Cu, 0x39A0u, 0x39A4u);
                    h.forwardAnim(0x25DF20u, 0x19u);
                    h.template field<uint32_t>(0x16ECu) = 0u;
                    h.template field<int16_t>(0x56Au) = int16_t{0};
                    h.nextStepInto(); // [fr]
                }
                h.moveWithGene();
                if (h.moveMotion(0x25DF54u))
                    h.nextStep();
                h.nullSpeeds(0x25DF7Cu, 0x25DF88u);
            }
            else if (step < 4u)
            {
                if (step == 2u)
                {
                    h.releaseAndStart(0x25DF9Cu, 0x25DFC8u, 0x39A8u, 0x39ACu);
                    h.forwardAnim(0x25DFDCu, 0x1Au);
                    em.timerA() = 1;
                    em.timer() = 0.0f;
                    h.nextStepInto(); // [fr]
                }
                h.moveWithGene();
                if (h.moveMotion(0x25E014u))
                    em.timer() = fadd(em.timer(), 1.0f);
                h.nullSpeeds(0x25E048u, 0x25E054u);
                em.step() = static_cast<uint8_t>(h.template mem<uint8_t>(h.gene + 0x2F6u)); // the enemy's step is Gene's
            }
            else if (step < 6u)
            {
                if (step == 4u)
                {
                    h.releaseAndStart(0x25E068u, 0x25E094u, 0x39B0u, 0x39B4u);
                    h.forwardAnim(0x25E0A8u, 0x1Bu);
                    em.timerA() = 1;
                    h.template field<int16_t>(0x56Eu) = int16_t{15};
                    h.nextStepInto(); // [fr]
                }
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                if (h.moveMotion(0x25E0F8u))
                {
                    const uint32_t parts = em.partNum();
                    h.template local<uint32_t>(0u) = parts;
                    const uint32_t part = h.part(4u);
                    if (part != 0u)
                        h.spark(0x10u, {0x25E140u, 0x25E14Cu, 0x25E15Cu, 0x25E184u, 0x25E1A4u}, part, bitsToFloat(0x3DCCCCCDu), bitsToFloat(0x3E4CCCCDu));
                    h.hit(0x25E1DCu, static_cast<uint32_t>(FPU_CVT_W_S(fmul(em.timer(), 20.0f))));
                    h.heat(0x25E1F0u, em.timer());
                    h.setState(1, 4, 0, 2);
                }
                h.nullSpeeds(0x25E220u, 0x25E22Cu);
            }
            return h.leave();
        }

        // ---- func_0025E248 (the held phase of the kind with sub-objects, 6 steps) ----
        // Like cEm_heldByPlayerPhase's 0..3 (the enemy's step follows Gene's), then 4 / 5 the finish (recovery). Every update
        // the motion's effect flags (+0x3AC) decide: bit 1 = the spark and a hit for 20, bit 2 = a hit for 200, each with
        // heat; +0x56A holds them back for the update after a motion start.
        template <class Env>
        bool func25E248(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x50u);
            if (!h.enter(0x1870u, 0x50u))
                return false;
            const auto em = h.em();
            h.copyRate(0x25E264u, 0x25E27Cu);
            em.hitFlash() = 3.0f;
            h.collisionOff(0x25E29Cu);
            const uint32_t step = em.step();
            if (step < 4u)
            {
                if (step == 0u)
                {
                    h.startMotion(0x25E2F0u, h.record(0x3E4Cu), h.record(0x3E50u), 0u, 0.0f, 0u);
                    h.subs(0x25E304u, 0x25E318u, 0x25E32Cu, 0u);
                    h.template field<int16_t>(0x56Au) = int16_t{0};
                    h.nextStepInto(); // [fr]
                }
                else if (step == 2u)
                {
                    h.startMotion(0x25E364u, h.record(0x3E54u), h.record(0x3E58u), 0u, 0.0f, 0u);
                    h.subs(0x25E378u, 0x25E38Cu, 0x25E3A0u, 1u);
                    h.nextStepInto(); // [fr]
                }
                h.moveMotion(0x25E3BCu);
                h.nullSpeeds(0x25E3C8u, 0x25E3D4u);
                em.step() = static_cast<uint8_t>(h.template mem<uint8_t>(h.gene + 0x2F6u)); // the enemy's step is Gene's
            }
            else if (step < 6u)
            {
                if (step == 4u)
                {
                    h.startMotion(0x25E40Cu, h.record(0x3E5Cu), h.record(0x3E60u), 0u, 0.0f, 0u);
                    h.subs(0x25E420u, 0x25E434u, 0x25E448u, 2u);
                    h.nextStepInto(); // [fr]
                }
                if (h.moveMotion(0x25E45Cu))
                    h.call(kRecover, 0x25E46Cu, {h.s()});
                h.nullSpeeds(0x25E480u, 0x25E48Cu);
            }
            if ((em.seqFlags() & 3u) != 0u)
            {
                if ((em.seqFlags() & 1u) != 0u)
                    h.spark(0u, {0x25E4BCu, 0x25E4C8u, 0x25E4E4u, 0x25E50Cu, 0x25E52Cu}, h.gene, 1.5f, bitsToFloat(0x3F333333u));
                if (h.template field<int16_t>(0x56Au) != 0)
                {
                    if ((em.seqFlags() & 1u) != 0u)
                    {
                        h.hit(0x25E568u, 0x14u);
                        if (em.hp() <= 0)
                            em.hp() = int16_t{1};
                        h.heat(0x25E590u, 0.5f);
                    }
                    if ((em.seqFlags() & 2u) != 0u)
                    {
                        h.hit(0x25E5C0u, 0xC8u);
                        h.heat(0x25E5D8u, 0.5f);
                    }
                }
                h.template field<int16_t>(0x56Au) = int16_t{0};
            }
            else
                h.template field<int16_t>(0x56Au) = int16_t{1};
            return h.leave();
        }

        // ---- func_0025D678 (a held phase with the motion's own hits, 8 steps) ----
        // Like cEm_heldByPlayerPhase: 0 / 1 the catch, 2 / 3 the loop (the enemy's step follows Gene's; a hit for 10 at each
        // motion effect of bit 1), 4 / 5 and 6 / 7 the two finishes (15 updates of Gene's move; 4 / 5: a hit for 30 on bit 2,
        // then the recovery; 6 / 7: dead, mode 2 phase 2). Every update: the spark while +0x56A allows it.
        template <class Env>
        bool func25D678(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x60u);
            if (!h.enter(0x1870u, 0x60u))
                return false;
            const auto em = h.em();
            h.copyRate(0x25D694u, 0x25D6ACu);
            em.hitFlash() = 3.0f;
            h.collisionOff(0x25D6CCu);
            const uint32_t step = em.step();
            if (step < 2u)
            {
                if (step == 0u)
                {
                    h.releaseAndStart(0x25D6FCu, 0x25D728u, 0x31E4u, 0x31E8u);
                    h.template field<uint32_t>(0x16ECu) = 0u;
                    h.template field<int16_t>(0x56Au) = int16_t{0};
                    h.nextStepInto(); // [fr]
                }
                h.moveWithGene();
                if (h.moveMotion(0x25D75Cu))
                    h.nextStep();
                h.nullSpeeds(0x25D994u, 0x25D9A0u);
            }
            else if (step < 4u)
            {
                if (step == 2u)
                {
                    h.releaseAndStart(0x25D77Cu, 0x25D7A8u, 0x31ECu, 0x31F0u);
                    em.timerA() = 1;
                    h.nextStepInto(); // [fr]
                }
                h.moveWithGene();
                h.moveMotion(0x25D7E4u);
                h.nullSpeeds(0x25D7F0u, 0x25D7FCu);
                if ((em.seqFlags() & 1u) != 0u)
                {
                    if (em.timerA() != 0)
                    {
                        em.timerA() = 0;
                        h.hit(0x25D83Cu, 0xAu);
                        h.heat(0x25D854u, 0.5f);
                    }
                }
                else
                    em.timerA() = 1;
                em.step() = static_cast<uint8_t>(h.template mem<uint8_t>(h.gene + 0x2F6u)); // the enemy's step is Gene's
            }
            else if (step < 6u)
            {
                if (step == 4u)
                {
                    h.releaseAndStart(0x25D874u, 0x25D8A0u, 0x31F4u, 0x31F8u);
                    em.timerA() = 1;
                    h.template field<int16_t>(0x56Eu) = int16_t{15};
                    h.nextStepInto(); // [fr]
                }
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                if ((em.seqFlags() & 2u) != 0u && em.timerA() != 0)
                {
                    em.timerA() = 0;
                    h.hit(0x25D928u, 0x1Eu);
                    h.heat(0x25D940u, 1.0f);
                    if (em.hp() < 2)
                        em.hp() = int16_t{1};
                }
                if (h.moveMotion(0x25D95Cu))
                {
                    if (em.hp() < 2)
                        em.hp() = int16_t{1};
                    h.call(kRecover, 0x25D980u, {h.s()});
                }
                h.nullSpeeds(0x25D994u, 0x25D9A0u);
            }
            else if (step < 8u)
            {
                if (step == 6u)
                {
                    h.releaseAndStart(0x25D9B0u, 0x25D9DCu, 0x31FCu, 0x3200u);
                    em.timerA() = 1;
                    h.template field<int16_t>(0x56Eu) = int16_t{15};
                    h.nextStepInto(); // [fr]
                }
                const auto left = h.template field<int16_t>(0x56Eu);
                if (static_cast<int16_t>(left) != 0)
                {
                    h.countDown(left); // [fr]
                    h.moveWithGene();
                }
                if ((em.seqFlags() & 2u) != 0u && em.timerA() != 0)
                {
                    em.timerA() = 0;
                    em.hp() = int16_t{0};
                }
                if (h.moveMotion(0x25DA50u))
                {
                    em.hp() = int16_t{0};
                    h.setState(2, 2, 0, 0);
                }
                h.nullSpeeds(0x25DA80u, 0x25DA8Cu);
            }
            if ((em.seqFlags() & 3u) != 0u)
            {
                if (h.template field<int16_t>(0x56Au) != 0)
                {
                    h.template local<uint32_t>(0u) = em.partNum();
                    const uint32_t part = h.part(4u);
                    if (part != 0u)
                        h.spark(0x10u, {0x25DAE8u, 0x25DAF4u, 0x25DB04u, 0x25DB2Cu, 0x25DB4Cu}, part, bitsToFloat(0x3DCCCCCDu), bitsToFloat(0x3E4CCCCDu));
                }
                h.template field<int16_t>(0x56Au) = int16_t{0};
            }
            else
                h.template field<int16_t>(0x56Au) = int16_t{1};
            return h.leave();
        }

        // ---- func_0025D0B8 (mode 1 phase 35: the charge, 6 steps) ----
        // 0 / 1 start the charge motion and run along `home` x the speed rate until the motion ends (then aim, or step 2);
        // 2 / 3 the stop motion, `home` slowing by 0.92 a frame, then the next state; 4 / 5 keep charging for up to 60.
        // Step 2 goes to 4 while emFlags bit 0x4000000 is clear, and steps 4 and up back to 2 once it is set.
        template <class Env>
        bool func25D0B8(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x60u);
            if (!h.enter(0x1870u, 0x60u))
                return false;
            const auto em = h.em();
            const auto flags = h.template field<uint32_t>(0x16D0u);
            const auto flags2 = h.template field<uint32_t>(0x16D4u);
            const auto flags3 = h.template field<uint32_t>(0x1644u);
            const uint32_t entryStep = em.step();
            const uint32_t armed = static_cast<uint32_t>(flags) | 0x1000u; // EMFLAG_ARMOR
            flags = armed;
            if (entryStep == 2u && (armed & 0x4000000u) == 0u)
                h.stepInto(4u); // [fr]
            if (em.step() >= 4u && (static_cast<uint32_t>(flags) & 0x4000000u) != 0u)
                h.stepInto(2u); // [fr]
            // the death's next state (flag 0x800000: phase 3; else func_0025FE30: phase 2, or phase 1)
            const auto dieNext = [&](uint32_t raCheck)
            {
                if ((static_cast<uint32_t>(flags3) & 0x800000u) != 0u)
                    h.setState(2, 3, 0, 0);
                else if (h.call(kDieCheck, raCheck, {h.s(), word(0x1000000u), word(0u)}) != 0u)
                    h.setState(2, 2, 0, 0);
                else
                    h.setState(2, 1, 0, 0);
            };
            // nullSpeed.xyz = home.xyz x the speed rate (vmulx.xyz through the frame at sp + 0x10, copied to sp + 0)
            const auto homeByRate = [&]()
            {
                const __m128 home = h.loadVec(h.self + 0x5C0u);
                const __m128 scaled = PS2_VBLEND(home, PS2_VMUL(home, _mm_set1_ps(em.speedRate())), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)));
                h.storeVec(h.localAddress(0x10u), scaled);
                h.storeVec(h.localAddress(0u), scaled);
                for (uint32_t i = 0; i < 12u; i += 4u)
                    h.template field<uint32_t>(0x330u + i) = static_cast<uint32_t>(h.template local<uint32_t>(i));
            };
            const uint32_t step = em.step();
            if (step < 2u)
            {
                if (step == 0u)
                {
                    h.template field<uint32_t>(0x1710u) = 0u;
                    em.home().x() = 0.0f;
                    em.home().y() = 0.0f;
                    em.home().z() = 0.5f;
                    em.home().w() = 1.0f;
                    if (h.call(kPrepare, 0x25D17Cu, {h.s()}) != 0u)
                        h.template field<uint8_t>(0x17C3u) = static_cast<uint8_t>(h.irand(0x25D18Cu) & 1u);
                    const uint32_t sel = h.call(kByte17C3, 0x25D1ACu, {h.s()}) & 0xFFFFu;
                    h.startMotion(0x25D1D8u, h.record(0x14D8u), h.record(0x14DCu), 2u, 0.0f, sel);
                    const uint32_t base = h.call(fn::kSeBase, 0x25D1E8u, {h.s()});
                    h.sound(0x25D214u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xCu))));
                    h.sound(0x25D238u, 0u, 0x2Bu);
                    h.sound(0x25D25Cu, 0u, 0x2Eu);
                    h.call(kInitRender, 0x25D278u, {h.s(), word(0x58u), word(4u), word(0u), word(2u), word(0u)});
                    h.call(kInitRender, 0x25D294u, {h.s(), word(0x58u), word(8u), word(0u), word(2u), word(0u)});
                    h.nextStepInto(); // [fr]
                }
                em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
                if (h.moveMotion(0x25D2B4u))
                {
                    em.step() = uint8_t{2};
                    if (h.call(kHitUnitAim, 0x25D2C8u, {h.s()}) != 0u)
                    {
                        h.setState(1, 4, 4, 1);
                        return h.leave();
                    }
                }
                homeByRate();
                h.nullSpeeds(0x25D34Cu, 0x25D358u);
                em.hitFlash() = 15.0f;
                h.call(kHitCheck, 0x25D370u, {h.s(), word(0u)});
                h.call(kWallTest, 0x25D378u, {h.s()});
            }
            else if (step < 4u)
            {
                if (step == 2u)
                {
                    const uint32_t sel = h.call(kByte17C3, 0x25D388u, {h.s()}) & 0xFFFFu;
                    h.startMotion(0x25D3B4u, h.record(0x14E0u), h.record(0x14E4u), 5u, 0.0f, sel);
                    h.nextStepInto(); // [fr]
                }
                if (h.moveMotion(0x25D3C8u))
                {
                    if (em.hp() <= 0)
                    {
                        if ((static_cast<uint32_t>(flags2) & 0x100000u) != 0u)
                            h.setState(2, 2, 0, 0);
                        else
                            dieNext(0x25D434u);
                    }
                    else if (h.call(kHitUnitAim, 0x25D468u, {h.s()}) == 0u)
                        h.call(kAimNext, 0x25D478u, {h.s()});
                    return h.leave();
                }
                // home.z x= 0.92, and the copy to the null speed (60 FPS: z x sqrt 0.92, the copy x r / (1 + r) with r = sqrt 0.92,
                // km_fps60_mul_root_f0f0f1 / km_fps60_slide92_*)
                const float damp = bitsToFloat(0x3F6B851Fu);
                // d^(1/k); k = 2 a constant the compiler works out (rounded to nearest), as frame_patches.cpp slideCopy's
                const float r2 = std::sqrt(damp), r = rate::k() == 2u ? r2 : rate::root(damp);
                const float z = em.home().z();
                em.home().z() = rate::k() == 1u ? fmul(z, damp) : z * r; // [fr]
                for (uint32_t i = 0; i < 12u; i += 4u)
                {
                    if (rate::k() == 1u)
                        h.template field<uint32_t>(0x330u + i) = static_cast<uint32_t>(h.template field<uint32_t>(0x5C0u + i));
                    else
                        h.template field<float>(0x330u + i) = static_cast<float>(h.template field<float>(0x5C0u + i)) * (rate::k() == 2u ? r2 / (1.0f + r2) : rate::lastPower(r) / rate::geomSum(r)); // [fr]
                }
                h.nullSpeeds(0x25D4CCu, 0x25D4D8u);
                if ((em.seqFlags() & 0x10u) != 0u && em.hp() <= 0)
                    dieNext(0x25D52Cu);
            }
            else if (step < 6u)
            {
                if (step == 4u)
                {
                    em.timer() = 0.0f;
                    h.nextStepInto(); // [fr]
                }
                em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
                h.moveMotion(0x25D57Cu);
                homeByRate();
                h.nullSpeeds(0x25D5E0u, 0x25D5ECu);
                if (em.stepArg() == 0u)
                {
                    em.hitFlash() = 15.0f;
                    h.call(kHitCheck, 0x25D60Cu, {h.s(), word(0u)});
                }
                const uint32_t hit = h.call(kWallTest, 0x25D614u, {h.s()});
                if (hit != 0u && hit < 3u)
                    return h.leave();
                const float timer = fadd(em.timer(), em.speedRate());
                em.timer() = timer;
                if (flt(60.0f, timer))
                    h.setState(2, 2, 0, 1);
            }
            return h.leave();
        }

        // ---- func_0025ED00 and func_0025E790 (mode 2 phase 1: a death's fall, 2 steps) ----
        // step 0: the death motion pair of the kind, its sound, and for a few kinds an effect and a second sound; step 1: wait
        // for the motion's end, then mode 2 phase 2 (phase 3 with flag +0x1644 bit 0x800000).
        // kMotion: jump tables 0x443CA0 / 0x443AC0, emNo 0x205..0x279 -> group (generated from the ELF's tables: both
        // have the same groups, in this order); out of range: group 0. Group 2 is kinds 0x250 / 0x251 (an extra sound).
        constexpr uint8_t kMotion[0x75] = {6, 6, 6, 6, 7, 1, 1, 1, 1, 1, 8, 8, 8, 0, 0, 0, 0, 0, 0, 1, 0, 9, 9, 9, 9, 9, 7, 0, 0, 0, 0, 6, 9, 8, 0, 0, 0, 0, 0, 9, 9, 9, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 1, 1, 1, 9, 9, 0, 0, 9, 9, 9, 1, 2, 2, 9, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 8, 8, 8, 8, 0, 0, 0, 1, 1};
        constexpr uint32_t kSoundGroup = 2u;
        // func_0025ED00: the pack's record pairs of the groups: {first, second} when +0x3AC bit 0x200 is set, then when it is clear
        // (group 0: the pairs of a coin flip: set / clear x heads / tails)
        constexpr uint16_t kPairsED[10][4] = {{0, 0, 0, 0},
                                              {0xB44, 0xB48, 0xB3C, 0xB40},
                                              {0xB44, 0xB48, 0xB3C, 0xB40},
                                              {0xB44, 0xB48, 0xB3C, 0xB40},
                                              {0x326C, 0x3270, 0x326C, 0x3270},
                                              {0x3818, 0x381C, 0x3818, 0x381C},
                                              {0x17B8, 0x17BC, 0x17B0, 0x17B4},
                                              {0x17B8, 0x17BC, 0x17B0, 0x17B4},
                                              {0xF6C, 0xF70, 0xF64, 0xF68},
                                              {0x1398, 0x139C, 0x1390, 0x1394}};
        constexpr uint16_t kDefaultED[4][2] = {{0x370, 0x374}, {0x378, 0x37C}, {0x380, 0x384}, {0x388, 0x38C}};

        template <class Env>
        bool func25ED00(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x100u);
            if (!h.enter(0x1870u, 0x100u))
                return false;
            const auto em = h.em();
            h.effectBlock();
            const uint32_t step = em.step();
            if (step == 0u)
            {
                const uint32_t nb = h.call(kByte17C3, 0x25EDC4u, {h.s()}) & 0xFFFFu;
                const uint32_t index = static_cast<uint32_t>(em.emNo()) - 0x205u;
                const uint32_t group = index < 0x75u ? kMotion[index] : 0u;
                const bool second = (em.seqFlags() & 0x200u) != 0u;
                uint32_t recA, recB;
                if (group == 0u)
                {
                    const bool heads = (h.irand(second ? 0x25EE0Cu : 0x25EE40u) & 1u) != 0u;
                    const uint32_t row = (second ? 2u : 0u) + (heads ? 0u : 1u);
                    recA = h.record(kDefaultED[row][0]);
                    recB = h.record(kDefaultED[row][1]);
                }
                else
                {
                    const uint32_t at = second ? 0u : 2u;
                    recA = h.record(kPairsED[group][at]);
                    recB = h.record(kPairsED[group][at + 1u]);
                    if (group == kSoundGroup)
                        h.seqSound(0x25EED4u, 0x25EF04u, 0x23u);
                }
                h.startMotion(0x25F084u, recA, recB, 5u, 0.0f, nb);
                h.seqSound(0x25F08Cu, 0x25F0B8u, 8u);
                h.kindEffect(0x25F118u, 0x25F120u, 0x25F14Cu);
                h.nextStepInto(); // [fr]
            }
            if (step <= 1u)
                h.deathWait(0x25F160u, 0x25F1B8u, 0x25F1C4u);
            return h.leave();
        }

        // func_0025E790: the same with the damage volume (the vtable's +0xB0 entry) switched off and the kinds' own pairs: a coin
        // flip picks the first or the second pair (two kinds have only one pair, and 0x264 / 0x265 take theirs from a flag /
        // an effect to kill).
        constexpr uint16_t kPairsE7[10][4] = {{0x340, 0x344, 0x338, 0x33C},
                                              {0xACC, 0xAD0, 0xAD4, 0xAD8},
                                              {0xACC, 0xAD0, 0xAD4, 0xAD8},
                                              {0x31A4, 0x31A8, 0x31A4, 0x31A8},
                                              {0, 0, 0, 0},
                                              {0, 0, 0, 0},
                                              {0x1768, 0x176C, 0x1760, 0x1764},
                                              {0x1768, 0x176C, 0x1760, 0x1764},
                                              {0xF0C, 0xF10, 0xF14, 0xF18},
                                              {0x1340, 0x1344, 0x1338, 0x133C}};
        constexpr uint32_t kIrandE7[10] = {0x25E8A8u, 0x25E8DCu, 0x25E910u, 0x25E984u, 0u, 0u, 0x25EA5Cu, 0x25EA90u, 0x25EAC4u, 0x25EAF8u};

        template <class Env>
        bool func25E790(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x110u);
            if (!h.enter(0x1870u, 0x110u))
                return false;
            const auto em = h.em();
            h.effectBlock();
            h.callEntry(em.vtable() + 0xB0u, 0x25E848u);
            const Arg dmg{ee::u64(ctx, ee::v0)};
            const uint32_t step = em.step();
            if (step == 0u)
            {
                const uint32_t nb = h.call(kByte17C3, 0x25E870u, {h.s()}) & 0xFFFFu;
                const uint32_t index = static_cast<uint32_t>(em.emNo()) - 0x205u;
                const uint32_t group = index < 0x75u ? kMotion[index] : 0u;
                uint32_t recA, recB;
                if (group == 4u) // 0x264: the pair by flag +0x16D4 bit 0x10000000, and the sub-object at +0x740 told which
                {
                    const bool flagged = (static_cast<uint32_t>(h.template field<uint32_t>(0x16D4u)) & 0x10000000u) != 0u;
                    const uint32_t sub = h.template field<uint32_t>(0x740u);
                    recA = h.record(flagged ? 0x33A8u : 0x33B0u);
                    recB = h.record(flagged ? 0x33ACu : 0x33B4u);
                    if (sub != 0u)
                        h.call(kSubBytes, flagged ? 0x25E9ECu : 0x25EA1Cu, {word(sub), word(flagged ? 1u : 0u)});
                }
                else if (group == 5u) // 0x265: kills the effect (1, 2)
                {
                    recA = h.record(0x3988u);
                    recB = h.record(0x398Cu);
                    h.call(kKillEffect, 0x25EA4Cu, {h.s(), word(1u), word(2u)});
                }
                else
                {
                    const bool heads = (h.irand(kIrandE7[group]) & 1u) != 0u;
                    const uint32_t row = heads ? 0u : 2u;
                    recA = h.record(kPairsE7[group][row]);
                    recB = h.record(kPairsE7[group][row + 1u]);
                    if (group == kSoundGroup)
                        h.seqSound(0x25E944u, 0x25E974u, 0x23u);
                }
                h.startMotion(0x25EB48u, recA, recB, 5u, 0.0f, nb);
                if ((static_cast<uint32_t>(h.template field<uint32_t>(0x1644u)) & 0x800000u) == 0u)
                    if (h.call(kDieCheck, 0x25EB68u, {h.s(), word(0u), word(0u)}) != 0u)
                        h.call(kSetDamageActive, 0x25EB78u, {dmg, word(0u)});
                h.seqSound(0x25EB84u, 0x25EBB0u, 8u);
                h.kindEffect(0x25EC10u, 0x25EC18u, 0x25EC44u);
                h.nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                em.hitFlash() = 3.0f;
                em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
                h.deathWait(0x25EC70u, 0x25ECC8u, 0x25ECD4u);
            }
            return h.leave();
        }

        // ---- func_0025F1F0 (mode 2 phase 2: the death, 7 steps) ----
        // The body's collision is off. Step 0: kill the effects, no hit points, drop the weapons at +0x6F4 / +0x704, count the kill,
        // set the fade's times (+0x600 / +0x604); step 1: the tint fades, then the alpha (a bit-0x100000 death starts with its
        // effects); steps 2 / 3 wait, then release the enemy from cEmManage; with emFlags2 bit 0x1000 step 0 goes to 5 (counts
        // the kill and ends with no fade). +0x608 counts down to the end sounds.
        template <class Env>
        bool func25F1F0(Env &env, R5900Context *ctx)
        {
            HitE<Env> h(env, ctx, 0x30u);
            if (!h.enter(0x1870u, 0x30u))
                return false;
            const auto em = h.em();
            const auto flags = h.template field<uint32_t>(0x16D0u);  // emFlags
            const auto flags2 = h.template field<uint32_t>(0x16D4u); // emFlags2
            const auto objFlags = h.template field<uint32_t>(0x250u);
            const auto entryNo = h.template field<uint16_t>(0x640u);
            const auto tint = em.tint();
            const auto unk62C = h.template field<uint16_t>(0x62Cu);
            const auto unk531 = h.template field<uint8_t>(0x531u);
            constexpr uint32_t kBit = 0x100000u; // emFlags2: the fast death
            const auto bit = [&]() { return (static_cast<uint32_t>(flags2) & kBit) != 0u; };
            const auto none = [&]() { return word(0u); };
            const auto effect = [&](uint32_t ra, uint32_t kind, uint32_t id)
            {
                h.call(kSetEffect, ra, {word(kind), word(id), h.s(), none(), word(0xFFFFFFFFu), word(0xFFFFFFFFu)});
            };
            const auto killEffect = [&](uint32_t ra, uint32_t n) { h.call(kKillEffect, ra, {h.s(), word(n), word(2u)}); };
            // the kill counted once: not already dead, and an entry
            const auto countKill = [&](uint32_t raDead, uint32_t raAdd, uint32_t raNote)
            {
                if (h.call(kDeadFlag, raDead, {h.s()}) == 0u && static_cast<uint32_t>(entryNo) != 0xFFu)
                {
                    h.call(kAddKill, raAdd, {word(kKillSave)});
                    h.call(kKillNote, raNote, {h.s()});
                }
            };
            const auto notKind21F = [&]() { return em.emNo() != 0x21F || !bit(); };
            em.hitFlash() = 3.0f;
            flags = static_cast<uint32_t>(flags) | 0x10000u;
            h.collisionOff(0x25F234u);
            flags = static_cast<uint32_t>(flags) | 0x20000u;
            objFlags = static_cast<uint32_t>(objFlags) | 0x10000u;
            h.template field<uint8_t>(0x617u) = uint8_t{1};
            if (em.step() == 0u && (static_cast<uint32_t>(flags2) & 0x1000u) != 0u)
                h.stepInto(5u); // [fr]
            const uint32_t step = em.step();
            // [fr] the two fades' step (0.1; 0.05 at 60: the conditional patches at 0x25F5B4 / 0x25F7AC)
            const float fade = rate::perFrame(0x3DCCCCCDu, 0x3D4CCCCDu, rate::Per::Div);
            if (step == 0u)
            {
                killEffect(0x25F2ACu, 1u);
                killEffect(0x25F2BCu, 9u);
                h.call(kStopAnim, 0x25F2C4u, {h.s()});
                em.hp() = int16_t{0};
                if ((static_cast<uint32_t>(flags2) & 0x1000u) != 0u)
                {
                    tint.w() = 1.0f;
                    objFlags = static_cast<uint32_t>(objFlags) & ~0x10u;
                }
                const float pending = h.template field<float>(0x770u);
                if (flt(0.0f, pending))
                {
                    flags2 = static_cast<uint32_t>(flags2) | kBit;
                    h.template field<float>(0x770u) = 0.0f;
                }
                unk531 = uint8_t{0xFF};
                em.timer2() = 0.0f;
                em.timer() = 0.0f;
                if (em.stepArg() == 2u)
                {
                    em.timer() = 1.0f;
                    em.timer2() = 11.0f;
                }
                if (bit())
                {
                    if (em.stepArg() != 0u)
                    {
                        em.timer() = 1.0f;
                        em.timer2() = 11.0f;
                    }
                    else
                    {
                        em.timer() = 15.0f;
                        em.timer2() = 18.0f;
                    }
                    if (bit() && (em.emNo() == 0x249 || em.emNo() == 0x24E))
                    {
                        h.sound(0x25F3F4u, 0u, 2u);
                        killEffect(0x25F404u, 0xBu);
                        effect(0x25F424u, 0x58u, 0xB2u);
                        em.seqFlags() = static_cast<uint16_t>(em.seqFlags() | 1u);
                        h.call(kStoreMotion, 0x25F44Cu, {h.s(), word(0x1Eu), word(0x1Bu), word(0x52u), word(0u), word(0x123u)});
                        h.call(kMotionFinish, 0x25F454u, {h.s()});
                        tint.y() = 0.0f;
                        em.timer() = 1.0f;
                        em.timer2() = 11.0f;
                        tint.x() = 0.0f;
                        tint.z() = 0.0f;
                    }
                }
                unk62C = static_cast<uint16_t>(unk62C | 4u);
                if (em.stepArg() == 0u)
                {
                    if (!bit())
                    {
                        h.call(kDeathCount, 0x25F4ACu, {h.s()});
                        if (notKind21F())
                            countKill(0x25F4D4u, 0x25F4F4u, 0x25F4FCu);
                    }
                    const uint32_t w36D = h.template field<uint32_t>(0x6F4u);
                    if (w36D != 0u)
                    {
                        h.call(kSetFall, 0x25F510u, {word(w36D)});
                        h.template field<uint32_t>(0x6F4u) = 0u;
                    }
                    if ((em.emNo() ^ 0x21F) != 0)
                    {
                        const uint32_t w375 = h.template field<uint32_t>(0x704u);
                        if (w375 != 0u)
                        {
                            h.call(kSetFall, 0x25F538u, {word(w375)});
                            h.template field<uint32_t>(0x704u) = 0u;
                        }
                    }
                }
                if (static_cast<uint32_t>(entryNo) == 0xFFu && notKind21F())
                    h.call(kAddKill, 0x25F57Cu, {word(kKillSave)});
                em.timer3() = 0.0f;
                h.nextStepInto(); // [fr]
            }
            if (step <= 1u)
            {
                if (bit() || em.stepArg() == 2u)
                {
                    float x = fsub(tint.x(), fade);
                    tint.x() = x;
                    if (fle(x, 0.0f))
                        tint.x() = 0.0f;
                    const float level = tint.x();
                    tint.y() = level;
                    tint.z() = level;
                }
                const float timer = em.timer();
                if (flt(0.0f, timer))
                {
                    const float left = fsub(timer, em.speedRate());
                    em.timer() = left;
                    if (fle(left, 0.0f))
                    {
                        if (bit())
                        {
                            const int32_t kind = em.emNo();
                            if (kind == 0x223)
                            {
                                effect(0x25F698u, 0x7Bu, 0x95u);
                                if (h.call(kEmTest, 0x25F6A4u, {word(kEmManage)}) != 0u)
                                    effect(0x25F6C8u, 0x58u, 0x3Eu);
                                em.timer3() = 5.0f;
                            }
                            else if (kind == 0x21F)
                            {
                                effect(0x25F73Cu, 0x77u, 1u);
                                em.timer3() = 5.0f;
                            }
                            else if (kind == 0x249 || kind == 0x24E)
                                em.timer3() = 5.0f;
                            else
                            {
                                effect(0x25F698u, 0x58u, 0x3Du);
                                if (h.call(kEmTest, 0x25F6A4u, {word(kEmManage)}) != 0u)
                                    effect(0x25F6C8u, 0x58u, 0x3Eu);
                                em.timer3() = 5.0f;
                            }
                        }
                        else if (em.stepArg() == 2u)
                        {
                            effect(0x25F70Cu, 0x58u, 0xAu);
                            if (h.call(kEmTest, 0x25F718u, {word(kEmManage)}) != 0u)
                                effect(0x25F73Cu, 0x58u, 0x3Eu);
                            em.timer3() = 5.0f;
                        }
                    }
                }
                else
                {
                    const float timer2 = em.timer2();
                    if (flt(0.0f, timer2))
                    {
                        const float left = fsub(timer2, em.speedRate());
                        em.timer2() = left;
                        if (fle(left, 0.0f))
                        {
                            if (bit())
                            {
                                tint.w() = 0.0f;
                                em.step() = uint8_t{2};
                            }
                            else if (em.stepArg() == 2u)
                            {
                                tint.w() = 0.0f;
                                em.step() = uint8_t{2};
                            }
                        }
                    }
                    else
                    {
                        const float alpha = fsub(tint.w(), fade);
                        tint.w() = alpha;
                        if (fle(alpha, 0.0f))
                        {
                            tint.w() = 0.0f;
                            em.step() = uint8_t{2};
                        }
                    }
                }
            }
            else if (step == 2u)
            {
                if (bit())
                    em.timer() = 43.0f;
                else
                {
                    em.timer() = 30.0f;
                    if (em.stepArg() == 2u)
                        em.timer() = 45.0f;
                }
                h.nextStepInto(); // [fr]
            }
            if (step == 2u || step == 3u)
            {
                const float timer = em.timer();
                if (flt(0.0f, timer))
                    em.timer() = fsub(timer, em.speedRate());
                else
                {
                    if (em.stepArg() == 0u && bit())
                        h.call(kDeathCount, 0x25F87Cu, {h.s()});
                    if (notKind21F())
                    {
                        h.call(kBodyGone, 0x25F8A4u, {h.s()});
                        countKill(0x25F8ACu, 0x25F8CCu, 0x25F8D4u);
                    }
                    h.call(kEmDone, 0x25F8E4u, {word(kEmManage)});
                    h.call(kEmRelease, 0x25F8F0u, {word(kEmManage), h.s()});
                    h.nextStepInto(); // [fr]
                }
            }
            else if (step == 5u)
            {
                em.hp() = int16_t{0};
                em.timer3() = 0.0f;
                h.call(kDeathCount, 0x25F910u, {h.s()});
                if (notKind21F())
                {
                    h.call(kBodyGone, 0x25F938u, {h.s()});
                    countKill(0x25F940u, 0x25F964u, 0x25F96Cu);
                }
                unk531 = uint8_t{0xFF};
                h.nextStep();
            }
            // the end sounds
            const float last = em.timer3();
            if (flt(0.0f, last))
            {
                const float left = fsub(last, em.speedRate());
                em.timer3() = left;
                if (feq(left, 0.0f))
                {
                    h.sound(0x25F9E0u, 0u, 6u);
                    h.sound(0x25FA04u, 0u, 3u);
                }
            }
            return h.leave();
        }

        void add(const char *name, uint32_t address, uint32_t size, bool (*real)(RealEnv &, R5900Context *), bool (*shadow)(ShadowEnv &, R5900Context *))
        {
            kamite::native::registerFunction(handlerNative(name, address, size, "em_hits", true, real, shadow));
        }
    }

    void registerHitENatives()
    {
        add("func_0025DB70", 0x25DB70u, 0x2E8u, &guest::onFiber<&func25DB70<RealEnv>>, &func25DB70<ShadowEnv>);
        add("cEm_heldByPlayerPhase", 0x25DE58u, 0x3F0u, &guest::onFiber<&funcHeldByPlayer<RealEnv>>, &funcHeldByPlayer<ShadowEnv>);
        add("func_0025E248", 0x25E248u, 0x3B8u, &guest::onFiber<&func25E248<RealEnv>>, &func25E248<ShadowEnv>);
        add("func_0025D678", 0x25D678u, 0x4F8u, &guest::onFiber<&func25D678<RealEnv>>, &func25D678<ShadowEnv>);
        add("func_0025D0B8", 0x25D0B8u, 0x5C0u, &guest::onFiber<&func25D0B8<RealEnv>>, &func25D0B8<ShadowEnv>);
        add("func_0025ED00", 0x25ED00u, 0x4F0u, &guest::onFiber<&func25ED00<RealEnv>>, &func25ED00<ShadowEnv>);
        add("func_0025E790", 0x25E790u, 0x570u, &guest::onFiber<&func25E790<RealEnv>>, &func25E790<ShadowEnv>);
        add("func_0025F1F0", 0x25F1F0u, 0x828u, &guest::onFiber<&func25F1F0<RealEnv>>, &func25F1F0<ShadowEnv>);
        add("func_0025FA18", 0x25FA18u, 0x2E0u, &guest::onFiber<&func25FA18<RealEnv>>, &func25FA18<ShadowEnv>);
        add("func_0025FCF8", 0x25FCF8u, 0x138u, &guest::onFiber<&func25FCF8<RealEnv>>, &func25FCF8<ShadowEnv>);
    }
}
