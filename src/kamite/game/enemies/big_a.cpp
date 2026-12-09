// Enemy handlers and helpers, "big A", native (family "em_acts"): the small steps cEm00_stepTextureHide, cEm00_stepFadeIn,
// func_0026A200, func_0026A3D8, func_0026BBD0, func_002705D8 (the next-action picker) and the big attack / think handlers.
// [fr] lines do nothing at k = 1 (the decomp's logic); at k > 1 they are what the fps60 hooks and conditional patches of the
// recompiled functions did (recomp/kamite.toml): the countdowns that step once a 30 FPS frame (handler.h countDown), the step
// stores the step hold reads (stepInto), the rate reads of the enemies in cEmManage's list. A step store without a hook is a plain store.

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names) the shared Enemy base doesn't have.
        constexpr uint32_t kGetPlayer = 0x2DB6B0u;   // Getplayer()
        constexpr uint32_t kGameLevel = 0x1FA010u;   // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kCoreSave = 0x569B70u;    // D_00569B70
        constexpr uint32_t kSetActive = 0x1351D8u;   // cCollisionSolidManage_SetActive(&D_00462FC0, obj, 0)
        constexpr uint32_t kSolidManage = 0x462FC0u; // D_00462FC0
        constexpr uint32_t kBlendFrames = 0x276468u; // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kMotionParams = 0x2609A8u; // StoreMotionParamsBoth_2609A8(self, a, b, c, d, e)
        constexpr uint32_t kParamsA = 0x2609E0u;     // StoreMotionParams_2609E0(self, a, b, c, d, e)
        constexpr uint32_t kParamsB = 0x2609F8u;     // Set_Fields_1884_1894_2609F8(self, a, b, c, d, e)
        constexpr uint32_t kRender = 0x2A8608u;      // InitRenderStruct_2A8608(self, kind, no, 0, mode, follow)
        constexpr uint32_t kCheckSlots = 0x262A10u;  // CheckSlotsShort2FEAndSetByte1864_262A10(self)
        constexpr uint32_t kMarks = 0x260B30u;       // func_00260B30(self)
        constexpr uint32_t kRecover = 0x2705D8u;     // func_002705D8(self)
        constexpr uint32_t kStopAtEnd = 0x262AA8u;   // func_00262AA8(self): nonzero when the state was left
        constexpr uint32_t kTurnDest = 0x2DA038u;    // Turn_dest(from pos, yaw f12, to pos, max step f13): f0 = the turn
        constexpr uint32_t kAdjustTheta = 0x1F7D48u; // Adjust_theta(f12): f0 = the angle wrapped
        constexpr uint32_t kIsSet = 0x1D0B08u;       // Obj1D00_IsSet_Byte_2F4_EqFour_Byte_2F5_1D0B08(obj)

        template <class Env, uint32_t Frame>
        struct Act : Enemy<Env>
        {
            using E = Enemy<Env>;
            Act(Env &e, R5900Context *c) : E(e, c, Frame) {}

            bool begin() { return this->enter(view::cEm00Layout::size, Frame); }

            // cEm00's unnamed fields, read raw
            view::Field<Env, uint8_t> u8(uint32_t offset) const { return this->template field<uint8_t>(offset); }
            view::Field<Env, uint16_t> u16(uint32_t offset) const { return this->template field<uint16_t>(offset); }
            view::Field<Env, uint32_t> u32(uint32_t offset) const { return this->template field<uint32_t>(offset); }
            view::Field<Env, float> f32(uint32_t offset) const { return this->template field<float>(offset); }
            view::Field<Env, int32_t> i32(uint32_t offset) const { return this->template field<int32_t>(offset); }
            bool emIs(int32_t n) const { return static_cast<int32_t>(this->em().emNo()) == n; }
            uint32_t level(uint32_t ra) { return this->call(kGameLevel, ra, {word(kCoreSave)}); }
            uint32_t blend(uint32_t ra) { return this->call(kBlendFrames, ra, {this->s()}) & 0xFFFFu; }
            void checkSlots(uint32_t ra) { this->call(kCheckSlots, ra, {this->s()}); }
            void marks(uint32_t ra) { this->call(kMarks, ra, {this->s()}); }
            void recover(uint32_t ra) { this->call(kRecover, ra, {this->s()}); }
            bool seq(uint32_t mask) const { return (static_cast<uint32_t>(this->em().seqFlags()) & mask) != 0u; }
            // a callee taking (self, a, b, c, d, e): the motion parameters (0x2609A8 both, 0x2609E0 and 0x2609F8 one each), the render struct
            void five(uint32_t target, uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
            {
                this->call(target, ra, {this->s(), word(a), word(b), word(c), word(d), word(e)});
            }
            void motionParams(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) { five(kMotionParams, ra, a, b, c, d, e); }
            // The turn timer (+0x5F0) by the game level: levels 1 (and any other) / 2 / 3 and 4 take the factors, level 5 keeps it
            static int32_t scaled(int32_t n, float k) { return FPU_CVT_W_S(fmul(FPU_CVT_S_W(n), k)); }
            void scaleTimerByLevel(uint32_t lv, const float (&k)[3]) const
            {
                if (lv == 5u)
                    return;
                const uint32_t i = lv == 2u ? 1u : (lv == 3u || lv == 4u) ? 2u : 0u;
                this->em().timerA() = scaled(this->em().timerA(), k[i]);
            }
            // The yaw copy (+0x600) and the yaw (+0x104) both turn toward Gene by the same Turn_dest, each wrapped by Adjust_theta
            void yawTurn(uint32_t raPlayer, uint32_t raTurn, uint32_t raAdjA, uint32_t raAdjB, float step)
            {
                const uint32_t from = this->em().pos();
                const uint32_t pos = playerPos(raPlayer);
                const float max = fmul(this->em().speedRate(), step);
                this->call(kTurnDest, raTurn, {word(from), word(pos)}, {this->em().timer(), max});
                const float turn = this->f0();
                float yaw = fadd(this->em().timer(), turn);
                this->em().timer() = yaw;
                this->call(kAdjustTheta, raAdjA, {}, {yaw});
                this->em().timer() = this->f0();
                yaw = fadd(this->f32(0x104u), turn);
                this->f32(0x104u) = yaw;
                this->call(kAdjustTheta, raAdjB, {}, {yaw});
                this->f32(0x104u) = this->f0();
            }
            uint32_t playerPos(uint32_t ra)
            {
                const uint32_t gene = this->call(kGetPlayer, ra, {});
                return static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u));
            }
        };
        // The timer of 15 / 20 / 30 updates scaled by game level, the factors of most of the attacks here
        constexpr float kScale75[3] = {0.75f, 0.8f, 0.9f};
        constexpr float kTurn30 = 0.19634955f; // pi / 16, the turn of a 30 FPS frame (0x3E490FDB)

        // ================================================================================================================
        // cEm00_stepTextureHide: enemy 0x265 hides its texture while +0x186A counts down, then swaps in the pack's record 0x8C
        // ================================================================================================================
        template <class Env>
        struct TextureHide : Act<Env, 0x10u>
        {
            using B = Act<Env, 0x10u>;
            using B::B;
            void run()
            {
                if (!this->emIs(0x265))
                    return;
                const auto left = this->u8(0x186Au);
                if (static_cast<int8_t>(static_cast<uint8_t>(left)) != 0)
                {
                    this->em().texFlags() = static_cast<int32_t>(static_cast<uint32_t>(this->em().texFlags()) & 0xEFFFFFFFu);
                    this->countDown(left); // [fr]
                }
                else
                    this->em().texFlags() = static_cast<int32_t>(static_cast<uint32_t>(this->em().texFlags()) | 0x10000000u);
                const uint32_t texSet = static_cast<uint32_t>(this->em().texSet());
                const uint32_t rec = this->record(0x8Cu);
                this->call(0x149AD8u, 0x274008u, {this->s(), word(texSet), word(rec), word(0u)}); // cModel_setTextureExchange(self, set, rec, 0)
            }
        };

        // ================================================================================================================
        // cEm00_stepFadeIn: while +0x1704 > 0 it counts down (0.02 a 30 FPS frame; 0.01 at 60) and the alpha is 1 - it. Returns 0 when out.
        // ================================================================================================================
        template <class Env>
        struct FadeIn : Act<Env, 0x20u>
        {
            using B = Act<Env, 0x20u>;
            using B::B;
            int32_t run()
            {
                if (fle(this->f32(0x1704u), 0.0f))
                    return 0;
                this->call(kSetActive, 0x26EA8Cu, {word(kSolidManage), this->s(), word(0u)});
                const float step = rate::perFrame(0x3CA3D70Au, 0x3C23D70Au, rate::Per::Div); // [fr] the conditional patch at 0x26EA90
                const float left = fsub(this->f32(0x1704u), step);
                const float alpha = fsub(1.0f, left);
                this->f32(0x1704u) = left;
                this->em().tint().w() = alpha;
                if (fle(1.0f, alpha))
                {
                    this->em().tint().w() = 1.0f;
                    this->em().objFlags() = static_cast<int32_t>(static_cast<uint32_t>(this->em().objFlags()) & 0xFFFFFFEFu);
                }
                else
                    this->em().objFlags() = static_cast<int32_t>(static_cast<uint32_t>(this->em().objFlags()) | 0x10u);
                return 1;
            }
        };

        // ================================================================================================================
        // func_0026A200: enemy 0x222: seven parts (the byte table at D_004452D8) swell by the speed rate while +0x1865 runs, else shrink back to 1
        // ================================================================================================================
        template <class Env>
        struct F26A200 : Act<Env, 0x20u>
        {
            using B = Act<Env, 0x20u>;
            using B::B;
            void run()
            {
                if (!this->emIs(0x222))
                    return;
                const auto left = this->u8(0x1865u);
                if (static_cast<int8_t>(static_cast<uint8_t>(left)) != 0)
                    this->countDown(left); // [fr]
                for (uint32_t i = 0; i < 7u; ++i)
                {
                    const uint32_t idx = this->template mem<uint8_t>(0x4452D8u + i);
                    const uint32_t part = this->part(idx);
                    if (part != 0u)
                    {
                        const auto scale = this->template mem<float>(part + 0x110u);
                        if (static_cast<int8_t>(static_cast<uint8_t>(left)) != 0)
                        {
                            scale = fadd(scale, this->em().speedRate());
                            const float limit = this->f32(0x17D4u);
                            if (flt(limit, scale))
                                scale = limit;
                        }
                        else
                        {
                            const float half = fmul(this->em().speedRate(), 0.5f);
                            scale = fsub(scale, half);
                            if (flt(scale, 1.0f))
                                scale = 1.0f;
                        }
                        const float v = scale;
                        this->template mem<float>(part + 0x114u) = v;
                        this->template mem<float>(part + 0x118u) = v;
                    }
                    if (i + 1u < 7u)
                        backEdge(this->env);
                }
            }
        };

        // ================================================================================================================
        // func_0026A3D8: the twist +0x16FC goes to the extra yaw of parts 1 and 2, then x 0.6 (x -0.6: kinds 0x223 / 0x275 / 0x276)
        // ================================================================================================================
        template <class Env>
        bool hitTwist(Env &env, R5900Context *ctx)
        {
            Enemy<Env> h(env, ctx, 0u);
            if (!recordAt(h.self, view::cEm00Layout::size, h.at))
                return false;
            const auto twist = h.template field<float>(0x16FCu);
            for (uint32_t i = 1; i <= 2u; ++i)
            {
                const uint32_t part = h.part(i);
                if (part == 0u)
                    continue;
                const auto flags = h.template mem<int32_t>(part + 0x154u);
                const auto yaw = h.template mem<float>(part + 0x150u);
                if (feq(twist, 0.0f))
                {
                    yaw = 0.0f;
                    flags = static_cast<int32_t>(static_cast<uint32_t>(flags) & 0xFFFFF7FFu);
                }
                else
                {
                    flags = static_cast<int32_t>(static_cast<uint32_t>(flags) | 0x800u);
                    yaw = twist;
                }
            }
            const int32_t emNo = h.template field<int32_t>(0x564u);
            const bool shake = emNo == 0x223 || emNo == 0x275 || emNo == 0x276;
            const float d = bitsToFloat(shake ? 0xBF19999Au : 0x3F19999Au);
            const float x = twist;
            if (rate::k() == 1u)
                twist = fmul(x, d);
            else if (d > 0.0f) // [fr] km_rate_em_hit_twist: the share of the factor; a shake keeps its value until the 30 FPS frame's last update
                twist = x * rate::root(d);
            else if (rate::subStepAt(frameCounter(env)) + 1u == rate::k())
                twist = x * d;
            else
                twist = x;
            float a = twist;
            if (flt(a, 0.0f))
                a = -a;
            if (fle(a, bitsToFloat(0x3C8EFA35u)))
                twist = 0.0f;
            return returnToCaller(ctx);
        }

        // ================================================================================================================
        // func_0026BBD0(self, weapon): the weapon leaves part 8 (the hand): its start in the part's space by +0x1869 (counting down),
        // then a throw of 0.1 along the enemy's facing
        // ================================================================================================================
        template <class Env>
        struct F26BBD0 : Act<Env, 0xB0u>
        {
            using B = Act<Env, 0xB0u>;
            using B::B;
            void run()
            {
                const uint64_t weaponReg = ee::u64(this->ctx, ee::a1);
                const uint32_t weapon = static_cast<uint32_t>(weaponReg);
                if (weaponReg == 0u)
                    return;
                const uint32_t hand = this->part(8u);
                if (hand == 0u)
                    return;
                this->setLocalVec(0x50u, 0.0f, 0.0f, 0.0f, 1.0f); // vf0
                this->setLocalVec(0x60u, 0.0f, 0.0f, 0.0f, 1.0f);
                // the start point by the byte at +0x1869: 1, 2, 3 or the default (0 and the rest)
                constexpr uint32_t kStart[4][3] = {{0xBEE1A36Eu, 0x3DF79A6Bu, 0x3DF62B6Bu},
                                                   {0xBEE1A36Eu, 0xBDF6C8B4u, 0x3DF79A6Bu},
                                                   {0xBEE1A36Eu, 0xBDF7CED9u, 0xBDF5C28Fu},
                                                   {0xBEE1A36Eu, 0x3DF5F6FDu, 0xBDF7CED9u}};
                const int8_t kind = static_cast<int8_t>(this->u8(0x1869u));
                const uint32_t pick = kind == 1 ? 1u : kind == 2 ? 2u : kind == 3 ? 3u : 0u;
                this->template local<uint32_t>(0x50u) = kStart[pick][0];
                this->template local<uint32_t>(0x54u) = kStart[pick][1];
                this->template local<uint32_t>(0x58u) = kStart[pick][2];
                const auto count = this->u8(0x1869u);
                uint32_t n = count;
                n = this->held() ? n : n - 1u; // [fr] km_fps60_countdown_self
                count = static_cast<uint8_t>(static_cast<int8_t>(static_cast<uint8_t>(n)) > 0 ? n : 0u);
                const uint32_t pos = this->localAddress(0x50u), matrix = this->localAddress(0x10u), dir = this->localAddress(0x60u);
                this->call(0x30A2B0u, 0x26BD28u, {word(pos), word(hand + 0x80u), word(pos)}); // sceVu0ApplyMatrix(pos, hand matrix, pos)
                const uint32_t target = this->template mem<uint32_t>(weapon + 0xF0u);
                if (target != pos)
                {
                    this->template mem<float>(target) = this->template local<float>(0x50u);
                    this->template mem<float>(target + 4u) = this->template local<float>(0x54u);
                    this->template mem<float>(target + 8u) = this->template local<float>(0x58u);
                }
                if (weapon + 0x490u != pos)
                {
                    this->template mem<float>(weapon + 0x490u) = this->template local<float>(0x50u);
                    this->template mem<float>(weapon + 0x494u) = this->template local<float>(0x54u);
                    this->template mem<float>(weapon + 0x498u) = this->template local<float>(0x58u);
                }
                const float yaw = this->f32(0x104u);
                this->call(0x147988u, 0x26BD7Cu, {word(matrix)}, {yaw}); // MtxInitRotY(m, yaw)
                this->template local<float>(0x68u) = 0.1f;
                this->template local<uint32_t>(0x60u) = 0u;
                this->template local<uint32_t>(0x64u) = 0u;
                this->call(0x30A2B0u, 0x26BDA4u, {word(dir), word(matrix), word(dir)});
                this->call(0x1D0140u, 0x26BDB4u, {Arg{weaponReg}, word(dir), this->s()}); // func_001D0140(weapon, dir, self)
            }
        };

        // ================================================================================================================
        // func_002705D8: the next action: it clears what the enemy held, then picks a phase by the kind, the distance and chance
        // ================================================================================================================
        // emNo - 0x205 groups: 1 = the shaken ones, 2 = the plain walkers, 3 = 0x220..0x222, 4 = 0x256 / 0x27E, 5 = 0x223, 6 = 0x279, 0 = the rest
        // T2705D8: jump table 0x445e20, emNo 0x205..0x27e; out of range: group 0 (target 0x2709e0)
        //   group 0 = 0x2709e0: the others
        //   group 1 = 0x270a04: 0x208 0x20b 0x270 0x271 0x272 0x273 0x274
        //   group 2 = 0x270a74: 0x205 0x206 0x207 0x209 0x21a 0x21b 0x21c 0x21d 0x21e 0x21f 0x224 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 3 = 0x270ae0: 0x220 0x221 0x222
        //   group 4 = 0x270b08: 0x256 0x27e
        //   group 5 = 0x270b40: 0x223
        //   group 6 = 0x270b98: 0x279
        constexpr uint8_t T2705D8[0x7a] = {2, 2, 2, 1, 2, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                           0, 2, 2, 2, 2, 2, 2, 3, 3, 3, 5, 2, 2, 0, 0, 0, 0, 0, 0, 2,
                                           2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                           0, 0, 0, 0, 0, 0, 0, 2, 2, 0, 0, 2, 2, 2, 0, 0, 0, 2, 0, 0,
                                           0, 4, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                           0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 6, 0, 0, 0,
                                           0, 4};
        template <class Env>
        struct F2705D8 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            // the enemies' speed rate read as a state (km_fps60_em_rate_f1_s0): doubled for an enemy in cEmManage's list [fr]
            bool listed(uint32_t obj) const
            {
                uint32_t slot = this->template mem<uint32_t>(0x5864F0u + 0x500u);
                for (int guard = 0; guard < 128 && slot >= 0x100000u && slot < 0x2000000u - 16u; ++guard)
                {
                    if (this->template mem<uint32_t>(slot + 8u) == obj)
                        return obj != 0u;
                    slot = this->template mem<uint32_t>(slot + 4u);
                }
                return false;
            }
            float stateRate() const
            {
                const float rate = this->em().speedRate();
                return rate::k() > 1u && listed(this->self) ? rate * rate::updates() : rate; // [fr] km_fps60_em_rate_*: x k
            }
            void go(uint8_t phase, uint8_t arg) const { this->setState(0, phase, 0, arg); }
            void run()
            {
                const uint32_t player = this->call(kGetPlayer, 0x2705F0u, {});
                if (const uint32_t effect = this->u32(0x738u); effect != 0u)
                {
                    this->call(0x1D0408u, 0x270604u, {word(effect)}); // func_001D0408
                    this->u32(0x738u) = 0u;
                }
                if (this->emIs(0x279))
                    this->call(0x26B1E8u, 0x270620u, {this->s()}); // ReleaseField6ECByTag564
                if (this->emIs(0x26A))
                {
                    if ((this->u32(0x16D0u) & 0x1000000u) != 0u)
                        go(0xA5u, 0u);
                    else
                        go(0xA1u, 0u);
                    return;
                }
                if (flt(0.0f, this->f32(0x16C0u)))
                {
                    go(0x13u, 0u);
                    return;
                }
                const uint32_t hit = this->call(0x274150u, 0x2706A0u, {this->s()});
                if (hit != 0u || flt(0.0f, this->f32(0x1734u)))
                {
                    go(0x89u, 0u);
                    return;
                }
                if (this->call(0x274F50u, 0x2706DCu, {this->s()}) != 0u)
                    return;
                if (this->call(0x274E98u, 0x2706ECu, {this->s()}) != 0u) // cEm00_startHitUnitAim
                    return;
                if (this->u8(0x1864u) != 0u)
                {
                    const uint32_t lv = this->level(0x270708u);
                    if (static_cast<int32_t>(lv) >= 3)
                    {
                        const uint32_t r = this->irand(0x27071Cu);
                        if ((r & 1u) != 0u)
                            this->u8(0x1864u) = uint8_t{0};
                    }
                    if (this->u32(0x16ECu) != 0u)
                        this->u8(0x1864u) = uint8_t{0};
                    if (flt(1.57079637f, this->f32(0x760u)))
                        this->u8(0x1864u) = uint8_t{0};
                }
                const int32_t emNo = this->em().emNo();
                if (emNo >= 0x220 && emNo <= 0x222)
                {
                    if (this->u8(0x1864u) != 0u)
                    {
                        this->u8(0x1864u) = uint8_t{0};
                        go(0x6Bu, 0u);
                        return;
                    }
                    if (!flt(this->f32(0x618u), 9.0f))
                    {
                        go(0u, 0u);
                        return;
                    }
                    const uint32_t flag = this->template mem<uint8_t>(0x5CB010u);
                    if (flag != 0u || flt(this->stateRate(), 1.0f))
                    {
                        go(0x6Bu, 0u);
                        return;
                    }
                    const uint32_t lv = this->level(0x270820u);
                    if (static_cast<int32_t>(lv) < 3)
                    {
                        go(0u, 0u);
                        return;
                    }
                    go(0x12u, 1u);
                    return;
                }
                if (emNo == 0x211)
                {
                    if ((this->u32(0x16D4u) & 0x20u) != 0u)
                    {
                        go(0x7Fu, 0u);
                        return;
                    }
                    const uint32_t groups = this->call(0x260650u, 0x27086Cu, {this->s()}); // cOmBase_countGroupsInAction211
                    if (static_cast<int32_t>(groups) < 2)
                    {
                        const uint32_t items = this->call(0x2DDDF8u, 0x270880u, {}); // getItemNumInRoom
                        if (items < 10u)
                        {
                            go(0x84u, 0u);
                            return;
                        }
                    }
                }
                else if (emNo == 0x265)
                {
                    if ((this->u32(0x16D4u) & 0x20000000u) != 0u)
                    {
                        const uint32_t seen = this->call(0x12C4F0u, 0x2708B4u, {word(player)});
                        if (seen != 0u)
                        {
                            const uint32_t left = this->call(0x262AA8u, 0x2708C4u, {this->s()}); // func_00262AA8: nonzero when the state was left
                            if (left != 0u)
                                return;
                        }
                        if (this->u8(0x1864u) != 0u)
                        {
                            this->u8(0x1864u) = uint8_t{0};
                            go(0x6Cu, 0u);
                            return;
                        }
                        if (flt(this->f32(0x618u), 12.25f))
                        {
                            this->u32(0x16D0u) = this->u32(0x16D0u) | 0x800000u;
                            go(0x9Eu, 0u);
                            return;
                        }
                        go(0x9Cu, 0u);
                        return;
                    }
                }
                else if (emNo == 0x21F)
                {
                    if (flt(9.0f, this->f32(0x618u)) && fle(this->f32(0x16E4u), 0.0f))
                    {
                        const uint32_t actor = this->em().actorId();
                        const uint32_t n = this->call(0x2919C0u, 0x270988u, {word(0x5864F0u), word(actor), word(0x21Fu)});
                        if (n < 2u)
                        {
                            go(0x8Bu, 0u);
                            return;
                        }
                    }
                }
                if (this->u8(0x1864u) != 0u)
                {
                    this->u8(0x1864u) = uint8_t{0};
                    const uint32_t index = static_cast<uint32_t>(this->em().emNo()) - 0x205u;
                    const uint32_t group = index < 0x7Au ? T2705D8[index] : 0u;
                    switch (group)
                    {
                    default:
                        if (this->call(0x12C4F0u, 0x2709E8u, {word(player)}) == 0u)
                        {
                            go(0x6Cu, 0u);
                            return;
                        }
                        break;
                    case 1u: // the shaken ones: close, a flip or the player seen: the hold test; else wait
                    {
                        if (flt(this->f32(0x618u), 9.0f))
                        {
                            bool test = (this->irand(0x270A2Cu) & 1u) != 0u;
                            if (!test)
                                test = this->call(0x12C4F0u, 0x270A40u, {word(player)}) != 0u;
                            if (test)
                            {
                                const uint32_t r = this->call(0x273960u, 0x270A58u, {this->s()}, {6.0f});
                                if (r != 0u)
                                    return;
                            }
                        }
                        go(0x6Cu, 0u);
                        return;
                    }
                    case 2u:
                        if (this->call(0x12C4F0u, 0x270A7Cu, {word(player)}) != 0u)
                            break;
                        if (flt(this->f32(0x618u), 9.0f) && (this->irand(0x270AACu) & 1u) != 0u)
                        {
                            go(0xAu, 1u);
                            return;
                        }
                        go(0x6Cu, 0u);
                        return;
                    case 3u:
                        if (this->call(0x12C4F0u, 0x270AE8u, {word(player)}) != 0u)
                            break;
                        go(0x12u, 1u);
                        return;
                    case 4u:
                        if (this->call(0x12C4F0u, 0x270B10u, {word(player)}) != 0u)
                        {
                            go(0x4Bu, 0u);
                            break;
                        }
                        go(0x6Cu, 0u);
                        return;
                    case 5u:
                        if (this->call(0x12C4F0u, 0x270B48u, {word(player)}) == 0u && flt(this->f32(0x618u), 9.0f) &&
                            (this->irand(0x270B78u) & 1u) != 0u)
                        {
                            go(0xAu, 1u);
                            return;
                        }
                        break;
                    case 6u:
                        if (flt(this->f32(0x618u), 25.0f) && (this->irand(0x270BC0u) & 1u) != 0u)
                        {
                            go(9u, 2u);
                            return;
                        }
                        go(0x6Cu, 0u);
                        return;
                    }
                }
                this->u8(0x1864u) = uint8_t{0};
                const float yaw = this->f32(0x104u);
                const uint32_t from = this->em().pos();
                this->call(0x2DA038u, 0x270C14u, {word(from), word(this->self + 0x16A0u)}, {yaw, 3.14159274f}); // Turn_dest
                if (flt(1.57079637f, this->f0()))
                {
                    this->u32(0x16D4u) = this->u32(0x16D4u) | 1u;
                    go(8u, 0u);
                    return;
                }
                go(0u, 0u);
            }
        };

        // ================================================================================================================
        // func_00232500: a charge-up attack: step 0 starts the motion by the enemy kind (and its effect), step 1 plays it, turns while +0x5F0
        // runs and hands over to func_002705D8 at its end; the marks and the kind's own touches after
        // ================================================================================================================
        // emNo - 0x202 groups of the motion picker (T232500: jump table 0x439AF0, out of range: group 0 = the default)
        //   1 = 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b       2 = 0x21a-0x21e 0x225 0x22c-0x22f 0x248 0x249 0x24c-0x24e 0x25a
        //   3 = 0x205 0x207 0x224 0x241       4 = 0x206       5 = 0x209 0x21f       6 = 0x208       7 = 0x20f       8 = 0x210 0x211 0x226
        //   9 = 0x270-0x274       10 = 0x20a 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f       11 = 0x20b       12 = 0x278 0x279
        //   13 = 0x250 0x251       14 = 0x260       15 = 0x264       16 = 0x220       17 = 0x221       18 = 0x222       19 = 0x223
        //   20 = 0x275 0x276       21 = 0x256 0x27e       22 = 0x252
        constexpr uint8_t T232500[0x7d] = {1, 1, 0, 3, 4, 3, 6, 5, 10, 11, 10, 10, 10, 7, 8, 8, 0, 1, 0, 0, 1, 1, 10, 0, 2, 2, 2, 2, 2, 5, 16, 17,
                                           18, 19, 3, 2, 8, 0, 0, 1, 1, 0, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3,
                                           0, 0, 0, 10, 10, 10, 2, 2, 0, 1, 2, 2, 2, 10, 13, 13, 22, 0, 0, 0, 21, 0, 0, 0, 2, 0, 0, 0, 0, 0, 14, 0,
                                           0, 0, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9, 9, 9, 20, 20, 0, 12, 12, 0, 0, 0, 0, 21};
        template <class Env>
        struct F232500 : Act<Env, 0xA0u>
        {
            using B = Act<Env, 0xA0u>;
            using B::B;
            uint32_t recA = 0u, recB = 0u; // the motion's two records
            bool top = false;              // the last pick's level was 5
            uint32_t sel = 0u;             // the blend frames
            // the pair at a / b; at level 5 the second at c (c = 0: no level test)
            void pick(uint32_t a, uint32_t b, uint32_t c, uint32_t raLevel)
            {
                recA = this->record(a);
                recB = this->record(b);
                top = false;
                if (c != 0u && this->level(raLevel) == 5u)
                {
                    top = true;
                    recB = this->record(c);
                }
            }
            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                this->checkSlots(0x232558u);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    uint32_t fxKind = 0x4E2u, fxNo = 1u, fxMode = 0u, fxFollow = 0u; // no effect
                    this->u8(0x1864u) = uint8_t{0};
                    sel = this->blend(0x23257Cu);
                    this->em().timerB() = 0;
                    this->i32(0x5F8u) = 1;
                    this->em().timerC() = 0;
                    this->em().timerA() = 0xF;
                    this->em().timer3() = 1.0f;
                    this->motionParams(0x2325BCu, 0x14u, 0u, 0x37u, 0xFFFFFFFFu, 0u);
                    this->em().timer2() = 0.0f;
                    this->f32(0x60Cu) = 0.0f;
                    const uint32_t index = static_cast<uint32_t>(this->em().emNo()) - 0x202u;
                    switch (index < 0x7Du ? T232500[index] : 0u)
                    {
                    default:
                        this->motionParams(0x23260Cu, 0x14u, 1u, 0x37u, 0xFFFFFFFFu, 0u);
                        pick(0x144u, 0x148u, 0x14Cu, 0x23262Cu);
                        break;
                    case 1u:
                        this->motionParams(0x232664u, 0x14u, 2u, 0x37u, 0xFFFFFFFFu, 0u);
                        pick(0x6F4u, 0x6F8u, 0x6FCu, 0x232684u);
                        break;
                    case 2u:
                    {
                        const uint32_t r = this->irand(0x2326A8u);
                        bool plain = (r & 1u) != 0u;
                        if (plain)
                            plain = this->em().weapon366() == 0u;
                        if (plain)
                        {
                            this->motionParams(0x2326DCu, 0x14u, 0u, 0x37u, 0xFFFFFFFFu, 0u);
                            pick(0x1134u, 0x1138u, 0x113Cu, 0x2326FCu);
                            this->em().timerA() = 0xF;
                        }
                        else
                        {
                            this->five(kParamsA, 0x232730u, 0xFu, 0u, 0x3Du, 0xFFFFFFFFu, 0u);
                            this->five(kParamsB, 0x232750u, 0x14u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x1158u, 0x115Cu, 0x1160u, 0x23276Cu);
                            this->em().timerA() = 0x32;
                        }
                        break;
                    }
                    case 3u:
                        this->motionParams(0x2327ACu, 0x14u, 0u, 0x37u, 0xFFFFFFFFu, 0u);
                        pick(0x15DCu, 0x15E0u, 0u, 0u);
                        this->em().timerA() = 0xF;
                        break;
                    case 4u:
                        this->five(kParamsA, 0x2327E8u, 0xFu, 5u, 0x37u, 0u, 0xF0u);
                        this->five(kParamsB, 0x232808u, 0xFu, 4u, 0x37u, 0u, 0xF0u);
                        pick(0x1884u, 0x1888u, 0x188Cu, 0x232824u);
                        this->em().timerA() = 0x28;
                        break;
                    case 5u:
                        fxFollow = this->em().weapon375();
                        this->motionParams(0x23286Cu, 0x32u, 0x19u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        fxKind = 0x61u;
                        fxNo = 0xCu;
                        fxMode = 2u;
                        pick(0x34B8u, 0x34BCu, 0x34C0u, 0x232894u);
                        if (!top)
                            fxNo = 0xBu;
                        this->em().timerA() = 0xF;
                        break;
                    case 6u:
                    {
                        this->motionParams(0x2328CCu, 0x14u, 0u, 0x37u, 0xFFFFFFFFu, 0u);
                        pick(0x15DCu, 0x15E0u, 0u, 0u);
                        this->em().timerA() = 0xF;
                        const uint32_t fx4 = static_cast<uint32_t>(this->em().fx4());
                        if (fx4 != 0u)
                        {
                            const uint32_t set = this->call(kIsSet, 0x2328F8u, {word(fx4)});
                            if (set == 0u)
                            {
                                this->motionParams(0x23291Cu, 0x14u, 0u, 0x37u, 0xFFFFFFFFu, 0u);
                                pick(0x1E70u, 0x1E74u, 0x1E78u, 0x23293Cu);
                                const uint32_t fx = static_cast<uint32_t>(this->em().fx4());
                                this->call(0x26AF20u, 0x232960u, {this->s(), word(fx), word(1u)}); // SetOrientByType_26AF20(self, fx4, 1)
                            }
                        }
                        this->em().timerA() = 0xF;
                        break;
                    }
                    case 7u:
                        this->motionParams(0x232A00u, 2u, 2u, 0x37u, 1u, 0x20u);
                        pick(0xDB0u, 0xDB4u, 0xDB8u, 0x232A20u);
                        break;
                    case 8u:
                        this->motionParams(0x2329A4u, 0xFu, 2u, 0x37u, 0xFFFFFFFFu, 0u);
                        pick(0xE24u, 0xE28u, 0xE2Cu, 0x2329C4u);
                        break;
                    case 9u:
                        this->motionParams(0x232A00u, 5u, 2u, 0x37u, 0xFFFFFFFFu, 0u);
                        pick(0xDB0u, 0xDB4u, 0xDB8u, 0x232A20u);
                        break;
                    case 10u:
                        this->motionParams(0x232A78u, 0x14u, 0x29u, 0x42u, 0u, 0xF6u);
                        pick(0x8F0u, 0x8F4u, 0x8F8u, 0x232A98u);
                        break;
                    case 11u:
                        this->motionParams(0x232A78u, 0x14u, 0x29u, 0x42u, 0u, 0x111u);
                        pick(0x8F0u, 0x8F4u, 0x8F8u, 0x232A98u);
                        break;
                    case 12u:
                        this->motionParams(0x232AD0u, 0x28u, 0x29u, 0x3Eu, 0u, 0xF6u);
                        pick(0x200Cu, 0x2010u, 0x2014u, 0x232AF0u);
                        break;
                    case 13u:
                        this->motionParams(0x232B28u, 0x32u, 0x1Bu, 0x45u, 0xFFFFFFFFu, 0u);
                        pick(0x19E8u, 0x19ECu, 0x19F0u, 0x232B48u);
                        this->em().timer2() = 35.0f;
                        break;
                    case 14u:
                        this->motionParams(0x232B7Cu, 0x46u, 0x1Bu, 0x45u, 0xFFFFFFFFu, 0u);
                        pick(0x30D8u, 0x30DCu, 0x30E0u, 0x232B9Cu);
                        this->em().timer2() = 35.0f;
                        break;
                    case 15u:
                    {
                        this->motionParams(0x232BE0u, 0x50u, 0x37u, 0x45u, 0xFFFFFFFFu, 0u);
                        pick(0x32DCu, 0x32E0u, 0x32E4u, 0x232C00u);
                        this->em().timer2() = 32.0f;
                        this->em().timerA() = 0x14;
                        const uint32_t sub = static_cast<uint32_t>(this->em().subA());
                        if (sub != 0u)
                            this->call(0x27DD10u, 0x232C44u, {word(sub)}, {60.0f}); // func_0027DD10(subA, 60.0)
                        break;
                    }
                    case 16u:
                        this->motionParams(0x232C68u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        pick(0x1C30u, 0x1C34u, 0x1C38u, 0x232C88u);
                        break;
                    case 17u:
                    {
                        this->motionParams(0x232CC0u, 0x32u, 0u, 0x3Eu, 0u, 0xF0u);
                        const bool shown = (static_cast<uint32_t>(this->em().emFlags()) & 0x10000000u) != 0u;
                        this->u8(0x17C3u) = static_cast<uint8_t>(shown ? 1u : 0u);
                        sel = this->blend(0x232CECu); // the blend frames again: +0x17C3 now says which
                        pick(0x1CB8u, 0x1CBCu, 0x1CC0u, 0x232D0Cu);
                        break;
                    }
                    case 18u:
                        this->motionParams(0x232D44u, 0x1Eu, 0x22u, 0x37u, 0u, 0xF0u);
                        pick(0x1C70u, 0x1C74u, 0x1C78u, 0x232D64u);
                        break;
                    case 19u:
                        this->motionParams(0x232D9Cu, 0x3Cu, 0x2Au, 0x3Eu, 0xFFFFFFFFu, 0u);
                        pick(0x2DC4u, 0x2DC8u, 0x2DCCu, 0x232DBCu);
                        break;
                    case 20u:
                        this->motionParams(0x232DF4u, 0x1Eu, 0x2Au, 0x39u, 0u, 0xF5u);
                        pick(0x2310u, 0x2314u, 0u, 0u);
                        this->em().timer2() = 40.0f;
                        break;
                    case 21u:
                    {
                        const uint32_t lv = this->level(0x232E18u);
                        bool first = static_cast<int32_t>(lv) < 3;
                        if (!first)
                            first = (this->irand(0x232E2Cu) & 1u) != 0u;
                        if (first)
                        {
                            this->motionParams(0x232E50u, 0x32u, 0x1Bu, 0x45u, 0xFFFFFFFFu, 0u);
                            pick(0x2668u, 0x266Cu, 0u, 0u);
                        }
                        else
                        {
                            this->motionParams(0x232E80u, 0x32u, 0x1Bu, 0x45u, 0xFFFFFFFFu, 0u);
                            pick(0x2A48u, 0x2A4Cu, 0u, 0u);
                        }
                        this->em().timer2() = 32.0f;
                        break;
                    }
                    case 22u:
                        recA = this->record(0x2504u);
                        recB = this->record(0x2508u);
                        this->em().stepArg() = uint8_t{3};
                        this->em().timerA() = 0;
                        this->em().timer2() = 52.0f;
                        this->motionParams(0x232EECu, 0x1Eu, 0x1Du, 0x3Eu, 0xFFFFFFFFu, 0u);
                        break;
                    }
                    this->scaleTimerByLevel(this->level(0x232EF8u), kScale75);
                    this->startMotion(0x232FA8u, recA, recB, 10u, 0.0f, sel);
                    if (fxKind != 0x4E2u)
                        this->five(kRender, 0x232FCCu, fxKind, fxNo, 0u, fxMode, fxFollow);
                    this->em().timer() = this->f32(0x104u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const float t2 = this->em().timer2();
                    if (flt(0.0f, t2))
                    {
                        this->em().timer2() = fsub(t2, this->em().speedRate());
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                    }
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->yawTurn(0x23302Cu, 0x233050u, 0x233068u, 0x233080u, kTurn30);
                    }
                    if (this->moveMotion(0x23308Cu))
                    {
                        this->nullSpeeds(0x2330A8u, 0x2330B4u);
                        this->recover(0x2330BCu);
                        return;
                    }
                    this->em().nullSpeed().z() = fmul(this->em().nullSpeed().z(), this->em().timer3());
                    this->nullSpeeds(0x2330E4u, 0x2330F0u);
                }
                if (this->emIs(0x222) && this->seq(2u))
                {
                    this->em().seqFlags() = static_cast<uint16_t>(static_cast<uint32_t>(this->em().seqFlags()) & 0xFFFDu);
                    this->u8(0x1865u) = uint8_t{2};
                    this->f32(0x17D4u) = 6.0f;
                }
                if (this->emIs(0x208))
                {
                    const uint32_t fx4 = static_cast<uint32_t>(this->em().fx4());
                    if (fx4 != 0u && this->call(kIsSet, 0x23314Cu, {word(fx4)}) == 0u)
                        this->em().emFlags() = static_cast<int32_t>(static_cast<uint32_t>(this->em().emFlags()) | 0x80000000u);
                }
                this->marks(0x23316Cu);
                const uint32_t lv = this->level(0x233178u);
                if (static_cast<int32_t>(lv) >= 3 && this->call(0x26F1D8u, 0x23318Cu, {this->s()}) == 0u && this->seq(0x10u) && this->u8(0x1864u) == 0u)
                {
                    if (this->call(kStopAtEnd, 0x2331B8u, {this->s()}) != 0u)
                        return;
                }
                if (this->emIs(0x264) && this->seq(1u) && this->i32(0x5F8u) != 0)
                {
                    this->i32(0x5F8u) = 0;
                    this->call(0x26BEF0u, 0x2331FCu, {this->s(), word(0x16u), word(0u)}); // func_0026BEF0(self, 0x16, 0)
                }
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };

        // ================================================================================================================
        // func_00214DE0: the step after a guard or a dodge: step 0 starts the recovery motion for the kind, step 1 plays it and, once it ends
        // (or its hit frame is reached), picks the next action from the distance and chance. Enemy 0x20F throws its held object on the throw
        // frame, 0x256 / 0x27E run the marks.
        // ================================================================================================================
        // emNo - 0x205 groups of the motion picker (A214DE0: jump table 0x436120; out of range: group 0 = the default)
        //   1 = 0x213 0x217     2 = 0x242-0x244     3 = 0x21a-0x21e 0x225 0x22c-0x22f 0x248 0x249 0x24c-0x24e 0x25a     4 = 0x252
        //   5 = 0x256     6 = 0x27e     7 = 0x20f 0x210 0x211 0x226 0x270-0x274     8 = 0x275 0x276     9 = 0x20a 0x20b 0x20d 0x20e 0x218 0x245-0x247
        //   10 = 0x278 0x279     11 = 0x20c 0x24f     12 = 0x205-0x208 0x224 0x241     13 = 0x209 0x21f     14 = 0x250 0x251     15 = 0x260
        //   16 = 0x264     17 = 0x265     18 = 0x223
        constexpr uint8_t A214DE0[0x7a] = {12, 12, 12, 12, 13, 9, 9, 11, 9, 9, 7, 7, 7, 0, 1, 0, 0, 0, 1, 9, 0, 3, 3, 3, 3, 3, 13, 0, 0, 0, 18, 12,
                                           3, 7, 0, 0, 0, 0, 0, 3, 3, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 2, 2, 2,
                                           9, 9, 9, 3, 3, 0, 0, 3, 3, 3, 11, 14, 14, 4, 0, 0, 0, 5, 0, 0, 0, 3, 0, 0, 0, 0, 0, 15, 0, 0, 0, 16,
                                           17, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 7, 7, 7, 7, 8, 8, 0, 10, 10, 0, 0, 0, 0, 6};
        // emNo - 0x200 groups of the next-action picker (B214DE0: jump table 0x436310; out of range and the rest: group 0 = the recovery only)
        //   1 = 0x200-0x204 0x216 0x227-0x22b 0x23a 0x23b 0x240 0x242-0x244 0x24a 0x24b 0x25b     2 = 0x275 0x276     3 = 0x205 0x207 0x224 0x241
        //   4 = 0x208     5 = 0x21f     6 = 0x209     7 = 0x214 0x215     8 = 0x21a-0x21e 0x225 0x22c-0x22e 0x248 0x249 0x24c-0x24e 0x252
        //   9 = 0x22f     10 = 0x20b     11 = 0x256 0x27e     12 = 0x278     13 = 0x213 0x217     14 = 0x250     15 = 0x251     16 = 0x260
        constexpr uint8_t B214DE0[0x7f] = {1, 1, 1, 1, 1, 3, 0, 3, 4, 6, 0, 10, 0, 0, 0, 0, 0, 0, 0, 13, 7, 7, 1, 13, 0, 0, 8, 8, 8, 8, 8, 5,
                                           0, 0, 0, 0, 3, 8, 0, 1, 1, 1, 1, 1, 8, 8, 8, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0,
                                           1, 3, 1, 1, 1, 0, 0, 0, 8, 8, 1, 1, 8, 8, 8, 0, 14, 15, 8, 0, 0, 0, 11, 0, 0, 0, 0, 1, 0, 0, 0, 0,
                                           16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 0, 12, 0, 0, 0, 0, 0, 11};
        template <class Env>
        struct F214DE0 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            float dist() const { return this->em().playerDist(); }
            void go(uint8_t phase, uint8_t arg) const { this->setState(0, phase, 0, arg); }
            bool odd(uint32_t ra) { return (this->irand(ra) & 1u) != 0u; }
            // the next-action picker's group: true when the common recovery (func_002705D8) follows, false to leave at once
            bool pickNext()
            {
                const int32_t emNo = this->em().emNo();
                const uint32_t index = static_cast<uint32_t>(emNo) - 0x200u;
                const uint32_t flags2 = this->em().emFlags2();
                switch (index < 0x7Fu ? B214DE0[index] : 0u)
                {
                default:
                    this->recover(0x215788u);
                    return true;
                case 1u:
                    if (emNo == 0x228 && flt(12.25f, dist()))
                    {
                        go((flags2 & 8u) != 0u ? 0x10u : 0xFu, 0);
                        return true;
                    }
                    return shortOrWait(0x21537Cu, 0x21598Cu);
                case 2u:
                    if ((flags2 & 0x10000u) != 0u)
                    {
                        go(0x8A, 0);
                        return false;
                    }
                    if ((flags2 & 0x80u) != 0u && odd(0x2153B8u))
                    {
                        go(0x8A, 0);
                        return false;
                    }
                    {
                        const uint32_t f = this->em().emFlags2();
                        if ((f & 0x100u) != 0u && static_cast<int8_t>(this->u8(0x1869u)) > 0 && flt(9.0f, dist()))
                        {
                            go(0x39, 0);
                            return false;
                        }
                        if ((f & 0x380u) == 0u && flt(9.0f, dist()) && static_cast<int32_t>(this->u32(0x17A8u)) >= 0x33)
                        {
                            go(0x3A, 0);
                            return false;
                        }
                        if ((f & 0x10380u) != 0u)
                        {
                            this->call(kStopAtEnd, 0x21598Cu, {this->s()});
                            return true;
                        }
                    }
                    return shortOrWait(0x21537Cu, 0x21598Cu, true);
                case 3u:
                    if (flt(dist(), 9.0f) && odd(0x215488u) && this->call(0x273960u, 0x2154A4u, {this->s()}, {6.0f}) != 0u)
                        return false;
                    if (flt(12.25f, dist()))
                    {
                        const uint32_t manage = 0x5864F0u;
                        if (this->call(0x294A78u, 0x2154D8u, {word(manage)}) == 0u)
                        {
                            this->template mem<uint8_t>(manage + 0x541u) = uint8_t{90};
                            go((this->irand(0x2154ECu) & 1u) != 0u ? 0x11u : 0xCu, 0);
                        }
                    }
                    if (flt(dist(), 6.25f) && odd(0x21553Cu))
                    {
                        go(0x16, 0);
                        return true;
                    }
                    return actOrRecover(0x215550u, 0x215778u);
                case 4u:
                    if (flt(dist(), 9.0f))
                    {
                        if (fle(this->f32(0x16E4u), 0.0f) && (this->irand(0x2155A8u) & 3u) == 0u)
                        {
                            go(0x2D, 0);
                            this->f32(0x16E4u) = 300.0f;
                            return false;
                        }
                        if (flt(dist(), 9.0f) && odd(0x2155FCu) && this->call(0x273960u, 0x215618u, {this->s()}, {6.0f}) != 0u)
                            return false;
                    }
                    if (flt(9.0f, dist()))
                    {
                        const uint32_t fx4 = this->em().fx4();
                        if (fx4 != 0u && this->call(kIsSet, 0x215654u, {word(fx4)}) == 0u)
                        {
                            go(0xE, 0);
                            return true;
                        }
                    }
                    if (flt(dist(), 6.25f) && odd(0x215688u))
                    {
                        const uint32_t fx4 = this->em().fx4();
                        if (fx4 != 0u && this->call(kIsSet, 0x2156A8u, {word(fx4)}) == 0u)
                        {
                            go(0x16, 0);
                            return true;
                        }
                    }
                    return actOrRecover(0x2156B8u, 0x215778u);
                case 5u:
                case 6u:
                    if (index == 0x21Fu - 0x200u)
                    {
                        if (fle(this->f32(0x16E4u), 0.0f) && flt(9.0f, dist()))
                        {
                            const uint32_t actor = this->em().actorId();
                            const uint32_t n = this->call(0x2919C0u, 0x215714u, {word(0x5864F0u), word(actor), word(static_cast<uint32_t>(emNo))});
                            if (n < 2u)
                            {
                                go(0x8B, 0);
                                return false;
                            }
                        }
                    }
                    if (flt(dist(), 25.0f) && odd(0x215748u))
                    {
                        go(0x16, 0);
                        return true;
                    }
                    if (!odd(0x21575Cu))
                    {
                        go(0xA, 1);
                        return true;
                    }
                    this->u32(0x16DCu) = 0u;
                    this->u32(0x16E0u) = 0u;
                    if (this->call(kStopAtEnd, 0x215778u, {this->s()}) != 0u)
                        return true;
                    this->recover(0x215788u);
                    return true;
                case 7u:
                    if (this->call(0x294970u, 0x21579Cu, {word(0x5864F0u)}) != 0u)
                    {
                        if (flt(dist(), 9.0f))
                        {
                            go(0xA, 1);
                            return false;
                        }
                        if (flt(dist(), 36.0f))
                        {
                            go(0x17, 1);
                            return false;
                        }
                    }
                    return shortOrWait(0x21537Cu, 0x21598Cu, true);
                case 8u:
                {
                    if (odd(0x215808u))
                    {
                        const uint32_t held = this->em().weapon366();
                        if (held != 0u ? flt(dist(), 16.0f) : flt(dist(), 6.25f))
                        {
                            go(0x16, 0);
                            return true;
                        }
                    }
                    return nearOrWait(0x215888u);
                }
                case 9u:
                    if (flt(9.0f, dist()))
                    {
                        const uint32_t fx4 = this->em().fx4();
                        if (fx4 != 0u && this->call(kIsSet, 0x2158D0u, {word(fx4)}) == 0u)
                        {
                            go(0xE, 0);
                            return true;
                        }
                    }
                    if (odd(0x2158E0u))
                    {
                        const uint32_t held = this->em().weapon366();
                        if (held != 0u ? flt(dist(), 16.0f) : flt(dist(), 6.25f))
                        {
                            go(0x16, 0);
                            return true;
                        }
                    }
                    return nearOrWait(0x215960u);
                case 10u:
                {
                    const uint32_t r = this->irand(0x21599Cu) % 3u;
                    if (r == 1u)
                        go(0x1B, 0);
                    else if (r == 0u)
                        go(0x1F, 0);
                    else
                        go(flt(dist(), 6.25f) ? 0x16u : 0x1Fu, 0);
                    return false;
                }
                case 11u:
                    if (flt(25.0f, dist()) && this->template mem<uint16_t>(0x747A50u) == 0x406u && (this->irand(0x215A30u) & 3u) == 0u)
                    {
                        go(0x6B, 0);
                        return false;
                    }
                    if (flt(dist(), 4.0f))
                    {
                        go(0x16, 0);
                        return false;
                    }
                    if (!flt(dist(), 25.0f))
                        return true;
                    if (emNo != 0x27E)
                    {
                        go(0x17, 0);
                        return false;
                    }
                    go(odd(0x215A90u) ? 0x11u : 0x17u, 0);
                    return false;
                case 12u:
                    if (this->template mem<uint16_t>(0x747A50u) != 0x303u || !flt(9.0f, dist()))
                        return true;
                    {
                        const int32_t hpMax = static_cast<int16_t>(this->em().hpMax());
                        const int32_t hp = static_cast<int16_t>(this->em().hp());
                        if (hp < hpMax / 2 && fle(this->f32(0x1728u), 0.0f))
                        {
                            go(0x8C, 0);
                            return false;
                        }
                    }
                    return true;
                case 13u:
                    if (flt(9.0f, dist()))
                    {
                        const uint32_t manage = 0x5864F0u;
                        if (this->call(0x294A78u, 0x215B50u, {word(manage)}) == 0u)
                        {
                            this->template mem<uint8_t>(manage + 0x541u) = uint8_t{150};
                            go(0x49, 0);
                            return false;
                        }
                    }
                    return true;
                case 14u:
                    if (flt(9.0f, dist()))
                    {
                        go(odd(0x215B94u) ? 0x20u : 0x19u, 0);
                        return false;
                    }
                    return true;
                case 15u:
                    if (flt(9.0f, dist()))
                    {
                        const uint32_t r = this->irand(0x215BD0u) % 3u;
                        if (r == 1u)
                            go(0x19, 0);
                        else if (r == 2u)
                            go(0x23, 1);
                        else
                            go(0x20, 0);
                        return false;
                    }
                    return true;
                case 16u:
                {
                    const uint32_t r = this->irand(0x215C18u) & 3u;
                    go(r == 1u ? 0x23u : r == 2u ? 0x1Au : r == 3u ? 0x22u : 0x16u, 0);
                    return false;
                }
                }
            }
            // a 50 / 50 pick of the guard (phase 0x16), else the end-of-motion hand-over (262AA8)
            bool shortOrWait(uint32_t raRoll, uint32_t raEnd, bool back = false)
            {
                if (back)
                    backEdge(this->env);
                if (odd(raRoll))
                {
                    go(0x16, 0);
                    return true;
                }
                this->call(kStopAtEnd, raEnd, {this->s()});
                return true;
            }
            // close (< 6.25) and a roll: phase 0xA arg 1; else the hand-over
            bool nearOrWait(uint32_t raRoll)
            {
                if (flt(dist(), 6.25f) && odd(raRoll))
                {
                    go(0xA, 1);
                    return true;
                }
                this->call(kStopAtEnd, 0x21598Cu, {this->s()});
                return true;
            }
            // a roll: the hand-over (262AA8, then func_002705D8 if it left nothing), else phase 0xA arg 1
            bool actOrRecover(uint32_t raRoll, uint32_t raEnd)
            {
                if (odd(raRoll))
                {
                    this->u32(0x16DCu) = 0u;
                    this->u32(0x16E0u) = 0u;
                    if (this->call(kStopAtEnd, raEnd, {this->s()}) == 0u)
                        this->recover(0x215788u);
                    return true;
                }
                go(0xA, 1);
                return true;
            }
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->call(0x26A938u, 0x214E2Cu, {this->s(), word(0u), word(0u)}); // EmThrower_throwHeld(self, 0, 0)
                    this->call(0x26A938u, 0x214E3Cu, {this->s(), word(1u), word(0u)});
                    const uint32_t held = this->em().weapon366();
                    if (held != 0u)
                        this->call(0x1D04D0u, 0x214E50u, {word(held)}); // Obj1D00_ClearState_6
                    const uint32_t fx6 = this->u32(0x708u);
                    if (fx6 != 0u)
                        this->call(0x1D05C0u, 0x214E64u, {word(fx6)}); // Obj1D00_ClearState_7
                    float frame = 0.0f;
                    const uint32_t sel = this->blend(0x214E70u);
                    this->em().timer2() = 1.0f;
                    uint32_t recA = 0u, recB = 0u;
                    const auto pick = [&](uint32_t a, uint32_t b)
                    {
                        recA = this->record(a);
                        recB = this->record(b);
                    };
                    const uint32_t index = static_cast<uint32_t>(this->em().emNo()) - 0x205u;
                    switch (index < 0x7Au ? A214DE0[index] : 0u)
                    {
                    default:
                        pick(0xECu, 0xF0u);
                        this->em().timer2() = 0.6f;
                        frame = 5.0f;
                        break;
                    case 1u:
                        frame = 8.0f;
                        pick(0x2F1Cu, 0x2F20u);
                        break;
                    case 2u:
                        pick(0x35FCu, 0x3600u);
                        this->em().timer2() = 0.6f;
                        frame = 7.0f;
                        break;
                    case 3u:
                        frame = 3.0f;
                        pick(0x10DCu, 0x10E0u);
                        break;
                    case 4u:
                        if ((this->call(0x31CEF8u, 0x214F38u, {}) & 1u) != 0u) // Rnd()
                            pick(0x10DCu, 0x10E0u);
                        else
                            pick(0x10F4u, 0x10F8u);
                        this->em().timer2() = 1.2f;
                        frame = 3.0f;
                        break;
                    case 5u:
                    case 6u:
                        if (this->irand(index == 0x256u - 0x205u ? 0x214F90u : 0x214FF8u) & 1u)
                        {
                            if (index == 0x256u - 0x205u)
                            {
                                recA = this->record(0x2B8Cu);
                                recB = this->record(0x2B90u);
                                if ((this->em().emFlags2() & 0x4000000u) != 0u)
                                    recB = this->record(0x2B94u);
                                this->motionParams(0x214FE0u, 0x32u, 0u, 0x37u, 0xFFFFFFFFu, 0u);
                            }
                            else
                            {
                                pick(0x2B8Cu, 0x2B94u);
                                this->motionParams(0x215038u, 0x32u, 0u, 0x37u, 0xFFFFFFFFu, 0u);
                            }
                            frame = 1.0f;
                        }
                        else
                        {
                            frame = 2.0f;
                            pick(0x25D4u, 0x25D8u);
                        }
                        this->em().timer2() = 1.3f;
                        break;
                    case 7u:
                        frame = 6.0f;
                        pick(0xD08u, 0xD0Cu);
                        break;
                    case 8u:
                        pick(0x22B4u, 0x22B8u);
                        break;
                    case 9u:
                        pick(0x86Cu, 0x870u);
                        this->em().timer2() = 1.5f;
                        break;
                    case 10u:
                        pick(0x2004u, 0x2008u);
                        frame = 5.0f;
                        if (this->emIs(0x279))
                            this->call(0x26B1E8u, 0x2150F0u, {this->s()}); // ReleaseField6ECByTag564
                        break;
                    case 11u:
                        pick(0x1EBCu, 0x1EC0u);
                        this->em().timer2() = 1.5f;
                        frame = 7.0f;
                        break;
                    case 12u:
                    case 13u:
                        frame = 4.0f;
                        pick(0x15A4u, 0x15A8u);
                        break;
                    case 14u:
                        frame = 7.0f;
                        pick(0x194Cu, 0x1950u);
                        break;
                    case 15u:
                        frame = 7.0f;
                        pick(0x3078u, 0x307Cu);
                        break;
                    case 16u:
                        pick(0x326Cu, 0x3270u);
                        break;
                    case 17u:
                        pick(0x3724u, 0x3728u);
                        break;
                    case 18u:
                        pick(0x2D6Cu, 0x2D70u);
                        this->em().timer2() = 1.5f;
                        frame = 7.0f;
                        break;
                    }
                    if (this->em().stepArg() != 0u)
                    {
                        this->em().timer() = frame;
                        frame = 0.0f;
                        if (fle(this->em().timer(), 0.0f))
                            this->em().hitFlash() = 15.0f;
                    }
                    else
                    {
                        this->em().timer() = 0.0f;
                        this->em().hitFlash() = 15.0f;
                    }
                    this->startMotion(0x21524Cu, recA, recB, 3u, frame, sel | 0x40u);
                    this->u32(0x16E0u) = 0u;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t pos = this->playerPos(0x215264u);
                    this->turnTo(0x215284u, pos, kTurn30);
                    const float t = this->em().timer();
                    if (flt(0.0f, t))
                    {
                        const float left = fsub(t, this->em().speedRate());
                        this->em().timer() = left;
                        if (fle(left, 0.0f))
                            this->em().hitFlash() = 15.0f;
                    }
                    bool over = this->moveMotion(0x2152D4u);
                    if (this->call(0x26F1D8u, 0x2152E4u, {this->s()}) == 0u && this->seq(0x10u))
                        over = true;
                    if (over)
                    {
                        if (pickNext())
                            this->recover(0x215C68u);
                        return;
                    }
                    this->call(fn::kNullRotation, 0x215C80u, {this->s()}, {1.0f});
                    const float speed = this->em().timer2();
                    this->call(fn::kNullSpeed, 0x215C8Cu, {this->s()}, {speed});
                }
                const int32_t emNo = this->em().emNo();
                if (emNo == 0x256 || emNo == 0x27E)
                    this->marks(0x215D1Cu);
                else if (emNo == 0x20F && fle(this->f32(0x1714u), 0.0f) && this->seq(1u))
                {
                    this->call(0x26A638u, 0x215CFCu, {this->s(), word(0u)}); // func_0026A638(self, 0)
                    this->call(0x26A938u, 0x215D0Cu, {this->s(), word(0u), word(0u)});
                }
            }
        };
        // ================================================================================================================
        // func_0022FAE0: an attack. Step 0 picks the motion, its turn time and its effect for the kind, step 1 turns toward Gene while the
        // turn time runs and hands over to func_002705D8 when the motion ends.
        // ================================================================================================================
        // T22FAE0: jump table 0x438e90, emNo 0x209..0x27e; out of range: group 0 (target 0x230a14)
        //   group 0 = 0x230a14: 0x20a 0x20b 0x20d 0x20f 0x210 0x211 0x212 0x213 0x216 0x217 0x219 0x21a 0x21b 0x21c 0x21d 0x21e 0x220 0x221 0x222 0x224 0x226 0x227 0x229 0x22a 0x22d 0x22e 0x22f 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x242 0x243 0x244 0x245 0x247 0x248 0x249 0x24c 0x24e 0x250 0x251 0x252 0x253 0x254 0x255 0x257 0x258 0x259 0x25c 0x25d 0x25e 0x25f 0x260 0x261 0x262 0x263 0x264 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x270 0x271 0x272 0x273 0x274 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x22fba0: 0x214 0x215
        //   group 2 = 0x22fc80: 0x20c 0x24f
        //   group 3 = 0x22fde0: 0x20e
        //   group 4 = 0x22fe58: 0x278
        //   group 5 = 0x22fec0: 0x279
        //   group 6 = 0x23003c: 0x218 0x246
        //   group 7 = 0x230104: 0x256
        //   group 8 = 0x2301fc: 0x27e
        //   group 9 = 0x2302e8: 0x275 0x276
        //   group 10 = 0x2303a8: 0x223
        //   group 11 = 0x230478: 0x209 0x21f
        //   group 12 = 0x2304ec: 0x225 0x24d
        //   group 13 = 0x230548: 0x22b
        //   group 14 = 0x23068c: 0x24a
        //   group 15 = 0x230754: 0x228
        //   group 16 = 0x2307b0: 0x23a
        //   group 17 = 0x230880: 0x25b
        //   group 18 = 0x230a70: 0x24b
        //   group 19 = 0x230b34: 0x241
        //   group 20 = 0x230b90: 0x265
        //   group 21 = 0x230c84: 0x22c 0x25a
        constexpr uint8_t T22FAE0[0x76] = {11, 0, 0, 2, 0, 3, 0, 0, 0, 0, 0, 1, 1, 0, 0, 6,
                                           0, 0, 0, 0, 0, 0, 11, 0, 0, 0, 10, 0, 12, 0, 0, 15,
                                           0, 0, 13, 21, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                           0, 16, 0, 0, 0, 0, 0, 0, 19, 0, 0, 0, 0, 6, 0, 0,
                                           0, 14, 18, 0, 12, 0, 2, 0, 0, 0, 0, 0, 0, 7, 0, 0,
                                           0, 21, 17, 0, 0, 0, 0, 0, 0, 0, 0, 0, 20, 0, 0, 0,
                                           0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 0, 4,
                                           5, 0, 0, 0, 0, 8};
        template <class Env>
        struct F22FAE0 : Act<Env, 0xC0u>
        {
            using B = Act<Env, 0xC0u>;
            using B::B;
            uint32_t recA = 0u, recB = 0u; // the motion's two records
            // the pair at a / b; at game level 5 the second is c
            void pick(uint32_t a, uint32_t b, uint32_t c, uint32_t raLevel)
            {
                recA = this->record(a);
                recB = this->record(b);
                if (this->level(raLevel) == 5u)
                    recB = this->record(c);
            }
            void params(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) { this->motionParams(ra, a, b, c, d, e); }
            void turnTime(uint32_t n) { this->em().timerA() = static_cast<int32_t>(n); }
            // the shared arm of 0x278 / 0x218 / 0x246
            void swing()
            {
                params(0x230068u, 0x28u, 0xBu, 0x42u, 0u, 0xF5u);
                recA = this->record(0xCE4u);
                recB = this->record(0xCE8u);
                turnTime(0xAu);
                if (this->level(0x230090u) == 5u)
                {
                    recB = this->record(0xCECu);
                    turnTime(8u);
                }
            }
            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                this->checkSlots(0x22FB38u);
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    uint32_t mode = 3u, fxKind = 0x4E2u, fxNo = 1u, fxMode = 0u, fxFollow = 0u; // no effect
                    this->u8(0x1864u) = uint8_t{0};
                    const uint32_t sel = this->blend(0x22FB64u);
                    this->em().timer2() = 0.0f;
                    turnTime(0x19u);
                    const uint32_t index = static_cast<uint32_t>(this->em().emNo()) - 0x209u;
                    switch (index < 0x76u ? T22FAE0[index] : 0u)
                    {
                    default:
                        params(0x230A30u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        pick(0x718u, 0x71Cu, 0x720u, 0x230A50u);
                        turnTime(0x1Eu);
                        break;
                    case 1u:
                    {
                        bool quick = false;
                        if (this->em().stepArg() != 0u)
                        {
                            this->call(0x31D000u, 0x22FBB4u, {}); // fRand0_1()
                            quick = flt(this->f0(), 0.75f);
                        }
                        if (quick)
                        {
                            params(0x22FBE8u, 0x14u, 2u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            if (this->level(0x22FBF4u) == 5u)
                            {
                                recA = this->record(0x1B30u);
                                recB = this->record(0x1B34u);
                            }
                            else
                            {
                                recA = this->record(0x1B38u);
                                recB = this->record(0x1B3Cu);
                            }
                            turnTime(0x19u);
                        }
                        else
                        {
                            params(0x22FC40u, 0x14u, 0xCu, 0x3Eu, 0xFFFFFFFFu, 0u);
                            recA = this->record(0x1B40u);
                            recB = this->record(0x1B44u);
                            if (this->level(0x22FC60u) == 5u)
                                recB = this->record(0x1B48u);
                            turnTime(0x14u);
                        }
                        break;
                    }
                    case 2u:
                    {
                        const uint32_t r = this->irand(0x22FC88u) % 3u;
                        if (r == 0u)
                        {
                            params(0x22FCD4u, 0x28u, 0x13u, 0x3Eu, 0u, 0xF0u);
                            pick(0x1F5Cu, 0x1F60u, 0x1F64u, 0x22FCF4u);
                        }
                        else if (r == 1u)
                        {
                            params(0x22FD28u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x1F3Cu, 0x1F44u, 0x1F44u, 0x22FD48u);
                        }
                        else
                        {
                            this->five(kParamsA, 0x22FD7Cu, 0xFu, 0u, 0x3Du, 0u, 0xF0u);
                            this->five(kParamsB, 0x22FD9Cu, 0xFu, 0u, 0x3Eu, 0u, 0xF0u);
                            pick(0x1EE0u, 0x1EE4u, 0x1EE8u, 0x22FDB8u);
                            turnTime(0x14u);
                        }
                        turnTime(0x19u);
                        break;
                    }
                    case 3u:
                        this->five(kParamsA, 0x22FDFCu, 0x14u, 2u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        this->five(kParamsB, 0x22FE1Cu, 0x14u, 2u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        pick(0x3000u, 0x3004u, 0x3008u, 0x22FE38u);
                        turnTime(0x32u);
                        break;
                    case 4u:
                        if ((this->irand(0x22FE60u) & 1u) != 0u)
                            swing();
                        else
                        {
                            params(0x22FE84u, 0x28u, 0x29u, 0x3Eu, 0u, 0xF6u);
                            pick(0x200Cu, 0x2010u, 0x2014u, 0x22FEA4u);
                        }
                        break;
                    case 5u:
                    {
                        const uint32_t r = this->irand(0x22FEC8u) % 3u;
                        if (r == 0u)
                        {
                            params(0x22FF14u, 0x28u, 0x1Bu, 0x3Eu, 0u, 0xF5u);
                            pick(0x2054u, 0x2058u, 0x205Cu, 0x22FF3Cu);
                            turnTime(0xFu);
                            if (this->level(0x22FF60u) == 5u)
                                turnTime(0xCu);
                        }
                        else if (r == 1u)
                        {
                            params(0x22FF88u, 0x28u, 0xAu, 0x43u, 0u, 0xF5u);
                            pick(0x203Cu, 0x2040u, 0x2044u, 0x22FFB0u);
                            turnTime(0x19u);
                            if (this->level(0x22FFD4u) == 5u)
                                turnTime(0x16u);
                        }
                        else
                        {
                            params(0x22FFFCu, 0x28u, 0xAu, 0x3Eu, 0u, 0xF5u);
                            pick(0x2048u, 0x204Cu, 0x2050u, 0x23001Cu);
                            turnTime(0xFu);
                        }
                        break;
                    }
                    case 6u:
                        if ((this->irand(0x230044u) & 1u) != 0u)
                            swing();
                        else
                        {
                            params(0x2300C8u, 0x28u, 0x29u, 0x3Eu, 0u, 0xF6u);
                            pick(0x3B48u, 0x3B4Cu, 0x3B50u, 0x2300E8u);
                        }
                        break;
                    case 7u:
                    {
                        const uint32_t r = this->irand(0x23010Cu) % 3u;
                        if (r == 0u)
                        {
                            params(0x230158u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            recA = this->record(0x2A3Cu);
                            recB = this->record(0x2A40u);
                            if ((this->em().emFlags2() & 0x4000000u) != 0u)
                                recB = this->record(0x2A44u);
                            turnTime(0x14u);
                        }
                        else if (r == 1u)
                        {
                            params(0x2301A4u, 0x1Eu, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            recA = this->record(0x2A30u);
                            recB = this->record(0x2A34u);
                            if ((this->em().emFlags2() & 0x4000000u) != 0u)
                                recB = this->record(0x2A38u);
                            turnTime(0xAu);
                        }
                        else
                        {
                            params(0x2301F0u, 0x3Cu, 0xAu, 0x3Eu, 0xFFFFFFFFu, 0u);
                            recA = this->record(0x2670u);
                            recB = this->record(0x2674u);
                            turnTime(0x1Eu);
                        }
                        break;
                    }
                    case 8u:
                    {
                        const uint32_t r = this->irand(0x230204u) % 3u;
                        if (r == 0u)
                        {
                            params(0x230250u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            recA = this->record(0x2A3Cu);
                            recB = this->record(0x2A44u);
                            turnTime(0x14u);
                        }
                        else if (r == 1u)
                        {
                            params(0x23027Cu, 0x1Eu, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            recA = this->record(0x2A30u);
                            recB = this->record(0x2A34u);
                            if ((this->em().emFlags2() & 0x4000000u) != 0u)
                                recB = this->record(0x2A38u);
                            turnTime(0xAu);
                        }
                        else
                        {
                            params(0x2302C8u, 0x3Cu, 0xAu, 0x3Eu, 0xFFFFFFFFu, 0u);
                            recA = this->record(0x2670u);
                            recB = this->record(0x2674u);
                            turnTime(0x16u);
                        }
                        break;
                    }
                    case 9u:
                        if ((this->em().emFlags2() & 0x80u) != 0u)
                        {
                            params(0x230310u, 0x28u, 3u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x22ECu, 0x22F0u, 0x22F4u, 0x230330u);
                            turnTime(0xFu);
                        }
                        else
                        {
                            pick(0x2324u, 0x2328u, 0x232Cu, 0x230370u);
                            params(0x2303A0u, 0x3Cu, 0xAu, 0x3Eu, 0xFFFFFFFFu, 0u);
                            turnTime(0x1Bu);
                        }
                        break;
                    case 10u:
                        if ((this->irand(0x2303B0u) & 1u) != 0u)
                        {
                            params(0x2303D4u, 0x3Cu, 0x2Du, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x2DACu, 0x2DB0u, 0x2DB4u, 0x2303F4u);
                        }
                        else
                        {
                            params(0x230424u, 0x3Cu, 0x2Cu, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x2D88u, 0x2D8Cu, 0x2D90u, 0x230444u);
                        }
                        turnTime(0x23u);
                        mode = 0xAu;
                        this->em().timer2() = 35.0f;
                        break;
                    case 11u:
                        fxFollow = static_cast<uint32_t>(this->em().weapon375());
                        params(0x23049Cu, 0x32u, 0x18u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        fxMode = 2u;
                        fxKind = 0x61u;
                        recA = this->record(0x34A0u);
                        if (this->level(0x2304C0u) == 5u)
                        {
                            fxNo = 8u;
                            recB = this->record(0x34A8u);
                        }
                        else
                        {
                            fxNo = 7u;
                            recB = this->record(0x34A4u);
                        }
                        turnTime(0x1Eu);
                        break;
                    case 12u:
                        params(0x230508u, 0x1Eu, 2u, 0x3Eu, 0u, 0xF0u);
                        pick(0x3D04u, 0x3D08u, 0x3D0Cu, 0x230528u);
                        turnTime(0x1Eu);
                        break;
                    case 13u:
                    {
                        const uint32_t r = this->irand(0x230550u) % 3u;
                        if (r == 0u)
                        {
                            params(0x23059Cu, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x260u, 0x264u, 0x268u, 0x2305BCu);
                        }
                        else if (r == 1u)
                        {
                            params(0x2305F4u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x26Cu, 0x270u, 0x274u, 0x230614u);
                        }
                        else
                        {
                            params(0x23064Cu, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x278u, 0x27Cu, 0x280u, 0x23066Cu);
                        }
                        turnTime(0x14u);
                        break;
                    }
                    case 14u:
                        if ((this->irand(0x230694u) & 1u) != 0u)
                        {
                            params(0x2306B8u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x290u, 0x294u, 0x298u, 0x2306D8u);
                            turnTime(0xFu);
                        }
                        else
                        {
                            params(0x230714u, 0x3Cu, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x2C4u, 0x2C8u, 0x2CCu, 0x230734u);
                            turnTime(0x14u);
                        }
                        break;
                    case 15u:
                        params(0x230770u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        pick(0x284u, 0x288u, 0x28Cu, 0x230790u);
                        turnTime(0x1Eu);
                        break;
                    case 16u:
                        if ((this->irand(0x2307B8u) & 1u) == 0u)
                        {
                            params(0x2307E8u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x718u, 0x71Cu, 0x720u, 0x230808u);
                        }
                        else
                        {
                            params(0x230840u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x70Cu, 0x710u, 0x714u, 0x230860u);
                        }
                        turnTime(0x1Eu);
                        break;
                    case 17u:
                    {
                        const uint32_t r = this->irand(0x230888u) & 3u;
                        if (r == 0u)
                        {
                            params(0x2308CCu, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x718u, 0x71Cu, 0x720u, 0x2308ECu);
                            turnTime(0x1Eu);
                        }
                        else if (r == 1u)
                        {
                            params(0x230924u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x70Cu, 0x710u, 0x714u, 0x230944u);
                            turnTime(0x1Eu);
                        }
                        else if (r == 2u)
                        {
                            params(0x23097Cu, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x290u, 0x294u, 0x298u, 0x23099Cu);
                            turnTime(0xFu);
                        }
                        else
                        {
                            params(0x2309D4u, 0x3Cu, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x2C4u, 0x2C8u, 0x2CCu, 0x2309F4u);
                            turnTime(0x14u);
                        }
                        break;
                    }
                    case 18u:
                        if ((this->irand(0x230A78u) & 1u) != 0u)
                        {
                            params(0x230A9Cu, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x718u, 0x71Cu, 0x720u, 0x230ABCu);
                        }
                        else
                        {
                            params(0x230AF4u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            pick(0x70Cu, 0x710u, 0x714u, 0x230B14u);
                        }
                        turnTime(0x1Eu);
                        break;
                    case 19u:
                        params(0x230B50u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        pick(0x3A78u, 0x3A7Cu, 0x3A80u, 0x230B70u);
                        turnTime(0x32u);
                        break;
                    case 20u:
                        if ((this->em().emFlags2() & 0x20000000u) != 0u)
                        {
                            params(0x230BBCu, 0x50u, 0x38u, 0x3Eu, 0u, 0x123u);
                            pick(0x3908u, 0x390Cu, 0x3910u, 0x230BDCu);
                        }
                        else
                        {
                            params(0x230C10u, 0x50u, 0x39u, 0x3Eu, 0u, 0xF0u);
                            recA = this->record(0x380Cu);
                            const bool top = this->level(0x230C28u) == 5u;
                            recB = this->record(top ? 0x3814u : 0x3810u);
                            const uint32_t anim = static_cast<uint32_t>(this->u32(0x744u));
                            if (anim != 0u)
                                this->call(0x27EA50u, top ? 0x230C4Cu : 0x230C6Cu, {word(anim), word(top ? 0xFu : 0x10u)}); // ForwardAnimParamPairByIndex
                        }
                        turnTime(0x1Eu);
                        this->em().timer2() = 30.0f;
                        break;
                    case 21u:
                        params(0x230CA0u, 0x28u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        pick(0x120Cu, 0x1210u, 0x1214u, 0x230CC0u);
                        turnTime(0x23u);
                        break;
                    }
                    this->startMotion(0x230D00u, recA, recB, mode, 0.0f, sel);
                    if (fxKind != 0x4E2u)
                        this->five(kRender, 0x230D24u, fxKind, fxNo, 0u, fxMode, fxFollow);
                    this->scaleTimerByLevel(this->level(0x230D30u), kScale75);
                    this->em().timerC() = 0;
                    this->em().timer() = this->f32(0x104u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const float t2 = this->em().timer2();
                    if (flt(0.0f, t2))
                    {
                        this->em().timer2() = fsub(t2, this->em().speedRate());
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                    }
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->yawTurn(0x230E14u, 0x230E38u, 0x230E50u, 0x230E68u, kTurn30);
                    }
                    if (this->moveMotion(0x230E74u))
                        this->recover(0x230E84u);
                    this->nullSpeeds(0x230E98u, 0x230EA4u);
                }
                if (this->u8(0x1864u) == 0u)
                    this->marks(0x230EB8u);
                if (this->seq(3u))
                    this->em().timerC() = 1;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };
        // ================================================================================================================
        // func_0024DA80: the guard wait. Step 0 picks the guard motion for the kind and sets the wait (timerB) by the game level, step 1
        // turns toward the point (+0x5D0) and when the wait is out tries an attack or a counter; steps 2 / 3 are the same wait after a
        // turning guard (the attacker is behind), steps 4 / 5 are enemy 0x241's turn toward Gene.
        // ================================================================================================================
        // A24DA80: jump table 0x43e0b0, emNo 0x200..0x27e; out of range: group 0 (target 0x24dcd8)
        //   group 0 = 0x24dcd8: 0x202 0x203 0x20f 0x210 0x211 0x212 0x216 0x219 0x226 0x229 0x22a 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23c 0x23d 0x23e 0x23f 0x24b 0x253 0x254 0x255 0x257 0x258 0x259 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x270 0x271 0x272 0x273 0x274 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x24dc38: 0x200 0x201 0x204 0x213 0x217 0x227 0x228 0x22b 0x23a 0x23b 0x240 0x242 0x243 0x244 0x24a 0x25b
        //   group 2 = 0x24dc70: 0x256 0x27e
        //   group 3 = 0x24dd10: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 4 = 0x24dd3c: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 5 = 0x24dd68: 0x250 0x251
        //   group 6 = 0x24ddd8: 0x260
        //   group 7 = 0x24de04: 0x264
        //   group 8 = 0x24de78: 0x265
        //   group 9 = 0x24df84: 0x205 0x206 0x207 0x208 0x224
        //   group 10 = 0x24df94: 0x241
        //   group 11 = 0x24dfa4: 0x209 0x21f
        //   group 12 = 0x24dfb4: 0x220 0x221 0x222
        //   group 13 = 0x24dfc4: 0x223
        //   group 14 = 0x24dfd4: 0x275 0x276
        constexpr uint8_t A24DA80[0x7f] = {1, 1, 0, 0, 1, 9, 9, 9, 9, 11, 4, 4, 4, 4, 4, 0,
                                          0, 0, 0, 1, 3, 3, 0, 1, 4, 0, 3, 3, 3, 3, 3, 11,
                                          12, 12, 12, 13, 9, 3, 0, 1, 1, 0, 0, 1, 3, 3, 3, 3,
                                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0,
                                          1, 10, 1, 1, 1, 4, 4, 4, 3, 3, 1, 0, 3, 3, 3, 4,
                                          5, 5, 3, 0, 0, 0, 2, 0, 0, 0, 3, 1, 0, 0, 0, 0,
                                          6, 0, 0, 0, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                          0, 0, 0, 0, 0, 14, 14, 0, 4, 4, 0, 0, 0, 0, 2};
        // C24DA80: jump table 0x43e2f0, emNo 0x200..0x27e; out of range: group 0 (target 0x24e74c)
        //   group 0 = 0x24e74c: 0x202 0x203 0x20f 0x210 0x211 0x212 0x216 0x219 0x226 0x229 0x22a 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23c 0x23d 0x23e 0x23f 0x24b 0x253 0x254 0x255 0x257 0x258 0x259 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x270 0x271 0x272 0x273 0x274 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x24e72c: 0x200 0x201 0x204 0x213 0x217 0x227 0x228 0x22b 0x23a 0x23b 0x240 0x242 0x243 0x244 0x24a 0x25b
        //   group 2 = 0x24e73c: 0x256 0x27e
        //   group 3 = 0x24e75c: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 4 = 0x24e76c: 0x250 0x251
        //   group 5 = 0x24e7c4: 0x260
        //   group 6 = 0x24e7d4: 0x264
        //   group 7 = 0x24e830: 0x265
        //   group 8 = 0x24e8e8: 0x205 0x206 0x207 0x208 0x224
        //   group 9 = 0x24e8f8: 0x241
        //   group 10 = 0x24e908: 0x209 0x21f
        //   group 11 = 0x24e918: 0x220 0x221 0x222
        //   group 12 = 0x24e928: 0x223
        //   group 13 = 0x24e938: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 14 = 0x24e948: 0x275 0x276
        constexpr uint8_t C24DA80[0x7f] = {1, 1, 0, 0, 1, 8, 8, 8, 8, 10, 3, 3, 3, 3, 3, 0,
                                          0, 0, 0, 1, 13, 13, 0, 1, 3, 0, 13, 13, 13, 13, 13, 10,
                                          11, 11, 11, 12, 8, 13, 0, 1, 1, 0, 0, 1, 13, 13, 13, 13,
                                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0,
                                          1, 9, 1, 1, 1, 3, 3, 3, 13, 13, 1, 0, 13, 13, 13, 3,
                                          4, 4, 13, 0, 0, 0, 2, 0, 0, 0, 13, 1, 0, 0, 0, 0,
                                          5, 0, 0, 0, 6, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                          0, 0, 0, 0, 0, 14, 14, 0, 3, 3, 0, 0, 0, 0, 2};
        // R24DA80: jump table 0x43dfe0, emNo 0x227..0x25a; out of range: group 0 (target 0x24dbd0)
        //   group 0 = 0x24dbd0: 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x241 0x242 0x243 0x244 0x245 0x246 0x247 0x248 0x249 0x24c 0x24d 0x24e 0x24f 0x250 0x251 0x252 0x253 0x254 0x255 0x256 0x257 0x258 0x259
        //   group 1 = 0x24dbec: 0x227 0x228 0x229 0x22a 0x22b 0x22c 0x22d 0x22e 0x22f 0x23a 0x24a 0x24b 0x25a
        constexpr uint8_t R24DA80[0x34] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0,
                                          0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                          0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                          0, 0, 0, 1};
        template <class Env>
        struct F24DA80 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            static constexpr uint32_t kLong = 0x26F1D8u;      // func_0026F1D8(self)
            static constexpr uint32_t kEnd = 0x270C78u;       // func_00270C78(self)
            static constexpr uint32_t kFace = 0x26F120u;      // func_0026F120(self)
            static constexpr uint32_t kRelease = 0x26B1E8u;   // ReleaseField6ECByTag564_26B1E8(self)
            static constexpr uint32_t kFRand = 0x31D000u;     // fRand0_1()
            static constexpr uint32_t kFRandSigned = 0x31D020u; // fRand1_1()
            static constexpr uint32_t kBusy = 0x5CB010u;      // D_005CB010
            uint32_t recA = 0u, recB = 0u; // the motion's two records
            uint32_t rushInc = 2u;         // the rush counter's step (the sibling func_0024C3C8 counts 1)
            uint32_t rushEnd = 0x24EE94u;  // the return address of the shared hand-over call
            void pair(uint32_t a, uint32_t b)
            {
                recA = this->record(a);
                recB = this->record(b);
            }
            float dist() const { return this->em().playerDist(); }
            bool busy() const { return this->template mem<uint8_t>(kBusy) != 0u; }
            bool odd(uint32_t ra) { return (this->irand(ra) & 1u) != 0u; }
            // the pair of an irand() & 1 (first when the bit is set, as the decomp's if), or its other way (first when clear)
            void flip(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
            {
                if (odd(ra))
                    pair(a, b);
                else
                    pair(c, d);
            }
            // the sound of the motion: GetSeqSEBase(self) + add, as a short
            void motionSound(uint32_t raBase, uint32_t raSound, uint32_t add)
            {
                const uint32_t base = this->call(fn::kSeBase, raBase, {this->s()});
                this->sound(raSound, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + add))));
            }
            // cVec_copy3(&posB, pos): skipped when it is the same pointer
            void copyToTarget(uint32_t pos)
            {
                const uint32_t target = this->self + 0x5D0u;
                if (target == pos)
                    return;
                for (uint32_t k = 0; k < 12u; k += 4u)
                    this->template mem<uint32_t>(target + k) = static_cast<uint32_t>(this->template mem<uint32_t>(pos + k));
            }
            // the wait by the game level: irand() % 45 + base (levels 1 / default 60, 2: 45, 3: 30, 4 and 5: 15)
            void waitByLevel(uint32_t lv, const uint32_t (&ra)[4])
            {
                const uint32_t i = lv == 2u ? 1u : lv == 3u ? 2u : (lv == 4u || lv == 5u) ? 3u : 0u;
                constexpr uint32_t base[4] = {60u, 45u, 30u, 15u};
                const uint32_t r = this->irand(ra[i]);
                this->em().timerB() = static_cast<int32_t>(r % 45u + base[i]);
            }
            // the motion's end: true when the step must end at once (a flagged 0x264 hands over and leaves)
            bool motionEnd(uint32_t raMove, uint32_t raFlagged, uint32_t raLong, uint32_t raEnd, uint32_t raNext, bool flaggedCheck)
            {
                if (!this->moveMotion(raMove))
                    return false;
                if (flaggedCheck && (this->em().emFlags2() & 0x10000000u) != 0u && this->emIs(0x264))
                {
                    this->call(kEnd, raFlagged, {this->s()});
                    return true;
                }
                if (this->call(kLong, raLong, {this->s()}) != 0u)
                    this->call(kEnd, raEnd, {this->s()});
                else
                    this->recover(raNext);
                return false;
            }
            // the "long" wait's timer: when it runs out the end hand-over (not for a flagged 0x264)
            void longTimer(uint32_t raLong, uint32_t raEndA, uint32_t raEndB)
            {
                if (this->call(kLong, raLong, {this->s()}) == 0u)
                    return;
                const float t = fsub(this->em().timer(), this->em().speedRate());
                this->em().timer() = t;
                if (!fle(t, 0.0f))
                    return;
                if (!this->emIs(0x264))
                    this->call(kEnd, raEndA, {this->s()});
                else if ((this->em().emFlags2() & 0x10000000u) == 0u)
                    this->call(kEnd, raEndB, {this->s()});
            }
            // the rush roll of the kinds 0x223 / 0x260 / 0x264 / 0x265 / 0x275 / 0x276 after timer2 runs out
            void rushRoll(uint32_t raLevel, const uint32_t (&raRand)[5])
            {
                const int32_t emNo = this->em().emNo();
                if (emNo != 0x223 && emNo != 0x260 && emNo != 0x264 && emNo != 0x265 && emNo != 0x275 && emNo != 0x276)
                    return;
                const uint32_t n = (this->u8(0x17C0u) + rushInc) & 0xFFu;
                this->u8(0x17C0u) = static_cast<uint8_t>(n);
                if (n < 3u)
                    return;
                const uint32_t lv = this->level(raLevel);
                const uint32_t i = (lv >= 1u && lv <= 5u) ? lv - 1u : 0u;
                constexpr uint32_t limit[5] = {0x3E99999Au, 0x3EB33333u, 0x3ECCCCCDu, 0x3ECCCCCDu, 0x3F000000u}; // 0.3 .. 0.5
                this->call(kFRand, raRand[i], {});
                const bool go = flt(this->f0(), bitsToFloat(limit[i]));
                if (go && this->call(kStopAtEnd, rushEnd, {this->s()}) != 0u)
                {
                    this->u8(0x17C0u) = uint8_t{0};
                    this->em().emFlags() = this->em().emFlags() | 0x800000;
                }
            }
            // timer2 (2.0 at the start) counts down while no fight is on: at 0 the rush roll
            void timer2Roll(uint32_t raLevel, const uint32_t (&raRand)[5])
            {
                const float t2 = this->em().timer2();
                if (!flt(0.0f, t2))
                    return;
                if (busy())
                    return;
                if (this->em().stepArg() != 0u)
                    return;
                const float left = fsub(t2, this->em().speedRate());
                this->em().timer2() = left;
                if (fle(left, 0.0f))
                    rushRoll(raLevel, raRand);
            }
            // step 1: the wait is out; true when the function must end
            bool waitOut()
            {
                if (this->u8(0x17BBu) != 0u && fle(this->f32(0x1740u), 0.0f) && static_cast<int16_t>(this->u16(0x568u)) != 0)
                {
                    const int32_t emNo = this->em().emNo();
                    if (emNo == 0x20E)
                    {
                        if (flt(dist(), 9.0f) && !busy() && odd(0x24E3E0u))
                        {
                            this->setState(0, 0x28, 0, 0);
                            return true;
                        }
                    }
                    else if (emNo == 0x250 || emNo == 0x251 || emNo == 0x260)
                    {
                        if (flt(dist(), 25.0f) && !busy() && odd(0x24E42Cu) && this->call(0x268068u, 0x24E440u, {this->s(), word(1u)}) != 0u)
                            return true;
                    }
                    if (this->irand(0x24E450u) % 12u == 0u && flt(dist(), 9.0f) && !busy())
                    {
                        this->call(0x274238u, 0x24ECE4u, {this->s(), word(0u)}); // func_00274238(self, 0)
                        return true;
                    }
                }
                if (this->call(kLong, 0x24E4A0u, {this->s()}) != 0u)
                    return false;
                if (this->irand(0x24E4B0u) % 12u == 0u && flt(dist(), 9.0f) && !busy() && this->u8(0x17BBu) != 0u && fle(this->f32(0x1740u), 0.0f))
                {
                    this->call(0x274238u, 0x24ECE4u, {this->s(), word(0u)});
                    return true;
                }
                if (this->u8(0x17B9u) != 0u && (this->irand(0x24E534u) & 3u) == 0u && this->call(0x273C38u, 0x24E548u, {this->s()}) != 0u)
                {
                    this->setState(0, 0xA, 0, 1);
                    return true;
                }
                return this->call(kStopAtEnd, 0x24E570u, {this->s()}) != 0u;
            }
            // step 3: the wait is out; true when the function must end
            bool waitOut3()
            {
                if (this->call(kLong, 0x24EC5Cu, {this->s()}) != 0u)
                    return false;
                if (this->irand(0x24EC6Cu) % 12u == 0u && flt(dist(), 9.0f) && !busy() && this->u8(0x17BBu) != 0u && fle(this->f32(0x1740u), 0.0f))
                {
                    this->call(0x274238u, 0x24ECE4u, {this->s(), word(0u)});
                    return true;
                }
                return this->call(kStopAtEnd, 0x24ECF4u, {this->s()}) != 0u;
            }
            // before step 0: enemy 0x241 may go to step 4, an attacker far off the facing sends it to step 2
            void beforeStep(uint32_t raLong, uint32_t raRand, uint32_t raTurn)
            {
                if (this->emIs(0x241) && this->em().stepArg() == 0u && this->call(kLong, raLong, {this->s()}) == 0u && (this->irand(raRand) & 3u) == 0u)
                    this->stepInto(4); // [fr]
                const uint32_t hit = this->u32(0x698u);
                if (hit == 0u)
                    return;
                const uint32_t attacker = this->template mem<uint32_t>(hit + 0x34u);
                if (attacker == 0u)
                    return;
                const uint32_t from = this->em().pos();
                const uint32_t to = this->template mem<uint32_t>(attacker + 0xF0u);
                this->call(kTurnDest, raTurn, {word(from), word(to)}, {this->f32(0x104u), bitsToFloat(0x40490FDBu)});
                const float turn = this->f0();
                const float mag = flt(turn, 0.0f) ? -turn : turn;
                if (flt(bitsToFloat(0x4016CBE4u), mag))
                    this->stepInto(2); // [fr]
            }
            void run()
            {
                uint32_t step = this->em().step();
                if (step == 0u)
                {
                    beforeStep(0x24DAD4u, 0x24DAE4u, 0x24DB2Cu);
                    step = this->em().step();
                }
                if (step >= 6u)
                    return;
                if (step == 0u)
                {
                    const uint32_t weapon = this->u32(0x6ECu);
                    if (weapon != 0u)
                    {
                        const uint32_t emNo = static_cast<uint32_t>(this->em().emNo()) - 0x227u;
                        if (!(emNo < 0x34u && R24DA80[emNo] != 0u) && (this->irand(0x24DBD8u) & 3u) == 0u)
                            this->call(kRelease, 0x24DBECu, {this->s()});
                        if (this->em().stepArg() != 0u)
                            this->call(kRelease, 0x24DC00u, {this->s()});
                    }
                    const uint32_t sel = this->blend(0x24DC08u);
                    const uint32_t index = static_cast<uint32_t>(this->em().emNo()) - 0x200u;
                    switch (index < 0x7Fu ? A24DA80[index] : 0u)
                    {
                    default:
                        flip(0x24DCE0u, 0x78Cu, 0x790u, 0x784u, 0x788u);
                        break;
                    case 1u:
                        flip(0x24DC40u, 0x2E8u, 0x2ECu, 0x2E0u, 0x2E4u);
                        break;
                    case 2u:
                    {
                        const uint32_t r = this->irand(0x24DC78u) & 3u;
                        if (r == 1u)
                            pair(0x26E8u, 0x26ECu);
                        else if (r == 2u)
                            pair(0x2BC8u, 0x2BCCu);
                        else if (r == 3u)
                            pair(0x2BD0u, 0x2BD4u);
                        else
                            pair(0x26E0u, 0x26E4u);
                        break;
                    }
                    case 3u:
                        flip(0x24DD18u, 0x1248u, 0x124Cu, 0x1250u, 0x1254u);
                        break;
                    case 4u:
                        flip(0x24DD44u, 0x9D0u, 0x9D4u, 0x9D8u, 0x9DCu);
                        break;
                    case 5u:
                        flip(0x24DD70u, 0x9D0u, 0x9D4u, 0x9D8u, 0x9DCu);
                        motionSound(0x24DDA4u, 0x24DDD0u, 0x23u);
                        break;
                    case 6u:
                        flip(0x24DDE0u, 0x3134u, 0x3138u, 0x313Cu, 0x3140u);
                        break;
                    case 7u:
                        if ((this->em().emFlags2() & 0x10000000u) != 0u)
                            flip(0x24DE20u, 0x33A0u, 0x33A4u, 0x3398u, 0x339Cu);
                        else
                        {
                            pair(0x3318u, 0x331Cu);
                            const uint32_t sub = this->u32(0x740u);
                            if (sub != 0u)
                                this->call(0x27DB08u, 0x24DE70u, {word(sub)}); // Obj0000_Set_Bytes_2F4_2F5_2F6_2F7
                        }
                        break;
                    case 8u:
                        if ((this->em().emFlags2() & 0x20000000u) != 0u)
                            flip(0x24DE94u, 0x3950u, 0x3954u, 0x3948u, 0x394Cu);
                        else
                        {
                            const uint32_t r = this->irand(0x24DECCu) % 3u;
                            const uint32_t anim = this->u32(0x744u);
                            if (r == 1u)
                            {
                                pair(0x3820u, 0x3824u);
                                if (anim != 0u)
                                    this->call(0x27EA50u, 0x24DF50u, {word(anim), word(0x24u)});
                            }
                            else if (r == 2u)
                            {
                                pair(0x3828u, 0x382Cu);
                                if (anim != 0u)
                                    this->call(0x27EA50u, 0x24DF7Cu, {word(anim), word(0x25u)});
                            }
                            else
                            {
                                pair(0x3818u, 0x381Cu);
                                if (anim != 0u)
                                    this->call(0x27EA50u, 0x24DF24u, {word(anim), word(0x23u)});
                            }
                        }
                        break;
                    case 9u:
                    case 11u:
                        pair(0x1690u, 0x1694u);
                        break;
                    case 10u:
                        pair(0x3A94u, 0x3A98u);
                        break;
                    case 12u:
                        pair(0x1D08u, 0x1D0Cu);
                        break;
                    case 13u:
                        pair(0x2E4Cu, 0x2E50u);
                        break;
                    case 14u:
                        pair(0x2364u, 0x2368u);
                        break;
                    }
                    if (this->u32(0x6ECu) != 0u)
                        pair(0x784u, 0x788u);
                    this->startMotion(0x24E030u, recA, recB, 2u, 0.0f, sel);
                    motionSound(0x24E038u, 0x24E060u, 0u);
                    this->call(kFace, 0x24E068u, {this->s()});
                    waitByLevel(this->level(0x24E074u), {0x24E0A4u, 0x24E0C8u, 0x24E0ECu, 0x24E110u});
                    if (this->em().stepArg() != 0u)
                        this->em().timerB() = 999;
                    this->u16(0x568u) = uint16_t{0};
                    if (this->irand(0x24E144u) % 3u == 0u && this->call(kLong, 0x24E168u, {this->s()}) == 0u && !busy())
                    {
                        this->em().timerB() = 20;
                        this->u16(0x568u) = uint16_t{1};
                    }
                    copyToTarget(this->playerPos(0x24E190u));
                    this->em().timerA() = 0;
                    const uint32_t link = this->u32(0x698u);
                    if (link != 0u)
                    {
                        const uint32_t attacker = this->template mem<uint32_t>(link + 0x34u);
                        if (attacker != 0u)
                        {
                            this->em().timerA() = 10;
                            copyToTarget(this->template mem<uint32_t>(attacker + 0xF0u));
                        }
                    }
                    this->em().timer() = 15.0f;
                    this->em().timer2() = 2.0f;
                    this->nextStepInto(); // [fr]
                    step = 1u;
                }
                if (step == 1u)
                {
                    const int32_t emNo = this->em().emNo();
                    if (emNo != 0x264 && emNo != 0x265)
                    {
                        const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s2_5f0
                        if (left != 0u)
                        {
                            this->em().timerA() = static_cast<int32_t>(left - 1u);
                            this->turnTo(0x24E264u, this->self + 0x5D0u, bitsToFloat(0x3EC90FDBu));
                        }
                    }
                    if (motionEnd(0x24E26Cu, 0x24EB8Cu, 0x24E298u, 0x24E2A8u, 0x24E2B8u, true))
                        return;
                    if (this->em().stepArg() == 0u)
                        longTimer(0x24E2CCu, 0x24E30Cu, 0x24E32Cu);
                    const uint32_t wait = this->exactLoad(view::cEm00Layout::timerB); // [fr] em_cd_s2_5f4
                    if (wait != 0u)
                        this->em().timerB() = static_cast<int32_t>(wait - 1u);
                    else if (waitOut())
                        return;
                    if (this->em().stepArg() == 0u)
                        this->nullSpeeds(0x24E598u, 0x24E5A4u);
                    timer2Roll(0x24E65Cu, {0x24E68Cu, 0x24E6A8u, 0x24E6C4u, 0x24E6E0u, 0x24EE68u});
                    return;
                }
                if (step == 2u)
                {
                    const uint32_t sel = this->blend(0x24E6FCu);
                    const uint32_t index = static_cast<uint32_t>(this->em().emNo()) - 0x200u;
                    switch (index < 0x7Fu ? C24DA80[index] : 0u)
                    {
                    default:
                    case 1u:
                    case 11u:
                        pair(0x540u, 0x544u);
                        break;
                    case 2u:
                        pair(0x2BECu, 0x2BF0u);
                        break;
                    case 3u:
                        pair(0x9F0u, 0x9F4u);
                        break;
                    case 4u:
                        pair(0x9F0u, 0x9F4u);
                        motionSound(0x24E790u, 0x24E7BCu, 0x23u);
                        break;
                    case 5u:
                        pair(0x314Cu, 0x3150u);
                        break;
                    case 6u:
                        pair(0x3320u, 0x3324u);
                        if ((this->em().emFlags2() & 0x10000000u) != 0u)
                            flip(0x24E800u, 0x33A0u, 0x33A4u, 0x3398u, 0x339Cu);
                        break;
                    case 7u:
                        if ((this->em().emFlags2() & 0x20000000u) != 0u)
                            flip(0x24E84Cu, 0x3960u, 0x3964u, 0x3958u, 0x395Cu);
                        else if (odd(0x24E884u))
                        {
                            pair(0x3830u, 0x3834u);
                            const uint32_t anim = this->u32(0x744u);
                            if (anim != 0u)
                                this->call(0x27EA50u, 0x24E8B4u, {word(anim), word(0x26u)});
                        }
                        else
                        {
                            pair(0x3838u, 0x383Cu);
                            const uint32_t anim = this->u32(0x744u);
                            if (anim != 0u)
                                this->call(0x27EA50u, 0x24E8E0u, {word(anim), word(0x27u)});
                        }
                        break;
                    case 8u:
                    case 10u:
                        pair(0x16A8u, 0x16ACu);
                        break;
                    case 9u:
                        pair(0x3AACu, 0x3AB0u);
                        break;
                    case 12u:
                        pair(0x2EB4u, 0x2EB8u);
                        break;
                    case 13u:
                        pair(0x1268u, 0x126Cu);
                        break;
                    case 14u:
                        pair(0x236Cu, 0x2370u);
                        break;
                    }
                    this->startMotion(0x24E988u, recA, recB, 2u, 0.0f, sel | 0x40u);
                    motionSound(0x24E994u, 0x24E9BCu, 0u);
                    this->call(kFace, 0x24E9C4u, {this->s()});
                    waitByLevel(this->level(0x24E9CCu), {0x24E9FCu, 0x24EA20u, 0x24EA44u, 0x24EA68u});
                    const uint32_t lv = this->level(0x24EA8Cu);
                    if (lv == 2u)
                    {
                        if (this->irand(0x24EACCu) % 6u == 0u)
                            this->em().timerB() = 15;
                    }
                    else if (lv == 3u || lv == 4u || lv == 5u)
                    {
                        if ((this->irand(0x24EAF8u) & 3u) == 0u)
                            this->em().timerB() = 15;
                    }
                    else if ((this->irand(0x24EABCu) & 7u) == 0u)
                        this->em().timerB() = 15;
                    this->em().timer() = 10.0f;
                    this->em().timer2() = 2.0f;
                    this->call(kFRandSigned, 0x24EB24u, {}); // fRand1_1()
                    float yaw = fadd(this->f32(0x104u), fmul(this->f0(), bitsToFloat(0x3F060A92u)));
                    this->f32(0x104u) = yaw;
                    this->call(kAdjustTheta, 0x24EB48u, {}, {yaw});
                    this->f32(0x104u) = this->f0();
                    this->nextStepInto(); // [fr]
                    step = 3u;
                }
                if (step == 3u)
                {
                    if (motionEnd(0x24EB60u, 0x24EB8Cu, 0x24EB9Cu, 0x24EBACu, 0x24EBBCu, true))
                        return;
                    if (this->em().stepArg() != 0u)
                        return;
                    longTimer(0x24EBD0u, 0x24EC10u, 0x24EC30u);
                    if (this->seq(0x10u))
                        this->em().timerB() = 0;
                    const uint32_t wait = this->exactLoad(view::cEm00Layout::timerB); // [fr] em_cd_s2_5f4
                    if (wait != 0u)
                        this->em().timerB() = static_cast<int32_t>(wait - 1u);
                    else if (waitOut3())
                        return;
                    this->nullSpeeds(0x24ED10u, 0x24ED1Cu);
                    timer2RollStep3(0x24EDC8u, {0x24EDF8u, 0x24EE14u, 0x24EE30u, 0x24EE4Cu, 0x24EE68u});
                    return;
                }
                if (step == 4u)
                {
                    pair(0x3A70u, 0x3A74u);
                    const uint32_t sel = this->blend(0x24EECCu);
                    this->startMotion(0x24EEECu, recA, recB, 2u, 0.0f, sel);
                    motionSound(0x24EEFCu, 0x24EF24u, 0u);
                    this->motionParams(0x24EF40u, 0x1Eu, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                    this->em().timerA() = 15;
                    this->em().timer() = 30.0f;
                    this->nextStepInto(); // [fr]
                    step = 5u;
                }
                if (step == 5u)
                {
                    const float t = this->em().timer();
                    if (!feq(t, 0.0f))
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                        this->em().timer() = fsub(t, this->em().speedRate());
                    }
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s2_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        const uint32_t pos = this->playerPos(0x24EFACu);
                        this->turnTo(0x24EFCCu, pos, kTurn30);
                    }
                    if (this->moveMotion(0x24EFD4u))
                    {
                        if (this->call(kLong, 0x24EFE4u, {this->s()}) != 0u)
                            this->call(kEnd, 0x24EFF4u, {this->s()});
                        else
                            this->recover(0x24F004u);
                    }
                    this->nullSpeeds(0x24F018u, 0x24F024u);
                    this->marks(0x24F02Cu);
                }
            }
            // step 3's timer2 (the step is known to run with stepArg 0)
            void timer2RollStep3(uint32_t raLevel, const uint32_t (&raRand)[5])
            {
                const float t2 = this->em().timer2();
                if (!flt(0.0f, t2) || busy())
                    return;
                const float left = fsub(t2, this->em().speedRate());
                this->em().timer2() = left;
                if (fle(left, 0.0f))
                    rushRoll(raLevel, raRand);
            }
        };
        // ================================================================================================================
        // func_0024C3C8: the wait after a guard (the sibling of func_0024DA80, the same tables): step 0 picks the motion for the kind
        // and a short wait (timerB) by the game level, step 1 turns and waits it out, step 2 / 3 the turning wait (sometimes from
        // frame 10), steps 4 / 5 are enemy 0x241's turn toward Gene.
        // ================================================================================================================
        template <class Env>
        struct F24C3C8 : F24DA80<Env>
        {
            using B = F24DA80<Env>;
            F24C3C8(Env &e, R5900Context *c) : B(e, c)
            {
                this->rushInc = 1u;
                this->rushEnd = 0x24D8C0u;
            }
            // a pick by irand() % 3 of three pairs
            void third(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f)
            {
                const uint32_t r = this->irand(ra) % 3u;
                if (r == 1u)
                    this->pair(c, d);
                else if (r == 2u)
                    this->pair(e, f);
                else
                    this->pair(a, b);
            }
            void run()
            {
                uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->beforeStep(0x24C420u, 0x24C430u, 0x24C478u);
                    step = this->em().step();
                }
                if (step >= 6u)
                    return;
                if (step == 0u)
                {
                    const uint32_t weapon = this->u32(0x6ECu);
                    if (weapon != 0u)
                    {
                        const uint32_t emNo = static_cast<uint32_t>(this->em().emNo()) - 0x227u;
                        if (!(emNo < 0x34u && R24DA80[emNo] != 0u) && (this->irand(0x24C520u) & 7u) == 0u)
                            this->call(B::kRelease, 0x24C534u, {this->s()});
                        if (this->em().stepArg() != 0u)
                            this->call(B::kRelease, 0x24C548u, {this->s()});
                    }
                    const uint32_t index = static_cast<uint32_t>(this->em().emNo()) - 0x200u;
                    switch (index < 0x7Fu ? A24DA80[index] : 0u)
                    {
                    default:
                        this->flip(0x24C608u, 0x774u, 0x778u, 0x77Cu, 0x780u);
                        break;
                    case 1u:
                        this->flip(0x24C57Cu, 0x2D0u, 0x2D4u, 0x2D8u, 0x2DCu);
                        break;
                    case 2u:
                        third(0x24C5A8u, 0x26D8u, 0x26DCu, 0x29F0u, 0x29F4u, 0x29E8u, 0x29ECu);
                        break;
                    case 3u:
                        this->flip(0x24C634u, 0x1238u, 0x123Cu, 0x1240u, 0x1244u);
                        break;
                    case 4u:
                        third(0x24C660u, 0x9B0u, 0x9B4u, 0x9B8u, 0x9BCu, 0x9C0u, 0x9C4u);
                        break;
                    case 5u:
                        third(0x24C6C0u, 0x9B0u, 0x9B4u, 0x9B8u, 0x9BCu, 0x9C0u, 0x9C4u);
                        this->motionSound(0x24C728u, 0x24C754u, 0x23u);
                        break;
                    case 6u:
                        third(0x24C764u, 0x311Cu, 0x3120u, 0x3124u, 0x3128u, 0x312Cu, 0x3130u);
                        break;
                    case 7u:
                        third(0x24C7C4u, 0x3300u, 0x3304u, 0x3308u, 0x330Cu, 0x3310u, 0x3314u);
                        if ((this->em().emFlags2() & 0x10000000u) != 0u)
                            this->flip(0x24C83Cu, 0x33A0u, 0x33A4u, 0x3398u, 0x339Cu);
                        break;
                    case 8u:
                        if ((this->em().emFlags2() & 0x20000000u) != 0u)
                            this->flip(0x24C888u, 0x3930u, 0x3934u, 0x3928u, 0x392Cu);
                        else
                        {
                            const uint32_t r = this->irand(0x24C8C0u) % 3u;
                            const uint32_t anim = this->u32(0x744u);
                            if (r == 1u)
                            {
                                this->pair(0x3888u, 0x388Cu);
                                if (anim != 0u)
                                    this->call(0x27EA50u, 0x24C944u, {word(anim), word(0x1Fu)});
                            }
                            else if (r == 2u)
                            {
                                this->pair(0x3880u, 0x3884u);
                                if (anim != 0u)
                                    this->call(0x27EA50u, 0x24C970u, {word(anim), word(0x1Eu)});
                            }
                            else
                            {
                                this->pair(0x3890u, 0x3894u);
                                if (anim != 0u)
                                    this->call(0x27EA50u, 0x24C918u, {word(anim), word(0x20u)});
                            }
                        }
                        break;
                    case 9u:
                        this->flip(0x24C980u, 0x1688u, 0x168Cu, 0x1680u, 0x1684u);
                        break;
                    case 10u:
                        this->flip(0x24C9B8u, 0x3A8Cu, 0x3A90u, 0x3A84u, 0x3A88u);
                        break;
                    case 11u:
                        this->flip(0x24C9F0u, 0x1688u, 0x168Cu, 0x1680u, 0x1684u);
                        break;
                    case 12u:
                        this->flip(0x24CA28u, 0x1CF8u, 0x1CFCu, 0x1D00u, 0x1D04u);
                        break;
                    case 13u:
                        third(0x24CA54u, 0x2E34u, 0x2E38u, 0x2E3Cu, 0x2E40u, 0x2E44u, 0x2E48u);
                        break;
                    case 14u:
                        this->flip(0x24CAB4u, 0x2354u, 0x2358u, 0x235Cu, 0x2360u);
                        break;
                    }
                    if (this->u32(0x6ECu) != 0u)
                        this->flip(0x24CAF0u, 0x774u, 0x778u, 0x77Cu, 0x780u);
                    const uint32_t sel = this->blend(0x24CB28u);
                    this->startMotion(0x24CB48u, this->recA, this->recB, 2u, 0.0f, sel);
                    this->motionSound(0x24CB50u, 0x24CB78u, 0u);
                    this->call(B::kFace, 0x24CB80u, {this->s()});
                    this->em().timerA() = 0;
                    this->copyToTarget(this->playerPos(0x24CB88u));
                    const uint32_t link = this->u32(0x698u);
                    if (link != 0u)
                    {
                        const uint32_t attacker = this->template mem<uint32_t>(link + 0x34u);
                        if (attacker != 0u)
                        {
                            this->em().timerA() = 10;
                            this->copyToTarget(this->template mem<uint32_t>(attacker + 0xF0u));
                        }
                    }
                    const uint32_t lv = this->level(0x24CBFCu);
                    this->em().timerB() = (lv >= 3u && lv <= 5u) ? 10 : 15;
                    if (this->em().stepArg() != 0u)
                        this->em().timerB() = 999;
                    this->em().timer() = 5.0f;
                    this->em().timer2() = 2.0f;
                    this->em().timer3() = 20.0f;
                    this->nextStepInto(); // [fr]
                    step = 1u;
                }
                if (step == 1u)
                {
                    const int32_t emNo = this->em().emNo();
                    if (emNo != 0x264 && emNo != 0x265)
                    {
                        const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                        if (left != 0u)
                        {
                            this->em().timerA() = static_cast<int32_t>(left - 1u);
                            this->turnTo(0x24CCC4u, this->self + 0x5D0u, bitsToFloat(0x3EC90FDBu));
                        }
                    }
                    this->u16(0x434u) = static_cast<uint16_t>(this->u16(0x434u) | 8u);
                    if (this->em().stepArg() != 0u)
                    {
                        this->moveMotion(0x24CCE0u);
                        const float t3 = fsub(this->em().timer3(), this->em().speedRate());
                        this->em().timer3() = t3;
                        if (fle(t3, 0.0f))
                        {
                            if (this->call(B::kLong, 0x24CD08u, {this->s()}) != 0u)
                                this->call(B::kEnd, 0x24CDB4u, {this->s()});
                            else
                                this->recover(0x24CD18u);
                        }
                    }
                    else
                    {
                        if (this->moveMotion(0x24CD28u))
                        {
                            if ((this->em().emFlags2() & 0x10000000u) != 0u && this->emIs(0x264))
                                this->call(B::kEnd, 0x24D5B8u, {this->s()});
                            else if (this->call(B::kLong, 0x24CD54u, {this->s()}) != 0u)
                                this->call(B::kEnd, 0x24D5B8u, {this->s()});
                            else
                                this->recover(0x24CD64u);
                            return;
                        }
                        this->longTimer(0x24CD74u, 0x24CDB4u, 0x24CDD4u);
                    }
                    if (this->em().stepArg() == 0u)
                    {
                        this->nullSpeeds(0x24CDF4u, 0x24CE00u);
                        const uint32_t wait = this->exactLoad(view::cEm00Layout::timerB); // [fr] em_cd_s1_5f4
                        if (wait != 0u)
                            this->em().timerB() = static_cast<int32_t>(wait - 1u);
                        else if (this->call(B::kLong, 0x24CE1Cu, {this->s()}) == 0u)
                        {
                            const int32_t kind = this->em().emNo();
                            if (kind == 0x20E)
                            {
                                if ((this->irand(0x24CE68u) & 3u) == 0u && flt(this->dist(), 9.0f) && !this->busy() && this->odd(0x24CEA8u))
                                {
                                    this->setState(0, 0x28, 0, 0);
                                    return;
                                }
                            }
                            else if (kind == 0x250 || kind == 0x251 || kind == 0x260)
                            {
                                if ((this->irand(0x24CED0u) & 3u) == 0u && flt(this->dist(), 25.0f) && !this->busy()
                                    && this->call(0x268068u, 0x24CF10u, {this->s(), word(1u)}) != 0u)
                                    return;
                            }
                            if (this->irand(0x24CF20u) % 12u == 0u && flt(this->dist(), 9.0f) && !this->busy() && this->u8(0x17BBu) != 0u
                                && fle(this->f32(0x1740u), 0.0f))
                            {
                                this->call(0x274238u, 0x24D710u, {this->s(), word(0u)});
                                return;
                            }
                            if (this->call(kStopAtEnd, 0x24CF98u, {this->s()}) != 0u)
                                return;
                        }
                    }
                    this->timer2Roll(0x24D058u, {0x24D088u, 0x24D0A4u, 0x24D0C0u, 0x24D0DCu, 0x24D894u});
                    return;
                }
                if (step == 2u)
                {
                    this->em().timer3() = 0.0f;
                    const uint32_t sel = this->blend(0x24D0F8u);
                    const uint32_t index = static_cast<uint32_t>(this->em().emNo()) - 0x200u;
                    float start = 0.0f;
                    bool roll = true;
                    switch (index < 0x7Fu ? C24DA80[index] : 0u)
                    {
                    default:
                    case 1u:
                    case 11u:
                        this->pair(0x540u, 0x544u);
                        break;
                    case 2u:
                        this->pair(0x2BECu, 0x2BF0u);
                        break;
                    case 3u:
                        this->pair(0x9F0u, 0x9F4u);
                        break;
                    case 4u:
                        this->pair(0x9F0u, 0x9F4u);
                        this->motionSound(0x24D190u, 0x24D1BCu, 0x23u);
                        break;
                    case 5u:
                        this->pair(0x314Cu, 0x3150u);
                        break;
                    case 6u:
                        roll = false;
                        third(0x24D1DCu, 0x3300u, 0x3304u, 0x3308u, 0x330Cu, 0x3310u, 0x3314u);
                        if ((this->em().emFlags2() & 0x10000000u) != 0u)
                            this->flip(0x24D254u, 0x33A0u, 0x33A4u, 0x3398u, 0x339Cu);
                        break;
                    case 7u:
                        roll = false;
                        if ((this->em().emFlags2() & 0x20000000u) != 0u)
                            this->flip(0x24D2A0u, 0x3940u, 0x3944u, 0x3938u, 0x393Cu);
                        else if (this->odd(0x24D2E0u))
                        {
                            this->pair(0x3898u, 0x389Cu);
                            const uint32_t anim = this->u32(0x744u);
                            if (anim != 0u)
                                this->call(0x27EA50u, 0x24D310u, {word(anim), word(0x21u)});
                        }
                        else
                        {
                            this->pair(0x38A0u, 0x38A4u);
                            const uint32_t anim = this->u32(0x744u);
                            if (anim != 0u)
                                this->call(0x27EA50u, 0x24D33Cu, {word(anim), word(0x22u)});
                        }
                        break;
                    case 8u:
                    case 10u:
                        this->pair(0x16A8u, 0x16ACu);
                        break;
                    case 9u:
                        this->pair(0x3AACu, 0x3AB0u);
                        break;
                    case 12u:
                        this->pair(0x2EB4u, 0x2EB8u);
                        break;
                    case 13u:
                        this->pair(0x1268u, 0x126Cu);
                        break;
                    case 14u:
                        this->pair(0x236Cu, 0x2370u);
                        break;
                    }
                    if (roll && (this->irand(0x24D3C0u) & 3u) != 0u)
                    {
                        start = 10.0f;
                        this->em().timer3() = start;
                    }
                    this->startMotion(0x24D404u, this->recA, this->recB, 2u, start, sel | 0x40u);
                    this->motionSound(0x24D40Cu, 0x24D434u, 0u);
                    this->call(B::kFace, 0x24D43Cu, {this->s()});
                    this->waitByLevel(this->level(0x24D448u), {0x24D478u, 0x24D49Cu, 0x24D4C0u, 0x24D4E4u});
                    this->call(B::kFRandSigned, 0x24D504u, {}); // fRand1_1()
                    const float yaw = fadd(this->f32(0x104u), fmul(this->f0(), bitsToFloat(0x3F060A92u)));
                    this->f32(0x104u) = yaw;
                    this->call(kAdjustTheta, 0x24D528u, {}, {yaw});
                    this->f32(0x104u) = this->f0();
                    this->em().timer() = 10.0f;
                    this->em().timer2() = 2.0f;
                    this->nextStepInto(); // [fr]
                    step = 3u;
                }
                if (step == 3u)
                {
                    const float t3 = this->em().timer3();
                    if (flt(0.0f, t3))
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                        this->em().timer3() = fsub(t3, this->em().speedRate());
                    }
                    if (this->motionEnd(0x24D58Cu, 0x24D5B8u, 0x24D5C8u, 0x24D5D8u, 0x24D5E8u, true))
                        return;
                    if (this->em().stepArg() == 0u)
                        this->longTimer(0x24D5FCu, 0x24D63Cu, 0x24D65Cu);
                    if (this->seq(0x10u))
                        this->em().timerB() = 0;
                    const uint32_t wait = this->exactLoad(view::cEm00Layout::timerB); // [fr] em_cd_s1_5f4
                    if (wait != 0u)
                        this->em().timerB() = static_cast<int32_t>(wait - 1u);
                    else if (this->call(B::kLong, 0x24D688u, {this->s()}) == 0u)
                    {
                        if (this->irand(0x24D698u) % 12u == 0u && flt(this->dist(), 9.0f) && !this->busy() && this->u8(0x17BBu) != 0u
                            && fle(this->f32(0x1740u), 0.0f))
                        {
                            this->call(0x274238u, 0x24D710u, {this->s(), word(0u)});
                            return;
                        }
                        if (this->call(kStopAtEnd, 0x24D720u, {this->s()}) != 0u)
                            return;
                    }
                    this->nullSpeeds(0x24D73Cu, 0x24D748u);
                    this->timer2RollStep3(0x24D7F4u, {0x24D824u, 0x24D840u, 0x24D85Cu, 0x24D878u, 0x24D894u});
                    return;
                }
                if (step == 4u)
                {
                    this->pair(0x3A70u, 0x3A74u);
                    const uint32_t sel = this->blend(0x24D8F8u);
                    this->startMotion(0x24D918u, this->recA, this->recB, 2u, 0.0f, sel);
                    this->motionSound(0x24D928u, 0x24D950u, 0u);
                    this->motionParams(0x24D96Cu, 0x1Eu, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                    this->em().timerA() = 15;
                    this->em().timer() = 30.0f;
                    this->nextStepInto(); // [fr]
                    step = 5u;
                }
                if (step == 5u)
                {
                    const float t = this->em().timer();
                    if (!feq(t, 0.0f))
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                        this->em().timer() = fsub(t, this->em().speedRate());
                    }
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        const uint32_t pos = this->playerPos(0x24D9D8u);
                        this->turnTo(0x24D9F8u, pos, kTurn30);
                    }
                    if (this->moveMotion(0x24DA00u))
                    {
                        if (this->call(B::kLong, 0x24DA10u, {this->s()}) != 0u)
                            this->call(B::kEnd, 0x24DA20u, {this->s()});
                        else
                            this->recover(0x24DA30u);
                    }
                    this->nullSpeeds(0x24DA44u, 0x24DA50u);
                    this->marks(0x24DA58u);
                }
            }
        };

        // PLANTS FROM HERE
        // ================================================================================================================
        // func_0020FBB8: the action of a cEm00 that gets up / stands by (a step machine, step 0 -> 1 and 2 -> 3 run on in one update):
        //   step 0: the motion's two records by the kind (+0x1650) and the enemy, start it, then step 1
        //   step 1: keep the motion going, watch for Gene and the other enemies; when it ends pick the next action
        //   step 2: the second motion (frame 10), then step 3 plays it and picks the next action at its end
        // The motion is a pair of the pack's records: Pick names the offsets; the enemy number goes through the jump table's groups.
        // ================================================================================================================
        // How a group reads its pair (a, b), or (a2, b2) where it says
        struct Pick
        {
            uint16_t a, b, a2, b2;
            uint8_t kind; // 0: (a, b); 1: also the object at +0x744 steps its animation; 2: (a2, b2) when D_00747A50 is 0x504;
                          // 3: both from a2 when +0x1644 has 0x200000; 4: (a, b) on an odd irand(), else (a2, b2); 5: (a, b) and a render kind
        };
        // One jump table: the group of an enemy number from `first` on (count entries; others take group 0)
        struct Walk
        {
            const uint8_t *groups;
            uint32_t count;
            uint32_t first;
            const Pick *picks;
        };
        // WS0: jump table 0x433170, emNo 0x0..0x19; out of range: group 0 (target 0x20fc7c)
        //   group 0 = 0x20fc7c: 0x0 0x2 0x3 0x6 0x7 0x8 0x9 0xa 0xb 0xc 0xd 0xe 0xf 0x10 0x11 0x12 0x13 0x14 0x15 0x16 0x17
        //   group 1 = 0x20fe28: 0x18
        //   group 2 = 0x210048: 0x19
        //   group 3 = 0x21025c: 0x4
        //   group 4 = 0x210350: 0x1
        //   group 5 = 0x21044c: 0x5
        constexpr uint8_t WS0[0x1a] = {0, 4, 0, 0, 3, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 1, 2};
        // WS1: jump table 0x433e00, emNo 0x0..0x19; out of range: group 0 (target 0x2109c8)
        //   group 0 = 0x2109c8: 0x0 0x2 0x3 0x6 0x7 0x8 0xa 0xb 0xc 0xd 0xe 0xf 0x10 0x11 0x12 0x13 0x14 0x15 0x16 0x17 0x18 0x19
        //   group 1 = 0x210a0c: 0x9
        //   group 2 = 0x210eb8: 0x1 0x4 0x5
        constexpr uint8_t WS1[0x1a] = {0, 2, 0, 0, 2, 2, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        // WE0: jump table 0x4331e0, emNo 0x202..0x27e; out of range: group 0 (target 0x20fca8)
        //   group 0 = 0x20fca8: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x20fcb8: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2 = 0x20fcc8: 0x242 0x243 0x244
        //   group 3 = 0x20fcd8: 0x256 0x27e
        //   group 4 = 0x20fce8: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x25a
        //   group 5 = 0x20fcf8: 0x225 0x24d
        //   group 6 = 0x20fd08: 0x252
        //   group 7 = 0x20fd18: 0x20a 0x20b 0x20d 0x20e 0x245 0x246 0x247
        //   group 8 = 0x20fd28: 0x278 0x279
        //   group 9 = 0x20fd38: 0x218
        //   group 10 = 0x20fd48: 0x250 0x251
        //   group 11 = 0x20fd74: 0x260
        //   group 12 = 0x20fd84: 0x264
        //   group 13 = 0x20fd94: 0x26a
        //   group 14 = 0x20fda4: 0x20c 0x24f
        //   group 15 = 0x20fdb4: 0x205 0x206 0x207 0x208 0x224
        //   group 16 = 0x20fdc4: 0x241
        //   group 17 = 0x20fdd4: 0x209 0x21f
        //   group 18 = 0x20fde4: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 19 = 0x20fe08: 0x220 0x221 0x222
        //   group 20 = 0x20fe18: 0x275 0x276
        //   group 21 = 0x2104f8: 0x265
        //   group 22 = 0x210578: 0x223
        constexpr uint8_t WE0[0x7d] = {1, 1, 0, 15, 15, 15, 15, 17, 7, 7, 14, 7, 7, 18, 18, 18,
                                      0, 1, 4, 4, 1, 1, 9, 0, 4, 4, 4, 4, 4, 17, 19, 19,
                                      19, 22, 15, 5, 18, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16,
                                      2, 2, 2, 7, 7, 7, 4, 4, 0, 1, 4, 5, 4, 14, 10, 10,
                                      6, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 11, 0,
                                      0, 0, 12, 21, 0, 0, 0, 0, 13, 0, 0, 0, 0, 0, 18, 18,
                                      18, 18, 18, 20, 20, 0, 8, 8, 0, 0, 0, 0, 3};
        constexpr Pick PWE0[23] = {
            {0x98u, 0x9Cu, 0x0u, 0x0u, 0u}, {0x648u, 0x9Cu, 0x0u, 0x0u, 0u}, {0x35CCu, 0x35D0u, 0x0u, 0x0u, 0u}, {0x25ACu, 0x25B0u, 0x0u, 0x0u, 0u},
            {0x10A8u, 0x10ACu, 0x0u, 0x0u, 0u}, {0x3C88u, 0x3C8Cu, 0x0u, 0x0u, 0u}, {0x24ECu, 0x24F0u, 0x0u, 0x0u, 0u}, {0x828u, 0x82Cu, 0x0u, 0x0u, 0u},
            {0x1FB0u, 0x1FB4u, 0x0u, 0x0u, 0u}, {0x3BB4u, 0x3BB8u, 0x0u, 0x0u, 0u}, {0x18F0u, 0x18F4u, 0x1A48u, 0x1A4Cu, 2u}, {0x3038u, 0x303Cu, 0x0u, 0x0u, 0u},
            {0x326Cu, 0x3270u, 0x0u, 0x0u, 0u}, {0x3D34u, 0x3D38u, 0x0u, 0x0u, 0u}, {0x1EACu, 0x1EB0u, 0x0u, 0x0u, 0u}, {0x1560u, 0x1564u, 0x0u, 0x0u, 0u},
            {0x3A00u, 0x3A04u, 0x0u, 0x0u, 0u}, {0x3418u, 0x341Cu, 0x0u, 0x0u, 0u}, {0xCF8u, 0xCFCu, 0xFBCu, 0x0u, 3u}, {0x1BC0u, 0x1BC4u, 0x0u, 0x0u, 0u},
            {0x2274u, 0x2278u, 0x0u, 0x0u, 0u}, {0x3724u, 0x3728u, 0x0u, 0x0u, 1u}, {0x2D38u, 0x2D3Cu, 0x0u, 0x0u, 0u}
        };
        // WE18: jump table 0x433400, emNo 0x202..0x27e; out of range: group 0 (target 0x20fef4)
        //   group 0 = 0x20fef4: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x20ff04: 0x202 0x203 0x213 0x214 0x215 0x216 0x217 0x229 0x22a 0x242 0x243 0x244 0x24b
        //   group 2 = 0x20ff14: 0x256 0x27e
        //   group 3 = 0x20ff24: 0x21a 0x21c 0x21d 0x21e 0x22c 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x252 0x25a
        //   group 4 = 0x20ff34: 0x21b 0x22d
        //   group 5 = 0x20ff44: 0x225 0x24d
        //   group 6 = 0x20ff54: 0x20a 0x20b 0x20d 0x20e 0x218 0x245 0x246 0x247
        //   group 7 = 0x20ff64: 0x278 0x279
        //   group 8 = 0x20ff74: 0x250 0x251
        //   group 9 = 0x20ff84: 0x260
        //   group 10 = 0x20ff94: 0x264
        //   group 11 = 0x20ffa4: 0x26a
        //   group 12 = 0x20ffb4: 0x20c 0x24f
        //   group 13 = 0x20ffc4: 0x205 0x206 0x207 0x208 0x224
        //   group 14 = 0x20ffd4: 0x241
        //   group 15 = 0x20ffe4: 0x209 0x21f
        //   group 16 = 0x20fff4: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 17 = 0x210028: 0x220 0x221 0x222
        //   group 18 = 0x210038: 0x275 0x276
        //   group 19 = 0x2104f8: 0x265
        //   group 20 = 0x210578: 0x223
        constexpr uint8_t WE18[0x7d] = {1, 1, 0, 13, 13, 13, 13, 15, 6, 6, 12, 6, 6, 16, 16, 16,
                                       0, 1, 1, 1, 1, 1, 6, 0, 3, 4, 3, 3, 3, 15, 17, 17,
                                       17, 20, 13, 5, 16, 0, 0, 1, 1, 0, 3, 4, 3, 3, 0, 0,
                                       0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 14,
                                       1, 1, 1, 6, 6, 6, 3, 3, 0, 1, 3, 5, 3, 12, 8, 8,
                                       3, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 0, 0, 9, 0,
                                       0, 0, 10, 19, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0, 16, 16,
                                       16, 16, 16, 18, 18, 0, 7, 7, 0, 0, 0, 0, 2};
        constexpr Pick PWE18[21] = {
            {0x3F4u, 0x3F8u, 0x0u, 0x0u, 0u}, {0x3F4u, 0x3F8u, 0x0u, 0x0u, 0u}, {0x3F4u, 0x3F8u, 0x0u, 0x0u, 0u}, {0x13F8u, 0x13FCu, 0x0u, 0x0u, 0u},
            {0x1448u, 0x144Cu, 0x0u, 0x0u, 0u}, {0x1450u, 0x1454u, 0x0u, 0x0u, 0u}, {0xBCCu, 0xBD0u, 0x0u, 0x0u, 0u}, {0xBCCu, 0xBD4u, 0x0u, 0x0u, 0u},
            {0xBCCu, 0xBD0u, 0x0u, 0x0u, 0u}, {0x3038u, 0x303Cu, 0x0u, 0x0u, 0u}, {0x326Cu, 0x3270u, 0x0u, 0x0u, 0u}, {0x3D34u, 0x3D38u, 0x0u, 0x0u, 0u},
            {0xBCCu, 0xBD0u, 0x0u, 0x0u, 0u}, {0x1560u, 0x1564u, 0x0u, 0x0u, 0u}, {0x3A00u, 0x3A04u, 0x0u, 0x0u, 0u}, {0x3418u, 0x341Cu, 0x0u, 0x0u, 0u},
            {0xCF8u, 0xCFCu, 0xFBCu, 0x0u, 3u}, {0x1BC0u, 0x1BC4u, 0x0u, 0x0u, 0u}, {0x3F4u, 0x3F8u, 0x0u, 0x0u, 0u}, {0x3724u, 0x3728u, 0x0u, 0x0u, 1u},
            {0x2D38u, 0x2D3Cu, 0x0u, 0x0u, 0u}
        };
        // WE19: jump table 0x433620, emNo 0x205..0x279; out of range: group 0 (target 0x210114)
        //   group 0 = 0x210114: 0x212 0x213 0x214 0x215 0x216 0x217 0x219 0x227 0x228 0x229 0x22a 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x242 0x243 0x244 0x24a 0x24b 0x253 0x254 0x255 0x256 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x277
        //   group 1 = 0x210124: 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 2 = 0x210134: 0x20a 0x20b 0x20d 0x20e 0x218 0x245 0x246 0x247 0x278 0x279
        //   group 3 = 0x210144: 0x250 0x251
        //   group 4 = 0x210154: 0x260
        //   group 5 = 0x210164: 0x264
        //   group 6 = 0x210174: 0x26a
        //   group 7 = 0x210184: 0x20c 0x24f
        //   group 8 = 0x210194: 0x205 0x207
        //   group 9 = 0x2101a4: 0x224
        //   group 10 = 0x2101d0: 0x241
        //   group 11 = 0x2101fc: 0x206
        //   group 12 = 0x21020c: 0x208
        //   group 13 = 0x21021c: 0x209 0x21f
        //   group 14 = 0x21022c: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 15 = 0x21023c: 0x220 0x221 0x222
        //   group 16 = 0x21024c: 0x275 0x276
        //   group 17 = 0x2104f8: 0x265
        //   group 18 = 0x210578: 0x223
        constexpr uint8_t WE19[0x75] = {8, 11, 8, 12, 13, 2, 2, 7, 2, 2, 14, 14, 14, 0, 0, 0,
                                       0, 0, 0, 2, 0, 1, 1, 1, 1, 1, 13, 15, 15, 15, 18, 9,
                                       1, 14, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0,
                                       0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0,
                                       2, 2, 2, 1, 1, 0, 0, 1, 1, 1, 7, 3, 3, 1, 0, 0,
                                       0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5,
                                       17, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 14, 14, 14, 14, 14,
                                       16, 16, 0, 2, 2};
        constexpr Pick PWE19[19] = {
            {0x43Cu, 0x440u, 0x0u, 0x0u, 0u}, {0x1458u, 0x145Cu, 0x0u, 0x0u, 0u}, {0xBF8u, 0xBFCu, 0x0u, 0x0u, 0u}, {0xB84u, 0xB88u, 0x0u, 0x0u, 0u},
            {0x3038u, 0x303Cu, 0x0u, 0x0u, 0u}, {0x326Cu, 0x3270u, 0x0u, 0x0u, 0u}, {0x3D34u, 0x3D38u, 0x0u, 0x0u, 0u}, {0xB84u, 0xB88u, 0x0u, 0x0u, 0u},
            {0x17F8u, 0x17FCu, 0x0u, 0x0u, 0u}, {0x18DCu, 0x18E0u, 0x18E4u, 0x18E8u, 4u}, {0x3B1Cu, 0x3B20u, 0x3B24u, 0x3B28u, 4u}, {0x1890u, 0x1894u, 0x0u, 0x0u, 0u},
            {0x1EA0u, 0x1EA4u, 0x0u, 0x0u, 0u}, {0x3418u, 0x341Cu, 0x0u, 0x0u, 0u}, {0xF94u, 0xF98u, 0x0u, 0x0u, 0u}, {0x1BC0u, 0x1BC4u, 0x0u, 0x0u, 0u},
            {0x3F4u, 0x3F8u, 0x0u, 0x0u, 0u}, {0x3724u, 0x3728u, 0x0u, 0x0u, 1u}, {0x2D38u, 0x2D3Cu, 0x0u, 0x0u, 0u}
        };
        // WE4: jump table 0x433800, emNo 0x202..0x27e; out of range: group 0 (target 0x210288)
        //   group 0 = 0x210288: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x275 0x276 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x210298: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x242 0x243 0x244 0x24b 0x256 0x27e
        //   group 2 = 0x2102a8: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 3 = 0x2102b8: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 4 = 0x2102c8: 0x250 0x251
        //   group 5 = 0x2102d8: 0x260
        //   group 6 = 0x2102e8: 0x264
        //   group 7 = 0x2102f8: 0x26a
        //   group 8 = 0x210308: 0x205 0x206 0x207 0x208 0x224 0x241
        //   group 9 = 0x210318: 0x209 0x21f
        //   group 10 = 0x210328: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 11 = 0x210340: 0x220 0x221 0x222
        //   group 12 = 0x2104f8: 0x265
        //   group 13 = 0x210578: 0x223
        constexpr uint8_t WE4[0x7d] = {1, 1, 0, 8, 8, 8, 8, 9, 3, 3, 3, 3, 3, 10, 10, 10,
                                      0, 1, 2, 2, 1, 1, 3, 0, 2, 2, 2, 2, 2, 9, 11, 11,
                                      11, 13, 8, 2, 10, 0, 0, 1, 1, 0, 2, 2, 2, 2, 0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8,
                                      1, 1, 1, 3, 3, 3, 2, 2, 0, 1, 2, 2, 2, 3, 4, 4,
                                      2, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 0, 0, 5, 0,
                                      0, 0, 6, 12, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 10, 10,
                                      10, 10, 10, 0, 0, 0, 3, 3, 0, 0, 0, 0, 1};
        constexpr Pick PWE4[14] = {
            {0x40Cu, 0x410u, 0x0u, 0x0u, 0u}, {0x40Cu, 0x410u, 0x0u, 0x0u, 0u}, {0x1418u, 0x141Cu, 0x0u, 0x0u, 0u}, {0x40Cu, 0x410u, 0x0u, 0x0u, 0u},
            {0x18F0u, 0x18F4u, 0x0u, 0x0u, 0u}, {0x3038u, 0x303Cu, 0x0u, 0x0u, 0u}, {0x326Cu, 0x3270u, 0x0u, 0x0u, 0u}, {0x3D34u, 0x3D38u, 0x0u, 0x0u, 0u},
            {0x1800u, 0x1804u, 0x0u, 0x0u, 0u}, {0x3418u, 0x341Cu, 0x0u, 0x0u, 0u}, {0xFC4u, 0xFC8u, 0x0u, 0x0u, 5u}, {0x1BC0u, 0x1BC4u, 0x0u, 0x0u, 0u},
            {0x3724u, 0x3728u, 0x0u, 0x0u, 1u}, {0x2D38u, 0x2D3Cu, 0x0u, 0x0u, 0u}
        };
        // WE1: jump table 0x433a00, emNo 0x202..0x27e; out of range: group 0 (target 0x21037c)
        //   group 0 = 0x21037c: 0x204 0x212 0x214 0x215 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x275 0x276 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x21038c: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x242 0x243 0x24b 0x256 0x27e
        //   group 2 = 0x21039c: 0x244
        //   group 3 = 0x2103ac: 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 4 = 0x2103bc: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 5 = 0x2103cc: 0x250 0x251
        //   group 6 = 0x2103dc: 0x260
        //   group 7 = 0x2103ec: 0x264
        //   group 8 = 0x2103fc: 0x26a
        //   group 9 = 0x21040c: 0x205 0x206 0x207 0x208 0x224 0x241
        //   group 10 = 0x21041c: 0x209 0x21f
        //   group 11 = 0x21042c: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 12 = 0x21043c: 0x220 0x221 0x222
        //   group 13 = 0x2104f8: 0x265
        //   group 14 = 0x210578: 0x223
        constexpr uint8_t WE1[0x7d] = {1, 1, 0, 9, 9, 9, 9, 10, 4, 4, 4, 4, 4, 11, 11, 11,
                                      0, 1, 0, 0, 1, 1, 4, 0, 3, 3, 3, 3, 3, 10, 12, 12,
                                      12, 14, 9, 3, 11, 0, 0, 1, 1, 0, 3, 3, 3, 3, 0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9,
                                      1, 1, 2, 4, 4, 4, 3, 3, 0, 1, 3, 3, 3, 4, 5, 5,
                                      3, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0, 0, 0, 6, 0,
                                      0, 0, 7, 13, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 11, 11,
                                      11, 11, 11, 0, 0, 0, 4, 4, 0, 0, 0, 0, 1};
        constexpr Pick PWE1[15] = {
            {0x3FCu, 0x400u, 0x0u, 0x0u, 0u}, {0x3FCu, 0x400u, 0x0u, 0x0u, 0u}, {0x36F8u, 0x36FCu, 0x0u, 0x0u, 0u}, {0x1438u, 0x143Cu, 0x0u, 0x0u, 0u},
            {0xBD8u, 0xBDCu, 0x0u, 0x0u, 0u}, {0x18F0u, 0x18F4u, 0x0u, 0x0u, 0u}, {0x3038u, 0x303Cu, 0x0u, 0x0u, 0u}, {0x326Cu, 0x3270u, 0x0u, 0x0u, 0u},
            {0x3D34u, 0x3D38u, 0x0u, 0x0u, 0u}, {0x1810u, 0x1814u, 0x0u, 0x0u, 0u}, {0x1810u, 0x1814u, 0x0u, 0x0u, 0u}, {0xFACu, 0xFB0u, 0x0u, 0x0u, 0u},
            {0x1BC0u, 0x1BC4u, 0x0u, 0x0u, 0u}, {0x3724u, 0x3728u, 0x0u, 0x0u, 1u}, {0x2D38u, 0x2D3Cu, 0x0u, 0x0u, 0u}
        };
        // WE5: jump table 0x433c00, emNo 0x202..0x27e; out of range: group 0 (target 0x210478)
        //   group 0 = 0x210478: 0x204 0x212 0x214 0x215 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x275 0x276 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x210488: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x242 0x243 0x24b 0x256 0x27e
        //   group 2 = 0x210498: 0x244
        //   group 3 = 0x2104a8: 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 4 = 0x2104b8: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 5 = 0x2104c8: 0x250 0x251
        //   group 6 = 0x2104d8: 0x260
        //   group 7 = 0x2104e8: 0x264
        //   group 8 = 0x2104f8: 0x265
        //   group 9 = 0x210528: 0x26a
        //   group 10 = 0x210538: 0x205 0x206 0x207 0x208 0x224 0x241
        //   group 11 = 0x210548: 0x209 0x21f
        //   group 12 = 0x210558: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 13 = 0x210568: 0x220 0x221 0x222
        //   group 14 = 0x210578: 0x223
        constexpr uint8_t WE5[0x7d] = {1, 1, 0, 10, 10, 10, 10, 11, 4, 4, 4, 4, 4, 12, 12, 12,
                                      0, 1, 0, 0, 1, 1, 4, 0, 3, 3, 3, 3, 3, 11, 13, 13,
                                      13, 14, 10, 3, 12, 0, 0, 1, 1, 0, 3, 3, 3, 3, 0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10,
                                      1, 1, 2, 4, 4, 4, 3, 3, 0, 1, 3, 3, 3, 4, 5, 5,
                                      3, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0, 0, 0, 6, 0,
                                      0, 0, 7, 8, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 12, 12,
                                      12, 12, 12, 0, 0, 0, 4, 4, 0, 0, 0, 0, 1};
        constexpr Pick PWE5[15] = {
            {0x424u, 0x428u, 0x0u, 0x0u, 0u}, {0x424u, 0x428u, 0x0u, 0x0u, 0u}, {0x36F8u, 0x36FCu, 0x0u, 0x0u, 0u}, {0x1438u, 0x143Cu, 0x0u, 0x0u, 0u},
            {0xBD8u, 0xBDCu, 0x0u, 0x0u, 0u}, {0x18F0u, 0x18F4u, 0x0u, 0x0u, 0u}, {0x3038u, 0x303Cu, 0x0u, 0x0u, 0u}, {0x326Cu, 0x3270u, 0x0u, 0x0u, 0u},
            {0x3724u, 0x3728u, 0x0u, 0x0u, 1u}, {0x3D34u, 0x3D38u, 0x0u, 0x0u, 0u}, {0x1810u, 0x1814u, 0x0u, 0x0u, 0u}, {0x1810u, 0x1814u, 0x0u, 0x0u, 0u},
            {0xFD4u, 0xFD8u, 0x0u, 0x0u, 0u}, {0x1BC0u, 0x1BC4u, 0x0u, 0x0u, 0u}, {0x2D38u, 0x2D3Cu, 0x0u, 0x0u, 0u}
        };
        // WM0: jump table 0x433e70, emNo 0x202..0x27e; out of range: group 0 (target 0x210b04)
        //   group 0 = 0x210b04: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x275 0x276 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x210b14: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x242 0x243 0x244 0x24b 0x256 0x27e
        //   group 2 = 0x210b24: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 3 = 0x210b34: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 4 = 0x210b44: 0x250 0x251
        //   group 5 = 0x210b54: 0x260
        //   group 6 = 0x210b64: 0x264
        //   group 7 = 0x210b74: 0x26a
        //   group 8 = 0x210b84: 0x205 0x206 0x207 0x208 0x224 0x241
        //   group 9 = 0x210b94: 0x209 0x21f
        //   group 10 = 0x210ba4: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 11 = 0x210bb4: 0x220 0x221 0x222
        //   group 12 = 0x210d54: 0x265
        //   group 13 = 0x210dd4: 0x223
        constexpr uint8_t WM0[0x7d] = {1, 1, 0, 8, 8, 8, 8, 9, 3, 3, 3, 3, 3, 10, 10, 10,
                                      0, 1, 2, 2, 1, 1, 3, 0, 2, 2, 2, 2, 2, 9, 11, 11,
                                      11, 13, 8, 2, 10, 0, 0, 1, 1, 0, 2, 2, 2, 2, 0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8,
                                      1, 1, 1, 3, 3, 3, 2, 2, 0, 1, 2, 2, 2, 3, 4, 4,
                                      2, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 0, 0, 5, 0,
                                      0, 0, 6, 12, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 10, 10,
                                      10, 10, 10, 0, 0, 0, 3, 3, 0, 0, 0, 0, 1};
        constexpr Pick PWM0[14] = {
            {0x414u, 0x418u, 0x0u, 0x0u, 0u}, {0x7B4u, 0x7B8u, 0x0u, 0x0u, 0u}, {0x1420u, 0x1424u, 0x0u, 0x0u, 0u}, {0x414u, 0x418u, 0x0u, 0x0u, 0u},
            {0x18F0u, 0x18F4u, 0x0u, 0x0u, 0u}, {0x3038u, 0x303Cu, 0x0u, 0x0u, 0u}, {0x326Cu, 0x3270u, 0x0u, 0x0u, 0u}, {0x3D34u, 0x3D38u, 0x0u, 0x0u, 0u},
            {0x1808u, 0x180Cu, 0x0u, 0x0u, 0u}, {0x3418u, 0x341Cu, 0x0u, 0x0u, 0u}, {0xFCCu, 0xFD0u, 0x0u, 0x0u, 0u}, {0x1BC0u, 0x1BC4u, 0x0u, 0x0u, 0u},
            {0x3724u, 0x3728u, 0x0u, 0x0u, 1u}, {0x2D38u, 0x2D3Cu, 0x0u, 0x0u, 0u}
        };
        // WM1: jump table 0x434070, emNo 0x202..0x27e; out of range: group 0 (target 0x210bec)
        //   group 0 = 0x210bec: 0x204 0x212 0x214 0x215 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x275 0x276 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x210bfc: 0x202 0x203 0x213 0x216 0x217 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x229 0x22a 0x22c 0x22d 0x22e 0x22f 0x242 0x243 0x248 0x249 0x24b 0x24c 0x24d 0x24e 0x252 0x256 0x25a 0x27e
        //   group 2 = 0x210c0c: 0x244
        //   group 3 = 0x210c1c: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 4 = 0x210c2c: 0x250 0x251
        //   group 5 = 0x210c3c: 0x260
        //   group 6 = 0x210c4c: 0x264
        //   group 7 = 0x210c5c: 0x26a
        //   group 8 = 0x210c6c: 0x205 0x206 0x207 0x208 0x224 0x241
        //   group 9 = 0x210c7c: 0x209 0x21f
        //   group 10 = 0x210c8c: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 11 = 0x210c9c: 0x220 0x221 0x222
        //   group 12 = 0x210d54: 0x265
        //   group 13 = 0x210dd4: 0x223
        constexpr uint8_t WM1[0x7d] = {1, 1, 0, 8, 8, 8, 8, 9, 3, 3, 3, 3, 3, 10, 10, 10,
                                      0, 1, 0, 0, 1, 1, 3, 0, 1, 1, 1, 1, 1, 9, 11, 11,
                                      11, 13, 8, 1, 10, 0, 0, 1, 1, 0, 1, 1, 1, 1, 0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8,
                                      1, 1, 2, 3, 3, 3, 1, 1, 0, 1, 1, 1, 1, 3, 4, 4,
                                      1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 5, 0,
                                      0, 0, 6, 12, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 10, 10,
                                      10, 10, 10, 0, 0, 0, 3, 3, 0, 0, 0, 0, 1};
        constexpr Pick PWM1[14] = {
            {0x404u, 0x408u, 0x0u, 0x0u, 0u}, {0x404u, 0x408u, 0x0u, 0x0u, 0u}, {0x3700u, 0x3704u, 0x0u, 0x0u, 0u}, {0xBE0u, 0xBE4u, 0x0u, 0x0u, 0u},
            {0x18F0u, 0x18F4u, 0x0u, 0x0u, 0u}, {0x3038u, 0x303Cu, 0x0u, 0x0u, 0u}, {0x326Cu, 0x3270u, 0x0u, 0x0u, 0u}, {0x3D34u, 0x3D38u, 0x0u, 0x0u, 0u},
            {0x1818u, 0x181Cu, 0x0u, 0x0u, 0u}, {0x1818u, 0x181Cu, 0x0u, 0x0u, 0u}, {0xFB4u, 0xFB8u, 0x0u, 0x0u, 0u}, {0x1BC0u, 0x1BC4u, 0x0u, 0x0u, 0u},
            {0x3724u, 0x3728u, 0x0u, 0x0u, 1u}, {0x2D38u, 0x2D3Cu, 0x0u, 0x0u, 0u}
        };
        // WM5: jump table 0x434270, emNo 0x202..0x27e; out of range: group 0 (target 0x210cd4)
        //   group 0 = 0x210cd4: 0x204 0x212 0x214 0x215 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x275 0x276 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x210ce4: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x242 0x243 0x24b 0x256 0x27e
        //   group 2 = 0x210cf4: 0x244
        //   group 3 = 0x210d04: 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 4 = 0x210d14: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 5 = 0x210d24: 0x250 0x251
        //   group 6 = 0x210d34: 0x260
        //   group 7 = 0x210d44: 0x264
        //   group 8 = 0x210d54: 0x265
        //   group 9 = 0x210d84: 0x26a
        //   group 10 = 0x210d94: 0x205 0x206 0x207 0x208 0x224 0x241
        //   group 11 = 0x210da4: 0x209 0x21f
        //   group 12 = 0x210db4: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 13 = 0x210dc4: 0x220 0x221 0x222
        //   group 14 = 0x210dd4: 0x223
        constexpr uint8_t WM5[0x7d] = {1, 1, 0, 10, 10, 10, 10, 11, 4, 4, 4, 4, 4, 12, 12, 12,
                                      0, 1, 0, 0, 1, 1, 4, 0, 3, 3, 3, 3, 3, 11, 13, 13,
                                      13, 14, 10, 3, 12, 0, 0, 1, 1, 0, 3, 3, 3, 3, 0, 0,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10,
                                      1, 1, 2, 4, 4, 4, 3, 3, 0, 1, 3, 3, 3, 4, 5, 5,
                                      3, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0, 0, 0, 6, 0,
                                      0, 0, 7, 8, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 12, 12,
                                      12, 12, 12, 0, 0, 0, 4, 4, 0, 0, 0, 0, 1};
        constexpr Pick PWM5[15] = {
            {0x42Cu, 0x430u, 0x0u, 0x0u, 0u}, {0x7BCu, 0x7C0u, 0x0u, 0x0u, 0u}, {0x3700u, 0x3704u, 0x0u, 0x0u, 0u}, {0x1440u, 0x1444u, 0x0u, 0x0u, 0u},
            {0xBE0u, 0xBE4u, 0x0u, 0x0u, 0u}, {0x18F0u, 0x18F4u, 0x0u, 0x0u, 0u}, {0x3038u, 0x303Cu, 0x0u, 0x0u, 0u}, {0x326Cu, 0x3270u, 0x0u, 0x0u, 0u},
            {0x3724u, 0x3728u, 0x0u, 0x0u, 1u}, {0x3D34u, 0x3D38u, 0x0u, 0x0u, 0u}, {0x1818u, 0x181Cu, 0x0u, 0x0u, 0u}, {0x1818u, 0x181Cu, 0x0u, 0x0u, 0u},
            {0xFDCu, 0xFE0u, 0x0u, 0x0u, 0u}, {0x1BC0u, 0x1BC4u, 0x0u, 0x0u, 0u}, {0x2D38u, 0x2D3Cu, 0x0u, 0x0u, 0u}
        };
        // case 0: kind 0 / other, 0x18, 0x19, 4, 1, 5; case 2: kind 4 / other, 1, 5
        constexpr Walk kWalks[9] = {
            {WE0, 0x7Du, 0x202u, PWE0},  {WE18, 0x7Du, 0x202u, PWE18}, {WE19, 0x75u, 0x205u, PWE19},
            {WE4, 0x7Du, 0x202u, PWE4},  {WE1, 0x7Du, 0x202u, PWE1},   {WE5, 0x7Du, 0x202u, PWE5},
            {WM0, 0x7Du, 0x202u, PWM0},  {WM1, 0x7Du, 0x202u, PWM1},   {WM5, 0x7Du, 0x202u, PWM5}};
        // the start frame of kind 0x18 / 0x19 by (+0x640 & 7)
        constexpr float kStart18[8] = {7.0f, 6.0f, 5.0f, 4.0f, 3.0f, 2.0f, 1.0f, 0.0f};
        constexpr float kStart19[8] = {0.0f, 30.0f, 15.0f, 45.0f, 10.0f, 40.0f, 5.0f, 25.0f};

        template <class Env>
        struct F20FBB8 : Act<Env, 0x90u>
        {
            using B = Act<Env, 0x90u>;
            using B::B;

            static constexpr uint32_t kEnemies = 0x5864F0u; // D_005864F0: cEmManage's list
            static constexpr uint32_t kForward = 0x27EA50u; // ForwardAnimParamPairByIndex_27EA50(obj, 0)
            static constexpr uint32_t kNear = 0x2919F8u;    // cEmManage_ckEnemyActiveNear(list, pos, f12 radius)
            static constexpr uint32_t kEmNear = 0x291AC8u;  // cEmManage_ckEmNear(list, pos, self, f12 radius)
            static constexpr uint32_t kFace = 0x2A74E0u;    // func_002A74E0(self, Gene's pos, 1)
            static constexpr uint32_t kSees = 0x2A7CA0u;    // func_002A7CA0(self, self + 0x16A0): nonzero when it sees Gene
            static constexpr uint32_t kHome = 0x26F328u;    // func_0026F328(self)
            static constexpr uint32_t kClear = 0x2736F8u;   // cEm00_clearSetFlags(self)

            struct Motion
            {
                uint32_t a = 0u, b = 0u; // the records
                uint32_t kind = 0x4E2u;  // the render struct's kind (0x4E2: none) and number
                uint32_t no = 1u;
            };

            void orFlags(uint32_t bits) const
            {
                this->em().emFlags() = static_cast<int32_t>(static_cast<uint32_t>(this->em().emFlags()) | bits);
            }
            // D_007476B0 & 7 == the enemy's own slot (+0x17D0 & 7) [fr] km_fps60_think_*: at 60 FPS the update after the 30 FPS
            // frame's first never thinks (slot + 1 is never the slot), the first reads the 30 FPS frame count
            bool thinkNow()
            {
                const uint32_t slot = this->u32(0x17D0u);
                uint32_t clock = this->template mem<uint32_t>(0x7476B0u);
                if (rate::k() > 1u)
                    clock = this->held() ? slot + 1u : rate::frame30(this->env.ram);
                return (clock & 7u) == (slot & 7u);
            }
            // the pair of records for the enemy in one table
            Motion pick(const Walk &w, uint32_t raForward)
            {
                Motion m;
                const uint32_t index = static_cast<uint32_t>(this->em().emNo()) - w.first;
                const Pick &p = w.picks[index < w.count ? w.groups[index] : 0u];
                uint32_t a = p.a, b = p.b;
                switch (p.kind)
                {
                case 1:
                {
                    const uint32_t h = this->u32(0x744u);
                    m.a = this->record(a);
                    m.b = this->record(b);
                    if (h != 0u)
                        this->call(kForward, raForward, {word(h), word(0u)});
                    return m;
                }
                case 2:
                    if (static_cast<uint16_t>(this->template mem<uint16_t>(0x747A50u)) == 0x504u)
                    {
                        a = p.a2;
                        b = p.b2;
                    }
                    break;
                case 3:
                    if ((static_cast<uint32_t>(this->em().flags1644()) & 0x200000u) != 0u)
                    {
                        m.b = this->record(p.a2);
                        m.a = m.b;
                        return m;
                    }
                    break;
                case 4:
                {
                    const uint32_t t = this->irand(p.a == 0x18DCu ? 0x2101ACu : 0x2101D8u); // enemy 0x224 / 0x241
                    if ((t & 1u) == 0u)
                    {
                        a = p.a2;
                        b = p.b2;
                    }
                    break;
                }
                case 5:
                    m.kind = 0x58u;
                    m.no = 0x47u;
                    break;
                default:
                    break;
                }
                m.a = this->record(a);
                m.b = this->record(b);
                return m;
            }
            // x = x * keep + home * share on pos.x and pos.z [fr] km_rate_em_keep_f3f2: the 0.995 becomes its root and the 0.005 the rest of 1
            void pullHome()
            {
                float keep = bitsToFloat(0x3F7EB852u), share = bitsToFloat(0x3BA3D70Au);
                if (rate::k() > 1u)
                {
                    keep = rate::root(keep);
                    share = 1.0f - keep;
                }
                const uint32_t pos = this->em().pos();
                const float x = this->template mem<float>(pos);
                const float homeX = this->f32(0x5C0u);
                this->template mem<float>(pos) = fadd(fmul(x, keep), fmul(homeX, share));
                const uint32_t pos2 = this->em().pos();
                const float z = this->template mem<float>(pos2 + 8u);
                const float homeZ = this->f32(0x5C8u);
                this->template mem<float>(pos2 + 8u) = fadd(fmul(z, keep), fmul(homeZ, share));
            }
            // After a motion ends: a coin flip (and no slide, no stun) goes to action 0x6B, otherwise the next action is picked
            void endAction(uint32_t raRand, uint32_t raRecover)
            {
                if ((this->irand(raRand) & 1u) != 0u && fle(this->em().slideTime(), 0.0f) && static_cast<int32_t>(this->u32(0x16ECu)) <= 0)
                {
                    this->em().mode() = 0u;
                    this->em().phase() = 0x6Bu;
                    this->em().step() = 0u;
                    this->em().stepArg() = 0u;
                    return;
                }
                this->recover(raRecover);
            }

            void run()
            {
                const uint32_t old = static_cast<uint32_t>(this->em().emFlags());
                const uint32_t now = old | 0x400u;
                this->em().emFlags() = static_cast<int32_t>(now);
                const uint32_t step = this->em().step();
                if (step == 1u)
                    return stepOne();
                if (step == 0u)
                {
                    stepZero();
                    return stepOne();
                }
                if (step == 2u)
                {
                    stepTwo(old, now);
                    return stepThree();
                }
                if (step == 3u)
                    return stepThree();
            }

            void stepZero()
            {
                const uint32_t blend = this->blend(0x20FC44u);
                this->orFlags(0x8000u);
                const uint32_t kind = this->u8(0x1650u);
                const uint32_t group = kind < 0x1Au ? WS0[kind] : 0u;
                float start = 0.0f;
                if (group == 1u)
                    start = kStart18[this->u16(0x640u) & 7u];
                else if (group == 2u)
                    start = kStart19[this->u16(0x640u) & 7u];
                Motion m = pick(kWalks[group], 0x210520u);
                if (this->u32(0x6ECu) != 0u)
                {
                    this->em().stepArg() = 0u;
                    if (this->u8(0x1650u) == 9u)
                    {
                        m.a = this->record(0x490u);
                        m.b = this->record(0x494u);
                    }
                    else
                    {
                        m.a = this->record(0x44Cu);
                        m.b = this->record(0x450u);
                    }
                }
                this->startMotion(0x2105E8u, m.a, m.b, 0u, start, blend);
                if (m.kind != 0x4E2u)
                    this->five(kRender, 0x21060Cu, m.kind, m.no, 0u, 2u, 0u);
                const uint32_t dst = this->self + 0x5C0u;
                const uint32_t src = this->em().pos();
                if (dst != src)
                {
                    const uint32_t x = this->template mem<uint32_t>(src);
                    this->template mem<uint32_t>(dst) = x;
                    const uint32_t y = this->template mem<uint32_t>(src + 4u);
                    this->template mem<uint32_t>(dst + 4u) = y;
                    const uint32_t z = this->template mem<uint32_t>(src + 8u);
                    this->template mem<uint32_t>(dst + 8u) = z;
                }
                this->em().timerA() = 0x1E;
                this->nextStepInto(); // [fr]
            }

            void stepOne()
            {
                bool flag6 = false;
                if (this->u8(0x1650u) == 5u)
                    this->orFlags(0x20000u);
                if ((static_cast<uint32_t>(this->em().flags1644()) & 0x100000u) != 0u)
                    this->orFlags(0x10000u);
                if (flt(0.0f, this->f32(0x24Cu)))
                {
                    this->moveMotion(0x2106B4u);
                    this->nullSpeeds(0x2106C0u, 0x2106CCu);
                    this->pullHome();
                }
                if (this->thinkNow() && flt(this->em().playerDist(), 64.0f)) // [fr] km_fps60_think_v1_a0
                    this->call(kHome, 0x210768u, {this->s()});
                const uint32_t flags = static_cast<uint32_t>(this->em().flags1644());
                if ((flags & 0x10008000u) != 0u)
                {
                    if ((flags & 0x10000000u) != 0u)
                    {
                        this->call(kSetActive, 0x21079Cu, {word(kSolidManage), this->s(), word(0u)});
                        this->orFlags(0x1000u);
                    }
                    if (this->u32(0x16ECu) != 0u)
                    {
                        if (this->u8(0x1650u) == 9u)
                            this->em().step() = 2u;
                        if ((static_cast<uint32_t>(this->em().flags1644()) & 0x8000u) != 0u)
                            this->em().step() = 2u;
                    }
                }
                else
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s2_5f0
                    if (left != 0u)
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                    else if ((static_cast<uint32_t>(this->em().emFlags()) & 0x200000u) != 0u)
                    {
                        if (flt(this->em().playerDist(), 64.0f))
                        {
                            if (this->thinkNow()) // [fr] km_fps60_think_v0_v1
                            {
                                this->em().emFlags2() = this->em().emFlags2() & 0xF7FFFFFFu;
                                const uint32_t gene = this->playerPos(0x21084Cu);
                                this->call(kFace, 0x21085Cu, {this->s(), word(gene), word(1u)});
                                if (this->call(kSees, 0x210868u, {this->s(), word(this->self + 0x16A0u)}) != 0u)
                                    this->em().emFlags2() = this->em().emFlags2() | 0x8000000u;
                                if (flt(this->f32(0x510u), 8.0f))
                                    this->em().step() = 2u;
                            }
                        }
                        if (flt(this->em().playerDist(), 9.0f))
                            this->em().step() = 2u;
                    }
                    if ((static_cast<uint32_t>(this->em().emFlags()) & 0x200000u) != 0u)
                    {
                        if (this->thinkNow()) // [fr] km_fps60_think_v0_v1
                        {
                            const uint32_t pos = this->em().pos();
                            if (this->call(kNear, 0x21090Cu, {word(kEnemies), word(pos)}, {4.0f}) != 0u)
                                this->em().step() = 2u;
                            const uint32_t pos2 = this->em().pos();
                            if (this->call(kEmNear, 0x210930u, {word(kEnemies), word(pos2), this->s()}, {3.0f}) != 0u)
                                this->em().step() = 2u;
                        }
                    }
                    if (this->u32(0x16ECu) != 0u)
                        this->em().step() = 2u;
                }
                if ((static_cast<uint32_t>(this->em().emFlags()) & 0x20000000u) != 0u)
                {
                    flag6 = true;
                    this->em().step() = 2u;
                }
                if (flt(0.0f, this->em().slideTime()))
                    this->em().step() = 2u;
                if (this->em().step() != 2u)
                    return;
                this->call(kClear, 0x2109A0u, {this->s()});
                const uint32_t kind = this->u8(0x1650u);
                const uint32_t group = kind < 0x1Au ? WS1[kind] : 0u;
                if (group == 0u)
                    endAction(0x2109D0u, 0x210A50u);
                else if (group == 1u)
                {
                    if (flag6)
                    {
                        if (this->u32(0x6ECu) != 0u)
                        {
                            this->em().stepArg() = 1u;
                            this->em().phase() = 0x47u;
                        }
                        else
                        {
                            this->em().stepArg() = 0u;
                            this->em().phase() = 0x15u;
                        }
                        this->em().step() = 0u;
                        this->em().mode() = 0u;
                    }
                    else
                        this->recover(0x210A50u);
                }
            }

            void stepTwo(uint32_t old, uint32_t now)
            {
                if ((now & 0x20000000u) == 0u && !flt(0.0f, this->em().slideTime()))
                    this->em().emFlags() = static_cast<int32_t>(old | 0x402u);
                this->em().emFlags() = static_cast<int32_t>(static_cast<uint32_t>(this->em().emFlags()) & 0xFFFF7FFFu);
                const uint32_t blend = this->blend(0x210AA0u);
                const uint32_t kind = this->u8(0x1650u);
                const Motion m = pick(kWalks[kind == 1u ? 7u : kind == 5u ? 8u : 6u], 0x210D7Cu);
                this->startMotion(0x210E08u, m.a, m.b, 10u, 0.0f, blend);
                this->nextStepInto(); // [fr]
            }

            void stepThree()
            {
                if (this->u8(0x1650u) == 5u)
                    this->orFlags(0x20000u);
                if (this->moveMotion(0x210E38u))
                    endAction(0x210E48u, 0x210E98u);
                this->nullSpeeds(0x210EACu, 0x210EB8u);
            }
        };
    }

    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // A handler that returns nothing
        template <class Env, template <class> class Fn>
        bool act(Env &env, R5900Context *ctx)
        {
            Fn<Env> h(env, ctx);
            if (!h.begin())
                return false;
            h.run();
            return h.leave();
        }
        // A handler that returns a value (v0)
        template <class Env, template <class> class Fn>
        bool actValue(Env &env, R5900Context *ctx)
        {
            Fn<Env> h(env, ctx);
            if (!h.begin())
                return false;
            ee::setS32(ctx, ee::v0, static_cast<uint32_t>(h.run()));
            return h.leave();
        }
        template <template <class> class Fn>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(
                handlerNative(name, address, size, "em_acts", true, &guest::onFiber<&act<RealEnv, Fn>>, &act<ShadowEnv, Fn>));
        }
        template <template <class> class Fn>
        void addValue(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::NativeFunction fn =
                handlerNative(name, address, size, "em_acts", true, &guest::onFiber<&actValue<RealEnv, Fn>>, &actValue<ShadowEnv, Fn>);
            fn.returns = kamite::native::NativeFunction::kReturnsV0;
            kamite::native::registerFunction(fn);
        }
        // A leaf with no loop: no fiber, sp isn't moved.
        void addLeaf(const char *name, uint32_t address, uint32_t size, bool (*real)(RealEnv &, R5900Context *),
                     bool (*shadow)(ShadowEnv &, R5900Context *))
        {
            kamite::native::NativeFunction fn = handlerNative(name, address, size, "em_acts", true, real, shadow);
            fn.flags = kamite::native::NativeFunction::kRenderPath;
            kamite::native::registerFunction(fn);
        }
    }

    // Family "em_acts" (KAMITE_NATIVE_OFF=em_acts: the recompiled functions with their hooks).
    void registerBigANatives()
    {
        add<TextureHide>("cEm00_stepTextureHide", 0x273F98u, 0x80u);
        addValue<FadeIn>("cEm00_stepFadeIn", 0x26EA50u, 0xB0u);
        add<F26A200>("func_0026A200", 0x26A200u, 0x138u);
        addLeaf("func_0026A3D8", 0x26A3D8u, 0x180u, &hitTwist<RealEnv>, &hitTwist<ShadowEnv>);
        add<F26BBD0>("func_0026BBD0", 0x26BBD0u, 0x200u);
        add<F2705D8>("func_002705D8", 0x2705D8u, 0x6A0u);
        add<F232500>("func_00232500", 0x232500u, 0xD48u);
        add<F214DE0>("func_00214DE0", 0x214DE0u, 0xF60u);
        add<F22FAE0>("func_0022FAE0", 0x22FAE0u, 0x1440u);
        add<F24DA80>("func_0024DA80", 0x24DA80u, 0x15D0u);
        add<F24C3C8>("func_0024C3C8", 0x24C3C8u, 0x16B8u);
        add<F20FBB8>("func_0020FBB8", 0x20FBB8u, 0x1330u);
    }
}
