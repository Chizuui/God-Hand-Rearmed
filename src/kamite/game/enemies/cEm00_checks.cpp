// The enemies' wall checks, native (family "em_decision"): the decomp has not matched these three.
//   func_0024BB68 (an enemy's chance to jump off a wall, phase 0x75) and func_0024BDA0 (its chance to jump to a jump point
//   of the scene, phase 0x74): they think once in 8 frames (the enemy's slot; the kinds 0x220..0x222 every frame), and
//   when the enemy faces the wall point / the jump point (within 30 / 45 degrees) they set the spot to land on (+0x6D0), the
//   yaw (+0x6E0) and the phase; they return 1 when the enemy moved on to it, 0 when not.
//   func_00271EB0 (the knock-backs' wall test; mode 1 phases 3, 4 and 35): traces the enemy's way since the last update (from
//   +0x490 to the position) with two lines a little ahead of it, left and right; a wall hit bounces it (returns 2), a hit
//   that is not a wall makes it recoil or, in the one room that has the special spot, crash (returns 1), no hit returns 0.
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) the plain functions; at k > 1 what the fps60 hooks did
// (recomp/kamite.toml): the staggered think (km_fps60_think_v0_v1) and the start of the wall test's lines
// (km_rate_em_wall_from, enemy_steps.cpp hitWallFrom).

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::NativeFunction;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kThinkClock = 0x7476B0u; // D_007476B0: the 30 FPS frame count the staggered thinks read
        constexpr uint32_t kRoom = 0x747A50u;       // D_00747A50: the current room (game()->room)
        constexpr uint32_t kSaveData = 0x569B70u;   // D_00569B70.data: the save's data
        constexpr uint32_t kJumpPoints = 0x5FEA60u; // the scene's jump point manager
        constexpr uint32_t kHitWall = 0x271EB0u;
        constexpr float kPi = 3.1415927f;
        constexpr float kHalfPi = 1.5707964f;
        constexpr float kThirtyDegrees = 0.5235988f;
        constexpr float kFortyFiveDegrees = 0.7853982f;

        namespace C
        {
            constexpr uint32_t Turn_dest = 0x2DA038u;
            constexpr uint32_t Turn_dest_dir = 0x2DA1F8u;
            constexpr uint32_t sceVu0ApplyMatrix = 0x30A2B0u;
            constexpr uint32_t ChkLine = 0x131E10u;
            constexpr uint32_t capVu0Atan2 = 0x1F8180u;
            constexpr uint32_t capVu0MagnitudeSqXZ = 0x1F7EB0u;
            constexpr uint32_t MtxInitRotY = 0x147988u;
            constexpr uint32_t Adjust_theta = 0x1F7D48u;
            constexpr uint32_t SetEffectPos = 0x306838u;
            constexpr uint32_t cSnd_SeCall = 0x2CB968u;
            constexpr uint32_t cSceAtManager_findJumpPoint = 0x2C2B58u;
        }

        template <class Env>
        struct Check : Enemy<Env>
        {
            using E = Enemy<Env>;
            using E::call;
            Check(Env &e, R5900Context *c, uint32_t frame) : E(e, c, frame) {}

            template <class T>
            view::Field<Env, T> f(uint32_t offset) const { return this->template field<T>(offset); }
            template <class T>
            view::Field<Env, T> mem(uint32_t address) const { return this->E::template mem<T>(address); }
            template <class T>
            view::Field<Env, T> local(uint32_t offset) const { return this->E::template local<T>(offset); }

            int32_t emNo() const { return f<int32_t>(0x564u); }
            float rotY() const { return f<float>(0x104u); }
            uint32_t pos() const { return f<uint32_t>(0xF0u); }
            uint32_t spAt(uint32_t offset) const { return this->localAddress(offset); }

            float callF(uint32_t target, uint32_t ra, std::initializer_list<Arg> args, std::initializer_list<float> floats)
            {
                call(target, ra, args, floats);
                return this->f0();
            }

            // The kinds 0x220..0x222 always think; the others when D_007476B0 & 7 is the enemy's slot (+0x17D0 & 7) [fr]
            // km_fps60_think_v0_v1: at k > 1 the update after the 30 FPS frame's first never thinks (slot + 1 is never the
            // slot), the first reads the 30 FPS frame count.
            bool thinksNow() const
            {
                const int32_t no = emNo();
                if (no >= 0x220 && no < 0x223)
                    return true;
                const uint32_t slot = f<uint32_t>(0x17D0u);
                uint32_t clock = mem<uint32_t>(kThinkClock);
                if (rate::k() > 1u)
                    clock = this->held() ? slot + 1u : rate::frame30At(frameCounter(this->env));
                return (clock & 7u) == (slot & 7u);
            }

            // |Turn_dest(posA, goal, yaw, pi)|: how far the enemy's yaw is from facing the goal
            float turnToward(uint32_t ra, uint32_t goal)
            {
                float turn = callF(C::Turn_dest, ra, {word(this->self + 0x490u), word(goal)}, {rotY(), kPi});
                return flt(turn, 0.0f) ? -turn : turn;
            }

            // ChkLine(from, to, hit, normal, 1, flags, record, 1) with the five stack words 0, 0, 0, 0, 1
            uint32_t chkLine(uint32_t ra, uint32_t from, uint32_t to, uint32_t hit, uint32_t normal, uint32_t flags, uint32_t record)
            {
                for (const uint32_t o : {0x00u, 0x08u, 0x10u, 0x18u})
                    local<uint32_t>(o) = 0u;
                local<uint32_t>(0x20u) = 1u;
                return call(C::ChkLine, ra, {word(from), word(to), word(hit), word(normal), word(1u), word(flags), word(record), word(1u)});
            }

            // the four stores that end the arms: the enemy's next action
            void setAction(uint32_t mode, uint32_t phase, uint32_t step, uint32_t stepArg) const
            {
                f<uint8_t>(0x2F4u) = static_cast<uint8_t>(mode);
                f<uint8_t>(0x2F5u) = static_cast<uint8_t>(phase);
                f<uint8_t>(0x2F6u) = static_cast<uint8_t>(step);
                f<uint8_t>(0x2F7u) = static_cast<uint8_t>(stepArg);
            }
        };

        // ---- func_0024BB68 ----
        template <class Env>
        struct WallJump : Check<Env>
        {
            using B = Check<Env>;
            using B::B;
            static constexpr uint32_t kFrame = 0x120u;
            static constexpr uint32_t kA = 0x30u, kB = 0x40u, kHit = 0x50u, kNormal = 0x60u, kRotation = 0x70u, kSpot = 0xB0u, kRecord = 0xC0u;

            uint32_t run()
            {
                if (!this->thinksNow())
                    return 0u;
                if (flt(kThirtyDegrees, this->turnToward(0x24BBDCu, this->self + 0x16A0u)))
                    return 0u;
                // a line from the enemy's origin, half up, to 0.8 ahead (the points go through the enemy's matrix)
                this->setLocalVec(kA, 0.0f, 0.5f, 0.0f, 1.0f);
                this->setLocalVec(kB, 0.0f, 0.5f, 0.8f, 1.0f);
                this->setLocalVec(kHit, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kNormal, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t matrix = this->self + 0x80u;
                this->call(C::sceVu0ApplyMatrix, 0x24BC64u, {word(this->spAt(kA)), word(matrix), word(this->spAt(kA))});
                this->call(C::sceVu0ApplyMatrix, 0x24BC74u, {word(this->spAt(kB)), word(matrix), word(this->spAt(kB))});
                const uint32_t hit = this->chkLine(0x24BCB4u, this->spAt(kA), this->spAt(kB), this->spAt(kHit), this->spAt(kNormal), 0u, this->spAt(kRecord));
                const uint32_t record = this->template local<uint32_t>(kRecord);
                if (hit == 0u || !(this->template mem<uint32_t>(record + 4u) & 0x20u)) // a wall
                    return 0u;
                // The yaw into the wall (the normal's x and z negated); the spot to land on is 0.5 in front of the wall
                // (the hit point + the yaw's turn of (0, 0, -0.5)), at the enemy's height.
                this->setLocalVec(kSpot, 0.0f, 0.0f, 0.0f, 1.0f);
                const float x = -this->template local<float>(kNormal), z = -this->template local<float>(kNormal + 8u);
                const float yaw = this->callF(C::capVu0Atan2, 0x24BCECu, {}, {x, z});
                this->template local<float>(kSpot + 4u) = 0.0f;
                this->template local<float>(kSpot + 8u) = -0.5f;
                this->template local<float>(kSpot) = 0.0f;
                this->call(C::MtxInitRotY, 0x24BD14u, {word(this->spAt(kRotation))}, {yaw});
                this->call(C::sceVu0ApplyMatrix, 0x24BD24u, {word(this->spAt(kSpot)), word(this->spAt(kRotation)), word(this->spAt(kSpot))});
                this->addXyz(this->spAt(kSpot), this->spAt(kHit));
                const uint32_t y = this->template mem<uint32_t>(this->pos() + 4u); // the enemy's own height
                this->template local<uint32_t>(kSpot + 4u) = y;
                const uint32_t land = this->self + 0x6D0u;
                this->template mem<uint32_t>(land) = this->template local<uint32_t>(kSpot);
                this->template mem<uint32_t>(land + 4u) = y;
                this->template mem<uint32_t>(land + 8u) = this->template local<uint32_t>(kSpot + 8u);
                this->template f<float>(0x6E0u) = yaw;
                this->setAction(0u, 0x75u, 0u, 0u);
                return 1u;
            }
        };

        // ---- func_0024BDA0 ----
        template <class Env>
        struct JumpPointJump : Check<Env>
        {
            using B = Check<Env>;
            using B::B;
            static constexpr uint32_t kFrame = 0x50u;

            uint32_t run()
            {
                if (!this->thinksNow())
                    return 0u;
                if (this->template mem<uint16_t>(kRoom) == 0x100u) // room 0x100
                    return 0u;
                this->setLocalVec(0x00u, 0.0f, 0.0f, 0.0f, 1.0f);
                if (flt(kThirtyDegrees, this->turnToward(0x24BE2Cu, this->self + 0x16A0u)))
                    return 0u;
                const uint32_t pos = this->pos();
                const uint32_t found = this->call(C::cSceAtManager_findJumpPoint, 0x24BE78u, {word(kJumpPoints), word(pos), word(this->spAt(0u)), word(this->spAt(0x10u))});
                if (found == 0u)
                    return 0u;
                const float yaw = this->rotY();
                const float goal = this->template local<float>(0x10u);
                float turn = this->callF(C::Turn_dest_dir, 0x24BE8Cu, {}, {yaw, goal, kPi});
                if (flt(turn, 0.0f))
                    turn = -turn;
                if (flt(kFortyFiveDegrees, turn))
                    return 0u;
                const uint32_t land = this->self + 0x6D0u;
                this->template mem<uint32_t>(land) = this->template local<uint32_t>(0u);
                this->template mem<uint32_t>(land + 4u) = this->template local<uint32_t>(4u);
                this->template mem<uint32_t>(land + 8u) = this->template local<uint32_t>(8u);
                this->template mem<uint32_t>(this->self + 0x6E0u) = this->template local<uint32_t>(0x10u);
                this->setAction(0u, 0x74u, 0u, 0u);
                return 1u;
            }
        };

        // ---- func_00271EB0 ----
        template <class Env>
        struct KnockWall : Check<Env>
        {
            using B = Check<Env>;
            using B::B;
            static constexpr uint32_t kFrame = 0x190u;
            // the frame: the motion since the last update (0x30), the hit's normal (0x40), the lines' start (0x50) and end
            // (0x60), the yaw's matrix (0x70), the special spot (0xB0), the position difference (0xC0), the hit record (0xD0)
            static constexpr uint32_t kMove = 0x30u, kNormal = 0x40u, kFrom = 0x50u, kTo = 0x60u, kRotation = 0x70u, kSpot = 0xB0u, kDiff = 0xC0u, kRecord = 0xD0u;
            static constexpr uint32_t kSounds = 0x5FEE00u; // D_005FEE00

            float turnAway = 0.0f; // f20: the angle between the enemy's yaw and the way it moved, as a size
            float reach = 0.0f;    // f21: how far ahead the lines go (x the enemy's depth scale)

            // the room 0x409's spot, when the save has its flag: 7.5 .. 12 away (squared XZ 56.25 .. 144) from (-33, -4)
            bool nearSpecialSpot(uint32_t raMagnitude)
            {
                this->setLocalVec(kSpot, 0.0f, 0.0f, 0.0f, 1.0f);
                if (this->template mem<uint16_t>(kRoom) != 0x409u)
                    return false;
                const uint32_t save = this->template mem<uint32_t>(kSaveData);
                if (!(this->template mem<uint8_t>(save + 0x15u) >> 7))
                    return false;
                const uint32_t pos = this->pos();
                this->template local<float>(kSpot + 8u) = -4.0f;
                this->template local<float>(kSpot) = -33.0f;
                this->template local<float>(kSpot + 4u) = -17.0f;
                const float d = this->callF(C::capVu0MagnitudeSqXZ, raMagnitude, {word(this->spAt(kSpot)), word(pos)}, {});
                return flt(56.25f, d) && flt(d, 144.0f);
            }

            // The enemy's virtual call at its vtable's entry 0x15 (+0xA8): (this + delta, a1, 0, 1, 0)
            void vcall(uint32_t ra, uint32_t a1)
            {
                const uint32_t vtable = this->template f<uint32_t>(0x214u);
                this->callEntry(vtable + 0xA8u, ra, {word(a1), word(0u), word(1u), word(0u)});
            }

            // A hit that is not a wall: the special spot is a crash (the effect and the sounds), anything else recoils
            // (mode 1, phase 4, step 2; stepArg 1 when the way it moved is within 90 degrees of its yaw). Returns 1.
            uint32_t recoil(uint32_t raMagnitude, uint32_t raCall)
            {
                if (!nearSpecialSpot(raMagnitude))
                {
                    vcall(raCall, 0xAu);
                    this->setAction(1u, 4u, 2u, flt(turnAway, kHalfPi) ? 1u : 0u);
                    return 1u;
                }
                vcall(0x2723F4u, 0x64u);
                const float x = this->template local<float>(kNormal), z = this->template local<float>(kNormal + 8u);
                float yaw = this->callF(C::capVu0Atan2, 0x272400u, {}, {x, z});
                yaw = fadd(yaw, kPi);
                this->template f<float>(0x104u) = yaw;
                yaw = this->callF(C::Adjust_theta, 0x272420u, {}, {yaw});
                const uint32_t pos = this->pos();
                this->template f<float>(0x104u) = yaw;
                this->call(C::SetEffectPos, 0x272444u, {word(0u), word(0x57u), word(0u), word(pos), word(0xFFFFFFFFu)}, {1.0f});
                const uint32_t pos2 = this->pos();
                this->call(C::cSnd_SeCall, 0x272468u, {word(kSounds), word(2u), word(0xD2u), word(pos2), word(0u), word(0u)});
                const uint32_t pos3 = this->pos();
                this->call(C::cSnd_SeCall, 0x272484u, {word(kSounds), word(2u), word(0xD3u), word(pos3), word(0u), word(0u)});
                this->template f<float>(0x54Cu) = 15.0f;
                this->setAction(1u, 3u, 0u, 2u);
                return 1u;
            }

            // A wall: the enemy bounces off it (mode 1, phase 3, step 0; the kind 0x223 steps 2). Returns 2.
            uint32_t bounce()
            {
                const float x = this->template local<float>(kNormal), z = this->template local<float>(kNormal + 8u);
                float yaw = this->callF(C::capVu0Atan2, 0x2722A8u, {}, {x, z});
                yaw = fadd(yaw, kPi);
                this->template f<float>(0x104u) = yaw;
                yaw = this->callF(C::Adjust_theta, 0x2722C8u, {}, {yaw});
                const int32_t no = this->emNo();
                this->template f<float>(0x104u) = yaw;
                this->template f<float>(0x1710u) = 0.5f;
                this->setAction(1u, 3u, 0u, 1u);
                if (no == 0x223)
                {
                    this->template f<uint32_t>(0x1710u) = 0u;
                    this->template f<uint8_t>(0x2F6u) = uint8_t{2};
                }
                this->sound(0x27232Cu, 2u, 0x107u);
                return 2u;
            }

            // what a line's hit makes of the enemy: a wall (record flag 2) bounces it, another surface recoils it
            uint32_t hitResult(uint32_t raMagnitude, uint32_t raCall)
            {
                const uint32_t record = this->template local<uint32_t>(kRecord);
                if (this->template mem<uint32_t>(record + 4u) & 2u)
                    return bounce();
                return recoil(raMagnitude, raCall);
            }

            // The line to one side of the enemy's way: (side, reach x its depth scale, height + 0.8) turned by the yaw, from
            // the position; ChkLine from the start. Returns ChkLine's.
            uint32_t trace(uint32_t raMatrix, uint32_t raChk, float side, bool first)
            {
                const float scale = this->template f<float>(0x118u);
                const float ahead = fmul(reach, scale);
                this->template local<float>(kTo + 4u) = 0.8f;
                this->template local<float>(kTo) = side;
                this->template local<float>(kTo + 8u) = ahead;
                if (first) // the start is raised once, for both lines
                    this->template local<float>(kFrom + 4u) = fadd(this->template local<float>(kFrom + 4u), 0.8f);
                this->call(C::sceVu0ApplyMatrix, raMatrix, {word(this->spAt(kTo)), word(this->spAt(kRotation)), word(this->spAt(kTo))});
                const uint32_t pos = this->pos();
                this->addXyz(this->spAt(kTo), pos);
                return this->chkLine(raChk, this->spAt(kFrom), this->spAt(kTo), 0u, this->spAt(kNormal), 0x124u, this->spAt(kRecord));
            }

            uint32_t run()
            {
                this->setLocalVec(kMove, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kNormal, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kFrom, 0.0f, 0.0f, 0.0f, 1.0f); // two vectors, as a loop
                backEdge(this->env);
                this->setLocalVec(kTo, 0.0f, 0.0f, 0.0f, 1.0f);
                // the motion since the last update: position - posA (x, y, z)
                const uint32_t pos = this->pos();
                this->setLocalVec(kDiff, 0.0f, 0.0f, 0.0f, 1.0f);
                const __m128 a = this->loadVec(pos), diff = PS2_VSUB(a, this->loadVec(this->self + 0x490u));
                this->storeVec(this->spAt(kDiff), PS2_VBLEND(a, diff, _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                this->storeVec(this->spAt(kSpot), this->loadVec(this->spAt(kDiff)));
                for (uint32_t i = 0; i < 12u; i += 4u)
                    this->template local<uint32_t>(kMove + i) = this->template local<uint32_t>(kSpot + i);
                const float x = this->template local<float>(kMove), z = this->template local<float>(kMove + 8u);
                const float way = this->callF(C::capVu0Atan2, 0x271F88u, {}, {x, z});
                this->call(C::MtxInitRotY, 0x271F98u, {word(this->spAt(kRotation))}, {way});
                float turn = this->callF(C::Turn_dest_dir, 0x271FB0u, {}, {this->rotY(), way, kPi});
                if (flt(turn, 0.0f))
                    turn = -turn;
                turnAway = turn;
                // how far ahead the lines go: 0x264 and 0x265 swap 2 and 4 around 90 degrees, the rest 0.7
                const int32_t no = this->emNo();
                if (no == 0x264)
                    reach = flt(turn, kHalfPi) ? 4.0f : 2.0f;
                else if (no == 0x265)
                    reach = flt(turn, kHalfPi) ? 2.0f : 4.0f;
                else
                    reach = bitsToFloat(0x3F333333u);
                // the lines start at the position of the last update
                for (uint32_t i = 0; i < 12u; i += 4u)
                    this->template local<uint32_t>(kFrom + i) = this->template mem<uint32_t>(this->self + 0x490u + i);
                if (rate::k() > 1u) // [fr] km_rate_em_wall_from: where the 30 FPS frame began
                    if (const rate::hold::HandlerMoves *m = rate::hold::askedOnTickAt(frameCounter(this->env), this->self, kHitWall))
                        for (uint32_t i = 0; i < 3u; ++i)
                            this->template local<float>(kFrom + 4u * i) = m->lateFrom[i];
                // one line on one side of the way, then (when it hits nothing) the other
                uint32_t hit = trace(0x2720BCu, 0x27210Cu, 0.3f, true);
                if (hit != 0u)
                    return hitResult(0x272180u, 0x2721E4u);
                hit = trace(0x27223Cu, 0x272288u, -0.3f, false);
                if (hit == 0u)
                    return 0u;
                return hitResult(0x272390u, 0x2724D4u);
            }
        };

        template <template <class> class Fn, class Env>
        bool check(Env &env, R5900Context *ctx)
        {
            Fn<Env> h(env, ctx, Fn<Env>::kFrame);
            if (!h.enter(view::cEm00Layout::size, Fn<Env>::kFrame))
                return false;
            ee::setS32(ctx, ee::v0, h.run());
            return h.leave();
        }
    }

    void registerChecksNatives()
    {
        const auto add = [](const char *name, uint32_t address, uint32_t size, bool (*real)(RealEnv &, R5900Context *), bool (*shadow)(ShadowEnv &, R5900Context *))
        {
            NativeFunction fn = handlerNative(name, address, size, "em_decision", true, real, shadow);
            fn.returns = NativeFunction::kReturnsV0;
            kamite::native::registerFunction(fn);
        };
        add("func_0024BB68", 0x24BB68u, 0x238u, &guest::onFiber<&check<WallJump, RealEnv>>, &check<WallJump, ShadowEnv>);
        add("func_0024BDA0", 0x24BDA0u, 0x180u, &guest::onFiber<&check<JumpPointJump, RealEnv>>, &check<JumpPointJump, ShadowEnv>);
        add("func_00271EB0", 0x271EB0u, 0x6C0u, &guest::onFiber<&check<KnockWall, RealEnv>>, &check<KnockWall, ShadowEnv>);
    }
}
