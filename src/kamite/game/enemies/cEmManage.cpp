// The enemy manager's update, native (Native 60 FPS batch A, the enemy core: claude/native-60-map.md "Enemy core: the
// map"). cEmManage_Main (0x290250; the decomp's src/cod/00102150.c) runs once a game update on the room's one manager
// (D_005864F0): it counts every wait down, drops kept actors that are dead, works out the unk5A0..unk5A2 flags, hands
// the speed rate (times GameWork.timeScale) to every listed enemy, then puts the rate back.
//
// Frame-rate lines are marked [fr]. At k = 1 (30 FPS) they are the decomp's logic; at 60 they do what the patches they
// replace did (recomp/kamite.toml "The enemy manager's timers", 0x290578 / 0x290584 / 0x29059C / 0x2905AC):
//   - the 12 waits step on the tick only (km_fps60_countdown / _em510 / _em514 / _em530);
//   - the updates after the tick hand out the tick's rate and leave +0x548 alone (rate::enemyRateHeld);
//   - the rate goes back to 1 / k (the enemies' per-update rate) and SetMotionStep gets the rate x k (the motion's
//     step per 30 FPS frame: moveMotion halves it again at 60).
// unk544 is already a per-update wait (it steps by speedRate).
//
// Its six callees are recompiled guest code: it runs on a fiber (kGuestCalls, kamite/game/guest_call.h), charging 8
// cycles per call and 32 per taken back-edge where the original does.

#include "kamite/game/game_native.h"
#include "kamite/game/guest_call.h"
#include "kamite/game/view/cEmActor.h"
#include "kamite/game/view/cEmList.h"
#include "kamite/game/view/cEmManage.h"
#include "kamite/game/view/cEmSlot.h"
#include "kamite/game/view/cOmBase.h"

#include "ps2_runtime_macros.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::NativeFunction;
        using kamite::native::Ra;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names).
        constexpr uint32_t kBegin = 0x294AD8u;         // func_00294AD8(self)
        constexpr uint32_t kGetplayer = 0x2DB6B0u;     // Getplayer()
        constexpr uint32_t kPlayerStep = 0x125F38u;    // func_00125F38(player)
        constexpr uint32_t kSetMotionStep = 0x158288u; // SetMotionStep(em, step)
        constexpr uint32_t kEnd1 = 0x291D48u;          // func_00291D48(self)
        constexpr uint32_t kEnd2 = 0x292F68u;          // func_00292F68(self)

        constexpr uint32_t kFrameSize = 0x40u;  // the original's frame (s0-s2, ra: not written, see GuestFrame)
        constexpr uint32_t kDead = 0x80000000u; // EMACTOR_FLAG_DEAD / GAMEOBJ_OBJ_SKIP: the objFlags sign bit
        constexpr uint32_t kSpecialNum = 5u;    // EM_SPECIAL_NUM
        constexpr uint32_t kStopFlags = GameWork::address(GameWork::kFlags5D8) & PS2_RAM_MASK;
        constexpr uint32_t kTimeScale = GameWork::address(GameWork::kTimeScale) & PS2_RAM_MASK;

        // cEmManage's unnamed fields (decomp unkNNN), read raw.
        constexpr uint32_t kUnk510 = 0x510u, kUnk530 = 0x530u; // int waits
        constexpr uint32_t kUnk539 = 0x539u, kUnk53A = 0x53Au; // signed char waits
        constexpr uint32_t kUnk540 = 0x540u, kUnk541 = 0x541u; // signed char waits
        constexpr uint32_t kUnk542 = 0x542u;                   // short wait
        constexpr uint32_t kUnk544 = 0x544u;                   // float wait, counted down by speedRate
        constexpr uint32_t kUnk560 = 0x560u, kUnk588 = 0x588u; // cEmActor *[5], [4]
        constexpr uint32_t kUnk5A0 = 0x5A0u;                   // unsigned char flags 5A0..5A5
        constexpr uint32_t kUnk5AC = 0x5ACu;                   // cOmbb *[2], the room's bombs

        KM_NATIVE_INLINE float floatOf(uint32_t bits)
        {
            float f;
            std::memcpy(&f, &bits, 4);
            return f;
        }
        KM_NATIVE_INLINE uint32_t bitsOf(float f)
        {
            uint32_t b;
            std::memcpy(&b, &f, 4);
            return b;
        }

        // EM_COUNT_DOWN: if (n != 0) n = n - 1 ([fr] on the tick only: no write on the other updates).
        template <class Env, class T>
        KM_NATIVE_INLINE void countDown(const view::Field<Env, T> &n, bool step)
        {
            const T v = n;
            if (v != 0 && step)
                n = static_cast<T>(static_cast<uint32_t>(v) - 1u);
        }

        // EM_DROP_DEAD (and the specials' / bombs' loops): a kept pointer is cleared once its object's dead bit is set.
        template <class Env>
        KM_NATIVE_INLINE void dropDead(Env &env, const view::Field<Env, uint32_t> &kept)
        {
            const uint32_t p = kept;
            uint32_t at;
            if (p == 0u || !recordAt(p, view::cOmBaseLayout::objFlags + 4u, at))
                return; // (a pointer outside plain RAM: never, actors live in RAM)
            if (static_cast<uint32_t>(view::cEmActor<Env>{env, at}.objFlags()) & kDead)
                kept = 0u;
        }

        template <class Env>
        bool emManageMain(Env &env, R5900Context *ctx)
        {
            const uint64_t selfReg = ee::u64(ctx, ee::a0);
            const uint32_t selfAddr = static_cast<uint32_t>(selfReg);
            uint32_t at;
            if (!recordAt(selfAddr, view::cEmManageLayout::size, at))
                return false;
            const view::cEmManage<Env> self{env, at};
            GuestFrame<Env> frame{env, ctx, kFrameSize};
            frame.enter();

            env.callGuest(ctx, kBegin, Ra{0x29026Cu}, false, 1, 0); // func_00294AD8(self): a0 is still self
            if (ee::read32(env, kStopFlags) & Stp::kEm) // the enemies are stopped
                return frame.leave();

            const bool step = tick(env); // [fr] the waits step once a 30 FPS frame
            countDown(view::raw<int32_t>(self, kUnk510), step);
            countDown(self.slotWait(), step);
            countDown(view::raw<int32_t>(self, kUnk530), step);
            countDown(self.bigHitEffWait(), step);
            countDown(view::raw<int8_t>(self, kUnk539), step);
            countDown(view::raw<int8_t>(self, kUnk53A), step);
            countDown(self.plBombHit(), step);
            countDown(self.plCatched(), step);
            countDown(self.plSorry(), step);
            const auto wait544 = view::raw<float>(self, kUnk544);
            if (FPU_C_OLT_S(0.0f, static_cast<float>(wait544)))
                wait544 = FPU_SUB_S(static_cast<float>(wait544), static_cast<float>(self.speedRate()));
            countDown(view::raw<int8_t>(self, kUnk540), step);
            countDown(view::raw<int8_t>(self, kUnk541), step);
            countDown(view::raw<int16_t>(self, kUnk542), step);
            for (uint32_t i = 0; i < 5u; ++i)
                dropDead(env, view::raw<uint32_t>(self, kUnk560 + 4u * i));
            for (uint32_t i = 0; i < 4u; ++i)
                dropDead(env, view::raw<uint32_t>(self, kUnk588 + 4u * i));
            for (uint32_t i = 0;;) // the specials (a loop in the original: its back-edges charged)
            {
                dropDead(env, self.specialEm()[i]);
                if (++i == kSpecialNum)
                    break;
                backEdge(env);
            }
            for (uint32_t i = 0;;) // the bombs
            {
                dropDead(env, view::raw<uint32_t>(self, kUnk5AC + 4u * i));
                if (++i == 2u)
                    break;
                backEdge(env);
            }
            const auto flag = [&](uint32_t i) { return view::raw<uint8_t>(self, kUnk5A0 + i); };
            flag(0) = static_cast<uint8_t>(flag(3) == 3u ? 1u : 0u);
            flag(1) = static_cast<uint8_t>(flag(4) == 3u ? 1u : 0u);
            flag(2) = static_cast<uint8_t>(flag(5) != 0u ? 1u : 0u);
            if (view::raw<uint32_t>(self, kUnk560) == 0u || view::raw<uint32_t>(self, kUnk560 + 4u) == 0u)
            {
                flag(0) = uint8_t{0};
                flag(1) = uint8_t{0};
                flag(2) = uint8_t{0};
            }

            env.callGuest(ctx, kGetplayer, Ra{0x290550u}, false, 0, 0);
            ee::move(ctx, ee::a0, ee::v0);
            env.callGuest(ctx, kPlayerStep, Ra{0x290558u}, false, 1, 0); // func_00125F38(Getplayer())

            // Every listed enemy gets the rate (x the game's time scale) and its motion step.
            const uint32_t k = rate::k();
            const view::cEmList<Env> list{env, at + view::cEmManageLayout::list};
            uint32_t slotAddr = list.top();
            uint32_t slotAt = 0;
            uint32_t em = 0;
            if (slotAddr != 0u && !recordAt(slotAddr, view::cEmSlotLayout::size, slotAt))
                slotAddr = 0u; // (a slot outside RAM: never)
            if (slotAddr != 0u)
                em = view::cEmSlot<Env>{env, slotAt}.em();
            while (slotAddr != 0u)
            {
                if (em != 0u)
                {
                    float rateNow;
                    const uint32_t counter = frameCounter(env);
                    const bool first = rate::subStepAt(counter) == 0u;
                    if (!rate::enemyRateHeld(first, counter, rateNow)) // [fr] after the tick: the tick's rate
                    {
                        rateNow = self.speedRate();
                        if (k > 1u)
                            rate::enemyRateTick(first, counter, rateNow);
                    }
                    const float v = FPU_MUL_S(rateNow, floatOf(ee::read32(env, kTimeScale)));
                    uint32_t emAt;
                    if (recordAt(em, view::cEmActorLayout::speedRate + 4u, emAt)) // (never outside RAM)
                        view::cEmActor<Env>{env, emAt}.speedRate() = v;
                    // [fr] the motion's step per 30 FPS frame: the rate x k (k = 2: the 60 FPS patch's add.s f12,f1,f1)
                    ee::setFBits(ctx, 12, bitsOf(k == 1u ? v : k == 2u ? FPU_ADD_S(v, v) : FPU_MUL_S(v, rate::updates())));
                    ee::setS32(ctx, ee::a0, em);
                    env.callGuest(ctx, kSetMotionStep, Ra{0x290590u}, false, 1, 1);
                }
                const uint32_t next = view::cEmSlot<Env>{env, slotAt}.next();
                if (next == 0u || !recordAt(next, view::cEmSlotLayout::size, slotAt))
                    break; // (a slot outside RAM: never)
                slotAddr = next;
                em = view::cEmSlot<Env>{env, slotAt}.em(); // loaded in the bnel's delay slot, before its back-edge
                backEdge(env);
            }

            // EM_SPEED_RATE_NORMAL, per update: [fr] 1 / k (k = 2: the 60 FPS patch's 0.5); the updates after the tick
            // leave it alone
            const float normal = rate::perUpdate();
            float held;
            const uint32_t counter = frameCounter(env);
            if (!rate::enemyRateHeld(rate::subStepAt(counter) == 0u, counter, held))
                self.speedRate() = normal;
            ee::setFBits(ctx, 0, bitsOf(normal));
            ee::setLow64(ctx, ee::a0, selfReg);
            env.callGuest(ctx, kEnd1, Ra{0x2905B0u}, false, 1, 0); // func_00291D48(self)
            ee::setLow64(ctx, ee::a0, selfReg);
            env.callGuest(ctx, kEnd2, Ra{0x2905B8u}, false, 1, 0); // func_00292F68(self)
            return frame.leave();
        }
    }

    void registerDispatchNatives();    // cEm00_dispatch.cpp (batch B: the hit reactions' dispatchers)
    void registerHitReactionNatives(); // cEm00_hitReaction.cpp (batch C)

    // Native 60 FPS family "em_core" (KAMITE_NATIVE_EM_CORE; KAMITE_NATIVE_OFF=em_core: the recompiled functions with
    // their patches). cEmManage_Main checked (Dec 6, batch B's push, K's grill: 0 mismatches over ~15.5k calls at 30
    // and ~31k at 60 in K's replay of 7544b77, every .ram.bin = the reference but one the merge's).
    void registerEnemyNatives()
    {
        NativeFunction fn{"cEmManage_Main", 0x290250u, "em_core", true, &guest::onFiber<&emManageMain<RealEnv>>,
                          &emManageMain<ShadowEnv>, nullptr};
        fn.flags = NativeFunction::kRenderPath | NativeFunction::kGuestCalls;
        fn.returns = 0u;
        fn.size = 0x380u;
        kamite::native::registerFunction(fn);
        registerDispatchNatives();
        registerHitReactionNatives();
    }
}
