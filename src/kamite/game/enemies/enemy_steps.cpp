// The enemies' per-frame steps that the game takes with no speed rate in them (found by the rate lab and the censuses
// of Dec 7, claude/rate-lab.md "Part A"): each one's share for an update, for any k (updates per 30 FPS frame), so the
// values at every 30 FPS frame's end are the PS2's. Hooks (recomp/kamite.toml, flag fps60) on the one instruction that
// applies the step; what each site is stands in the toml.

#include "kamite/game/enemies/enemy_steps.h"

#include "kamite/function_hooks.h"
#include "kamite/game/frame_rate.h"
#include "kamite/game/step_hold.h"
#include "kamite/log.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"

#include <cstring>

namespace kamite::game::enemies
{
    namespace
    {
        float part() { return rate::perUpdate(); } // 1 / k rounded to nearest (k = 3: 0x3EAAAAAB, not the RZ quotient)
        float field(const uint8_t *rdram, uint32_t address)
        {
            float v = 0.0f;
            std::memcpy(&v, rdram + (address & PS2_RAM_MASK), sizeof(v));
            return v;
        }

        // x += c, x -= c a frame
        template <int Dst, int A, int B>
        void addPart(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            ctx->f[Dst] = ctx->f[A] + ctx->f[B] * part();
        }
        template <int Dst, int A, int B>
        void subPart(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            ctx->f[Dst] = ctx->f[A] - ctx->f[B] * part();
        }
        // a x b, for a frame: a step, or a distance a frame compared with an update's
        template <int Dst, int A, int B>
        void mulPart(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            ctx->f[Dst] = ctx->f[A] * ctx->f[B] * part();
        }
        // x *= d a frame
        template <int Dst, int A, int D>
        void mulRoot(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            ctx->f[Dst] = ctx->f[A] * rate::root(ctx->f[D]);
        }
        // x = x keep + target share, keep + share = 1: before the first product (both registers serve x and z)
        template <int Keep, int Share>
        void keepShare(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            ctx->f[Keep] = rate::root(ctx->f[Keep]);
            ctx->f[Share] = 1.0f - ctx->f[Keep];
        }
        // x += (target - x) a: a in F, before its use
        template <int F>
        void pullShare(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            ctx->f[F] = rate::pull(ctx->f[F]);
        }
        // the gap x a as a product (mul.s Dst,Gap,A)
        template <int Dst, int Gap, int A>
        void pullProduct(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            ctx->f[Dst] = ctx->f[Gap] * rate::pull(ctx->f[A]);
        }
        // a squared distance a frame, compared with an update's: before the compare
        template <int F>
        void partSquared(uint8_t *, R5900Context *ctx, PS2Runtime *)
        {
            ctx->f[F] = ctx->f[F] * part() * part();
        }
        // v -= g; y += v a frame, no rate: the velocity takes subPart; y (add.s f0,f0,f1) += v / k - g (k - 1) / (2 k k), g
        // at s1 + Gravity, so k updates move v0 - g
        template <uint32_t Gravity>
        void fallMove(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
        {
            const float p = part(), g = field(rdram, GPR_U32(ctx, 17) + Gravity);
            ctx->f[0] = ctx->f[0] + ctx->f[1] * p - g * (1.0f - p) * p * 0.5f;
        }
        // v *= d; position += v x rate a frame (d in f1, lwc1 f2,0x5A8(s2)): the decay takes mulRoot, so the k moves add
        // up to v d when each is scaled by d k / (r + r^2 + .. + r^k), r = d^(1/k)
        void slideRate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
        {
            const float d = ctx->f[1], r = rate::root(d);
            float sum = 0.0f, power = 1.0f;
            for (uint32_t i = 0; i < rate::k(); ++i)
                sum += power *= r;
            ctx->f[2] = field(rdram, GPR_U32(ctx, 18) + 0x5A8u) * (sum > 0.0f ? d * static_cast<float>(rate::k()) / sum : 1.0f);
        }
        // The hit twist (func_0026A3D8: +0x16FC, an extra yaw on parts 1 and 2 after a hit that causes no reaction, x 0.6 a
        // frame; x -0.6 for kinds 0x223 / 0x275 / 0x276, which shake). It is shown, then multiplied: a shake's value stays for
        // its whole 30 FPS frame.
        void hitTwist(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
        {
            const float d = ctx->f[1];
            if (d > 0.0f)
                ctx->f[0] = ctx->f[0] * rate::root(d);
            else if (rate::subStep(rdram) + 1u == rate::k())
                ctx->f[0] = ctx->f[0] * d;
        }
        // The bust's swing in fights: the push is the angle, over a short arm (0.03 m, or the class's own at ArmAt), of the
        // point the bone left behind since the last update (sp + 0x60, in the bone's space), x 0.5 x the speed rate. An update
        // leaves it 1 / k as far, and the angle isn't linear: the angle of a whole frame's move, for the rate to share out.
        template <uint32_t ArmAt>
        void swingPoint(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
        {
            const uint32_t at = (GPR_U32(ctx, 29) + 0x60u) & PS2_RAM_MASK;
            const float k = static_cast<float>(rate::k()), arm = ArmAt ? field(rdram, ArmAt) : 0.03f;
            float p[3];
            std::memcpy(p, rdram + at, sizeof(p));
            p[0] *= k, p[1] *= k, p[2] = arm + (p[2] - arm) * k;
            std::memcpy(rdram + at, p, sizeof(p));
        }

        // lw Dst,0x34(Base): what the enemy's attack has hit. A charge (mode 0 phases 25, 26, 46, 67) ends on it: at 30 the frame
        // after the touch, a whole frame's way (up to 0.9 m) further on. Seen on a frame's second update it ended the charge
        // up to 1.2 m short (Dec 8, the rate lab). func_00262A10 notes a hit on Gene for the combos (+0x1864) from the same word.
        template <int Dst, int Base>
        void attackHit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
        {
            const uint32_t record = GPR_U32(ctx, Base);
            uint32_t hit = 0;
            std::memcpy(&hit, rdram + ((record + 0x34u) & PS2_RAM_MASK), sizeof(hit));
            SET_GPR_U32(ctx, Dst, rate::hold::frameContact(rdram, record, hit));
        }

        // func_00271EB0 (a0 = the enemy; v0: did he fly into a wall): the knock-backs' test (mode 1 phases 3, 4 and 35), two traces
        // from his last position to 0.7 m ahead of where the flight has taken him, 0.3 m to each side. He covers up to 1.6 m a
        // frame, so at 30 he has mostly reached the wall when it first answers yes; asked after every 60 FPS update it answered
        // half a frame earlier and he stuck to the air up to 0.7 m short of the wall. Asked where the 30 FPS game asks: after
        // the frame's last update (by the step hold when his handler is held there), and from where the 30 FPS frame began: a
        // corner is in the way of one trace and not of the shorter one (the rate lab: Elvis slid along the wall, no slam).
        constexpr uint32_t kHitWall = 0x271EB0u;
        kamite::GuestFunction g_hitWall = nullptr;
        void hitWall(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            if (ctx->pc == kHitWall && rate::subStep(rdram) + 1u != rate::k())
            {
                rate::hold::askLater(rdram, GPR_U32(ctx, 4), kHitWall);
                SET_GPR_U32(ctx, 2, 0u);
                ctx->pc = GPR_U32(ctx, 31);
                return;
            }
            g_hitWall(rdram, ctx, runtime);
        }
        // Mode 0 phase 103 heals 1 HP a frame (0x23ABF0: addiu a2, a2, 1); phase 43 rolls its second blow (1 in 2) once a frame of the
        // mark 0x10 (0x228BEC: slti v0, v0, 2, taken = no roll). Both native (act_e.cpp, act_c.cpp): these are for the fuzzer.
        void selfHeal(uint8_t *rdram, R5900Context *ctx, PS2Runtime *) { SET_GPR_S32(ctx, 6, GPR_S32(ctx, 6) + (rate::tick(rdram) ? 1 : 0)); }
        void secondBlowRoll(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
        {
            SET_GPR_U32(ctx, 2, GPR_S32(ctx, 2) < 2 || !rate::tick(rdram) ? 1u : 0u);
        }
        void hitWallFrom(uint8_t *rdram, R5900Context *ctx, PS2Runtime *) // 0x272078: s1 = the enemy, the traces' start at sp+0x50
        {
            if (const rate::hold::HandlerMoves *m = rate::hold::askedOnTick(rdram, GPR_U32(ctx, 17), kHitWall))
                std::memcpy(rdram + ((GPR_U32(ctx, 29) + 0x50u) & PS2_RAM_MASK), m->lateFrom, sizeof(m->lateFrom));
        }
        // The knock-back asks on the motion's frames flagged 0x10 (0x25019C: andi v0, v0, 0x10): a frame whose flag was up on the
        // tick only still asks at its end.
        void hitWallFlag(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
        {
            SET_GPR_U32(ctx, 2, rate::hold::askedOnTick(rdram, GPR_U32(ctx, 18), kHitWall) ? 0x10u : GPR_U32(ctx, 2) & 0x10u);
        }
    }

    void installEnemySteps(PS2Runtime &runtime)
    {
        if (!runtime.hasFunction(kHitWall) || !(g_hitWall = runtime.lookupFunction(kHitWall)) ||
            !FunctionHooks::instance().replace(kHitWall, "func_00271EB0 (the knock-backs' wall test)", &hitWall,
                                               ReplacementStatus::Native, "60 FPS: asked once a 30 FPS frame, at its end"))
        {
            g_hitWall = nullptr;
            KM_WARN(Game, "fps60: func_00271EB0 is not hookable");
        }
    }

    void registerEnemySteps()
    {
        ps2xRegisterHostHook("km_rate_em_add_f0f0f1", &addPart<0, 0, 1>);
        ps2xRegisterHostHook("km_rate_em_sub_f0f0f2", &subPart<0, 0, 2>);
        ps2xRegisterHostHook("km_rate_em_sub_f1f1f0", &subPart<1, 1, 0>);
        ps2xRegisterHostHook("km_rate_em_mul_f1f1f2", &mulPart<1, 1, 2>);
        ps2xRegisterHostHook("km_rate_em_mul_f22f0f1", &mulPart<22, 0, 1>);
        ps2xRegisterHostHook("km_rate_em_root_f0f0f1", &mulRoot<0, 0, 1>);
        ps2xRegisterHostHook("km_rate_em_root_f0f1f0", &mulRoot<0, 1, 0>);
        ps2xRegisterHostHook("km_rate_em_root_f2f1f2", &mulRoot<2, 1, 2>);
        ps2xRegisterHostHook("km_rate_em_keep_f3f2", &keepShare<3, 2>);
        ps2xRegisterHostHook("km_rate_em_keep_f2f3", &keepShare<2, 3>);
        ps2xRegisterHostHook("km_rate_em_pull_f0", &pullShare<0>);
        ps2xRegisterHostHook("km_rate_em_pull_f0f21f0", &pullProduct<0, 21, 0>);
        ps2xRegisterHostHook("km_rate_em_part_squared_f1", &partSquared<1>);
        ps2xRegisterHostHook("km_rate_em_fall_1564", &fallMove<0x1564u>);
        ps2xRegisterHostHook("km_rate_em_fall_15B4", &fallMove<0x15B4u>);
        ps2xRegisterHostHook("km_rate_em_fall_15A4", &fallMove<0x15A4u>);
        ps2xRegisterHostHook("km_rate_em_slide_rate", &slideRate);
        ps2xRegisterHostHook("km_rate_em_hit_twist", &hitTwist);
        ps2xRegisterHostHook("km_rate_em_attack_hit_v1", &attackHit<3, 2>);
        ps2xRegisterHostHook("km_rate_em_attack_hit_v0", &attackHit<2, 2>);
        ps2xRegisterHostHook("km_rate_em_wall_flag", &hitWallFlag);
        ps2xRegisterHostHook("km_rate_em_wall_from", &hitWallFrom);
        ps2xRegisterHostHook("km_rate_em_heal", &selfHeal);
        ps2xRegisterHostHook("km_rate_em_roll_43", &secondBlowRoll);
        ps2xRegisterHostHook("km_rate_em_swing_point", &swingPoint<0u>);
        ps2xRegisterHostHook("km_rate_em_swing_point_a2", &swingPoint<0x3C0460u>);
        ps2xRegisterHostHook("km_rate_em_swing_point_a5", &swingPoint<0x3C0488u>);
    }
}
