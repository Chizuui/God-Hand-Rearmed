// Mode 1 (hit reaction) phase handlers, group A, native (family "em_hits"; the decomp's src/cod/0024f050.c, 0024c3c8.c,
// 0024da80.c). An enemy that has been hit plays one of these as its phase's handler, a step a game update:
//
//     func_0024F050   the get-up wait: plays the motion of its kind, may look at the attacker, waits on timerB, then attacks
//     func_0024C3C8   the recovery wait (turn, wait, attack on timer2 after three waits)
//     func_0024DA80   the guard wait (like the recovery wait, may also start a counter)
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they are what the
// fps60 hooks of the recompiled functions did (recomp/kamite.toml): exact countdown loads of timerA / timerB
// (km_fps60_em_cd_*: handler.h exactLoad) and the step stores the step hold reads (km_fps60_step_ft_*: stepInto).
//
// The emNo switches are the ELF's jump tables, one group each (generated: the group tables and their comment lines).

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names) the shared Enemy base doesn't have.
        constexpr uint32_t kBlendFrames = 0x276468u; // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kFaceAttacker = 0x26F120u; // func_0026F120(self)
        constexpr uint32_t kHeld = 0x26F1D8u;         // func_0026F1D8(self)
        constexpr uint32_t kGameLevel = 0x1FA010u;    // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kRecover = 0x2705D8u;      // func_002705D8(self)
        constexpr uint32_t kRecoverHeld = 0x270C78u;  // func_00270C78(self)
        constexpr uint32_t kCounter = 0x274238u;      // func_00274238(self, 0): a counter attack
        constexpr uint32_t kNextAction = 0x262AA8u;   // func_00262AA8(self)

        constexpr uint32_t kCoreSave = 0x569B70u; // D_00569B70
        constexpr uint32_t kEasyFlag = 0x5CB010u; // D_005CB010 (unsigned char)

        // cEm00's unnamed fields (decomp unkNNN), read raw.
        constexpr uint32_t kUnk698 = 0x698u, kUnk6EC = 0x6ECu;
        constexpr uint32_t kUnk17C3 = 0x17C3u, kUnk17BB = 0x17BBu, kUnk1740 = 0x1740u;
        constexpr uint32_t kPosB = 0x5D0u;

        // A raw 32-bit word as the decomp's float.
        KM_NATIVE_INLINE float f32(uint32_t bits) { return bitsToFloat(bits); }
        // (short) of a call's result, as the argument register gets it (sll 16, sra 16)
        KM_NATIVE_INLINE uint32_t asShort(uint32_t v) { return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(static_cast<uint16_t>(v)))); }

        template <class Env>
        struct HitBase : Enemy<Env>
        {
            using H = Handler<Env>;
            using E = Enemy<Env>;
            using H::self, H::at, H::env, H::s;
            HitBase(Env &e, R5900Context *c, uint32_t frameSize) : E(e, c, frameSize) {}

            template <class T>
            view::Field<Env, T> raw(uint32_t offset) const { return this->template field<T>(offset); }

            uint32_t recA = 0, recB = 0, sel = 0;

            uint32_t byte17C3(uint32_t ra) { return this->call(kBlendFrames, ra, {s()}); }
            bool held(uint32_t ra) { return this->call(kHeld, ra, {s()}) != 0u; }
            bool easy() const { return static_cast<uint8_t>(this->template mem<uint8_t>(kEasyFlag)) != 0u; }
            uint32_t level(uint32_t ra) { return this->call(kGameLevel, ra, {word(kCoreSave)}); }
            void pair(uint32_t a, uint32_t b)
            {
                recA = this->record(a);
                recB = this->record(b);
            }
            // sound(1, (short)(GetSeqSEBase(self) + add))
            void seCall(uint32_t raBase, uint32_t raCall, uint32_t add)
            {
                const uint32_t b = this->call(fn::kSeBase, raBase, {s()});
                this->sound(raCall, 1u, asShort(b + add));
            }
            // timerA = 0; the watched enemy (unk698 +0x34): timerA = 10, posB = its pos (cVec_copy3, unless the same)
            void watchAttacker()
            {
                this->em().timerA() = 0;
                const uint32_t link = raw<uint32_t>(kUnk698);
                if (link == 0u)
                    return;
                const uint32_t watched = this->template mem<uint32_t>(link + 0x34u);
                if (watched == 0u)
                    return;
                this->em().timerA() = 10;
                const uint32_t pos = this->template mem<uint32_t>(watched + 0xF0u);
                if (self + kPosB == pos)
                    return;
                for (uint32_t k = 0; k < 12u; k += 4u)
                    raw<uint32_t>(kPosB + k) = this->template mem<uint32_t>(pos + k);
            }
        };

        // ================================================================================================================
        // func_0024F050
        // ================================================================================================================

        // kClass24F050: jump table 0x43e550, emNo 0x200..0x27e; out of range: group 1
        // groups by target address:
        //   0: 0x24f0e8 (18) 200 201 204 213 217 227 ...
        //   1: 0x24f10c (61) 202 203 20F 210 211 212 ... (the default)
        //   2: 0x24f130 (12) 20A 20B 20C 20D 20E 218 ...
        //   3: 0x24f154 (2) 250 251
        //   4: 0x24f1bc (1) 260
        //   5: 0x24f1f4 (1) 264
        //   6: 0x24f218 (1) 265
        //   7: 0x24f23c (5) 205 206 207 208 224
        //   8: 0x24f260 (1) 241
        //   9: 0x24f284 (2) 209 21F
        //   10: 0x24f2a8 (3) 220 221 222
        //   11: 0x24f2cc (1) 223
        //   12: 0x24f2dc (19) 214 215 21A 21B 21C 21D ...
        constexpr uint8_t kClass24F050[0x7f] = {0, 0, 1, 1, 0, 7, 7, 7, 7, 9, 2, 2, 2, 2, 2, 1, 1, 1, 1, 0, 12, 12, 1, 0, 2, 1, 12, 12, 12, 12, 12, 9, 10, 10, 10, 11, 7, 12, 1, 0, 0, 1, 1, 0, 12, 12, 12, 12, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 8, 0, 0, 0, 2, 2, 2, 12, 12, 0, 1, 12, 12, 12, 2, 3, 3, 12, 1, 1, 1, 0, 1, 1, 1, 12, 0, 1, 1, 1, 1, 4, 1, 1, 1, 5, 6, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 1, 1, 1, 1, 0};
        // The motion pair's offsets in the pack's table by group: { stepArg != 0: a, b; stepArg == 0: a, b }
        constexpr uint16_t kPairs24F050[13][4] = {
            {0x300, 0x304, 0x2F8, 0x2FC},   // 0
            {0x820, 0x824, 0x818, 0x81C},   // 1
            {0x9E8, 0x9EC, 0x9E0, 0x9E4},   // 2
            {0x9E8, 0x9EC, 0x9E0, 0x9E4},   // 3: and a sound
            {0x3144, 0x3148, 0x3144, 0x3148}, // 4: and the blend frames again when stepArg == 0
            {0x3310, 0x3314, 0x3308, 0x330C}, // 5
            {0x3888, 0x388C, 0x3880, 0x3884}, // 6
            {0x16A0, 0x16A4, 0x1698, 0x169C}, // 7
            {0x3AA4, 0x3AA8, 0x3A9C, 0x3AA0}, // 8
            {0x16A0, 0x16A4, 0x1698, 0x169C}, // 9
            {0x820, 0x824, 0x818, 0x81C},   // 10
            {0x2E4C, 0x2E50, 0x2E4C, 0x2E50}, // 11
            {0x1260, 0x1264, 0x1258, 0x125C}, // 12
        };

        template <class Env>
        struct Wait24F050 : HitBase<Env>
        {
            using B = HitBase<Env>;
            using B::s, B::recA, B::recB, B::sel;
            Wait24F050(Env &e, R5900Context *c) : B(e, c, 0x70u) {}

            // step 0: the get-up motion of the enemy's kind (stepArg picks the pair), the first aim, timerB from the level
            void step0()
            {
                sel = this->byte17C3(0x24F098u) & 0xFFFFu;
                if (this->template raw<uint8_t>(kUnk17C3) != 0u)
                    this->em().stepArg() = static_cast<uint8_t>(this->em().stepArg() != 0u ? 0u : 1u);
                const uint32_t emNo = static_cast<uint32_t>(static_cast<int32_t>(this->em().emNo()));
                const uint32_t group = emNo - 0x200u < 0x7Fu ? kClass24F050[emNo - 0x200u] : 1u;
                const auto column = [&] { return this->em().stepArg() != 0u ? 0u : 2u; };
                B::pair(kPairs24F050[group][column()], kPairs24F050[group][column() + 1u]);
                if (group == 3u)
                    this->seCall(0x24F188u, 0x24F1B4u, 0x23u);
                if (group == 4u && this->em().stepArg() == 0u)
                    sel = this->byte17C3(0x24F1ECu) & 0xFFFFu;
                if (this->template raw<int32_t>(kUnk6EC) != 0)
                    B::pair(kPairs24F050[1][column()], kPairs24F050[1][column() + 1u]);
                this->startMotion(0x24F360u, recA, recB, 2u, 0.0f, sel);
                this->seCall(0x24F368u, 0x24F390u, 0u);
                this->call(kFaceAttacker, 0x24F398u, {s()});
                this->watchAttacker();
                switch (this->level(0x24F3E8u)) // jump table 0x43e750 (1..5; else as 1)
                {
                case 2: this->em().timerB() = static_cast<int32_t>(this->irand(0x24F424u) % 15u + 0x14u); break;
                case 3: this->em().timerB() = static_cast<int32_t>(this->irand(0x24F448u) % 15u + 0xFu); break;
                case 4: this->em().timerB() = static_cast<int32_t>(this->irand(0x24F46Cu) % 15u + 0xFu); break;
                case 5: this->em().timerB() = static_cast<int32_t>(this->irand(0x24F490u) % 15u + 0xAu); break;
                default: this->em().timerB() = 0x3E7; break;
                }
                this->nextStepInto(); // [fr] step_ft 0x24F4B4
            }
            // step 1: turn toward posB while timerA lasts, the motion, then wait out timerB and act
            void step1()
            {
                if (this->em().emNo() != 0x264)
                {
                    const uint32_t a = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s2_5f0
                    if (a != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(a - 1u);
                        this->turnTo(0x24F4F8u, this->self + kPosB, f32(0x3EC90FDBu)); // pi / 8
                    }
                }
                if (this->moveMotion(0x24F500u))
                {
                    if (B::held(0x24F510u))
                        this->call(kRecoverHeld, 0x24F520u, {s()});
                    else
                        this->call(kRecover, 0x24F530u, {s()});
                }
                this->nullSpeeds(0x24F544u, 0x24F550u);
                if (this->em().seqFlags() & 0x10u)
                    this->em().timerB() = 0;
                const uint32_t b = this->exactLoad(view::cEm00Layout::timerB); // [fr] em_cd_s2_5f4
                if (b != 0u)
                {
                    this->em().timerB() = static_cast<int32_t>(b - 1u);
                    return;
                }
                if (B::held(0x24F57Cu))
                    return;
                if (this->irand(0x24F58Cu) % 12u == 0u && flt(this->em().playerDist(), 9.0f) && !B::easy() && this->template raw<uint8_t>(kUnk17BB) != 0u &&
                    fle(this->template raw<float>(kUnk1740), 0.0f))
                    this->call(kCounter, 0x24F604u, {s(), word(0u)});
                else
                    this->call(kNextAction, 0x24F614u, {s()});
            }
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                    step0();
                if (step <= 1u)
                    step1();
            }
        };

        template <class Env>
        bool wait24F050(Env &env, R5900Context *ctx)
        {
            Wait24F050<Env> h(env, ctx);
            if (!h.enter(view::cEm00Layout::size, 0x70u))
                return false;
            h.run();
            return h.leave();
        }
    }

    // Family "em_hits" (KAMITE_NATIVE_OFF=em_hits: the recompiled functions with their hooks).
    void registerHitANatives()
    {
        kamite::native::registerFunction(handlerNative("func_0024F050", 0x24F050u, 0x5E8u, "em_hits", true, &guest::onFiber<&wait24F050<RealEnv>>,
                                                       &wait24F050<ShadowEnv>));
    }
}
