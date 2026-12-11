// Small state handlers of the enemy classes at 0x27E3F8 .. 0x282D68, native (family "em_classes"; the decomp's
// src/cod/0027c790.c, 0027ce70.c, 0027e3f8.c ... 00282bb0.c). Each one is a step machine on +0x2F6:
//
//     step 2k      starts the stage's motion (a pair of the pack's records), moves on to step 2k + 1 and runs it at once
//     step 2k + 1  moveMotion; at the motion's end some stages clear mode / phase / step / stepArg
//
// Most of them are one table (Machine below): per stage which records the stepArg / +0x15B0 flag picks, the motion
// count, the blend (2 when the +0x15B0 flag is set), timerA, a sound, and the return addresses of the original's call
// sites (two steps that share code in the original share an address here). The rest are written out:
//
//     func_0027E3F8, func_0027E438   no start / start + null speeds
//     func_0027F970                  records by the target's health, flags +0x1560, the +0x5F0 / +0x568 upkeep
//     func_00280000, func_002801F8   records by a roll (is the target held? irand), sound, the end depends on it again
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they are what the
// fps60 hooks of the recompiled functions did (recomp/kamite.toml): every step + 1 store that runs on into the next
// step is km_fps60_step_ft_* (handler.h stepInto). The 60 FPS patches are nothing else for these functions.

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names) the shared Enemy base doesn't have.
        constexpr uint32_t kGetPlayer = 0x2DB6B0u;     // Getplayer()
        constexpr uint32_t kSetMotionStep = 0x158288u; // SetMotionStep(self, f12)
        constexpr uint32_t kTargetHeld = 0x26F1D8u;    // func_0026F1D8(target)
        constexpr uint32_t kGameLevel = 0x1FA010u;     // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kUpkeep = 0x280EB8u;        // func_00280EB8(self, 0, which)
        constexpr uint32_t kCoreSave = 0x569B70u;      // D_00569B70

        // cEm00's unnamed fields (decomp unkNNN), read raw.
        constexpr uint32_t kFlags1560 = 0x1560u; // int: bit 0 / 1 set by func_0027F970
        constexpr uint32_t kUnk568 = 0x568u;     // short

        // (short) of a call's result, as the argument register gets it (sll 16, sra 16)
        KM_NATIVE_INLINE uint32_t asShort(uint32_t v) { return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(static_cast<uint16_t>(v)))); }

        // A motion pair: the pack table's offsets of the two records, and the return address of the call that starts it.
        struct Pair
        {
            uint16_t a, b;
            uint32_t ra;
        };
        // Which pair of a stage is picked.
        enum Pick : uint8_t
        {
            kOne,     // pair 0
            kArgNz,   // stepArg != 0
            kFlag,    // the +0x15B0 flag
            kArgFlag, // (stepArg != 0) * 2 + flag
            kArg,     // pair stepArg, 0 past the pairs
        };
        enum Option : uint8_t
        {
            kBlend = 1u,  // blend frames = 2 when the +0x15B0 flag is set
            kTimerA = 2u, // timerA = 1 after the start
        };
        struct Stage
        {
            Pick pick;
            uint8_t count; // motion count (the start call's a3)
            uint8_t options;
            uint32_t motionRa; // moveMotion's return address (of both steps of the stage)
            bool end;          // the motion's end clears mode / phase / step / stepArg
            uint32_t seBase, seCall; // a sound after the start (GetSeqSEBase's and cSnd_SeCall's return addresses), 0: none
            Pair pair[6];
        };
        struct Machine
        {
            uint32_t frame;
            uint32_t raPlayer, raStep; // Gene's speed rate goes to the enemy and SetMotionStep first (0: not)
            uint8_t stages;
            Stage stage[4];
        };

        constexpr Machine kM27F570 = {0x20u, 0u, 0u, 1, {{kOne, 5, 0, 0x27F5DCu, false, 0u, 0u, {{0xC, 0x10, 0x27F5C8u}}}}};
        constexpr Machine kM27F5F0 = {0x20u, 0u, 0u, 1, {{kArg, 5, 0, 0x27F69Cu, false, 0u, 0u, {{0x2C, 0x30, 0x27F658u}, {0x34, 0x38, 0x27F688u}}}}};
        constexpr Machine kM27F6B0 = {0x20u, 0u, 0u, 1, {{kArgNz, 5, 0, 0x27F754u, true, 0u, 0u, {{0x3C, 0x40, 0x27F740u}, {0x3C, 0x44, 0x27F710u}}}}};
        constexpr Machine kM27F780 = {0x20u, 0u, 0u, 3,
                                      {{kArgNz, 5, 0, 0x27F864u, false, 0u, 0u, {{0x48, 0x4C, 0x27F818u}, {0x48, 0x50, 0x27F850u}}},
                                       {kOne, 5, 0, 0x27F864u, false, 0u, 0u, {{0x48, 0x58, 0x27F850u}}},
                                       {kOne, 5, 0, 0x27F8ACu, true, 0u, 0u, {{0x48, 0x60, 0x27F898u}}}}};
        constexpr Machine kM27F8D8 = {0x20u, 0u, 0u, 1, {{kOne, 5, 0, 0x27F944u, true, 0u, 0u, {{0x64, 0x68, 0x27F930u}}}}};
        constexpr Machine kM27FB48 = {0x20u, 0u, 0u, 1, {{kOne, 5, kTimerA, 0x27FBBCu, true, 0u, 0u, {{0x78, 0x7C, 0x27FBA0u}}}}};
        constexpr Machine kM27FBE8 = {0x20u, 0u, 0u, 3,
                                      {{kOne, 5, kTimerA, 0x27FC6Cu, false, 0u, 0u, {{0x14, 0x18, 0x27FC50u}}},
                                       {kOne, 5, kTimerA, 0x27FCD8u, true, 0u, 0u, {{0x1C, 0x20, 0x27FCBCu}}},
                                       {kOne, 5, kTimerA, 0x27FCD8u, true, 0u, 0u, {{0x24, 0x28, 0x27FCBCu}}}}};
        constexpr Machine kM27FD00 = {0x20u, 0u, 0u, 1, {{kArgNz, 5, kTimerA, 0x27FDACu, true, 0u, 0u, {{0x80, 0x84, 0x27FD90u}, {0x80, 0x88, 0x27FD60u}}}}};
        constexpr Machine kM27FDD8 = {0x20u, 0u, 0u, 1, {{kArgNz, 5, kTimerA, 0x27FE84u, true, 0u, 0u, {{0x8C, 0x90, 0x27FE68u}, {0x8C, 0x94, 0x27FE38u}}}}};
        constexpr Machine kM27FEB0 = {0x20u, 0u, 0u, 4,
                                      {{kOne, 5, 0, 0x27FF48u, false, 0u, 0u, {{0x138, 0x13C, 0x27FF34u}}},
                                       {kOne, 5, 0, 0x27FF48u, false, 0u, 0u, {{0x140, 0x144, 0x27FF34u}}},
                                       {kOne, 5, 0, 0x27FF90u, true, 0u, 0u, {{0x140, 0x144, 0x27FF7Cu}}},
                                       {kOne, 5, 0, 0x27FFECu, false, 0u, 0u, {{0x150, 0x154, 0x27FFD8u}}}}};
        constexpr Machine kM2803F0 = {0x30u, 0u, 0u, 1,
                                      {{kArgNz, 2, 0, 0x2804D0u, true, 0x280494u, 0x2804BCu, {{0x100, 0x104, 0x280484u}, {0x100, 0x104, 0x280454u}}}}};
        constexpr Machine kM2804F8 = {0x30u, 0u, 0u, 1,
                                      {{kArg, 2, 0, 0x280670u, false, 0x280634u, 0x28065Cu,
                                        {{0xA8, 0xAC, 0x2805F0u}, {0xA0, 0xA4, 0x2805F0u}, {0xB0, 0xB4, 0x2805F0u}, {0xB8, 0xBC, 0x2805F0u}, {0xC0, 0xC4, 0x2805F0u}, {0xC8, 0xCC, 0x280624u}}}}};
        constexpr Machine kM280688 = {0x20u, 0u, 0u, 2,
                                      {{kOne, 2, 0, 0x280714u, false, 0u, 0u, {{0x158, 0x15C, 0x280700u}}},
                                       {kOne, 2, 0, 0x28075Cu, false, 0u, 0u, {{0x160, 0x164, 0x280748u}}}}};
        constexpr Machine kM280770 = {0x30u, 0u, 0u, 3,
                                      {{kOne, 2, 0, 0x280864u, false, 0x2807ECu, 0x280814u, {{0x120, 0x124, 0x2807DCu}}},
                                       {kOne, 2, 0, 0x280864u, false, 0u, 0u, {{0x128, 0x12C, 0x280850u}}},
                                       {kOne, 2, 0, 0x2808ACu, true, 0u, 0u, {{0x130, 0x134, 0x280898u}}}}};
        constexpr Machine kM2808D8 = {0x30u, 0x2808F4u, 0x280908u, 3,
                                      {{kOne, 2, 0, 0x280990u, false, 0u, 0u, {{0x168, 0x16C, 0x28097Cu}}},
                                       {kOne, 2, 0, 0x280990u, false, 0u, 0u, {{0x170, 0x174, 0x28097Cu}}},
                                       {kOne, 2, 0, 0x2809D8u, true, 0u, 0u, {{0x178, 0x17C, 0x2809C4u}}}}};
        constexpr Machine kM281D10 = {0x20u, 0u, 0u, 1, {{kOne, 5, kBlend, 0x281D88u, false, 0u, 0u, {{0xC, 0x10, 0x281D74u}}}}};
        constexpr Machine kM281D98 = {0x20u, 0u, 0u, 1, {{kArg, 5, kBlend, 0x281E50u, false, 0u, 0u, {{0x2C, 0x30, 0x281E10u}, {0x34, 0x38, 0x281E3Cu}}}}};
        constexpr Machine kM281E60 = {0x20u, 0u, 0u, 1, {{kArgNz, 5, kBlend, 0x281F0Cu, true, 0u, 0u, {{0x54, 0x58, 0x281EF8u}, {0x54, 0x5C, 0x281ECCu}}}}};
        constexpr Machine kM281F38 = {0x20u, 0u, 0u, 3,
                                      {{kArgNz, 5, kBlend, 0x282010u, false, 0u, 0u, {{0x60, 0x64, 0x281FCCu}, {0x60, 0x68, 0x281FFCu}}},
                                       {kOne, 5, kBlend, 0x282010u, false, 0u, 0u, {{0x6C, 0x70, 0x281FFCu}}},
                                       {kOne, 5, kBlend, 0x282054u, true, 0u, 0u, {{0x74, 0x78, 0x282040u}}}}};
        constexpr Machine kM282080 = {0x20u, 0u, 0u, 1, {{kOne, 5, kBlend, 0x2820F8u, true, 0u, 0u, {{0x7C, 0x80, 0x2820E4u}}}}};
        constexpr Machine kM282120 = {0x20u, 0u, 0u, 1, {{kFlag, 5, 0, 0x2821C4u, true, 0u, 0u, {{0x84, 0x88, 0x2821B0u}, {0x8C, 0x90, 0x282180u}}}}};
        constexpr Machine kM2821F0 = {0x20u, 0u, 0u, 3,
                                      {{kFlag, 5, 0, 0x2822A4u, false, 0u, 0u, {{0x14, 0x18, 0x282290u}, {0x3C, 0x40, 0x282260u}}},
                                       {kFlag, 5, 0, 0x282360u, true, 0u, 0u, {{0x1C, 0x20, 0x28234Cu}, {0x44, 0x48, 0x28231Cu}}},
                                       {kFlag, 5, 0, 0x282360u, true, 0u, 0u, {{0x24, 0x28, 0x28234Cu}, {0x4C, 0x50, 0x28231Cu}}}}};
        constexpr Machine kM282388 = {0x20u, 0u, 0u, 1, {{kArgNz, 5, kBlend, 0x282434u, true, 0u, 0u, {{0x94, 0x98, 0x282420u}, {0x94, 0x9C, 0x2823F4u}}}}};
        constexpr Machine kM282460 = {0x20u, 0u, 0u, 1,
                                      {{kArgFlag, 5, 0, 0x28254Cu, true, 0u, 0u,
                                        {{0xA0, 0xA4, 0x282538u}, {0xAC, 0xB0, 0x282508u}, {0xA0, 0xA8, 0x282508u}, {0xAC, 0xB4, 0x282508u}}}}};
        constexpr Machine kM282578 = {0x20u, 0u, 0u, 4,
                                      {{kOne, 5, kBlend, 0x28261Cu, false, 0u, 0u, {{0x138, 0x13C, 0x282608u}}},
                                       {kOne, 5, kBlend, 0x28261Cu, false, 0u, 0u, {{0x140, 0x144, 0x282608u}}},
                                       {kOne, 5, kBlend, 0x282660u, true, 0u, 0u, {{0x148, 0x14C, 0x28264Cu}}},
                                       {kOne, 5, kBlend, 0x2826B8u, false, 0u, 0u, {{0x150, 0x154, 0x2826A4u}}}}};
        constexpr Machine kM2826C8 = {0x20u, 0u, 0u, 1,
                                      {{kArgFlag, 2, 0, 0x2827B4u, false, 0u, 0u,
                                        {{0xE8, 0xEC, 0x2827A0u}, {0xF8, 0xFC, 0x282770u}, {0xF0, 0xF4, 0x282770u}, {0x100, 0x104, 0x282770u}}}}};
        constexpr Machine kM2827C8 = {0x20u, 0u, 0u, 1,
                                      {{kArg, 2, kBlend, 0x282918u, false, 0u, 0u,
                                        {{0xC0, 0xC4, 0x2828D4u}, {0xB8, 0xBC, 0x2828D4u}, {0xC8, 0xCC, 0x2828D4u}, {0xD0, 0xD4, 0x2828D4u}, {0xD8, 0xDC, 0x2828D4u}, {0xD0, 0xD4, 0x282904u}}}}};
        constexpr Machine kM282928 = {0x20u, 0u, 0u, 2,
                                      {{kOne, 2, kBlend, 0x2829C0u, false, 0u, 0u, {{0x158, 0x15C, 0x2829ACu}}},
                                       {kOne, 2, kBlend, 0x282A04u, false, 0u, 0u, {{0x160, 0x164, 0x2829F0u}}}}};
        constexpr Machine kM282A18 = {0x20u, 0u, 0u, 3,
                                      {{kFlag, 2, 0, 0x282B08u, false, 0u, 0u, {{0x108, 0x10C, 0x282AF4u}, {0x120, 0x124, 0x282AC4u}}},
                                       {kFlag, 2, 0, 0x282B08u, false, 0u, 0u, {{0x110, 0x114, 0x282AF4u}, {0x128, 0x12C, 0x282AC4u}}},
                                       {kFlag, 2, 0, 0x282B88u, true, 0u, 0u, {{0x118, 0x11C, 0x282B74u}, {0x130, 0x134, 0x282B44u}}}}};
        constexpr Machine kM282BB0 = {0x30u, 0x282BCCu, 0x282BE0u, 3,
                                      {{kFlag, 2, 0, 0x282CBCu, false, 0u, 0u, {{0x168, 0x16C, 0x282CA8u}, {0x180, 0x184, 0x282C78u}}},
                                       {kFlag, 2, 0, 0x282CBCu, false, 0u, 0u, {{0x170, 0x174, 0x282CA8u}, {0x188, 0x18C, 0x282C78u}}},
                                       {kFlag, 2, 0, 0x282D3Cu, true, 0u, 0u, {{0x178, 0x17C, 0x282D28u}, {0x190, 0x194, 0x282CF8u}}}}};

        template <class Env>
        struct ClsB : Enemy<Env>
        {
            using E = Enemy<Env>;
            ClsB(Env &e, R5900Context *c, uint32_t frameSize) : E(e, c, frameSize) {}

            template <class T>
            view::Field<Env, T> raw(uint32_t offset) const { return this->template field<T>(offset); }

            bool flag() const { return static_cast<uint8_t>(raw<uint8_t>(view::cEm00Layout::gotoFlags)) != 0u; } // lbu +0x15B0
            uint32_t arg() const { return static_cast<uint8_t>(this->em().stepArg()); }
            // func_002A8578(self, record a, record b, count, 0.0, blend, 0)
            void start(uint32_t ra, const Pair &p, uint32_t count, uint32_t blend)
            {
                const uint32_t recA = this->record(p.a);
                const uint32_t recB = this->record(p.b);
                this->startMotion(ra, recA, recB, count, 0.0f, blend);
            }
            // the motion's end: back to mode 0 phase 0 step 0 stepArg 0
            void finish() const { this->setState(0, 0, 0, 0); }
            bool moveEnd(uint32_t ra)
            {
                if (!this->moveMotion(ra))
                    return false;
                finish();
                return true;
            }
            // sound(1, (short)GetSeqSEBase(self))
            void seCall(uint32_t raBase, uint32_t raCall)
            {
                const uint32_t b = this->call(fn::kSeBase, raBase, {this->s()});
                this->sound(raCall, 1u, asShort(b));
            }
        };

        // ================================================================================================================
        // The stage tables
        // ================================================================================================================

        template <class Env, const Machine &M>
        struct Stages : ClsB<Env>
        {
            using B = ClsB<Env>;
            Stages(Env &e, R5900Context *c) : B(e, c, M.frame) {}

            void run()
            {
                if (M.raPlayer != 0u)
                {
                    // Gene's speed rate: the enemy takes it as it is, and SetMotionStep gets it
                    const uint32_t gene = this->call(kGetPlayer, M.raPlayer, {});
                    const float rate = this->template mem<float>(gene + 0x5A8u);
                    this->em().speedRate() = rate;
                    rateCopied(this->env, this->self, rate, gene, false); // [fr] km_fps60_halved_store (0x280904 / 0x282BDC): Gene's
                    this->call(kSetMotionStep, M.raStep, {this->s()}, {rate});
                }
                const uint32_t step = this->em().step();
                if (step >= 2u * static_cast<uint32_t>(M.stages))
                    return;
                const Stage &st = M.stage[step / 2u];
                if ((step & 1u) == 0u)
                    setup(st);
                if (st.end)
                    this->moveEnd(st.motionRa);
                else
                    this->moveMotion(st.motionRa);
            }
            void setup(const Stage &st)
            {
                uint32_t i = 0;
                switch (st.pick)
                {
                case kArgNz: i = this->arg() != 0u ? 1u : 0u; break;
                case kFlag: i = this->flag() ? 1u : 0u; break;
                case kArgFlag: i = (this->arg() != 0u ? 2u : 0u) + (this->flag() ? 1u : 0u); break;
                case kArg:
                {
                    uint32_t n = 0; // the pairs the stage has (the last used one has a nonzero return address)
                    while (n < 6u && st.pair[n].ra != 0u)
                        ++n;
                    i = this->arg() < n ? this->arg() : 0u;
                    break;
                }
                default: break;
                }
                const bool blend = (st.options & kBlend) != 0u && this->flag();
                this->start(st.pair[i].ra, st.pair[i], st.count, blend ? 2u : 0u);
                if ((st.options & kTimerA) != 0u)
                    this->em().timerA() = 1;
                if (st.seBase != 0u)
                    this->seCall(st.seBase, st.seCall);
                this->nextStepInto(); // [fr] step_ft (the store of step + 1 that runs on into the next step)
            }
        };

        template <const Machine &M, class Env>
        bool stagesNative(Env &env, R5900Context *ctx)
        {
            Stages<Env, M> h(env, ctx);
            if (!h.enter(view::cEm00Layout::size, M.frame))
                return false;
            h.run();
            return h.leave();
        }

        // ================================================================================================================
        // func_0027E3F8, func_0027E438
        // ================================================================================================================

        template <class Env>
        struct Move27E3F8 : ClsB<Env>
        {
            Move27E3F8(Env &e, R5900Context *c) : ClsB<Env>(e, c, 0x10u) {}
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                    this->nextStepInto(); // [fr] step_ft 0x27E41C
                if (step <= 1u)
                    this->moveMotion(0x27E428u);
            }
        };
        template <class Env>
        bool native27E3F8(Env &env, R5900Context *ctx)
        {
            Move27E3F8<Env> h(env, ctx);
            if (!h.enter(view::cEm00Layout::size, 0x10u))
                return false;
            h.run();
            return h.leave();
        }

        template <class Env>
        struct Move27E438 : ClsB<Env>
        {
            Move27E438(Env &e, R5900Context *c) : ClsB<Env>(e, c, 0x30u) {}
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->start(0x27E494u, Pair{0x190, 0x194, 0u}, 0u, 0u);
                    this->nextStepInto(); // [fr] step_ft 0x27E49C
                }
                if (step <= 1u)
                {
                    this->moveMotion(0x27E4B0u);
                    this->nullSpeeds(0x27E4BCu, 0x27E4C8u);
                }
            }
        };
        template <class Env>
        bool native27E438(Env &env, R5900Context *ctx)
        {
            Move27E438<Env> h(env, ctx);
            if (!h.enter(view::cEm00Layout::size, 0x30u))
                return false;
            h.run();
            return h.leave();
        }

        // ================================================================================================================
        // func_00280000, func_002801F8: the start depends on whether the target is held (func_0026F1D8) and a roll
        // ================================================================================================================

        struct Roll
        {
            uint32_t raHeld, raIrandHeld, raIrand; // the held test, the irand of the held / the free branch
            Pair held;                             // held: either irand outcome starts this
            Pair free[3];                          // not held: irand % 3
            uint32_t seBase, seCall, motionRa, raHeldEnd;
        };
        constexpr Roll kR280000 = {0x280040u, 0x280050u, 0x2800A8u, {0x110, 0x114, 0x280120u},
                                   {{0xD0, 0xD4, 0x280120u}, {0xD8, 0xDC, 0x280120u}, {0xE0, 0xE4, 0x280150u}}, 0x280160u, 0x280188u, 0x28019Cu, 0x2801ACu};
        constexpr Roll kR2801F8 = {0x280238u, 0x280248u, 0x2802A0u, {0x118, 0x11C, 0x280318u},
                                   {{0xE8, 0xEC, 0x280318u}, {0xE8, 0xF4, 0x280318u}, {0xE8, 0xFC, 0x280348u}}, 0x280358u, 0x280380u, 0x280394u, 0x2803A4u};

        template <class Env, const Roll &R>
        struct Rolled : ClsB<Env>
        {
            using B = ClsB<Env>;
            Rolled(Env &e, R5900Context *c) : B(e, c, 0x40u) {}
            bool targetHeld(uint32_t ra, uint32_t target) { return this->call(kTargetHeld, ra, {word(target)}) != 0u; }
            void run()
            {
                const uint32_t target = this->template raw<uint32_t>(view::cEm00Layout::target); // read on every entry
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    if (targetHeld(R.raHeld, target))
                    {
                        this->irand(R.raIrandHeld); // &1: both outcomes are the same pair
                        this->start(R.held.ra, R.held, 2u, 0u);
                    }
                    else
                    {
                        const Pair &p = R.free[this->irand(R.raIrand) % 3u];
                        this->start(p.ra, p, 2u, 0u);
                    }
                    this->seCall(R.seBase, R.seCall);
                    this->nextStepInto(); // [fr] step_ft
                }
                if (step <= 1u && this->moveMotion(R.motionRa))
                {
                    if (targetHeld(R.raHeldEnd, target))
                        this->setState(0, 0x10, 2, 0);
                    else
                        this->setState(0, 0, 0, 0);
                }
            }
        };
        template <const Roll &R, class Env>
        bool rolledNative(Env &env, R5900Context *ctx)
        {
            Rolled<Env, R> h(env, ctx);
            if (!h.enter(view::cEm00Layout::size, 0x40u))
                return false;
            h.run();
            return h.leave();
        }

        // ================================================================================================================
        // func_0027F970
        // ================================================================================================================

        template <class Env>
        struct Func27F970 : ClsB<Env>
        {
            using B = ClsB<Env>;
            Func27F970(Env &e, R5900Context *c) : B(e, c, 0x30u) {}

            void run()
            {
                const auto flags = this->template raw<int32_t>(kFlags1560);
                flags = static_cast<int32_t>(static_cast<int32_t>(flags) | 1);
                const uint32_t target = this->template raw<uint32_t>(view::cEm00Layout::target);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    // the target's health at most half: roll for the special start
                    bool low = false;
                    if (target != 0u)
                    {
                        const int32_t hpMax = this->template mem<int16_t>(target + view::cEm00Layout::hpMax);
                        const int32_t hp = this->template mem<int16_t>(target + view::cEm00Layout::hp);
                        low = hpMax / 2 >= hp;
                    }
                    if (low && (this->irand(0x27F9F0u) & 1u) != 0u)
                    {
                        this->start(0x27FA24u, Pair{0x98, 0x9C, 0u}, 5u, 0u);
                    }
                    else
                    {
                        const uint32_t level = this->call(kGameLevel, 0x27FA38u, {word(kCoreSave)});
                        if (static_cast<int32_t>(level) >= 3)
                            this->start(0x27FA6Cu, Pair{0x6C, 0x74, 0u}, 5u, 0u);
                        else
                            this->start(0x27FA9Cu, Pair{0x6C, 0x70, 0u}, 5u, 0u);
                    }
                    this->template raw<int16_t>(kUnk568) = int16_t{1};
                    this->em().timerA() = 1;
                    this->nextStepInto(); // [fr] step_ft 0x27FAB0
                }
                if (step <= 1u)
                    this->moveEnd(0x27FABCu);
                const uint32_t seq = this->em().seqFlags();
                if ((seq & 1u) != 0u)
                {
                    if (this->em().timerA() != 0)
                    {
                        this->em().timerA() = 0;
                        this->call(kUpkeep, 0x27FB00u, {this->s(), word(0u), word(0u)});
                        this->call(kUpkeep, 0x27FB10u, {this->s(), word(0u), word(1u)});
                        this->template raw<int16_t>(kUnk568) = int16_t{0};
                    }
                }
                else
                {
                    this->em().timerA() = 1;
                }
                if (static_cast<int16_t>(this->template raw<int16_t>(kUnk568)) != 0)
                    flags = static_cast<int32_t>(static_cast<int32_t>(flags) | 2);
            }
        };
        template <class Env>
        bool native27F970(Env &env, R5900Context *ctx)
        {
            Func27F970<Env> h(env, ctx);
            if (!h.enter(view::cEm00Layout::size, 0x30u))
                return false;
            h.run();
            return h.leave();
        }

        template <const Machine &M>
        void addStages(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(
                handlerNative(name, address, size, "em_classes", true, &guest::onFiber<&stagesNative<M, RealEnv>>, &stagesNative<M, ShadowEnv>));
        }
        template <const Roll &R>
        void addRolled(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(
                handlerNative(name, address, size, "em_classes", true, &guest::onFiber<&rolledNative<R, RealEnv>>, &rolledNative<R, ShadowEnv>));
        }
    }

    // Family "em_classes" (KAMITE_NATIVE_OFF=em_classes: the recompiled functions with their hooks).
    void registerClsBNatives()
    {
        kamite::native::registerFunction(
            handlerNative("func_0027E3F8", 0x27E3F8u, 0x40u, "em_classes", true, &guest::onFiber<&native27E3F8<RealEnv>>, &native27E3F8<ShadowEnv>));
        kamite::native::registerFunction(
            handlerNative("func_0027E438", 0x27E438u, 0xA8u, "em_classes", true, &guest::onFiber<&native27E438<RealEnv>>, &native27E438<ShadowEnv>));
        kamite::native::registerFunction(
            handlerNative("func_0027F970", 0x27F970u, 0x1D8u, "em_classes", true, &guest::onFiber<&native27F970<RealEnv>>, &native27F970<ShadowEnv>));
        addRolled<kR280000>("func_00280000", 0x280000u, 0x1F8u);
        addRolled<kR2801F8>("func_002801F8", 0x2801F8u, 0x1F8u);

        addStages<kM27F570>("func_0027F570", 0x27F570u, 0x80u);
        addStages<kM27F5F0>("func_0027F5F0", 0x27F5F0u, 0xC0u);
        addStages<kM27F6B0>("func_0027F6B0", 0x27F6B0u, 0xD0u);
        addStages<kM27F780>("func_0027F780", 0x27F780u, 0x158u);
        addStages<kM27F8D8>("func_0027F8D8", 0x27F8D8u, 0x98u);
        addStages<kM27FB48>("func_0027FB48", 0x27FB48u, 0xA0u);
        addStages<kM27FBE8>("func_0027FBE8", 0x27FBE8u, 0x118u);
        addStages<kM27FD00>("func_0027FD00", 0x27FD00u, 0xD8u);
        addStages<kM27FDD8>("func_0027FDD8", 0x27FDD8u, 0xD8u);
        addStages<kM27FEB0>("func_0027FEB0", 0x27FEB0u, 0x150u);
        addStages<kM2803F0>("func_002803F0", 0x2803F0u, 0x108u);
        addStages<kM2804F8>("func_002804F8", 0x2804F8u, 0x190u);
        addStages<kM280688>("func_00280688", 0x280688u, 0xE8u);
        addStages<kM280770>("func_00280770", 0x280770u, 0x168u);
        addStages<kM2808D8>("func_002808D8", 0x2808D8u, 0x130u);
        addStages<kM281D10>("func_00281D10", 0x281D10u, 0x88u);
        addStages<kM281D98>("func_00281D98", 0x281D98u, 0xC8u);
        addStages<kM281E60>("func_00281E60", 0x281E60u, 0xD8u);
        addStages<kM281F38>("func_00281F38", 0x281F38u, 0x148u);
        addStages<kM282080>("func_00282080", 0x282080u, 0xA0u);
        addStages<kM282120>("func_00282120", 0x282120u, 0xD0u);
        addStages<kM2821F0>("func_002821F0", 0x2821F0u, 0x198u);
        addStages<kM282388>("func_00282388", 0x282388u, 0xD8u);
        addStages<kM282460>("func_00282460", 0x282460u, 0x118u);
        addStages<kM282578>("func_00282578", 0x282578u, 0x150u);
        addStages<kM2826C8>("func_002826C8", 0x2826C8u, 0x100u);
        addStages<kM2827C8>("func_002827C8", 0x2827C8u, 0x160u);
        addStages<kM282928>("func_00282928", 0x282928u, 0xF0u);
        addStages<kM282A18>("func_00282A18", 0x282A18u, 0x198u);
        addStages<kM282BB0>("func_00282BB0", 0x282BB0u, 0x1B8u);
    }
}
