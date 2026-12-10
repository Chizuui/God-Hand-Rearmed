#pragma once

// What the enemies' state handlers share, on kamite/game/handler.h: cEm00's fields, its motions (the pack's record pairs), the
// turns, sounds and rolls, and the rate-free steps' shares (enemy_steps.cpp's hooks, under one name each).

#include "kamite/game/handler.h"
#include "kamite/game/view/cEm00.h"

namespace kamite::game::enemies
{
    // The callees most handlers have (the decomp's names).
    namespace fn
    {
        inline constexpr uint32_t kMoveMotion = 0x157C18u;   // moveMotion(self): nonzero at the motion's end
        inline constexpr uint32_t kNullRotation = 0x14F9F0u; // cObjBase_addNullSpeed_Rotation(self, f12)
        inline constexpr uint32_t kNullSpeed = 0x14F928u;    // cObjBase_addNullSpeed(self, f12)
        inline constexpr uint32_t kMotionStart = 0x2A8578u;  // func_002A8578(self, recA, recB, n, f12 start, nb, 0)
        inline constexpr uint32_t kSetTgtTurn = 0x2A7498u;   // cGameObj_SetTgtTurn(self, pos, f12)
        inline constexpr uint32_t kIrand = 0x31CFE0u;        // irand()
        inline constexpr uint32_t kSeCall = 0x2CBA48u;       // cSnd_SeCall_2CBA48(&D_005FEE00, bank, se, self, 0, 0, 0, 0)
        inline constexpr uint32_t kSeBase = 0x1595F0u;       // GetSeqSEBase(self)
        inline constexpr uint32_t kSound = 0x5FEE00u;        // D_005FEE00
    }

    template <class Env>
    struct Enemy : Handler<Env>
    {
        using H = Handler<Env>;
        Enemy(Env &e, R5900Context *c, uint32_t frameSize) : H(e, c, frameSize) {}

        view::cEm00<Env> em() const { return {this->env, this->at}; }

        // EM_RES_REC(pack, offset): the record at an offset the pack's table holds
        uint32_t record(uint32_t offset) const
        {
            const uint32_t pack = em().pack();
            return static_cast<uint32_t>(this->template mem<uint32_t>(pack + offset)) + pack;
        }
        void startMotion(uint32_t ra, uint32_t recA, uint32_t recB, uint32_t n, float start, uint32_t blend)
        {
            this->call(fn::kMotionStart, ra, {this->s(), word(recA), word(recB), word(n), word(blend), word(0u)}, {start});
        }
        bool moveMotion(uint32_t ra) { return this->call(fn::kMoveMotion, ra, {this->s()}) != 0u; }
        void nullSpeeds(uint32_t raRotation, uint32_t raSpeed, float rotation = 1.0f, float speed = 1.0f)
        {
            this->call(fn::kNullRotation, raRotation, {this->s()}, {rotation});
            this->call(fn::kNullSpeed, raSpeed, {this->s()}, {speed});
        }
        uint32_t irand(uint32_t ra) { return this->call(fn::kIrand, ra, {}); }
        void sound(uint32_t ra, uint32_t bank, uint32_t se)
        {
            this->call(fn::kSeCall, ra, {word(fn::kSound), word(bank), word(se), this->s(), word(0u), word(0u), word(0u), word(0u)});
        }
        // the turn toward a point, `step` radians a 30 FPS frame x the speed rate
        void turnTo(uint32_t ra, uint32_t pos, float step) { this->call(fn::kSetTgtTurn, ra, {this->s(), word(pos)}, {fmul(em().speedRate(), step)}); }

        // lw v,0x34(record): what an attack's collision record has hit, as the 30 FPS game sees it (between ticks a touch
        // shows on the next 30 FPS frame) [fr] km_rate_em_attack_hit (step_hold's frameContact; a shadow run only decides)
        uint32_t contact(uint32_t record)
        {
            const uint32_t hit = static_cast<uint32_t>(this->template mem<uint32_t>(record + 0x34u));
            if (rate::k() == 1u)
                return hit;
            if constexpr (H::kReal)
                return rate::hold::frameContact(this->env.ram, record, hit);
            else
            {
                const uint32_t counter = frameCounter(this->env);
                if (rate::subStepAt(counter) != 0u)
                    return 0u;
                const auto &seen = rate::hold::state().contact;
                const auto it = seen.find(record);
                return hit != 0u || it == seen.end() || counter - it->second.counter >= rate::k() ? hit : it->second.state;
            }
        }

        // ---- [fr] the steps with no speed rate in them (at k = 1 the game's own operation) ----
        // Plain * and +, as the hooks have them (not fmul / fadd, which treat huge values apart).
        static float addShare(float x, float c) { return rate::k() == 1u ? fadd(x, c) : x + c * rate::perUpdate(); } // km_rate_em_add
        static float subShare(float x, float c) { return rate::k() == 1u ? fsub(x, c) : x - c * rate::perUpdate(); } // km_rate_em_sub
        static float mulShare(float a, float b) { return rate::k() == 1u ? fmul(a, b) : a * b * rate::perUpdate(); } // km_rate_em_mul
        static float decay(float x, float d) { return rate::k() == 1u ? fmul(x, d) : x * rate::root(d); }                                // km_rate_em_root
    };
}
