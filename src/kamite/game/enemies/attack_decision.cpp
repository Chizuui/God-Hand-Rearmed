// The enemies' attack decision and the two small callees the other enemy natives share, native (Native 60 FPS line,
// enemy native code batch 1: claude/enemy-native-map.md). Family "em_decision".
//   - CheckSlotsShort2FEAndSetByte1864_262A10: did one of the enemy's four attack records hit Gene (+0x1864 = 1);
//   - cEmManage_SetSpeedRate: the slow-motion rate Gene's states set for the enemies and the effects;
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) the decomp's logic; at k > 1 what the fps60 hooks of the recompiled
// functions did (recomp/kamite.toml), written for any k.

#include "kamite/game/enemies/enemy_handler.h"
#include "kamite/game/guest_call.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::NativeFunction;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // ============================================================================================================
        // CheckSlotsShort2FEAndSetByte1864_262A10 (src/cod/0014a2b0.c): the first of the attack records +0x670 / +0x678 /
        // +0x680 / +0x688 whose hit object (+0x34) is Gene in a hit state (+0x2FE = 0x0100) sets +0x1864 and returns 1.
        // ============================================================================================================
        template <class Env>
        bool checkSlots(Env &env, R5900Context *ctx)
        {
            Enemy<Env> h(env, ctx, 0u);
            if (!recordAt(h.self, view::cEm00Layout::size, h.at))
                return false;
            constexpr uint32_t kRecords[] = {0x670u, 0x678u, 0x680u, 0x688u};
            uint32_t hit = 0u;
            for (uint32_t i = 0; i < 4u; ++i)
            {
                const uint32_t t = h.contact(h.template field<uint32_t>(kRecords[i])); // [fr] km_rate_em_attack_hit_v0
                if (t != 0u && static_cast<uint16_t>(h.template mem<uint16_t>(t + 0x2FEu)) == 0x100u)
                {
                    if (i != 0u)
                        backEdge(env); // records 2-4 branch back to the first one's tail
                    h.template field<uint8_t>(0x1864u) = static_cast<uint8_t>(1u);
                    hit = 1u;
                    break;
                }
            }
            ee::setS32(ctx, ee::v0, hit);
            return returnToCaller(ctx);
        }

        // ============================================================================================================
        // cEmManage_SetSpeedRate (src/cod/00292f38.c): the manager's rate (+0x548) and the effects' (D_00741DC0) and the
        // objects' (D_00754C48) slow-motion rates for this frame.
        // [fr] km_fps60_enemy_slow_rate / _effect_slow_rate: the manager's and the effects' rates are per update (x 1 / k);
        // a call from Gene's states (pl00, 0x108000..0x128000) is noted for the step hold (the enemies get it on the
        // next 30 FPS frame, as at 30).
        // ============================================================================================================
        template <class Env>
        bool setSpeedRate(Env &env, R5900Context *ctx)
        {
            Handler<Env> h(env, ctx, 0u);
            if (!recordAt(h.self, 0x54Cu, h.at))
                return false;
            const float rate = ctx->f[12];
            float manager = rate, effects = rate;
            if (rate::k() > 1u)
            {
                if constexpr (Handler<Env>::kReal)
                {
                    const uint32_t caller = guest::siteOf(ee::u32(ctx, ee::ra));
                    if (caller >= 0x108000u && caller < 0x128000u)
                        rate::hold::slowRateCalled(env.ram, h.self, rate);
                }
                manager = rate * rate::perUpdate();
                effects = rate * rate::perUpdate();
            }
            h.template field<float>(0x548u) = manager;
            h.template mem<float>(0x741DC0u) = effects;
            h.template mem<float>(0x754C48u) = rate;
            return returnToCaller(ctx);
        }

        // A leaf: no fiber, sp isn't moved; a back-edge's cycles are charged at its end (kChargeAtEnd).
        void addLeaf(const char *name, uint32_t address, uint32_t size, uint32_t returns, bool (*real)(RealEnv &, R5900Context *),
                     bool (*shadow)(ShadowEnv &, R5900Context *))
        {
            NativeFunction fn = handlerNative(name, address, size, "em_decision", true, real, shadow);
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = returns;
            kamite::native::registerFunction(fn);
        }
    }

    // Family "em_decision" (KAMITE_NATIVE_OFF=em_decision: the recompiled functions with their hooks).
    void registerDecisionNatives()
    {
        addLeaf("CheckSlotsShort2FEAndSetByte1864_262A10", 0x262A10u, 0x98u, NativeFunction::kReturnsV0, &checkSlots<RealEnv>,
                &checkSlots<ShadowEnv>);
        addLeaf("cEmManage_SetSpeedRate", 0x292F38u, 0x18u, 0u, &setSpeedRate<RealEnv>, &setSpeedRate<ShadowEnv>);
    }
}
