// State handlers of the enemy classes at 0x285F78 .. 0x28CB90, native (family "em_classes"; the decomp's src/cod/00285f78.c,
// 00286aa8.c, 00286d10.c, 00287090.c, 00287268.c, 002880c8.c ... and the matched TUs that hold the rest). Each one is a step
// machine on +0x2F6, as in cls_b.cpp:
//
//     step 2k      starts the stage's motion (a pair of the pack's records), moves on to step 2k + 1 and runs it at once
//     step 2k + 1  moveMotion and the null speeds
//
// What they share is written once: the dying steps (a killed enemy's body: Death below), the fades (Fade), the pull toward
// the home point (Pull), the target-turn calls. Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the
// decomp's logic); at k > 1 they are what the fps60 hooks and conditional patches of the recompiled functions did
// (recomp/kamite.toml): every step + 1 store that runs on into the next step is km_fps60_step_ft_* (handler.h stepInto).

#include "kamite/game/enemies/enemy_handler.h"

#include <bit>

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names) the shared Enemy base doesn't have.
        constexpr uint32_t kSetActive = 0x1351D8u;    // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kCollision = 0x462FC0u;    // D_00462FC0
        constexpr uint32_t kCalcNullPart = 0x14A2B0u; // cModel_calcNullPart(self)
        constexpr uint32_t kAddNullspeed = 0x2DA9B8u; // Add_nullspeed(self)
        constexpr uint32_t kDie = 0x28FB08u;          // func_0028FB08(self)
        constexpr uint32_t kAddKill = 0x1FBEE8u;      // cCoreSave_addKillNpcNum(&D_00569B70)
        constexpr uint32_t kCoreSave = 0x569B70u;     // D_00569B70
        constexpr uint32_t kRand01 = 0x31D000u;       // fRand0_1()
        constexpr uint32_t kReleaseEm = 0x290770u;    // cEmManage_ReleaseEm(&D_005864F0, self)
        constexpr uint32_t kEmManage = 0x5864F0u;     // D_005864F0

        constexpr uint32_t kInFront = 0x291010u;      // func_00291010(&D_005864F0, point, yaw, 10.0, pi, 0, 1, 0): is the point in front?
        constexpr uint32_t kMagnitudeXZ = 0x1F7EB0u;  // capVu0MagnitudeSqXZ(a, b): f0
        constexpr uint32_t kFaceGoal = 0x2A74E0u;     // func_002A74E0(self, vec, 1)
        constexpr uint32_t kFaceTurn = 0x2A7CA0u;     // func_002A7CA0(self, vec)
        constexpr uint32_t kLineToPlayer = 0x289328u; // cEma2_ckLineToPlayer(self)
        constexpr uint32_t kGetPlayer = 0x2DB6B0u;    // Getplayer()
        constexpr uint32_t kActor = 0x289418u;        // IsAnyActorActive_289418(self)
        constexpr uint32_t kThinkClock = 0x7476B0u;   // D_007476B0: the 30 FPS frame count the staggered thinks read
        constexpr uint32_t kTalkFlags = 0x747A78u;    // D_00747A78

        // cEm00's unnamed fields (decomp unkNNN), read raw.
        constexpr uint32_t kFlags258 = 0x258u;  // int (unk258)
        constexpr uint32_t kFlags15A0 = 0x15A0u; // int (a float, the swing speed, in func_0028CB90)
        constexpr uint32_t kUnk1560 = 0x1560u;   // byte
        constexpr uint32_t kUnk1590 = 0x1590u;   // cVec: the goal point
        constexpr uint32_t kUnk1570 = 0x1570u;   // cVec: the point faced
        constexpr uint32_t kUnk15BC = 0x15BCu;   // float: the wait before the next call
        constexpr uint32_t kItem = 0x15C4u;      // int: the dropped item's handle

        // The fade of 0.1 an update becomes 0.05 at 60 FPS (conditional patch 0x3C013D4C: lui at, 0x3D4C for 0x3DCC).
        KM_NATIVE_INLINE float fadeStep() { return bitsToFloat(rate::k() == 1u ? 0x3DCCCCCDu : 0x3D4CCCCDu); } // [fr]

        template <class Env, uint32_t Frame>
        struct ClsC : Enemy<Env>
        {
            using E = Enemy<Env>;
            static constexpr uint32_t kFrame = Frame;
            ClsC(Env &e, R5900Context *c) : E(e, c, Frame) {}

            template <class T>
            view::Field<Env, T> raw(uint32_t offset) const { return this->template field<T>(offset); }

            uint32_t step() const { return this->em().step(); }
            // flags |= bits (lw, ori / or, sw)
            void orWord(uint32_t offset, uint32_t bits) const
            {
                const auto f = raw<uint32_t>(offset);
                f = static_cast<uint32_t>(f) | bits;
            }
            // func_002A8578(self, record a, record b, count, 0.0, 0, 0)
            void start(uint32_t ra, uint32_t a, uint32_t b, uint32_t count)
            {
                const uint32_t recA = this->record(a);
                const uint32_t recB = this->record(b);
                this->startMotion(ra, recA, recB, count, 0.0f, 0u);
            }
            void setActive(uint32_t ra) { this->call(kSetActive, ra, {word(kCollision), this->s(), word(0u)}); }
            void calcNull(uint32_t raCalc, uint32_t raAdd)
            {
                this->call(kCalcNullPart, raCalc, {this->s()});
                this->call(kAddNullspeed, raAdd, {this->s()});
            }
            void die(uint32_t ra) { this->call(kDie, ra, {this->s()}); }
            void addKill(uint32_t ra) { this->call(kAddKill, ra, {word(kCoreSave)}); }
            float rand01(uint32_t ra)
            {
                this->call(kRand01, ra, {});
                return this->f0();
            }
            // the sound of a growl: a timer of 0 or less sounds and draws the next wait (rand x scale + base)
            void growl(uint32_t raSound, uint32_t raRand, uint32_t se, uint32_t offset, float scale, float base)
            {
                this->sound(raSound, 2u, se);
                const float r = rand01(raRand);
                raw<float>(offset) = fadd(fmul(r, scale), base);
            }
            // timer -= speedRate (sub.s, then the store); the timer is at or under 0
            bool timerRan(uint32_t offset) const
            {
                const float t = fsub(raw<float>(offset), this->em().speedRate());
                raw<float>(offset) = t;
                return fle(t, 0.0f);
            }
            // mode = 0 (or the given), phase, step, stepArg: the end of a stage
            void setState(uint8_t mode, uint8_t phase, uint8_t step, uint8_t arg) const
            {
                this->em().mode() = mode;
                this->em().phase() = phase;
                this->em().step() = step;
                this->em().stepArg() = arg;
            }
            // flags &= ~bits
            void andNotWord(uint32_t offset, uint32_t bits) const
            {
                const auto f = raw<uint32_t>(offset);
                f = static_cast<uint32_t>(f) & ~bits;
            }
            // dest (3 floats) = the position, unless they are the same address
            void copyVec3(uint32_t destOffset) const
            {
                const uint32_t src = this->em().pos();
                if (this->self + destOffset == src)
                    return;
                for (uint32_t i = 0; i < 12u; i += 4u)
                    this->template raw<uint32_t>(destOffset + i) = this->template mem<uint32_t>(src + i);
            }
            // The position to the frame's buffer (lqc2 / sqc2), then func_00291010(&D_005864F0, buffer, yaw, 10.0, pi, 0, 1, 0)
            bool inFront(uint32_t ra, uint32_t at = 0u)
            {
                this->storeVec(this->localAddress(at), this->loadVec(this->em().pos()));
                const float yaw = this->em().rot().y();
                return this->call(kInFront, ra, {word(kEmManage), word(this->localAddress(at)), word(0u), word(1u), word(0u)},
                                  {yaw, 10.0f, bitsToFloat(0x40490FDBu)}) != 0u;
            }
            // pos.x and pos.z pulled toward home (x = x * 0.99 + home.x * 0.01) [fr] km_rate_em_keep_f3f2: the 0.99 becomes its root
            // and the 0.01 the rest of 1, before the first product
            void pullHome()
            {
                float keep = bitsToFloat(0x3F7D70A4u), share = bitsToFloat(0x3C23D70Au);
                if (rate::k() > 1u)
                {
                    keep = rate::root(keep);
                    share = 1.0f - keep;
                }
                const uint32_t pos = this->em().pos();
                const float home = this->em().home().x();
                const float x = this->template mem<float>(pos);
                this->template mem<float>(pos) = fadd(fmul(x, keep), fmul(home, share));
                const uint32_t pos2 = this->em().pos();
                const float homeZ = this->em().home().z();
                const float z = this->template mem<float>(pos2 + 8u);
                this->template mem<float>(pos2 + 8u) = fadd(fmul(z, keep), fmul(homeZ, share));
            }
            // D_007476B0 & 7 == the enemy's own slot (+0x2FC & 7) [fr] km_fps60_think_*: at 60 FPS the update after the 30 FPS
            // frame's first never thinks (own slot + 1 is never the slot), the first reads the 30 FPS frame count
            bool thinkNow()
            {
                const uint32_t mine = static_cast<uint32_t>(this->template raw<uint8_t>(0x2FCu)) & 7u;
                uint32_t clock = this->template mem<uint32_t>(kThinkClock);
                if (rate::k() > 1u)
                    clock = this->held() ? mine + 1u : rate::frame30(this->env.ram);
                return (clock & 7u) == mine;
            }
            // Getplayer(), then the turn toward its position: speed rate x step radians
            void turnToPlayer(uint32_t raPlayer, uint32_t raTurn, float step)
            {
                const uint32_t player = this->call(kGetPlayer, raPlayer, {});
                this->turnTo(raTurn, this->template mem<uint32_t>(player + 0xF0u), step);
            }
        };

        template <template <class> class H, class Env>
        bool nativeOf(Env &env, R5900Context *ctx)
        {
            H<Env> h(env, ctx);
            if (!h.enter(view::cEm00Layout::size, H<Env>::kFrame))
                return false;
            h.run();
            return h.leave();
        }
        template <template <class> class H>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(
                handlerNative(name, address, size, "em_classes", true, &guest::onFiber<&nativeOf<H, RealEnv>>, &nativeOf<H, ShadowEnv>));
        }

        // ================================================================================================================
        // Step machines with a start and moveMotion, calcNull, addNull
        // ================================================================================================================

        // func_002880C8: flags |= 0x10020, hit flash, the start (0x168), moveMotion only
        template <class Env>
        struct F2880C8 : ClsC<Env, 0x20u>
        {
            using B = ClsC<Env, 0x20u>;
            using B::B;
            void run()
            {
                this->orWord(view::cEm00Layout::gotoFlags, 0x10020u);
                this->em().hitFlash() = 3.0f;
                this->setActive(0x28810Cu);
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->start(0x288154u, 0x168u, 0x16Cu, 3u);
                    this->nextStepInto(); // [fr] step_ft 0x28815C
                }
                if (step <= 1u)
                    this->moveMotion(0x288168u);
            }
        };

        // func_002884E0: the start (0xD8), moveMotion, null part and speed
        template <class Env>
        struct F2884E0 : ClsC<Env, 0x20u>
        {
            using B = ClsC<Env, 0x20u>;
            using B::B;
            void run()
            {
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->start(0x288538u, 0xD8u, 0xDCu, 0xAu);
                    this->nextStepInto(); // [fr] step_ft 0x288540
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x28854Cu);
                    this->calcNull(0x288554u, 0x28855Cu);
                }
            }
        };

        // cEm00_stepGrowlWhileActive (0x287268): holds one pose and growls at random intervals while any actor is active
        template <class Env>
        struct F287268 : ClsC<Env, 0x20u>
        {
            using B = ClsC<Env, 0x20u>;
            using B::B;
            void run()
            {
                this->setActive(0x28728Cu);
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->orWord(view::cEm00Layout::gotoFlags, 0x10u);
                    this->start(0x2872E0u, 0x120u, 0x124u, 0xAu);
                    this->em().timer() = 10.0f;
                    this->nextStepInto(); // [fr] step_ft 0x2872F4
                }
                if (step <= 1u)
                {
                    this->em().hitFlash() = 3.0f;
                    this->moveMotion(0x28730Cu);
                    this->calcNull(0x287314u, 0x28731Cu);
                }
                if (this->call(kActor, 0x287324u, {this->s()}) != 0u) // IsAnyActorActive_289418(self)
                {
                    if (this->timerRan(view::cEm00Layout::timer))
                        this->growl(0x287374u, 0x28737Cu, 0x60u, view::cEm00Layout::timer, 30.0f, 60.0f);
                }
                else
                {
                    this->em().timer() = 10.0f;
                }
            }
        };

        // func_00287090: growls while it plays; step 2 starts the death (health 0, a kill counted), step 3 plays it
        template <class Env>
        struct F287090 : ClsC<Env, 0x20u>
        {
            using B = ClsC<Env, 0x20u>;
            using B::B;
            void run()
            {
                this->setActive(0x2870B4u);
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->orWord(view::cEm00Layout::gotoFlags, 1u);
                    this->start(0x287128u, 0x110u, 0x114u, 0u);
                    this->em().timer() = 10.0f;
                    this->nextStepInto(); // [fr] step_ft 0x28713C
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x287148u);
                    this->calcNull(0x287150u, 0x287158u);
                    if (this->timerRan(view::cEm00Layout::timer))
                        this->growl(0x2871A0u, 0x2871A8u, 0x60u, view::cEm00Layout::timer, 60.0f, 90.0f);
                    return;
                }
                if (step == 2u)
                {
                    this->em().hp() = int16_t{0};
                    this->start(0x2871F8u, 0x118u, 0x11Cu, 0u);
                    this->die(0x287200u);
                    this->addKill(0x28720Cu);
                    this->sound(0x287234u, 1u, 0x5Fu);
                    this->nextStepInto(); // [fr] step_ft 0x28723C
                }
                if (step == 2u || step == 3u)
                {
                    this->moveMotion(0x287248u);
                    this->calcNull(0x287250u, 0x287258u);
                }
            }
        };

        // ================================================================================================================
        // The death fades: cEm00_stepFadeOutAndRelease / ...B (the same code)
        // ================================================================================================================

        struct FadeRa
        {
            uint32_t die, release;
        };
        constexpr FadeRa kFadeA = {0x288CD8u, 0x288D20u};
        constexpr FadeRa kFadeB = {0x28AB88u, 0x28ABD0u};

        template <class Env, const FadeRa &R>
        struct Fade : ClsC<Env, 0x20u>
        {
            using B = ClsC<Env, 0x20u>;
            using B::B;
            void run()
            {
                this->em().hitFlash() = 3.0f;
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->die(R.die);
                    this->nextStepInto(); // [fr] step_ft (0x288CE0 / 0x28AB90)
                }
                if (step <= 1u)
                {
                    const float a = fsub(this->em().tint().w(), fadeStep()); // [fr] the fade step: the conditional patch
                    this->em().tint().w() = a;
                    if (fle(a, 0.0f))
                    {
                        this->em().tint().w() = 0.0f;
                        this->call(kReleaseEm, R.release, {word(kEmManage), this->s()});
                        this->em().step() = static_cast<uint8_t>(this->em().step() + 1u);
                    }
                }
            }
        };
        template <class Env>
        using F288C98 = Fade<Env, kFadeA>;
        template <class Env>
        using F28AB48 = Fade<Env, kFadeB>;

        // ================================================================================================================
        // The dying bodies: hit flash, a killed enemy's start (func_0028FB08, a kill counted, the death motion, its sound),
        // then the motion with the null speeds until it ends (func_00288A58, func_00288B78, func_0028A9E8)
        // ================================================================================================================

        struct DeathRa
        {
            uint32_t setActive, die, addKill, start, sound, move, rotation, speed;
            uint16_t recA, recB; // the death motion's pair
            uint16_t skipA, skipB; // a first pair every enemy but 0x2A7 / 0x2AB starts before it (0: none)
            uint32_t skipRa;
            uint8_t phase;       // the state it ends in: mode 2, this phase
        };
        constexpr DeathRa kD288A58 = {0x288A80u, 0x288AB0u, 0x288ABCu, 0x288AE8u, 0x288B10u, 0x288B24u, 0x288B54u, 0x288B60u, 0x90u, 0x94u, 0u, 0u, 0u, 2u};
        constexpr DeathRa kD288B78 = {0x288BA0u, 0x288BD0u, 0x288BDCu, 0x288C08u, 0x288C30u, 0x288C44u, 0x288C74u, 0x288C80u, 0x130u, 0x134u, 0u, 0u, 0u, 2u};
        constexpr DeathRa kD28A9E8 = {0x28AA10u, 0x28AA40u, 0x28AA4Cu, 0x28AAB8u, 0x28AAE0u, 0x28AAF4u, 0x28AB28u, 0x28AB34u, 0x98u, 0x9Cu, 0x70u, 0x74u, 0x28AA8Cu, 1u};

        template <class Env, const DeathRa &R>
        struct Death : ClsC<Env, 0x30u>
        {
            using B = ClsC<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->setActive(R.setActive);
                this->em().hitFlash() = 3.0f;
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->die(R.die);
                    this->addKill(R.addKill);
                    if (R.skipRa != 0u)
                    {
                        const int32_t no = this->em().emNo();
                        if (no != 0x2A7 && no != 0x2AB)
                            this->start(R.skipRa, R.skipA, R.skipB, 5u);
                    }
                    this->start(R.start, R.recA, R.recB, 5u);
                    this->sound(R.sound, 1u, 0x5Fu);
                    this->nextStepInto(); // [fr] step_ft
                }
                if (step <= 1u)
                {
                    if (this->moveMotion(R.move))
                    {
                        this->em().stepArg() = uint8_t{0};
                        this->em().mode() = uint8_t{2};
                        this->em().step() = uint8_t{0};
                        this->em().phase() = R.phase;
                    }
                    else
                    {
                        this->nullSpeeds(R.rotation, R.speed);
                    }
                }
            }
        };
        template <class Env>
        using F288A58 = Death<Env, kD288A58>;
        template <class Env>
        using F288B78 = Death<Env, kD288B78>;
        template <class Env>
        using F28A9E8 = Death<Env, kD28A9E8>;

        // func_00288178: like the growler's death, but the hit flash and flags first, the end by flags & 8, then two starts
        template <class Env>
        struct F288178 : ClsC<Env, 0x30u>
        {
            using B = ClsC<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->orWord(view::cEm00Layout::gotoFlags, 0x10020u);
                this->em().hitFlash() = 3.0f;
                this->setActive(0x2881C0u);
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->start(0x288228u, 0x180u, 0x184u, 3u);
                    this->nextStepInto(); // [fr] step_ft 0x288230
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x28823Cu);
                    this->calcNull(0x288244u, 0x28824Cu);
                    if ((this->template raw<uint32_t>(view::cEm00Layout::gotoFlags) & 8u) != 0u)
                    {
                        this->em().hp() = int16_t{0};
                        this->em().step() = uint8_t{2};
                    }
                    return;
                }
                if (step == 2u)
                {
                    this->start(0x288298u, 0x188u, 0x18Cu, 3u);
                    this->die(0x2882A0u);
                    this->addKill(0x2882ACu);
                    this->start(0x2882D8u, 0x90u, 0x94u, 5u);
                    this->sound(0x288300u, 1u, 0x5Fu);
                    this->nextStepInto(); // [fr] step_ft 0x288308
                }
                if (step == 2u || step == 3u)
                {
                    if (this->moveMotion(0x288314u))
                    {
                        this->em().step() = uint8_t{0};
                        this->em().phase() = uint8_t{2};
                        this->em().mode() = uint8_t{2};
                        this->em().stepArg() = uint8_t{0};
                    }
                    this->calcNull(0x288334u, 0x28833Cu);
                }
            }
        };

        // func_00287E50: a sinking, growling body: hit flash, flags, motion steps 0 .. 3 (step 2 costs 0x32 health), the fall
        // once health is gone, two growl timers
        template <class Env>
        struct F287E50 : ClsC<Env, 0x30u>
        {
            using B = ClsC<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->em().hitFlash() = 3.0f;
                this->orWord(view::cEm00Layout::gotoFlags, 0x10000u);
                this->setActive(0x287E94u);
                this->orWord(kFlags258, 0x80000000u);
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->start(0x287F0Cu, 0x168u, 0x16Cu, 3u);
                    this->nextStepInto(); // [fr] step_ft 0x287F14
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x287F20u);
                }
                else if (step == 2u || step == 3u)
                {
                    if (step == 2u)
                    {
                        this->start(0x287F54u, 0x170u, 0x174u, 3u);
                        this->em().hp() = static_cast<int16_t>(this->em().hp() - 0x32);
                        this->nextStepInto(); // [fr] step_ft 0x287F68
                    }
                    if (this->moveMotion(0x287F74u))
                        this->em().step() = uint8_t{0};
                }
                if (static_cast<int16_t>(this->em().hp()) <= 0)
                {
                    const uint32_t pos = this->em().pos();
                    const float sink = fmul(this->em().speedRate(), 0.1f);
                    this->template mem<float>(pos + 4u) = fsub(this->template mem<float>(pos + 4u), sink);
                    const uint32_t pos2 = this->em().pos();
                    if (flt(this->template mem<float>(pos2 + 4u), -5.0f))
                        this->setState(2, 2, 0, 0);
                }
                if (this->timerRan(view::cEm00Layout::timer))
                    this->growl(0x288024u, 0x28802Cu, 0x60u, view::cEm00Layout::timer, 60.0f, 90.0f);
                if (this->timerRan(view::cEm00Layout::timer2))
                    this->growl(0x28808Cu, 0x288094u, 0x51u, view::cEm00Layout::timer2, 4.0f, 8.0f);
            }
        };

        // func_00288660 (a random pair of two, the turn toward the damage taker's target for 10 updates) and func_002887D0
        template <class Env>
        struct F288660 : ClsC<Env, 0x40u>
        {
            using B = ClsC<Env, 0x40u>;
            using B::B;
            void run()
            {
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    const bool first = (this->irand(0x28869Cu) & 1u) != 0u;
                    const uint32_t recA = this->record(first ? 0x50u : 0x58u);
                    const uint32_t recB = this->record(first ? 0x54u : 0x5Cu);
                    this->sound(0x2886ECu, 1u, 0x5Cu);
                    this->startMotion(0x28870Cu, recA, recB, 5u, 0.0f, 0u);
                    this->em().timerA() = 10;
                    this->nextStepInto(); // [fr] step_ft 0x28871C
                }
                if (step > 1u)
                    return;
                const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0 (0x288688, 0x288720)
                if (left != 0u)
                {
                    const uint32_t q = this->template raw<uint32_t>(0x670u); // the damage taker's record
                    this->em().timerA() = static_cast<int32_t>(left - 1u);
                    const uint32_t from = this->template mem<uint32_t>(q + 0x34u);
                    if (from != 0u)
                    {
                        const float rate = this->em().speedRate();
                        this->call(fn::kSetTgtTurn, 0x28875Cu, {this->s(), word(this->template mem<uint32_t>(from + 0xF0u))}, {fmul(rate, bitsToFloat(0x3EC90FDBu))});
                    }
                }
                if (this->moveMotion(0x288764u))
                {
                    if ((this->template raw<uint32_t>(view::cEm00Layout::gotoFlags) & 0x80u) != 0u)
                    {
                        this->setState(0, 7, 0x10, 0);
                        return;
                    }
                    this->setState(0, 4, 0, 0);
                }
                this->calcNull(0x2887B0u, 0x2887B8u);
            }
        };
        template <class Env>
        struct F2887D0 : ClsC<Env, 0x20u>
        {
            using B = ClsC<Env, 0x20u>;
            using B::B;
            void run()
            {
                this->setActive(0x2887F4u);
                this->orWord(view::cEm00Layout::gotoFlags, 2u);
                const uint32_t step = this->step();
                if (step > 1u)
                    return;
                if (step == 0u)
                {
                    if ((this->irand(0x288824u) & 1u) != 0u)
                        this->start(0x288858u, 0xA8u, 0xACu, 0xAu);
                    else
                        this->start(0x288888u, 0xB0u, 0xB4u, 0xAu);
                    if (this->em().stepArg() == 0u)
                        this->sound(0x2888BCu, 1u, 0x5Cu);
                    this->nextStepInto(); // [fr] step_ft 0x2888C4
                }
                if (this->moveMotion(0x2888D0u))
                {
                    if ((this->template raw<uint32_t>(view::cEm00Layout::gotoFlags) & 0x80u) != 0u)
                    {
                        this->setState(0, 7, 0x12, 0);
                        return;
                    }
                    this->setState(0, 2, 0, 0);
                }
                this->call(kCalcNullPart, 0x28891Cu, {this->s()});
            }
        };

        // ================================================================================================================
        // The pull toward home: func_002865F0, func_0028A560 (start, copy the position to home, then pull while moving)
        // ================================================================================================================

        template <class Env>
        struct F2865F0 : ClsC<Env, 0x20u>
        {
            using B = ClsC<Env, 0x20u>;
            using B::B;
            void run()
            {
                const uint32_t step = this->step();
                if (step > 1u)
                    return;
                if (step == 0u)
                {
                    this->start(0x286648u, 0x140u, 0x144u, 0xAu);
                    this->copyVec3(view::cEm00Layout::home);
                    this->nextStepInto(); // [fr] step_ft 0x286678
                }
                this->pullHome();
                this->moveMotion(0x2866D4u);
                this->calcNull(0x2866DCu, 0x2866E4u);
            }
        };

        template <class Env>
        struct F28A560 : ClsC<Env, 0x20u>
        {
            using B = ClsC<Env, 0x20u>;
            using B::B;
            void run()
            {
                const uint32_t step = this->step();
                if (step > 1u)
                    return;
                if (step == 0u)
                {
                    const int32_t no = this->em().emNo();
                    if (no == 0x2A7 || no == 0x2AB)
                        this->start(0x28A600u, 0x78u, 0x7Cu, 5u);
                    else
                        this->start(0x28A5CCu, 0x50u, 0x54u, 5u);
                    this->copyVec3(view::cEm00Layout::home);
                    this->nextStepInto(); // [fr] step_ft 0x28A630
                }
                this->pullHome();
                this->orWord(kFlags15A0, 1u);
                this->moveMotion(0x28A698u);
                this->calcNull(0x28A6A0u, 0x28A6A8u);
            }
        };

        // func_0028E420: a talking enemy: faces Gene, plays one motion, then the model, the voice and the position follow-up
        template <class Env>
        struct F28E420 : ClsC<Env, 0x30u>
        {
            using B = ClsC<Env, 0x30u>;
            using B::B;
            void run()
            {
                if ((this->template mem<uint32_t>(kTalkFlags) & 0x40000000u) != 0u)
                    return;
                this->call(0x28E580u, 0x28E450u, {}); // cEmBase_setTalkButton()
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->startMotion(0x28E494u, this->record(0xCu), 0u, 0u, 0.0f, 0u);
                    this->nextStepInto(); // [fr] step_ft 0x28E49C
                }
                if (step <= 1u)
                {
                    this->turnToPlayer(0x28E4A8u, 0x28E4C8u, bitsToFloat(0x3DC90FDBu));
                    this->moveMotion(0x28E4D0u);
                }
                this->call(0x14FB48u, 0x28E4D8u, {this->s()}); // cObjBase_SetSeqEffect
                this->call(0x149EB8u, 0x28E4E0u, {this->s()}); // cModel_calcParts
                this->call(0x152A20u, 0x28E4ECu, {word(this->self + 0x448u), this->s()}); // IK_InverseKinematics(self + 0x448, self)
                this->call(0x14A038u, 0x28E4F4u, {this->s()}); // cModel_calcWorldParts
                this->call(0x2A87E8u, 0x28E500u, {this->s(), word(0u)}); // func_002A87E8(self, 0)
                const uint32_t handle = this->template raw<uint32_t>(0x1550u);
                if (this->call(0x2CBCF0u, 0x28E514u, {word(fn::kSound), word(handle)}) != 0u) // cSnd_SeEndCk
                {
                    const uint32_t h = this->call(fn::kSeCall, 0x28E53Cu,
                                                  {word(fn::kSound), word(1u), word(0x12u), this->s(), word(0u), word(0u), word(0u), word(0u)});
                    this->template raw<uint32_t>(0x1550u) = h;
                }
                this->copyVec3(view::cEm00Layout::posA);
            }
        };

        // func_00288350: walks on until the point ahead is in front of it, then a second motion that ends the state
        template <class Env>
        struct F288350 : ClsC<Env, 0x30u>
        {
            using B = ClsC<Env, 0x30u>;
            using B::B;
            void run()
            {
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->template raw<uint8_t>(kUnk1560) = uint8_t{5};
                    this->start(0x2883D0u, 0x140u, 0x144u, 0xAu);
                    this->nextStepInto(); // [fr] step_ft 0x2883D8
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x2883E4u);
                    this->calcNull(0x2883ECu, 0x2883F4u);
                    if (this->inFront(0x288434u))
                        this->nextStep();
                    return;
                }
                if (step == 2u)
                {
                    this->start(0x288478u, 0x48u, 0x4Cu, 0xAu);
                    this->orWord(view::cEm00Layout::gotoFlags, 2u);
                    this->nextStepInto(); // [fr] step_ft 0x28848C
                }
                if (step == 2u || step == 3u)
                {
                    this->orWord(view::cEm00Layout::gotoFlags, 1u);
                    if (this->moveMotion(0x2884A4u))
                        this->setState(0, 2, 0, 0);
                    this->calcNull(0x2884C4u, 0x2884CCu);
                }
            }
        };

        // ================================================================================================================
        // The knocked-about enemies that drift home: func_00286AA8, cEm00_updateKnockDrift, func_00286D10
        // ================================================================================================================

        struct DriftPair
        {
            uint16_t a, b;
        };
        constexpr DriftPair kDrift286AA8[5] = {{0xC0, 0xC4}, {0xC8, 0xCC}, {0xD0, 0xD4}, {0xD8, 0xDC}, {0x148, 0x14C}}; // by stepArg, 5+ is 0

        template <class Env, uint32_t Frame>
        struct Drift : ClsC<Env, Frame>
        {
            using B = ClsC<Env, Frame>;
            using B::B;
            // the end of a drift: back to the wait, facing the goal (func_002A74E0 / func_002A7CA0), mode 0 phase 4
            void goAndWait(uint32_t raGoal, uint32_t raTurn)
            {
                this->call(kFaceGoal, raGoal, {this->s(), word(this->self + kUnk1590), word(1u)});
                this->call(kFaceTurn, raTurn, {this->s(), word(this->self + kUnk1570)});
                this->setState(0, 4, 0, 0);
            }
        };

        template <class Env>
        struct F286AA8 : Drift<Env, 0x40u>
        {
            using B = Drift<Env, 0x40u>;
            using B::B;
            void run()
            {
                const bool front = this->inFront(0x286B00u);
                const uint32_t step = this->step();
                if (step > 1u)
                    return;
                if (step == 0u)
                {
                    this->orWord(view::cEm00Layout::gotoFlags, 1u);
                    const uint32_t arg = this->em().stepArg();
                    const DriftPair &p = kDrift286AA8[arg < 5u ? arg : 0u];
                    this->start(0x286BC0u, p.a, p.b, 0xAu);
                    this->copyVec3(view::cEm00Layout::home);
                    this->nextStepInto(); // [fr] step_ft 0x286BF0
                }
                this->pullHome();
                if (flt(0.0f, this->em().tint().w()))
                {
                    this->moveMotion(0x286C64u);
                    this->calcNull(0x286C6Cu, 0x286C74u);
                }
                bool go = false;
                if (this->template raw<uint8_t>(kUnk1560) != 5u)
                {
                    if (flt(this->em().playerDist(), 16.0f) && this->call(kLineToPlayer, 0x286CACu, {this->s()}) != 0u)
                        go = true;
                    else if (!front)
                        go = true;
                }
                if (go || (this->template raw<uint32_t>(view::cEm00Layout::gotoFlags) & 8u) != 0u)
                    this->goAndWait(0x286CD8u, 0x286CE4u);
            }
        };

        // cEm00_updateKnockDrift (0x2866F8)
        template <class Env>
        struct F2866F8 : Drift<Env, 0x50u>
        {
            using B = Drift<Env, 0x50u>;
            using B::B;
            void run()
            {
                const bool front = this->inFront(0x286758u);
                this->setActive(0x286770u);
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    this->andNotWord(view::cEm00Layout::gotoFlags, 1u);
                    this->start(0x2867ECu, 0x28u, 0x2Cu, 0xAu);
                    this->copyVec3(view::cEm00Layout::home);
                    this->nextStepInto(); // [fr] step_ft 0x28681C
                }
                if (step <= 1u)
                {
                    this->orWord(view::cEm00Layout::gotoFlags, 2u);
                    this->pullHome();
                    this->moveMotion(0x286884u);
                    this->calcNull(0x28688Cu, 0x286894u);
                    if ((this->template raw<uint32_t>(view::cEm00Layout::gotoFlags) & 0x40u) != 0u)
                        return;
                    if (this->template raw<uint8_t>(kUnk1560) != 5u)
                    {
                        if (flt(this->em().playerDist(), 16.0f) && this->call(kLineToPlayer, 0x2868DCu, {this->s()}) != 0u)
                            this->em().step() = uint8_t{2};
                        if (!front)
                            this->em().step() = uint8_t{2};
                    }
                    if ((this->template raw<uint32_t>(view::cEm00Layout::gotoFlags) & 8u) != 0u)
                        this->em().step() = uint8_t{2};
                    if (!fle(this->template raw<float>(kUnk15BC), 0.0f))
                        return;
                    const float wait = fadd(fmul(this->rand01(0x286930u), 90.0f), 90.0f);
                    this->template raw<float>(kUnk15BC) = wait;
                    if (front)
                        this->sound(0x286974u, 1u, 0x5Au);
                    return;
                }
                if (step == 2u)
                {
                    this->start(0x2869A8u, 0x30u, 0x34u, 0xAu);
                    this->andNotWord(view::cEm00Layout::gotoFlags, 1u);
                    this->template raw<uint8_t>(kUnk1560) = uint8_t{0};
                    this->nextStepInto(); // [fr] step_ft 0x2869C8
                }
                if (step == 2u || step == 3u)
                {
                    if (this->moveMotion(0x2869D4u))
                    {
                        this->call(kMagnitudeXZ, 0x2869E8u, {word(this->self + kUnk1590), word(this->em().pos())});
                        const float d = this->f0();
                        if (flt(d, 1.0f))
                        {
                            const float dy = fsub(this->template raw<float>(kUnk1590 + 4u), this->template mem<float>(this->em().pos() + 4u));
                            const float ady = flt(dy, 0.0f) ? -dy : dy;
                            if (flt(ady, 1.0f))
                            {
                                this->setState(0, 0, 0, 0);
                                return;
                            }
                        }
                        this->goAndWait(0x286A5Cu, 0x286A68u);
                    }
                    this->calcNull(0x286A84u, 0x286A8Cu);
                }
            }
        };

        // func_00286D10: a drifting enemy that rolls toward its goal point (+0x1590) and turns at its own think
        template <class Env>
        struct F286D10 : Drift<Env, 0x40u>
        {
            using B = Drift<Env, 0x40u>;
            using B::B;
            void run()
            {
                this->call(kMagnitudeXZ, 0x286D38u, {word(this->self + kUnk1590), word(this->em().pos())});
                const float dist = this->f0(); // f20: the squared distance to the goal in x z
                this->andNotWord(view::cEm00Layout::gotoFlags, 1u);
                if (this->thinkNow())
                {
                    this->call(kFaceGoal, 0x286D78u, {this->s(), word(this->self + kUnk1590), word(1u)});
                    this->call(kFaceTurn, 0x286D84u, {this->s(), word(this->self + kUnk1570)});
                }
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    const int32_t no = this->em().emNo();
                    const bool special = no == 0x2A7 || no == 0x2AB;
                    if (static_cast<int16_t>(this->em().hp()) < static_cast<int16_t>(this->em().hpMax()))
                    {
                        if (special)
                            this->start(0x286E74u, 0x40u, 0x44u, 0xAu);
                        else
                            this->start(0x286E74u, 0xB8u, 0xBCu, 0xAu);
                    }
                    else if (special)
                    {
                        this->start(0x286EA8u, 0x38u, 0x3Cu, 0xAu);
                    }
                    else if ((this->irand(0x286E20u) & 1u) != 0u)
                    {
                        this->start(0x286E74u, 0x38u, 0x3Cu, 0xAu);
                    }
                    else
                    {
                        this->start(0x286E74u, 0x40u, 0x44u, 0xAu);
                    }
                    this->sound(0x286ED0u, 1u, 0x5Au);
                    this->nextStepInto(); // [fr] step_ft 0x286ED8
                }
                if (step <= 1u)
                {
                    this->call(fn::kSetTgtTurn, 0x286EF4u, {this->s(), word(this->self + kUnk1570)}, {bitsToFloat(0x3DC90FDBu)});
                    if (this->moveMotion(0x286EFCu) && (this->template raw<uint32_t>(view::cEm00Layout::gotoFlags) & 0x200u) == 0u && flt(100.0f, dist) &&
                        this->em().emNo() != 0x2A7 && this->em().emNo() != 0x2AB && (this->irand(0x286F4Cu) & 7u) == 0u)
                    {
                        this->em().step() = uint8_t{2};
                        this->orWord(view::cEm00Layout::gotoFlags, 0x200u);
                    }
                    this->calcNull(0x286F70u, 0x286F78u);
                    if (flt(dist, 1.0f))
                    {
                        const float dy = fsub(this->template raw<float>(kUnk1590 + 4u), this->template mem<float>(this->em().pos() + 4u));
                        const float ady = flt(dy, 0.0f) ? -dy : dy;
                        if (flt(ady, 1.0f))
                            this->setState(0, 0, 0, 0);
                    }
                    return;
                }
                if (step == 2u)
                {
                    this->start(0x28700Cu, 0x178u, 0x17Cu, 0xAu);
                    this->sound(0x287034u, 1u, 0x5Cu);
                    this->nextStepInto(); // [fr] step_ft 0x28703C
                }
                if (step == 2u || step == 3u)
                {
                    this->call(fn::kSetTgtTurn, 0x287058u, {this->s(), word(this->self + kUnk1570)}, {bitsToFloat(0x3DC90FDBu)});
                    if (this->moveMotion(0x287060u))
                        this->em().step() = uint8_t{0};
                    this->calcNull(0x287070u, 0x287078u);
                }
            }
        };

        // ================================================================================================================
        // cEm00_stepPatrolAttackDrop (0x285F78): walks to Gene (steps 0 .. 5), one of three attacks (6, 7), the drop (8 .. 13)
        // ================================================================================================================

        template <class Env>
        struct F285F78 : ClsC<Env, 0x50u>
        {
            using B = ClsC<Env, 0x50u>;
            using B::B;
            static constexpr float kTurn = 0.049087386f; // the turn toward Gene, radians a 30 FPS frame x the speed rate
            static_assert(std::bit_cast<uint32_t>(kTurn) == 0x3D490FDBu);
            uint32_t flags() const { return this->template raw<uint32_t>(view::cEm00Layout::gotoFlags); }
            // the end of a walk or an attack: the drop (flag 4 not yet set) or the attack
            uint8_t nextAfterWalk() const { return (flags() & 4u) == 0u ? uint8_t{8} : uint8_t{6}; }
            // step 6: sound, then the attack's motion: the record the roll picks (0x2A7 / 0x2AB always the first)
            void startAttack()
            {
                const int32_t no = this->em().emNo();
                uint32_t recOffset = 0xE0u;
                if (no != 0x2A7 && no != 0x2AB)
                {
                    const uint32_t roll = this->irand(0x28628Cu) % 3u;
                    recOffset = roll == 1u ? 0xE8u : roll == 2u ? 0xF0u : 0xE0u;
                }
                const uint32_t rec = this->record(recOffset);
                this->sound(0x286308u, 1u, 0x5Du);
                this->startMotion(0x286328u, rec, rec, 0xAu, 0.0f, 0u);
            }
            // step 9, once the motion's flag 1 is up and no item is out: the drop, aimed at the enemy, and the dying call
            void dropItem()
            {
                if ((this->em().seqFlags() & 1u) == 0u)
                    return;
                if (this->template raw<uint32_t>(kItem) != 0u)
                    return;
                const uint32_t made = this->call(0x2923E8u, 0x286464u, {word(kEmManage), word(this->em().pos()), word(this->template raw<uint32_t>(view::cEm00Layout::dropItem)), word(0u)});
                this->template raw<uint32_t>(kItem) = made;
                if (made != 0u)
                {
                    // two zero vectors (w stays 1.0: sqc2 vf0), the item aims at the enemy
                    this->setLocalVec(0x0u, 0.0f, 0.0f, 0.0f, 1.0f);
                    this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                    this->call(0x1C2280u, 0x2864A4u, {word(made), this->s(), word(10u), word(this->localAddress(0x0u)), word(this->localAddress(0x10u))});
                }
                this->orWord(view::cEm00Layout::gotoFlags, 4u);
                this->die(0x2864B8u);
            }
            void run()
            {
                if (this->step() == 0u && (flags() & 0x40u) == 0u && flt(this->em().playerDist(), 100.0f))
                {
                    if (!this->inFront(0x286008u))
                    {
                        const uint8_t to = nextAfterWalk();
                        this->stepInto(to); // [fr] step_ft 0x286024
                    }
                }
                const uint32_t item = this->template raw<uint32_t>(kItem);
                if (item != 0u && this->call(0x1C2490u, 0x28603Cu, {word(item)}) != 0u) // IsEntryActive_1C2490
                {
                    this->template raw<uint32_t>(kItem) = 0u;
                    this->die(0x286050u);
                }
                switch (this->step())
                {
                case 0:
                    this->start(0x2860A4u, 0x48u, 0x4Cu, 0xAu);
                    this->nextStepInto(); // [fr] step_ft 0x2860AC
                    [[fallthrough]];
                case 1:
                    if (this->moveMotion(0x2860B8u))
                        this->nextStep();
                    this->calcNull(0x286394u, 0x28639Cu);
                    break;
                case 2:
                    this->start(0x2860FCu, 0x28u, 0x2Cu, 0xAu);
                    this->nextStepInto(); // [fr] step_ft 0x286104
                    [[fallthrough]];
                case 3:
                {
                    this->orWord(view::cEm00Layout::gotoFlags, 1u);
                    if (flt(0.0f, this->em().tint().w()))
                    {
                        this->moveMotion(0x28612Cu);
                        this->calcNull(0x286134u, 0x28613Cu);
                    }
                    if ((flags() & 0x40u) != 0u)
                        return;
                    if (!this->thinkNow()) // [fr] km_fps60_think_v0_v1
                        return;
                    if (!flt(this->em().playerDist(), 100.0f))
                        return;
                    if (!this->inFront(0x2861C8u))
                        this->nextStep();
                    break;
                }
                case 4:
                    this->start(0x2861FCu, 0x30u, 0x34u, 0xAu);
                    this->nextStepInto(); // [fr] step_ft 0x286204
                    [[fallthrough]];
                case 5:
                    if ((this->em().seqFlags() & 2u) == 0u)
                        this->turnToPlayer(0x286220u, 0x286240u, kTurn);
                    if (this->moveMotion(0x286248u))
                        this->em().step() = nextAfterWalk();
                    this->calcNull(0x286394u, 0x28639Cu);
                    break;
                case 6:
                    this->startAttack();
                    this->nextStepInto(); // [fr] step_ft 0x286330
                    [[fallthrough]];
                case 7:
                    this->orWord(view::cEm00Layout::gotoFlags, 1u);
                    this->turnToPlayer(0x286344u, 0x286364u, kTurn);
                    if (flt(400.0f, this->em().playerDist()))
                        return;
                    this->moveMotion(0x28638Cu);
                    this->calcNull(0x286394u, 0x28639Cu);
                    break;
                case 8:
                    this->start(0x2863D0u, 0xF8u, 0xFCu, 0xAu);
                    this->nextStepInto(); // [fr] step_ft 0x2863D8
                    [[fallthrough]];
                case 9:
                    this->turnToPlayer(0x2863E4u, 0x286404u, kTurn);
                    if (this->moveMotion(0x28640Cu))
                        this->nextStep();
                    this->calcNull(0x286428u, 0x286430u);
                    this->dropItem();
                    return;
                case 10:
                    this->start(0x2864ECu, 0x100u, 0x104u, 0xAu);
                    this->nextStepInto(); // [fr] step_ft 0x2864F4
                    [[fallthrough]];
                case 11:
                    this->turnToPlayer(0x286500u, 0x286520u, kTurn);
                    this->moveMotion(0x286528u);
                    this->calcNull(0x286530u, 0x286538u);
                    if (this->template raw<uint32_t>(kItem) != 0u)
                        return;
                    this->nextStep();
                    break;
                case 12:
                    this->start(0x286580u, 0x108u, 0x10Cu, 0xAu);
                    this->nextStepInto(); // [fr] step_ft 0x286588
                    [[fallthrough]];
                case 13:
                    this->turnToPlayer(0x286594u, 0x2865B4u, kTurn);
                    if (this->moveMotion(0x2865BCu))
                        this->em().step() = uint8_t{6};
                    this->calcNull(0x2865D0u, 0x2865D8u);
                    break;
                default:
                    break;
                }
            }
        };

        // ================================================================================================================
        // func_0028BEC8: one motion started at a point set by the entry number (entryNo % 15: 14.0 .. 0.0), and
        // func_0028CB90: the swing of part 0x1D (hanging accessories)
        // ================================================================================================================

        template <class Env>
        struct F28CB90 : ClsC<Env, 0xF0u>
        {
            using B = ClsC<Env, 0xF0u>;
            using B::B;
            static constexpr float kMax = 0.5235988f;   // the swing's limit
            static_assert(std::bit_cast<uint32_t>(kMax) == 0x3F060A92u);
            static constexpr uint32_t kPart = 0x1Du;
            // the enemies that swing (emNo 0x21A + i, the decomp's switch)
            static bool swings(int32_t no)
            {
                switch (no)
                {
                case 0x21A: case 0x21B: case 0x21C: case 0x21D: case 0x21E: case 0x225: case 0x22C: case 0x22D:
                case 0x22E: case 0x22F: case 0x248: case 0x249: case 0x24C: case 0x24D: case 0x24E: case 0x252:
                    return true;
                default:
                    return false;
                }
            }
            void run()
            {
                if (!swings(this->em().emNo()))
                    return;
                const uint32_t n = this->template raw<uint8_t>(0x2B4u); // partNum
                this->template local<uint32_t>(0x0u) = n;               // cOmBase_childAt's dead store
                uint32_t part = 0u;
                if (0x1Du < n)
                    part = this->template mem<uint32_t>(this->template raw<uint32_t>(0x278u) + 4u * kPart);
                if (part == 0u)
                    return;
                this->setLocalVec(0x50u, 0.0f, 0.0f, 0.0f, 1.0f); // push: sqc2 vf0
                const uint32_t mtx = part + 0x80u;
                this->call(0x147568u, 0x28CC24u, {word(this->localAddress(0x10u)), word(mtx)}); // MtxInverse(inv, part->mtx)
                this->storeVec(this->localAddress(0x70u), this->loadVec(this->self + kUnk1590));
                this->call(0x30A2B0u, 0x28CC44u, {word(this->localAddress(0x70u)), word(this->localAddress(0x10u)), word(this->localAddress(0x70u))}); // sceVu0ApplyMatrix
                this->storeVec(this->localAddress(0x60u), this->loadVec(this->localAddress(0x70u)));
                if (rate::k() > 1u) // [fr] km_rate_em_swing_point: the point the bone left behind, as the whole 30 FPS frame's move
                {
                    const float k = static_cast<float>(rate::k()), arm = 0.03f;
                    const auto px = this->template local<float>(0x60u), py = this->template local<float>(0x64u), pz = this->template local<float>(0x68u);
                    const float x = px, y = py, z = pz;
                    px = x * k;
                    py = y * k;
                    pz = arm + (z - arm) * k;
                }
                const float f0 = this->template local<float>(0x60u), f1 = this->template local<float>(0x68u);
                float f13 = fmul(f0, f0);
                const float f12 = this->template local<float>(0x64u);
                const float f2s = fmul(f1, f1);
                this->template local<float>(0x50u) = f0;
                this->template local<float>(0x54u) = f12;
                this->template local<float>(0x58u) = f1;
                f13 = fadd(f13, f2s);
                f13 = ps2FpuSqrt(this->ctx->fcr31, f13);
                this->call(0x1F8180u, 0x28CC84u, {}, {f12, f13}); // capVu0Atan2(push.y, length)
                float a = -this->f0();
                const float top = kMax, bottom = -kMax;
                if (flt(top, a))
                    a = top;
                if (flt(a, bottom))
                    a = bottom;
                const auto rotX = this->template mem<float>(part + 0x100u);
                float x = rotX;
                x = Enemy<Env>::addShare(x, fmul(a, 0.5f)); // [fr] km_rate_em_add_f0f0f1
                rotX = x;
                const auto speed = this->template raw<float>(kFlags15A0);
                x = Enemy<Env>::addShare(x, speed);         // [fr] km_rate_em_add_f0f0f1
                rotX = x;
                if (flt(top, x))
                {
                    rotX = top;
                    this->template raw<uint32_t>(kFlags15A0) = 0u;
                }
                if (flt(static_cast<float>(rotX), bottom))
                {
                    rotX = bottom;
                    this->template raw<uint32_t>(kFlags15A0) = 0u;
                }
                const float rate4 = this->em().speedRate();
                const float damp = fsub(1.0f, fmul(rate4, bitsToFloat(0x3E4CCCCDu)));
                float sp = fmul(static_cast<float>(speed), damp);
                speed = sp;
                this->template local<float>(0x58u) = bitsToFloat(0x3CF5C28Fu);
                float r = -static_cast<float>(rotX);
                this->template local<uint32_t>(0x50u) = 0u;
                this->template local<uint32_t>(0x54u) = 0u;
                r = fmul(fmul(r, 0.5f), rate4);
                sp = fadd(sp, r);
                speed = sp;
                this->call(0x30A2B0u, 0x28CD88u, {word(this->localAddress(0x50u)), word(mtx), word(this->localAddress(0x50u))}); // sceVu0ApplyMatrix(push, mtx, push)
                if (this->self + kUnk1590 != this->localAddress(0x50u))
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        this->template raw<uint32_t>(kUnk1590 + i) = this->template local<uint32_t>(0x50u + i);
            }
        };

        template <class Env>
        struct F28BEC8 : ClsC<Env, 0x20u>
        {
            using B = ClsC<Env, 0x20u>;
            using B::B;
            void run()
            {
                if ((this->template mem<uint32_t>(kTalkFlags) & 0x40000000u) != 0u)
                    return;
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    const uint32_t rank = static_cast<uint32_t>(this->em().entryNo()) % 15u;
                    const float start = static_cast<float>(14u - rank); // 14.0 .. 0.0 (the original's table)
                    const uint32_t kind = this->template raw<uint8_t>(0x1540u);
                    const uint32_t i = kind < 27u ? kind : 0u;
                    this->startMotion(i == 26u ? 0x28C2FCu : 0x28C2D0u, this->record(0x80u + 4u * i), 0u, 0u, start, 0u);
                    this->nextStepInto(); // [fr] step_ft 0x28C304
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x28C310u);
                    this->calcNull(0x28C318u, 0x28C320u);
                }
                this->call(0x14FB48u, 0x28C328u, {this->s()}); // cObjBase_SetSeqEffect
                this->call(0x149EB8u, 0x28C330u, {this->s()}); // cModel_calcParts
                this->call(0x152A20u, 0x28C33Cu, {word(this->self + 0x448u), this->s()}); // IK_InverseKinematics(self + 0x448, self)
                this->call(0x14A038u, 0x28C344u, {this->s()}); // cModel_calcWorldParts
                this->call(0x28CEA8u, 0x28C34Cu, {this->s()});
                this->call(0x28D7E8u, 0x28C354u, {this->s()});
                this->call(0x28CB90u, 0x28C35Cu, {this->s()});
                this->copyVec3(view::cEm00Layout::posA);
            }
        };
    }

    // Family "em_classes" (KAMITE_NATIVE_OFF=em_classes: the recompiled functions with their hooks).
    void registerClsCNatives()
    {
        add<F2880C8>("func_002880C8", 0x2880C8u, 0xB0u);
        add<F2884E0>("func_002884E0", 0x2884E0u, 0x90u);
        add<F287268>("cEm00_stepGrowlWhileActive", 0x287268u, 0x150u);
        add<F287090>("func_00287090", 0x287090u, 0x1D8u);
        add<F288C98>("cEm00_stepFadeOutAndRelease", 0x288C98u, 0xA8u);
        add<F28AB48>("cEm00_stepFadeOutAndReleaseB", 0x28AB48u, 0xA8u);
        add<F288A58>("func_00288A58", 0x288A58u, 0x120u);
        add<F288B78>("func_00288B78", 0x288B78u, 0x120u);
        add<F28A9E8>("func_0028A9E8", 0x28A9E8u, 0x160u);
        add<F288178>("func_00288178", 0x288178u, 0x1D8u);
        add<F287E50>("func_00287E50", 0x287E50u, 0x278u);
        add<F288660>("func_00288660", 0x288660u, 0x170u);
        add<F2887D0>("func_002887D0", 0x2887D0u, 0x160u);
        add<F2865F0>("func_002865F0", 0x2865F0u, 0x108u);
        add<F28A560>("func_0028A560", 0x28A560u, 0x158u);
        add<F28E420>("func_0028E420", 0x28E420u, 0x160u);
        add<F288350>("func_00288350", 0x288350u, 0x190u);
        add<F286AA8>("func_00286AA8", 0x286AA8u, 0x268u);
        add<F2866F8>("cEm00_updateKnockDrift", 0x2866F8u, 0x3B0u);
        add<F286D10>("func_00286D10", 0x286D10u, 0x380u);
        add<F285F78>("cEm00_stepPatrolAttackDrop", 0x285F78u, 0x678u);
        add<F28CB90>("func_0028CB90", 0x28CB90u, 0x240u);
        add<F28BEC8>("func_0028BEC8", 0x28BEC8u, 0x4D0u);
    }
}
