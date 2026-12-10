// The hit reactions' handlers left, native (family "em_hits_f"). The decomp has not matched any of them; they are written from the
// disassembly. Each is a step machine on the step byte (+0x2F6), one update a call: an even step starts a motion and falls into
// the odd one that plays it (the jump table's entry is the step's label, so the start runs on into its play).
//   func_0024A0B0  mode 1 phase: a short slide away from Gene, the motion, back to mode 0
//   func_0024F638, func_002508D8, func_00253048, func_00256898, func_00259548: see each
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they are what the fps60 hooks
// of the recompiled functions did (recomp/kamite.toml): the step stores the step hold reads (stepInto), the countdowns that step
// once a 30 FPS frame, the rates.

#include "kamite/enemy_view.h"
#include "kamite/game/enemies/enemy_handler.h"

#include <bit>

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The decomp's callees (names and addresses).
        namespace C
        {
            constexpr uint32_t Getplayer = 0x2DB6B0u;
            constexpr uint32_t Obj0000_Get_Byte_17C3 = 0x276468u; // the blend frames of the next motion (a short)
            constexpr uint32_t ForwardAnimParamPairByIndex = 0x27EA50u;
            constexpr uint32_t sceVu0ApplyMatrix = 0x30A2B0u;
            constexpr uint32_t ChkLine = 0x131E10u;
            constexpr uint32_t MtxInitRotY = 0x147988u;
            constexpr uint32_t fRand1_1 = 0x31D020u; // a float in f0
            constexpr uint32_t StoreMotionParamsBoth = 0x2609A8u;
            constexpr uint32_t func_002705D8 = 0x2705D8u;
            constexpr uint32_t SetActive = 0x1351D8u; // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
            constexpr uint32_t func_00260B30 = 0x260B30u;
            constexpr uint32_t capVu0Atan2 = 0x1F8180u;
            constexpr uint32_t Turn_dest = 0x2DA038u;
            constexpr uint32_t Adjust_theta = 0x1F7D48u;
            constexpr uint32_t cCoreSave_getGameLevel = 0x1FA010u;
            constexpr uint32_t func_00274FE8 = 0x274FE8u;
            constexpr uint32_t CheckSlots = 0x262A10u; // CheckSlotsShort2FEAndSetByte1864_262A10(self)
            constexpr uint32_t InitRenderStruct = 0x2A8608u;
            constexpr uint32_t cEmManage_CkPlSorry = 0x293120u;
            constexpr uint32_t cEmManage_CkPlCatched = 0x293100u;
            constexpr uint32_t capVu0MagnitudeSqXZ = 0x1F7EB0u;
            constexpr uint32_t func_00262750 = 0x262750u;
            constexpr uint32_t SetEffect = 0x306528u;
            constexpr uint32_t func_0027DD10 = 0x27DD10u;
            constexpr uint32_t func_00275888 = 0x275888u;
            constexpr uint32_t Obj293_OrByte_5A3 = 0x293718u;
            constexpr uint32_t Obj293_ClearBytes_5A0_5A3 = 0x293728u;
            constexpr uint32_t Obj293_OrByte_5A4 = 0x293738u;
            constexpr uint32_t SetMotionStep = 0x158288u;
            constexpr uint32_t Turn_dest_dir = 0x2DA1F8u;
            constexpr uint32_t func_0026F120 = 0x26F120u;
            constexpr uint32_t func_00270C78 = 0x270C78u;
            constexpr uint32_t cGameObj_startPhase3 = 0x2812A8u;         // (sub0, 0, a)
            constexpr uint32_t func_002831C8 = 0x2831C8u;                // (sub1, 0, a)
            constexpr uint32_t ClearBytes2F4To2F7 = 0x283170u;           // (sub2)
            constexpr uint32_t CopyVec3ToField30 = 0x147C40u;            // (matrix, position pointer)
            constexpr uint32_t cVec_length = 0x101E28u;
            constexpr uint32_t func_0026DB00 = 0x26DB00u;
            constexpr uint32_t func_002740D8 = 0x2740D8u;
            constexpr uint32_t func_0025FE30 = 0x25FE30u; // (self, 0x1000000, 0)
            constexpr uint32_t ReleaseField6EC = 0x26B1E8u; // ReleaseField6ECByTag564_26B1E8(self)
            constexpr uint32_t func_0027DCB8 = 0x27DCB8u;   // Obj0000_Set_Bytes_2F4_2F7_2F5_2F6_27DCB8(sub, n)
            constexpr uint32_t cEmManage_Test = 0x292F18u;  // func_00292F18(&D_005864F0)
            constexpr uint32_t SetEffectPos = 0x306838u;    // SetEffectPos(0, id, 0, &pos, f12 scale, -1)
            constexpr uint32_t SetTgtTurn = 0x2A7498u;
            constexpr uint32_t func_00273D30 = 0x273D30u;   // the death count (self)
            constexpr uint32_t func_00273630 = 0x273630u;   // the body gone (self)
            constexpr uint32_t cEmBase_checkDeadFlag = 0x28FB38u;
            constexpr uint32_t cCoreSave_addKillEmNum = 0x1FBE40u;
            constexpr uint32_t func_0028FB08 = 0x28FB08u;
            constexpr uint32_t func_001329C0 = 0x1329C0u;   // the floor under a point (self, point, normal, &hit, f12 reach)
            constexpr uint32_t func_0026F1D8 = 0x26F1D8u;
            constexpr uint32_t func_00274E98 = 0x274E98u;   // cEm00_startHitUnitAim(self)
            constexpr uint32_t func_00271EB0 = 0x271EB0u;   // the knock-backs' wall test (self)
            constexpr uint32_t func_0027DB20 = 0x27DB20u;   // (sub, n)
            constexpr uint32_t func_002717D0 = 0x2717D0u;   // (self)
            constexpr uint32_t func_0027DB50 = 0x27DB50u;   // (sub, n)
            constexpr uint32_t func_00306200 = 0x306200u;   // (self, 1, 2)
            constexpr uint32_t func_001CF4A8 = 0x1CF4A8u;   // (the held thing)
            constexpr uint32_t func_00292E80 = 0x292E80u;   // cEmManage_setBigHitEff(&D_005864F0)
        } // namespace C

        constexpr uint32_t kSolids = 0x462FC0u; // the collision solid manager
        constexpr uint32_t kCoreSave = 0x569B70u; // D_00569B70
        constexpr uint32_t kEmManage = 0x5864F0u; // the enemy manager
        constexpr float kPi = std::bit_cast<float>(0x40490FDBu);
        constexpr float kPi16 = std::bit_cast<float>(0x3E490FDBu);       // pi / 16
        constexpr float kPi32 = std::bit_cast<float>(0x3DC90FDBu);       // pi / 32
        constexpr float kSixthPi = std::bit_cast<float>(0x3F060A92u);    // pi / 6

        template <class Env, uint32_t Frame>
        struct Step : Enemy<Env>
        {
            using E = Enemy<Env>;
            Step(Env &e, R5900Context *c) : E(e, c, Frame) {}

            bool begin() { return this->enter(view::cEm00Layout::size, Frame); }

            // cEm00's fields, raw (the decomp's names where it has them)
            view::Field<Env, uint8_t> u8(uint32_t offset) const { return this->template field<uint8_t>(offset); }
            view::Field<Env, uint16_t> u16(uint32_t offset) const { return this->template field<uint16_t>(offset); }
            view::Field<Env, int32_t> i32(uint32_t offset) const { return this->template field<int32_t>(offset); }
            view::Field<Env, uint32_t> u32(uint32_t offset) const { return this->template field<uint32_t>(offset); }
            view::Field<Env, float> f32(uint32_t offset) const { return this->template field<float>(offset); }
            view::Field<Env, uint8_t> step() const { return u8(0x2F6u); }
            view::Field<Env, int32_t> emFlags() const { return i32(0x16D0u); }
            view::Field<Env, uint16_t> seqFlags() const { return u16(0x3ACu); }
            template <class T>
            view::Field<Env, T> mem(uint32_t address) const { return this->E::template mem<T>(address); }
            template <class T>
            view::Field<Env, T> local(uint32_t offset) const { return this->E::template local<T>(offset); }
            uint32_t spAt(uint32_t offset) const { return this->localAddress(offset); }

            void orFlags(uint32_t bits) const { emFlags() = static_cast<int32_t>(static_cast<uint32_t>(emFlags()) | bits); }

            float callF(uint32_t target, uint32_t ra, std::initializer_list<Arg> args, std::initializer_list<float> floats)
            {
                this->call(target, ra, args, floats);
                return this->f0();
            }

            uint32_t blend(uint32_t ra) { return this->call(C::Obj0000_Get_Byte_17C3, ra, {this->s()}) & 0xFFFFu; }
            void recover(uint32_t ra) { this->call(C::func_002705D8, ra, {this->s()}); }
            void solidsOff(uint32_t ra) { this->call(C::SetActive, ra, {word(kSolids), this->s(), word(0u)}); }
            // Getplayer(), then its position pointer
            uint32_t player(uint32_t ra) { return this->call(C::Getplayer, ra, {}); }
            uint32_t playerPos(uint32_t ra)
            {
                const uint32_t gene = player(ra);
                return static_cast<uint32_t>(mem<uint32_t>(gene + 0xF0u));
            }
            // The enemies' speed rate read as a state (km_fps60_em_rate_f0_*): x k for an enemy in cEmManage's list [fr]
            bool listed(uint32_t obj) const
            {
                uint32_t slot = this->template mem<uint32_t>(kEmManage + 0x500u);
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
                return rate::k() > 1u && listed(this->self) ? rate * rate::updates() : rate;
            }
            // [fr] km_fps60_em_rate_f0_s2's leave: a listed enemy at k > 1 leaves its step on the 30 FPS frame's last update
            bool lastUpdateOf() const
            {
                return rate::k() == 1u || !listed(this->self) || rate::subStepAt(frameCounter(this->env)) + 1u == rate::k();
            }
            // vy = after [fr] km_fps60_air_step_f0_*: at k > 1 the y step is corrected to the 30 FPS arc
            void storeVy(float after) const
            {
                if (rate::k() == 1u)
                {
                    f32(0x5C4u) = after;
                    return;
                }
                const float before = f32(0x5C4u);
                const float rate = f32(0x5A8u);
                f32(0x5C4u) = after;
                const uint32_t pos = u32(0xF0u);
                if (pos == 0u)
                    return;
                float y = this->template mem<float>(pos + 4u);
                y += (before - after) * rate * (rate::updates() - 1.0f) * 0.5f; // x (k - 1) / 2
                this->template mem<float>(pos + 4u) = y;
            }

            // ---- vectors (VU0), in memory ----
            static __m128 xyzMask() { return _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)); }
            // dst = (a - b).xyz, a's w (vsub.xyz)
            void subXyz(uint32_t dst, uint32_t a, uint32_t b) const
            {
                const __m128 x = this->loadVec(a), y = this->loadVec(b);
                this->storeVec(dst, PS2_VBLEND(x, PS2_VSUB(x, y), xyzMask()));
            }
            // v.xyz = v.xyz x k, w kept (vmulx.xyz)
            void scaleXyz(uint32_t v, float k) const
            {
                const __m128 x = this->loadVec(v);
                this->storeVec(v, PS2_VBLEND(x, PS2_VMUL(x, _mm_set1_ps(k)), xyzMask()));
            }
            // the whole quadword (lqc2 / sqc2)
            void copy16(uint32_t to, uint32_t from) const { this->storeVec(to, this->loadVec(from)); }
            // the three words x, y, z of a vector copied as they are (cVec_copy3: nothing when it is the same vector)
            void copy3(uint32_t to, uint32_t from) const
            {
                if (to == from)
                    return;
                for (uint32_t i = 0; i < 12u; i += 4u)
                    mem<uint32_t>(to + i) = static_cast<uint32_t>(mem<uint32_t>(from + i));
            }
            // dst.xyz = (a x b).xyz, a's w (vmul.xyz)
            void mulXyz(uint32_t dst, uint32_t a, uint32_t b) const
            {
                const __m128 x = this->loadVec(a), y = this->loadVec(b);
                this->storeVec(dst, PS2_VBLEND(x, PS2_VMUL(x, y), xyzMask()));
            }
            // sceVu0ApplyMatrix(dst, matrix, src)
            void apply(uint32_t ra, uint32_t dst, uint32_t matrix, uint32_t src)
            {
                this->call(C::sceVu0ApplyMatrix, ra, {word(dst), word(matrix), word(src)});
            }
        };

        // ================================================================================================================
        // func_0024A0B0: step 0 starts the motion (pack records 0x3D70 / 0x3D74) and the sub-objects' phases, and throws the
        // enemy off Gene along the line between them (a speed in +0x580, 5 at most); step 1 slides on it and plays the motion
        // until its end (mode 0 phase 0xA5)
        // ================================================================================================================
        template <class Env>
        struct S24A0B0 : Step<Env, 0xD0u>
        {
            using B = Step<Env, 0xD0u>;
            using B::B;

            // sp locals: the matrix 0x00, the offset 0x40, the line 0x50, copies 0x60 / 0x70 / 0x80
            static constexpr uint32_t kOffset = 0x40u, kLine = 0x50u, kCopyA = 0x60u, kCopyB = 0x70u, kCopyC = 0x80u;

            // the sub-objects' calls at the start: (sub0, 0, a), (sub1, 0, a), (sub2); `a` = 1 at game level 5
            void subs(uint32_t raSub0, uint32_t raSub1, uint32_t raSub2, uint32_t a)
            {
                const uint32_t sub0 = this->u32(0x748u);
                if (sub0 != 0u)
                    this->call(C::cGameObj_startPhase3, raSub0, {word(sub0), word(0u), word(a)});
                const uint32_t sub1 = this->u32(0x74Cu);
                if (sub1 != 0u)
                    this->call(C::func_002831C8, raSub1, {word(sub1), word(0u), word(a)});
                const uint32_t sub2 = this->u32(0x750u);
                if (sub2 != 0u)
                    this->call(C::ClearBytes2F4To2F7, raSub2, {word(sub2)});
            }

            void start()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t b = this->blend(0x24A10Cu);
                const uint32_t first = this->record(0x3D70u), second = this->record(0x3D74u);
                this->startMotion(0x24A138u, first, second, 0xAu, 0.0f, b);
                if (this->call(C::cCoreSave_getGameLevel, 0x24A144u, {word(kCoreSave)}) == 5u)
                    subs(0x24A160u, 0x24A174u, 0x24A188u, 1u);
                else
                    subs(0x24A1A0u, 0x24A1B4u, 0x24A1C8u, 0u);
                // the offset (-0.0001..., 0, 0.9753...) x the scale, turned by the enemy's yaw, as the vector from there to Gene
                this->template local<float>(kOffset) = bitsToFloat(0xBDB923A3u);
                this->template local<float>(kOffset + 8u) = bitsToFloat(0x3F79B3D0u);
                this->template local<uint32_t>(kOffset + 4u) = 0u;
                this->mulXyz(this->spAt(kOffset), this->spAt(kOffset), this->self + 0x110u);
                const float yaw = this->f32(0x104u);
                this->call(C::MtxInitRotY, 0x24A20Cu, {word(this->spAt(0u))}, {yaw});
                const uint32_t pos = this->u32(0xF0u);
                this->call(C::CopyVec3ToField30, 0x24A218u, {word(this->spAt(0u)), word(pos)});
                this->apply(0x24A228u, this->spAt(kOffset), this->spAt(0u), this->spAt(kOffset));
                const uint32_t gene = this->player(0x24A230u);
                const uint32_t genePos = static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u));
                this->subXyz(this->spAt(kCopyB), genePos, this->spAt(kOffset));
                this->copy16(this->spAt(kCopyA), this->spAt(kCopyB));
                // the flat line (x, 0, z) and its length, at most 5
                const float x = this->template local<float>(kCopyA);
                const float z = this->template local<float>(kCopyA + 8u);
                this->template local<float>(kLine) = x;
                this->template local<float>(kLine + 8u) = z;
                this->template local<uint32_t>(kLine + 4u) = 0u;
                float reach = ps2FpuSqrt(this->ctx->fcr31, fadd(fmul(x, x), fmul(z, z)));
                if (flt(5.0f, reach))
                    reach = 5.0f;
                this->setLocalVec(kCopyB, 0.0f, 0.0f, 0.0f, 1.0f);
                const float length = this->callF(C::cVec_length, 0x24A2ACu, {word(this->spAt(kLine))}, {});
                if (flt(0.0f, length))
                {
                    const float inverse = ps2FpuDivide(this->ctx->fcr31, 1.0f, length);
                    const float lx = this->template local<float>(kLine);
                    const float ly = this->template local<float>(kLine + 4u);
                    const float lz = this->template local<float>(kLine + 8u);
                    this->template local<float>(kCopyB + 12u) = this->template local<float>(kLine + 12u);
                    this->template local<float>(kCopyB + 8u) = fmul(lz, inverse);
                    this->template local<float>(kCopyB) = fmul(lx, inverse);
                    this->template local<float>(kCopyB + 4u) = fmul(ly, inverse);
                }
                this->copy16(this->spAt(kCopyA), this->spAt(kCopyB));
                for (const uint32_t o : {0u, 4u, 8u})
                    this->template local<float>(kLine + o) = this->template local<float>(kCopyA + o);
                this->scaleXyz(this->spAt(kLine), reach);
                this->copy3(this->self + 0x580u, this->spAt(kLine));
                this->nextStepInto(); // [fr]
            }

            // the slide: a tenth of the speed x the speed rate a step, off the speed and onto the position
            void slide()
            {
                this->copy16(this->spAt(kCopyC), this->self + 0x580u);
                this->scaleXyz(this->spAt(kCopyC), bitsToFloat(0x3DCCCCCDu));
                this->copy16(this->spAt(kCopyB), this->spAt(kCopyC));
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kCopyC), this->spAt(kCopyB));
                this->scaleXyz(this->spAt(kCopyC), rate);
                this->copy16(this->spAt(kCopyA), this->spAt(kCopyC));
                for (const uint32_t o : {0u, 4u, 8u})
                    this->template local<float>(kLine + o) = this->template local<float>(kCopyA + o);
                this->subXyz(this->self + 0x580u, this->self + 0x580u, this->spAt(kLine));
                this->addXyz(this->u32(0xF0u), this->spAt(kLine));
                float away = 150.0f;
                switch (this->call(C::cCoreSave_getGameLevel, 0x24A418u, {word(kCoreSave)}))
                {
                case 2u:
                    away = 120.0f;
                    break;
                case 3u:
                case 4u:
                    away = 90.0f;
                    break;
                case 5u:
                    away = 60.0f;
                    break;
                default:
                    break;
                }
                this->f32(0x176Cu) = away;
                if (this->moveMotion(0x24A498u))
                {
                    this->orFlags(0x1000000u);
                    this->u8(0x2F4u) = uint8_t{0};
                    this->u8(0x2F5u) = uint8_t{0xA5};
                    this->u8(0x2F6u) = uint8_t{0};
                    this->u8(0x2F7u) = uint8_t{0};
                }
                this->nullSpeeds(0x24A4D4u, 0x24A4E0u);
            }

            void run()
            {
                this->setLocalVec(kOffset, 0.0f, 0.0f, 0.0f, 1.0f); // VU0_SQC2_VF0
                this->setLocalVec(kLine, 0.0f, 0.0f, 0.0f, 1.0f);
                this->orFlags(0x30400u);
                const uint32_t step = this->step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                    slide();
                if ((static_cast<uint32_t>(this->seqFlags()) & 1u) != 0u)
                    this->call(C::func_0026DB00, 0x24A4FCu, {this->s(), word(0u), word(0u)});
            }
        };

        // ================================================================================================================
        // func_00259548: a flattened enemy (mode 1, the crush): step 0 picks the motion by kind and starts it, 1 squashes
        // (the height scale +0x114 down to 0.3) until the motion ends, 2 / 3 hold 75 frames; then back to mode 2
        // ================================================================================================================
        // kRecords: jump table 0x442e30, emNo 0x205..0x279; out of range: group 0
        constexpr uint8_t kRecords[0x75] = {7, 7, 7, 7, 8, 2, 2, 2, 2, 2, 9, 9, 9, 0, 0, 0, 0, 0, 0, 2, 0, 11, 11, 11, 11, 11, 8, 1, 1, 1, 10, 7, 11, 9, 0, 0, 0, 0, 0, 11, 11, 11, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 2, 2, 2, 11, 11, 0, 0, 11, 11, 11, 2, 3, 3, 11, 0, 0, 0, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9, 9, 9, 0, 0, 0, 2, 2};

        // the pairs of pack offsets each group of kRecords plays: the first two when the sequence flag 0x200 is up, the rest if not
        constexpr uint16_t kRecordPairs[12][4] = {
            {0x608, 0x60C, 0x610, 0x614}, {0x608, 0x60C, 0x610, 0x614}, {0xB1C, 0xB20, 0xB24, 0xB28}, {0xB1C, 0xB20, 0xB24, 0xB28},
            {0xB1C, 0xB20, 0xB24, 0xB28}, {0x326C, 0x3270, 0x326C, 0x3270}, {0x3818, 0x381C, 0x3818, 0x381C},
            {0x1798, 0x179C, 0x17A0, 0x17A4}, {0x1798, 0x179C, 0x17A0, 0x17A4}, {0xF44, 0xF48, 0xF4C, 0xF50},
            {0x2E74, 0x2E78, 0x2E6C, 0x2E70}, {0x1370, 0x1374, 0x1378, 0x137C}};

        template <class Env>
        struct S259548 : Step<Env, 0x60u>
        {
            using B = Step<Env, 0x60u>;
            using B::B;

            // the squashed kinds' collision: off, and while Gene stands on it (+0x2F7 != 0) the height scale goes down
            void squash()
            {
                this->solidsOff(0x2598D0u);
                if (this->u8(0x2F7u) != 0u)
                {
                    this->solidsOff(0x2598E8u);
                    const float height = this->f32(0x114u);
                    const uint32_t flags = this->u32(0x16D0u);
                    const float lower = this->subShare(height, bitsToFloat(0x3E99999Au)); // [fr] km_rate_em_sub_f0f0f2
                    this->u32(0x16D0u) = flags | 0x20000u;
                    this->f32(0x54Cu) = 3.0f;
                    this->f32(0x114u) = lower;
                    if (fle(lower, bitsToFloat(0x3E99999Au)))
                        this->f32(0x114u) = bitsToFloat(0x3E99999Au);
                }
            }
            // the motion's end: dead (hp <= 0) goes on to mode 2 phase 3 / 2, otherwise the next hit's aim
            void ended(uint32_t raAim, uint32_t raDie, bool counted)
            {
                if (counted)
                {
                    // step 1: the 0x2F7 flag sends a dead one to step 2
                    if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                    {
                        this->call(C::func_00274FE8, raAim, {this->s()});
                        return;
                    }
                    if (this->u8(0x2F7u) != 0u)
                    {
                        this->step() = uint8_t{2};
                        return;
                    }
                }
                over(raDie);
            }
            // mode 2: phase 3 when the flag +0x1644 & 0x800000 is up, else phase 2 after func_0025FE30(self, 0x1000000, 0)
            void over(uint32_t raDie)
            {
                if ((static_cast<uint32_t>(this->u32(0x1644u)) & 0x800000u) != 0u)
                {
                    this->u8(0x2F4u) = uint8_t{2};
                    this->u8(0x2F5u) = uint8_t{3};
                    this->u8(0x2F7u) = uint8_t{0};
                }
                else
                {
                    this->call(C::func_0025FE30, raDie, {this->s(), word(0x1000000u), word(0u)});
                    this->u8(0x2F7u) = uint8_t{0};
                    this->u8(0x2F5u) = uint8_t{2};
                    this->u8(0x2F4u) = uint8_t{2};
                }
                this->u8(0x2F6u) = uint8_t{0};
            }

            void start()
            {
                if (this->call(C::func_002740D8, 0x2595B0u, {this->s()}) != 0u)
                {
                    const uint32_t roll = this->irand(0x2595C0u);
                    this->u8(0x17C3u) = static_cast<uint8_t>((roll & 1u) != 0u ? 1u : 0u);
                }
                const uint32_t b = this->blend(0x2595D8u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u)) - 0x205u;
                const uint32_t group = no < 0x75u ? kRecords[no] : 0u;
                const uint32_t seq = this->seqFlags();
                const bool up = group == 10u ? (seq & 8u) == 0u : (seq & 0x200u) == 0u; // the second pair
                const uint32_t pack = this->u32(0x304u);
                const uint32_t first = static_cast<uint32_t>(this->template mem<uint32_t>(pack + kRecordPairs[group][up ? 2 : 0])) + pack;
                const uint32_t second = static_cast<uint32_t>(this->template mem<uint32_t>(pack + kRecordPairs[group][up ? 3 : 1])) + pack;
                if (group == 3u)
                {
                    const uint32_t base = this->call(fn::kSeBase, 0x259690u, {this->s()});
                    this->sound(0x2596BCu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0x23u))));
                }
                this->startMotion(0x259870u, first, second, 3u, 0.0f, b);
                const uint32_t count = static_cast<uint32_t>(this->u8(0x1866u)) + 1u;
                this->u8(0x1866u) = static_cast<uint8_t>(count);
                const uint32_t base = this->call(fn::kSeBase, 0x259884u, {this->s()});
                this->sound(0x2598ACu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base))));
                this->nextStepInto(); // [fr]
            }

            void run()
            {
                const uint32_t step = this->step();
                if (step == 0u)
                {
                    start();
                    squashStep();
                }
                else if (step == 1u)
                    squashStep();
                else if (step == 2u || step == 3u)
                {
                    if (step == 2u)
                    {
                        this->f32(0x600u) = 75.0f;
                        this->nextStepInto(); // [fr]
                    }
                    hold();
                }
            }

            // step 1: squash, then the motion
            void squashStep()
            {
                squash();
                this->u16(0x434u) = static_cast<uint16_t>(static_cast<uint32_t>(this->u16(0x434u)) | 8u);
                if (this->moveMotion(0x25993Cu))
                    ended(0x259994u, 0x259A50u, true);
            }
            // steps 2 / 3: the collision off, the flash, 75 frames (+0x600 down by the speed rate)
            void hold()
            {
                this->solidsOff(0x2599C8u);
                const uint32_t flags = this->u32(0x16D0u);
                const uint32_t motionFlags = this->u16(0x434u);
                this->u32(0x16D0u) = flags | 0x20000u;
                this->f32(0x54Cu) = 3.0f;
                this->u16(0x434u) = static_cast<uint16_t>(motionFlags | 8u);
                this->moveMotion(0x2599F8u);
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (fle(left, 0.0f))
                    over(0x259A50u);
            }
        };

        // ================================================================================================================
        // func_00256898: a knock-down's start (mode 1, the flung enemy) by kind: step 0 picks the motion pair and plays the
        // sound, step 1 falls (y += vy x rate, vy -= gravity x rate) until the rate allows, steps 2 / 3 the dust and the
        // wait, 4 / 5 the landing
        // ================================================================================================================
        // kPick: jump table 0x441fa0, emNo 0x205..0x27e; out of range: group 0
        constexpr uint8_t kPick[0x7a] = {8, 8, 8, 8, 9, 4, 4, 4, 4, 4, 3, 3, 3, 0, 0, 1, 1, 0, 0, 4, 0, 12, 12, 12, 12, 12, 9, 10, 10, 10, 11, 8, 12, 3, 0, 0, 0, 0, 0, 12, 12, 12, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 4, 4, 4, 12, 12, 0, 0, 12, 12, 12, 4, 4, 4, 12, 0, 0, 0, 2, 0, 0, 0, 12, 0, 0, 0, 0, 0, 5, 0, 0, 0, 6, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 3, 3, 3, 13, 13, 0, 4, 4, 0, 0, 0, 0, 0};
        // each kind's pick of the motion pair: the irand call's return address, its modulus and the pack offsets of the pair
        struct Pick
        {
            uint32_t ra;
            uint32_t mod;
            uint16_t pair[5][2];
        };
        // [6] and [7] are not picks (their blocks are in the code: a sub-object's call follows the pick)
        constexpr Pick kPicks[14] = {
            {0x2569A4, 5, {{0x310, 0x314}, {0x318, 0x31C}, {0x320, 0x324}, {0x328, 0x32C}, {0x330, 0x334}}},
            {0x256A34, 3, {{0x1B68, 0x1B6C}, {0x1B70, 0x1B74}, {0x1B78, 0x1B7C}}},
            {0x256A94, 3, {{0x2C04, 0x2C08}, {0x2C0C, 0x2C10}, {0x2C14, 0x2C18}}},
            {0x256AF4, 5, {{0xED4, 0xED8}, {0xEDC, 0xEE0}, {0xEE4, 0xEE8}, {0xEEC, 0xEF0}, {0xEF4, 0xEF8}}},
            {0x256B84, 5, {{0xA94, 0xA98}, {0xA9C, 0xAA0}, {0xAA4, 0xAA8}, {0xAAC, 0xAB0}, {0xAB4, 0xAB8}}},
            {0x256C14, 3, {{0x318C, 0x3190}, {0x3194, 0x3198}, {0x3194, 0x31A0}}}, // the third pair's second record is as the game has it
            {0, 0, {}},
            {0, 0, {}},
            {0x256DEC, 3, {{0x1738, 0x173C}, {0x1740, 0x1744}, {0x1748, 0x174C}}},
            {0x256E4C, 3, {{0x1738, 0x173C}, {0x1740, 0x1744}, {0x1748, 0x174C}}},
            {0x256EAC, 5, {{0x1D18, 0x1D1C}, {0x1D20, 0x1D24}, {0x1D28, 0x1D2C}, {0x1D30, 0x1D34}, {0x1D38, 0x1D3C}}},
            {0x256F3C, 5, {{0x2EBC, 0x2EC0}, {0x2EBC, 0x2EC0}, {0x2EBC, 0x2EC0}, {0x2EBC, 0x2EC0}, {0x2EBC, 0x2EC0}}},
            {0x256FCC, 5, {{0x1300, 0x1304}, {0x1308, 0x130C}, {0x1310, 0x1314}, {0x1318, 0x131C}, {0x1320, 0x1324}}},
            {0x25705C, 3, {{0x23C0, 0x23C4}, {0x23C8, 0x23CC}, {0x23D0, 0x23D4}}},
        };

        template <class Env>
        struct S256898 : Step<Env, 0x80u>
        {
            using B = Step<Env, 0x80u>;
            using B::B;

            uint32_t blendFrames = 0; // s3
            uint32_t recA = 0, recB = 0; // s1, s0

            void pickPair(const Pick &pick)
            {
                const uint32_t roll = this->irand(pick.ra) % pick.mod;
                recA = this->record(pick.pair[roll][0]);
                recB = this->record(pick.pair[roll][1]);
            }

            // the kind's pair, and for 0x264 / 0x265 the sub-object's call after it
            void choose(uint32_t group)
            {
                if (group == 6u)
                {
                    const uint32_t roll = this->irand(0x256C74u) % 3u;
                    const uint32_t sub = this->u32(0x740u);
                    static constexpr uint16_t kPairs[3][2] = {{0x3368, 0x336C}, {0x3370, 0x3374}, {0x3378, 0x337C}};
                    static constexpr uint32_t kRa[3] = {0x256CCCu, 0x256CF8u, 0x256D24u};
                    recA = this->record(kPairs[roll][0]);
                    recB = this->record(kPairs[roll][1]);
                    if (sub != 0u)
                        this->call(C::func_0027DCB8, kRa[roll], {word(sub), word(roll)});
                }
                else if (group == 7u)
                {
                    const uint32_t flags = this->u32(0x16D4u);
                    if ((flags & 0x20000000u) != 0u)
                    {
                        const uint32_t roll = this->irand(0x256D48u) & 1u;
                        recA = this->record(roll == 0u ? 0x3790u : 0x3798u);
                        recB = this->record(roll == 0u ? 0x3794u : 0x379Cu);
                    }
                    else
                    {
                        const uint32_t roll = this->irand(0x256D80u) & 1u;
                        const uint32_t sub = this->u32(0x744u);
                        recA = this->record(roll != 0u ? 0x3780u : 0x3788u);
                        recB = this->record(roll != 0u ? 0x3784u : 0x378Cu);
                        if (sub != 0u)
                            this->call(C::ForwardAnimParamPairByIndex, roll != 0u ? 0x256DB0u : 0x256DDCu, {word(sub), word(roll != 0u ? 0x30u : 0x31u)});
                    }
                }
                else
                    pickPair(kPicks[group]);
            }

            void start()
            {
                this->u32(0x1710u) = 0u;
                this->call(C::ReleaseField6EC, 0x256908u, {this->s()});
                this->f32(0x5C4u) = this->u8(0x2F7u) == 0u ? bitsToFloat(0x3EA66667u) : bitsToFloat(0x3E47AE15u); // the fall's start speed
                if (this->call(C::func_002740D8, 0x25693Cu, {this->s()}) != 0u)
                {
                    const uint32_t roll = this->irand(0x25694Cu);
                    this->u8(0x17C3u) = static_cast<uint8_t>((roll & 1u) != 0u ? 1u : 0u);
                }
                blendFrames = this->blend(0x25696Cu);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u)) - 0x205u;
                choose(no < 0x7Au ? kPick[no] : 0u);
                const bool flag = this->u8(0x2F7u) != 0u;
                this->startMotion(flag ? 0x2570E0u : 0x257104u, recA, recB, flag ? 2u : 5u, 0.0f, blendFrames);
                const uint32_t base = this->call(fn::kSeBase, 0x257114u, {this->s()});
                this->sound(0x25713Cu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base))));
                this->f32(0x600u) = this->u8(0x2F7u) == 0u ? 15.0f : 7.0f;
                if (this->u8(0x17C1u) == 0u)
                {
                    const int16_t max = static_cast<int16_t>(this->u16(0x548u));
                    this->u16(0x54Au) = max > 0 ? uint16_t{0} : this->u16(0x548u);
                }
                this->nextStepInto(); // [fr]
            }

            // step 1: the fall (a thrown enemy only), then the motion; once the rate allows, the next step (a held one: mode 1 phase 4)
            void fall()
            {
                if (this->u8(0x2F7u) == 0u)
                {
                    const float rate = this->f32(0x5A8u);
                    const float speed = this->f32(0x5C4u);
                    const uint32_t pos = this->u32(0xF0u);
                    const float moved = fmul(speed, rate);
                    const float y = fadd(this->template mem<float>(pos + 4u), moved);
                    this->template mem<float>(pos + 4u) = y;
                    const float now = this->f32(0x5C4u);
                    const float pull = this->f32(0x5A8u);
                    const float drag = fmul(pull, fle(now, 0.0f) ? bitsToFloat(0x3BFF9725u) : bitsToFloat(0x3C54FDF4u));
                    this->storeVy(fsub(now, drag)); // [fr] km_fps60_air_step_f0_s2
                }
                this->moveMotion(0x257214u);
                this->nullSpeeds(0x257220u, 0x25722Cu);
                const bool held = this->u8(0x2F7u) != 0u;
                const float rate = this->stateRate(); // [fr] km_fps60_em_rate_f0_s2
                if (fle(1.0f, rate) && this->lastUpdateOf()) // [fr] fix (Dec 10): one 30 FPS frame of fall, then the next step on the tick
                {
                    if (held)
                    {
                        this->u8(0x2F4u) = uint8_t{1};
                        this->u8(0x2F7u) = uint8_t{2};
                        this->u8(0x2F5u) = uint8_t{4};
                        this->u8(0x2F6u) = uint8_t{0};
                    }
                    else
                        this->step() = uint8_t{2};
                }
            }

            void effect(uint32_t ra, uint32_t id)
            {
                this->call(C::SetEffect, ra, {word(0x58u), word(id), this->s(), word(0u), word(0xFFFFFFFFu), word(0xFFFFFFFFu)});
            }

            // step 2: the dust, the counters, a roll in +0x600 (as the integer the game stores there)
            void dust()
            {
                effect(0x257298u, 0xAu);
                if (this->call(C::cEmManage_Test, 0x2572A4u, {word(kEmManage)}) != 0u)
                    effect(0x2572C8u, 0x3Eu);
                const uint32_t flags = this->u32(0x16D4u);
                this->u32(0x5F4u) = 0x2Du;
                if ((flags & 0x100000u) != 0u && static_cast<int16_t>(this->u16(0x54Au)) <= 0)
                    this->u32(0x5F4u) = 0xAu;
                this->u32(0x5FCu) = 0xAu;
                this->u32(0x5F8u) = 5u;
                const uint32_t roll = this->irand(0x257308u) % 3u;
                this->nextStepInto(); // [fr]
                this->u32(0x600u) = roll;
            }

            // step 3: the counters run, the mode ends the knock-down, the first part turns
            void settle()
            {
                const uint32_t wait = this->exactLoad(0x5F4u); // [fr] km_fps60_em_cd_s2_5f4
                if (wait != 0u)
                    this->u32(0x5F4u) = wait - 1u;
                else
                {
                    const uint32_t flags = this->u32(0x16D4u);
                    if ((flags & 0x100000u) != 0u && static_cast<int16_t>(this->u16(0x54Au)) <= 0)
                    {
                        this->u8(0x2F7u) = uint8_t{0};
                        this->u8(0x2F5u) = uint8_t{2};
                        this->u8(0x2F4u) = uint8_t{2};
                        this->u8(0x2F6u) = uint8_t{0};
                        return;
                    }
                    this->u8(0x2F4u) = uint8_t{1};
                    this->u8(0x2F5u) = uint8_t{8};
                    this->u8(0x2F6u) = uint8_t{0};
                    this->u8(0x2F7u) = uint8_t{0};
                }
                const uint32_t sound = this->raised(this->u32(0x5F8u)); // [fr] km_fps60_em_cd_s2_5f8
                if (sound != 0u)
                {
                    const uint32_t left = sound - 1u;
                    this->u32(0x5F8u) = left;
                    if (left == 0u)
                    {
                        this->sound(0x2573C8u, 0u, 0x129u);
                        this->sound(0x2573ECu, 0u, 0x12Au);
                    }
                }
                const uint32_t pause = this->exactLoad(0x5FCu); // [fr] km_fps60_em_cd_s2_5fc
                if (pause != 0u)
                {
                    this->u32(0x5FCu) = pause - 1u;
                    return;
                }
                const uint32_t part = firstPart();
                if (part == 0u)
                    return;
                const float turned = this->addShare(this->template mem<float>(part + 0x108u), bitsToFloat(0x3FB2B8C2u)); // [fr] km_rate_em_add_f0f0f1
                this->template mem<float>(part + 0x108u) = turned;
                const float theta = this->callF(C::Adjust_theta, 0x257448u, {}, {turned});
                this->template mem<float>(part + 0x108u) = theta;
            }

            // children[0] when there are parts (the part count is spilled to sp + 0)
            uint32_t firstPart()
            {
                const uint32_t count = this->u8(0x2B4u);
                this->template local<uint32_t>(0u) = count;
                if (count == 0u)
                    return 0u;
                const uint32_t children = this->u32(0x278u);
                return static_cast<uint32_t>(this->template mem<uint32_t>(children));
            }

            // step 4: a spark at the first part's position (or the enemy's), a sound, 15 frames
            void land()
            {
                this->copy16(this->spAt(0x10u), this->u32(0xF0u));
                const uint32_t part = firstPart();
                if (part != 0u)
                {
                    const uint32_t pos = static_cast<uint32_t>(this->template mem<uint32_t>(part + 0xF0u));
                    this->copy3(this->spAt(0x10u), pos);
                }
                const float y = fadd(this->template local<float>(0x14u), bitsToFloat(0x3DCCCCCDu));
                this->template local<float>(0x14u) = y;
                this->call(C::SetEffectPos, 0x2574D8u, {word(0u), word(0x30u), word(0u), word(this->spAt(0x10u)), word(0xFFFFFFFFu)}, {1.0f});
                this->sound(0x257500u, 0u, 0x112u);
                this->u32(0x5F4u) = 0xFu;
                this->nextStepInto(); // [fr]
            }

            // step 5: the 15 frames, then mode 1 phase 8
            void rise()
            {
                const uint32_t wait = this->exactLoad(0x5F4u); // [fr] km_fps60_em_cd_s2_5f4
                if (wait != 0u)
                {
                    this->u32(0x5F4u) = wait - 1u;
                    return;
                }
                this->u8(0x2F4u) = uint8_t{1};
                this->u8(0x2F5u) = uint8_t{8};
                this->u8(0x2F7u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
            }

            void run()
            {
                this->f32(0x54Cu) = 3.0f;
                const uint32_t flags = this->u32(0x16D0u);
                const uint32_t step = this->step();
                this->u32(0x16D0u) = flags | 0x10000u;
                switch (step)
                {
                case 0:
                    start();
                    [[fallthrough]];
                case 1:
                    fall();
                    break;
                case 2:
                    dust();
                    [[fallthrough]];
                case 3:
                    settle();
                    break;
                case 4:
                    land();
                    [[fallthrough]];
                case 5:
                    rise();
                    break;
                default:
                    break;
                }
            }
        };

        // ================================================================================================================
        // func_00253048: a hit that sends the enemy flying back (mode 1): step 0 turns him toward whoever hit him (+0x698's
        // owner) or away from Gene, picks the motion pair by kind (as func_00256898, other return addresses), starts it with
        // the fall's constants and the sound; step 1 pushes him along Gene's facing, drops him to the floor and waits
        // ================================================================================================================
        constexpr Pick kPicksB[14] = {
            {0x2531B8, 5, {{0x310, 0x314}, {0x318, 0x31C}, {0x320, 0x324}, {0x328, 0x32C}, {0x330, 0x334}}},
            {0x253248, 3, {{0x1B68, 0x1B6C}, {0x1B70, 0x1B74}, {0x1B78, 0x1B7C}}},
            {0x2532A8, 3, {{0x2C04, 0x2C08}, {0x2C0C, 0x2C10}, {0x2C14, 0x2C18}}},
            {0x253308, 5, {{0xED4, 0xED8}, {0xEDC, 0xEE0}, {0xEE4, 0xEE8}, {0xEEC, 0xEF0}, {0xEF4, 0xEF8}}},
            {0x253398, 5, {{0xA94, 0xA98}, {0xA9C, 0xAA0}, {0xAA4, 0xAA8}, {0xAAC, 0xAB0}, {0xAB4, 0xAB8}}},
            {0x253428, 3, {{0x318C, 0x3190}, {0x3194, 0x3198}, {0x3194, 0x31A0}}}, // the third pair's second record is as the game has it
            {0, 0, {}},
            {0, 0, {}},
            {0x2535B8, 3, {{0x1738, 0x173C}, {0x1740, 0x1744}, {0x1748, 0x174C}}},
            {0x253618, 3, {{0x1738, 0x173C}, {0x1740, 0x1744}, {0x1748, 0x174C}}},
            {0x253678, 5, {{0x1D18, 0x1D1C}, {0x1D20, 0x1D24}, {0x1D28, 0x1D2C}, {0x1D30, 0x1D34}, {0x1D38, 0x1D3C}}},
            {0x253708, 5, {{0x2EBC, 0x2EC0}, {0x2EBC, 0x2EC0}, {0x2EBC, 0x2EC0}, {0x2EBC, 0x2EC0}, {0x2EBC, 0x2EC0}}},
            {0x253798, 5, {{0x1300, 0x1304}, {0x1308, 0x130C}, {0x1310, 0x1314}, {0x1318, 0x131C}, {0x1320, 0x1324}}},
            {0x253828, 3, {{0x23C0, 0x23C4}, {0x23C8, 0x23CC}, {0x23D0, 0x23D4}}},
        };

        template <class Env>
        struct S253048 : Step<Env, 0xB0u>
        {
            using B = Step<Env, 0xB0u>;
            using B::B;

            uint32_t gene = 0;           // s4: Getplayer()
            uint32_t blendFrames = 0;    // s3
            uint32_t recA = 0, recB = 0; // s1, s0

            void pickPair(const Pick &pick)
            {
                const uint32_t roll = this->irand(pick.ra) % pick.mod;
                recA = this->record(pick.pair[roll][0]);
                recB = this->record(pick.pair[roll][1]);
            }

            // the kind's pair, and for 0x264 / 0x265 the sub-object's call after it
            void choose(uint32_t group)
            {
                if (group == 6u)
                {
                    const uint32_t roll = this->irand(0x253488u) & 1u;
                    const uint32_t sub = this->u32(0x740u);
                    recA = this->record(roll == 0u ? 0x3368u : 0x3378u);
                    recB = this->record(roll == 0u ? 0x336Cu : 0x337Cu);
                    if (sub != 0u)
                        this->call(C::func_0027DCB8, roll == 0u ? 0x2534C4u : 0x2534F0u, {word(sub), word(roll == 0u ? 0u : 2u)});
                }
                else if (group == 7u)
                {
                    const uint32_t flags = this->u32(0x16D4u);
                    if ((flags & 0x20000000u) != 0u)
                    {
                        const uint32_t roll = this->irand(0x253514u) & 1u;
                        recA = this->record(roll == 0u ? 0x3790u : 0x3798u);
                        recB = this->record(roll == 0u ? 0x3794u : 0x379Cu);
                    }
                    else
                    {
                        const uint32_t roll = this->irand(0x25354Cu) & 1u;
                        const uint32_t sub = this->u32(0x744u);
                        recA = this->record(roll != 0u ? 0x3780u : 0x3788u);
                        recB = this->record(roll != 0u ? 0x3784u : 0x378Cu);
                        if (sub != 0u)
                            this->call(C::ForwardAnimParamPairByIndex, roll != 0u ? 0x25357Cu : 0x2535A8u, {word(sub), word(roll != 0u ? 0x30u : 0x31u)});
                    }
                }
                else
                    pickPair(kPicksB[group]);
            }

            // the turn toward whoever struck him (+0x698's record, its owner at +0x34): Gene himself is turned a half turn
            // (he faces the blow), another is turned toward; the blow came from behind (more than 90 degrees off): +0x2F7 = 1
            // and the enemy's yaw turned a half turn
            void faceStriker()
            {
                const uint32_t record = this->u32(0x698u);
                if (record == 0u)
                    return;
                const uint32_t striker = static_cast<uint32_t>(this->template mem<uint32_t>(record + 0x34u));
                this->u8(0x2F7u) = uint8_t{0};
                if (striker == 0u)
                    return;
                const uint32_t own = this->u32(0xF0u);
                const float yaw = this->f32(0x104u);
                const uint32_t pos = static_cast<uint32_t>(this->template mem<uint32_t>(striker + 0xF0u));
                float off = this->callF(C::Turn_dest, 0x2530E8u, {word(own), word(pos)}, {yaw, kPi});
                if (flt(off, 0.0f))
                    off = -off;
                const uint32_t player = this->player(0x253108u);
                if (striker == player)
                {
                    const uint32_t again = this->player(0x253118u);
                    const float geneYaw = this->template mem<float>(again + 0x104u);
                    const float turned = this->callF(C::Adjust_theta, 0x253124u, {}, {fadd(geneYaw, kPi)});
                    this->f32(0x104u) = turned;
                }
                else
                {
                    const uint32_t there = static_cast<uint32_t>(this->template mem<uint32_t>(striker + 0xF0u));
                    this->call(C::SetTgtTurn, 0x253138u, {this->s(), word(there)}, {kPi});
                }
                if (flt(bitsToFloat(0x3FC90FDBu), off))
                {
                    const float yawNow = this->f32(0x104u);
                    this->u8(0x2F7u) = uint8_t{1};
                    const float turned = this->callF(C::Adjust_theta, 0x253174u, {}, {fadd(yawNow, kPi)});
                    this->f32(0x104u) = turned;
                }
            }

            void sounds()
            {
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                const bool single = no == 0x226u || (no >= 0x20Fu && no < 0x212u) || (no >= 0x270u && no < 0x275u);
                if (single)
                    this->sound(0x2539ECu, 1u, 0x1Eu);
                else
                {
                    this->sound(0x25399Cu, 0u, 0x2Bu);
                    this->sound(0x2539C0u, 0u, 0x2Eu);
                }
            }

            void start()
            {
                this->call(C::ReleaseField6EC, 0x2530ACu, {this->s()});
                this->u8(0x17C2u) = uint8_t{0};
                this->u32(0x1710u) = 0u;
                faceStriker();
                blendFrames = this->blend(0x253180u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u)) - 0x205u;
                choose(no < 0x7Au ? kPick[no] : 0u);
                this->startMotion(0x2538A8u, recA, recB, 0u, 0.0f, blendFrames);
                // the fall: speed (0.75, -1.5 or 1.5 up, 1) and 40 frames
                this->f32(0x5C4u) = 0.0f;
                this->f32(0x5C8u) = this->u8(0x2F7u) != 0u ? bitsToFloat(0x3FC00000u) : bitsToFloat(0xBFC00000u);
                this->f32(0x5CCu) = 1.0f;
                this->f32(0x5C0u) = 0.0f;
                this->u32(0x5F4u) = 0u;
                this->f32(0x5C4u) = bitsToFloat(0x3F400000u);
                this->u32(0x5F0u) = 0x28u;
                const uint32_t base = this->call(fn::kSeBase, 0x253904u, {this->s()});
                this->sound(0x253930u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xCu))));
                sounds();
                this->call(C::InitRenderStruct, 0x253A08u, {this->s(), word(0x58u), word(8u), word(0u), word(2u), word(0u)});
                const uint32_t pos = this->u32(0xF0u);
                if (this->self + 0x5D0u != pos)
                    this->copy3(this->self + 0x5D0u, pos);
                if (static_cast<int16_t>(this->u16(0x54Au)) <= 0)
                {
                    this->call(C::func_00273D30, 0x253A44u, {this->s()});
                    const uint32_t no2 = static_cast<uint32_t>(this->i32(0x564u));
                    const uint32_t flags = this->u32(0x16D4u);
                    if (!(no2 == 0x21Fu && (flags & 0x100000u) != 0u))
                    {
                        this->call(C::func_00273630, 0x253A6Cu, {this->s()});
                        if (this->call(C::cEmBase_checkDeadFlag, 0x253A74u, {this->s()}) == 0u)
                        {
                            const uint32_t entry = this->u16(0x640u);
                            if (entry != 0xFFu)
                            {
                                this->call(C::cCoreSave_addKillEmNum, 0x253A94u, {word(kCoreSave)});
                                this->call(C::func_0028FB08, 0x253A9Cu, {this->s()});
                            }
                        }
                    }
                }
                const uint32_t step = this->step();
                this->u32(0x54Cu) = 0u;
                this->f32(0x600u) = 30.0f;
                this->stepInto(static_cast<uint8_t>(step + 1u)); // [fr]
            }

            // step 1: a push along Gene's facing (scale by kind), the floor, the motion; at the end the recovery
            void slide()
            {
                const uint32_t target = this->playerPos(0x253AC0u);
                this->call(C::SetTgtTurn, 0x253AD8u, {this->s(), word(target)}, {kPi16});
                const uint32_t flags = this->u32(0x16D0u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                this->u32(0x16D0u) = flags | 0x10000u;
                const float reach = no == 0x264u ? 4.0f : no == 0x260u ? 1.5f : no == 0x265u ? 3.0f : 1.0f;
                this->template local<float>(0x08u) = reach;
                this->template local<uint32_t>(0x00u) = 0u;
                this->template local<uint32_t>(0x04u) = 0u;
                this->call(C::sceVu0ApplyMatrix, 0x253B74u, {word(this->spAt(0u)), word(gene + 0x80u), word(this->spAt(0u))});
                const uint32_t pos = this->u32(0xF0u);
                this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(0x20u), this->spAt(0u), pos);
                this->copy16(this->spAt(0x10u), this->spAt(0x20u));
                this->copy3(this->spAt(0u), this->spAt(0x10u));
                const float x = this->template local<float>(0u);
                const float y = this->template local<float>(4u);
                const float z = this->template local<float>(8u);
                const float squared = fadd(fadd(fmul(x, x), fmul(y, y)), fmul(z, z));
                const float distance = ps2FpuSqrt(this->ctx->fcr31, squared);
                if (flt(0.0f, distance))
                {
                    this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                    const float length = this->callF(C::cVec_length, 0x253C0Cu, {word(this->spAt(0u))}, {});
                    if (flt(0.0f, length))
                    {
                        const float inverse = ps2FpuDivide(this->ctx->fcr31, 1.0f, length);
                        const float lx = this->template local<float>(0u);
                        const float ly = this->template local<float>(4u);
                        const float lz = this->template local<float>(8u);
                        this->template local<float>(0x2Cu) = this->template local<float>(0xCu);
                        this->template local<float>(0x28u) = fmul(lz, inverse);
                        this->template local<float>(0x20u) = fmul(lx, inverse);
                        this->template local<float>(0x24u) = fmul(ly, inverse);
                    }
                    this->copy16(this->spAt(0x10u), this->spAt(0x20u));
                    this->copy3(this->spAt(0u), this->spAt(0x10u));
                    const float share = bitsToFloat(0x3E4CCCCDu);
                    const float push = rate::k() == 1u ? fmul(distance, share) : distance * rate::pull(share); // [fr] km_rate_em_pull_f0f21f0
                    this->scaleXyz(this->spAt(0u), push);
                    this->addXyz(this->u32(0xF0u), this->spAt(0u));
                }
                this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->u32(0x474u) = 0u;
                this->u32(0x480u) = 0u;
                this->f32(0x484u) = 1.0f;
                this->u32(0x488u) = 0u;
                const uint32_t floor = this->call(C::func_001329C0, 0x253CF4u, {this->s(), word(this->spAt(0x10u)), word(this->self + 0x480u), word(this->spAt(0x30u))}, {10.0f});
                float lowest;
                if (floor != 0u)
                {
                    const uint32_t hit = this->template local<uint32_t>(0x30u);
                    lowest = this->template local<float>(0x14u);
                    this->u32(0x474u) = this->template mem<uint16_t>(hit);
                }
                else
                {
                    const uint32_t at = this->u32(0xF0u);
                    const float y0 = this->template mem<float>(at + 4u);
                    this->f32(0x484u) = 1.0f;
                    lowest = fsub(y0, 10.0f);
                    this->u32(0x480u) = 0u;
                    this->u32(0x488u) = 0u;
                }
                const uint32_t at = this->u32(0xF0u);
                if (flt(this->template mem<float>(at + 4u), lowest))
                {
                    this->template mem<float>(at + 4u) = lowest;
                    this->u32(0x1710u) = 0u;
                    const uint32_t flags2 = this->u32(0x16D0u);
                    this->u32(0x16D0u) = flags2 | 0x4000000u;
                }
                this->moveMotion(0x253D58u);
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (fle(left, 0.0f))
                {
                    this->u32(0x5B4u) = 0x1869Fu;
                    this->call(C::func_0026F120, 0x253D8Cu, {this->s()});
                    if (this->call(C::func_0026F1D8, 0x253D94u, {this->s()}) != 0u)
                        this->call(C::func_00270C78, 0x253DA4u, {this->s()});
                    else
                        this->recover(0x253DB4u);
                }
            }

            void run()
            {
                gene = this->player(0x253074u);
                this->setLocalVec(0x00u, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t flags = this->u32(0x16D0u);
                const uint32_t step = this->step();
                this->u32(0x16D0u) = flags | 0x1020u;
                if (step == 0u)
                {
                    start();
                    slide();
                }
                else if (step == 1u)
                    slide();
                this->seqFlags() = static_cast<uint16_t>(static_cast<uint32_t>(this->seqFlags()) | 4u);
            }
        };

        // ================================================================================================================
        // func_0024F638: a hit that sends the enemy flying back (mode 1) with a landing, six steps: 0 faces the striker, picks
        // the motion pair by kind, plays the sounds; 1 flies (a wall test); 2 / 3 pick and play the landing motion and slide
        // out; 4 / 5 the slide's end
        // ================================================================================================================
        // kStart: jump table 0x43e860, emNo 0x205..0x279; out of range: group 0
        constexpr uint8_t kStart[0x75] = {7, 7, 7, 7, 8, 2, 2, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0, 0, 0, 2, 0, 11, 11, 11, 11, 11, 8, 9, 9, 9, 10, 7, 11, 1, 0, 0, 0, 0, 0, 11, 11, 11, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 2, 2, 2, 11, 11, 0, 0, 11, 11, 11, 2, 3, 3, 11, 0, 0, 0, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 2, 2};
        // kStep2: jump table 0x43ea40, emNo 0x205..0x279; out of range: group 0
        constexpr uint8_t kStep2[0x75] = {6, 6, 6, 6, 7, 2, 2, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0, 0, 0, 2, 0, 10, 10, 10, 10, 10, 7, 8, 8, 8, 9, 6, 10, 1, 0, 0, 0, 0, 0, 10, 10, 10, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 2, 2, 2, 10, 10, 0, 0, 10, 10, 10, 2, 2, 2, 10, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 2, 2};

        // the kinds that never release the held thing (+0x6EC) at the start: jump table 0x43E790, kinds 0x227..0x25A
        constexpr uint32_t kNoRelease[] = {0x227u, 0x228u, 0x229u, 0x22Au, 0x22Bu, 0x22Cu, 0x22Du, 0x22Eu, 0x22Fu, 0x23Au, 0x24Au, 0x24Bu, 0x25Au};

        // the picks of the start (groups 3..6 are in the code) and of the landing's motion
        constexpr Pick kPicksStart[12] = {
            {0x24F960, 3, {{0x548, 0x54C}, {0x550, 0x554}, {0x558, 0x55C}}},
            {0x24F9C0, 3, {{0xE3C, 0xE40}, {0xE44, 0xE48}, {0xE4C, 0xE50}}},
            {0x24FA20, 3, {{0x9F8, 0x9FC}, {0xA00, 0xA04}, {0xA08, 0xA0C}}},
            {0x24FA80, 3, {{0x9F8, 0x9FC}, {0xA00, 0xA04}, {0xA08, 0xA0C}}},
            {0, 0, {}},
            {0, 0, {}},
            {0, 0, {}},
            {0x24FE04, 2, {{0x16B0, 0x16B4}, {0x16B8, 0x16BC}}},
            {0x24FE3C, 2, {{0x16B0, 0x16B4}, {0x16B8, 0x16BC}}},
            {0x24FE74, 3, {{0x548, 0x54C}, {0x550, 0x554}, {0x558, 0x55C}}},
            {0x24FED4, 3, {{0x2E84, 0x2E88}, {0x2E84, 0x2E88}, {0x2E84, 0x2E88}}},
            {0x24FF34, 3, {{0x1270, 0x1274}, {0x1278, 0x127C}, {0x1280, 0x1284}}},
        };
        constexpr Pick kPicksLand[11] = {
            {0x250218, 3, {{0x560, 0x564}, {0x560, 0x564}, {0x568, 0x56C}}},
            {0x250278, 2, {{0xE54, 0xE58}, {0xE5C, 0xE60}}},
            {0x2502B0, 3, {{0xA10, 0xA14}, {0xA18, 0xA1C}, {0xA20, 0xA24}}},
            {0x250310, 3, {{0xA10, 0xA14}, {0xA18, 0xA1C}, {0xA20, 0xA24}}},
            {0x250370, 3, {{0x326C, 0x3270}, {0x326C, 0x3270}, {0x326C, 0x3270}}},
            {0x2503D0, 3, {{0x3818, 0x381C}, {0x3818, 0x381C}, {0x3818, 0x381C}}},
            {0x250430, 2, {{0x16C0, 0x16C4}, {0x16C8, 0x16CC}}},
            {0x250468, 2, {{0x16C0, 0x16C4}, {0x16C8, 0x16CC}}},
            {0x2504A0, 3, {{0x560, 0x564}, {0x560, 0x564}, {0x568, 0x56C}}},
            {0x250500, 3, {{0x2E9C, 0x2EA0}, {0x2E9C, 0x2EA0}, {0x2E9C, 0x2EA0}}},
            {0x250560, 3, {{0x1288, 0x128C}, {0x1290, 0x1294}, {0x1288, 0x128C}}},
        };
        constexpr float kHalfPi = std::bit_cast<float>(0x3FC90FDBu);

        template <class Env>
        struct S24F638 : Step<Env, 0xA0u>
        {
            using B = Step<Env, 0xA0u>;
            using B::B;

            float entryYaw = 0.0f;       // f21: +0x104 as the update began
            uint32_t blendFrames = 0;    // s4
            uint32_t recA = 0, recB = 0; // s3, s1

            void pickPair(const Pick &pick)
            {
                const uint32_t roll = this->irand(pick.ra) % pick.mod;
                recA = this->record(pick.pair[roll][0]);
                recB = this->record(pick.pair[roll][1]);
            }
            void pairAt(uint32_t offsetA, uint32_t offsetB)
            {
                recA = this->record(offsetA);
                recB = this->record(offsetB);
            }
            void turnYaw(uint32_t raAdjust, bool storeFirst)
            {
                const float yaw = this->f32(0x104u);
                const float sum = fadd(yaw, kPi);
                if (storeFirst)
                    this->f32(0x104u) = sum;
                const float turned = this->callF(C::Adjust_theta, raAdjust, {}, {sum});
                this->f32(0x104u) = turned;
            }
            // the direction the striker's record (+0x10) points in against the entry yaw: true when the blow is less than 90 degrees off
            bool blowFront(uint32_t record, uint32_t raAtan, uint32_t raDir)
            {
                this->copy16(this->spAt(0x00u), record + 0x10u);
                const float z = this->template local<float>(0x08u);
                const float x = this->template local<float>(0x00u);
                const float angle = this->callF(C::capVu0Atan2, raAtan, {}, {x, z});
                float turn = this->callF(C::Turn_dest_dir, raDir, {}, {entryYaw, angle, kPi});
                if (flt(turn, 0.0f))
                    turn = -turn;
                return flt(turn, kHalfPi);
            }

            // the kinds 0x260 / 0x264 / 0x265's own picks (the sub-objects' calls and the turn toward the striker)
            void chooseSpecial(uint32_t group)
            {
                if (group == 3u)
                {
                    pickPair(kPicksStart[3]);
                    const uint32_t base = this->call(fn::kSeBase, 0x24FAE8u, {this->s()});
                    this->sound(0x24FB14u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0x23u))));
                }
                else if (group == 4u)
                {
                    if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                        pairAt(0x3154u, 0x3158u);
                    else
                        pairAt(0x315Cu, 0x3160u);
                }
                else if (group == 5u)
                {
                    const uint32_t sub = this->u32(0x740u);
                    pairAt(0x3328u, 0x332Cu);
                    if (sub != 0u)
                        this->call(C::func_0027DB20, 0x24FB68u, {word(sub), word(0u)});
                    const uint32_t striker = this->u32(0x698u);
                    if (striker == 0u || this->u8(0x2F7u) != 0u)
                        return;
                    if (!blowFront(striker, 0x24FBA0u, 0x24FBB0u))
                        return;
                    turnYaw(0x24FC04u, true);
                    const uint32_t again = this->u32(0x740u);
                    pairAt(0x3330u, 0x3334u);
                    if (again != 0u)
                        this->call(C::func_0027DB20, 0x24FC30u, {word(again), word(1u)});
                }
                else
                {
                    if ((this->u32(0x16D4u) & 0x20000000u) != 0u)
                    {
                        const uint32_t striker = this->u32(0x698u);
                        pairAt(0x3968u, 0x396Cu);
                        if (striker == 0u || this->u8(0x2F7u) != 0u)
                            return;
                        if (!blowFront(striker, 0x24FC90u, 0x24FCA0u))
                            return;
                        turnYaw(0x24FCF4u, true);
                        pairAt(0x3970u, 0x3974u);
                        return;
                    }
                    const uint32_t sub = this->u32(0x744u);
                    pairAt(0x3840u, 0x3844u);
                    if (sub != 0u)
                        this->call(C::ForwardAnimParamPairByIndex, 0x24FD2Cu, {word(sub), word(0x28u)});
                    const uint32_t striker = this->u32(0x698u);
                    if (striker == 0u || this->u8(0x2F7u) != 0u)
                        return;
                    if (!blowFront(striker, 0x24FD64u, 0x24FD74u))
                        return;
                    turnYaw(0x24FDC8u, true);
                    const uint32_t again = this->u32(0x744u);
                    pairAt(0x3848u, 0x384Cu);
                    if (again != 0u)
                        this->call(C::ForwardAnimParamPairByIndex, 0x24FDF4u, {word(again), word(0x29u)});
                }
            }

            // the sounds of the hit by kind (the heavy ones also set +0x1710 = +0x170C x 10)
            void hitSounds()
            {
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                const bool heavy = no == 0x226u || (no >= 0x20Fu && no < 0x212u) || (no >= 0x270u && no < 0x275u);
                if (heavy)
                {
                    this->f32(0x1710u) = fmul(this->f32(0x170Cu), 10.0f);
                    this->sound(0x24F8ECu, 1u, 0x1Eu);
                }
                else
                {
                    this->sound(0x24F880u, 0u, 0x2Bu);
                    this->sound(0x24F8A8u, 0u, 0x2Eu);
                }
            }

            // step 0
            void start()
            {
                if (this->u32(0x6ECu) != 0u)
                {
                    const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                    bool never = false;
                    for (const uint32_t kind : kNoRelease)
                        never = never || kind == no;
                    if (!never && (this->irand(0x24F738u) & 3u) == 0u)
                        this->call(C::ReleaseField6EC, 0x24F74Cu, {this->s()});
                }
                const uint32_t arg = this->u8(0x2F7u);
                this->u32(0x1710u) = 0u;
                this->f32(0x5C8u) = arg == 1u || arg == 2u ? bitsToFloat(0xBE19999Au) : -0.5f;
                this->f32(0x5CCu) = 1.0f;
                this->u32(0x5C0u) = 0u;
                this->u32(0x5C4u) = 0u;
                const uint32_t striker = this->u32(0x698u);
                if (striker != 0u)
                {
                    const uint32_t kind = this->u8(0x2F7u);
                    if (kind == 0u || kind == 2u)
                    {
                        const uint32_t owner = static_cast<uint32_t>(this->template mem<uint32_t>(striker + 0x34u));
                        if (owner != 0u)
                        {
                            this->copy16(this->spAt(0x00u), striker + 0x10u);
                            const float z = this->template local<float>(0x08u);
                            const float x = this->template local<float>(0x00u);
                            const float angle = this->callF(C::capVu0Atan2, 0x24F7D8u, {}, {x, z});
                            const float sum = fadd(angle, kPi);
                            this->f32(0x104u) = sum;
                            const float turned = this->callF(C::Adjust_theta, 0x24F7F8u, {}, {sum});
                            this->f32(0x104u) = turned;
                        }
                        this->call(C::func_00292E80, 0x24F808u, {word(kEmManage)});
                        this->call(C::func_002717D0, 0x24F810u, {this->s()});
                        hitSounds();
                    }
                }
                if (this->call(C::func_002740D8, 0x24F8F8u, {this->s()}) != 0u)
                {
                    const uint32_t roll = this->irand(0x24F908u);
                    this->u8(0x17C3u) = static_cast<uint8_t>((roll & 1u) != 0u ? 1u : 0u);
                }
                blendFrames = this->blend(0x24F928u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u)) - 0x205u;
                const uint32_t group = no < 0x75u ? kStart[no] : 0u;
                if (group >= 3u && group <= 6u)
                    chooseSpecial(group);
                else
                    pickPair(kPicksStart[group]);
                this->startMotion(0x24FFB4u, recA, recB, 2u, 0.0f, blendFrames);
                const uint32_t base = this->call(fn::kSeBase, 0x24FFBCu, {this->s()});
                this->sound(0x24FFE8u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xCu))));
                this->call(C::InitRenderStruct, 0x250004u, {this->s(), word(0x58u), word(4u), word(0u), word(2u), word(0u)});
                this->call(C::InitRenderStruct, 0x250020u, {this->s(), word(0x58u), word(8u), word(0u), word(2u), word(0u)});
                this->nextStepInto(); // [fr]
            }

            // the speed (+0x5C0) x the rate, onto the null speed (+0x330), then the null speeds
            void slideByRate(uint32_t raRotation, uint32_t raSpeed)
            {
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(0x10u), this->self + 0x5C0u);
                this->scaleXyz(this->spAt(0x10u), rate);
                this->copy16(this->spAt(0x00u), this->spAt(0x10u));
                this->copy3(this->self + 0x330u, this->spAt(0x00u));
                this->nullSpeeds(raRotation, raSpeed);
            }
            // +0x2F4 / +0x2F5 / +0x2F7 / +0x2F6 for the end: mode 2 and the phase (0: 0x2F7 not touched)
            void endState(uint8_t mode, uint8_t phase, bool clearArg)
            {
                if (clearArg)
                    this->u8(0x2F7u) = uint8_t{0};
                this->u8(0x2F5u) = phase;
                this->u8(0x2F4u) = mode;
                this->u8(0x2F6u) = uint8_t{0};
            }
            // the death of a flung enemy: phase 3 when the flag +0x1644 & 0x800000 is up, else phase 2 or 1 by func_0025FE30
            void dies(uint32_t raDie, bool checkFlag16D4)
            {
                if ((static_cast<uint32_t>(this->u32(0x1644u)) & 0x800000u) != 0u)
                {
                    this->u8(0x2F4u) = uint8_t{2};
                    this->u8(0x2F5u) = uint8_t{3};
                    this->u8(0x2F7u) = uint8_t{0};
                    this->u8(0x2F6u) = uint8_t{0};
                    return;
                }
                if (checkFlag16D4 && (this->u32(0x16D4u) & 0x100000u) != 0u)
                {
                    endState(2, 2, true);
                    return;
                }
                if (this->call(C::func_0025FE30, raDie, {this->s(), word(0x1000000u), word(0u)}) == 0u)
                {
                    this->u8(0x2F4u) = uint8_t{2};
                    this->u8(0x2F5u) = uint8_t{1};
                    this->u8(0x2F7u) = uint8_t{0};
                    this->u8(0x2F6u) = uint8_t{0};
                }
                else
                    endState(2, 2, true);
            }

            // the wall test and the hit check after the flight's moves
            void tail()
            {
                if (this->u8(0x2F7u) == 0u)
                {
                    this->f32(0x54Cu) = 3.0f;
                    this->call(C::func_00262750, 0x2501C8u, {this->s(), word(0u)});
                }
                this->call(C::func_00271EB0, 0x2501D0u, {this->s()});
            }

            // step 1
            void fly()
            {
                const uint32_t flags = this->u16(0x434u);
                this->u16(0x434u) = static_cast<uint16_t>(flags | 8u);
                if (this->moveMotion(0x250040u))
                {
                    const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                    if (no == 0x260u)
                    {
                        if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                            this->recover(0x2500C4u);
                        else
                        {
                            this->u8(0x2F7u) = uint8_t{0};
                            this->u8(0x2F5u) = uint8_t{2};
                            this->u8(0x2F4u) = uint8_t{2};
                            this->u8(0x2F6u) = uint8_t{0};
                            return;
                        }
                    }
                    else if (no == 0x264u || no == 0x265u)
                    {
                        if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                            this->recover(0x2500ECu);
                        else
                        {
                            this->u8(0x2F7u) = uint8_t{0};
                            this->u8(0x2F4u) = uint8_t{2};
                            this->u8(0x2F5u) = uint8_t{0};
                            this->u8(0x2F6u) = uint8_t{0};
                            return;
                        }
                    }
                    else
                    {
                        this->u8(0x2F6u) = uint8_t{2};
                        if (this->call(C::func_00274E98, 0x250080u, {this->s()}) != 0u)
                        {
                            this->u8(0x2F7u) = uint8_t{1};
                            this->u8(0x2F6u) = uint8_t{4};
                            this->u8(0x2F4u) = uint8_t{1};
                            this->u8(0x2F5u) = uint8_t{4};
                            return;
                        }
                    }
                }
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                if (no == 0x264u || no == 0x265u)
                {
                    this->nullSpeeds(0x25018Cu, 0x250198u);
                    uint32_t flag = static_cast<uint32_t>(this->seqFlags()) & 0x10u;
                    if (rate::k() > 1u && rate::hold::askedOnTickAt(frameCounter(this->env), this->self, C::func_00271EB0) != nullptr)
                        flag = 0x10u; // [fr] km_rate_em_wall_flag
                    if (flag == 0u)
                        return;
                }
                else
                    slideByRate(0x250168u, 0x250174u);
                tail();
            }

            // step 2
            void landStart()
            {
                blendFrames = this->blend(0x2501E0u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u)) - 0x205u;
                pickPair(kPicksLand[no < 0x75u ? kStep2[no] : 0u]);
                this->startMotion(0x2505D0u, recA, recB, 5u, 0.0f, blendFrames);
                this->nextStepInto(); // [fr]
            }

            // step 3
            void landSlide()
            {
                if (this->moveMotion(0x2505E4u))
                {
                    if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                    {
                        if (this->call(C::func_00274E98, 0x250690u, {this->s()}) == 0u)
                            this->call(C::func_00274FE8, 0x2506A0u, {this->s()});
                        return;
                    }
                    const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                    if (no >= 0x220u && no < 0x224u)
                    {
                        endState(2, 2, true);
                        return;
                    }
                    dies(0x25065Cu, false);
                    return;
                }
                // the speed's z x 0.92 and its copy to the null speed; at 60 FPS z x sqrt 0.92, the copy x r / (1 + r) with r = sqrt 0.92
                // (km_fps60_mul_root_f0f0f1 / km_fps60_slide92_*)
                const float damp = bitsToFloat(0x3F6B851Fu);
                const float r2 = std::sqrt(damp), r = rate::k() == 2u ? r2 : rate::root(damp);
                const float z = this->f32(0x5C8u);
                this->f32(0x5C8u) = rate::k() == 1u ? fmul(z, damp) : z * r; // [fr]
                for (uint32_t i = 0; i < 12u; i += 4u)
                {
                    if (rate::k() == 1u)
                        this->u32(0x330u + i) = static_cast<uint32_t>(this->u32(0x5C0u + i));
                    else
                        this->f32(0x330u + i) = static_cast<float>(this->f32(0x5C0u + i)) * (rate::k() == 2u ? r2 / (1.0f + r2) : rate::lastPower(r) / rate::geomSum(r)); // [fr]
                }
                this->nullSpeeds(0x2506F4u, 0x250700u);
                if ((static_cast<uint32_t>(this->seqFlags()) & 0x10u) == 0u)
                    return;
                if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                    return;
                dies(0x250778u, true);
            }

            // steps 4 / 5
            void settle()
            {
                if (this->step() == 4u)
                {
                    this->u32(0x600u) = 0u;
                    this->nextStepInto(); // [fr]
                }
                const uint32_t flags = this->u16(0x434u);
                this->u16(0x434u) = static_cast<uint16_t>(flags | 8u);
                this->moveMotion(0x2507C8u);
                slideByRate(0x25082Cu, 0x250838u);
                if (this->u8(0x2F7u) == 0u)
                {
                    this->f32(0x54Cu) = 3.0f;
                    this->call(C::func_00262750, 0x250858u, {this->s(), word(0u)});
                }
                const uint32_t wall = this->call(C::func_00271EB0, 0x250860u, {this->s()});
                if (wall != 0u && wall < 3u)
                    return;
                const float timer = fadd(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = timer;
                if (flt(60.0f, timer))
                {
                    this->u8(0x2F7u) = uint8_t{1};
                    endState(2, 2, false);
                }
            }

            void run()
            {
                const uint32_t flags = this->u32(0x16D0u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                entryYaw = this->f32(0x104u);
                this->u32(0x16D0u) = flags | 0x1000u;
                if (no != 0x223u)
                {
                    if (this->step() == 2u && (flags & 0x4000000u) == 0u)
                        this->stepInto(4u); // [fr]
                    if (this->step() >= 4u && (this->u32(0x16D0u) & 0x4000000u) != 0u)
                        this->stepInto(2u); // [fr]
                }
                const uint32_t step = this->step();
                switch (step)
                {
                case 0:
                    start();
                    [[fallthrough]];
                case 1:
                    fly();
                    break;
                case 2:
                    landStart();
                    [[fallthrough]];
                case 3:
                    landSlide();
                    break;
                case 4:
                case 5:
                    settle();
                    break;
                default:
                    break;
                }
            }
        };

        // ================================================================================================================
        // func_002508D8: the big knock-back (mode 1 phase 4), eight steps: 0 faces the striker and starts the fall's motion by
        // kind and mode (+0x2F7), the sounds; 1 flies (mode 2: Gene's head turned toward him); 2 picks the landing's motion
        // (and lets go of a held enemy); 3 slides; 4 / 5 the second motion and its end; 6 / 7 the third and its slide.
        // The picks are jump tables by kind (A, B: step 0 modes 0 and 1; C, D: step 2; E, F: step 4; G, H: step 6) over the
        // pack's offsets (some by the sequence's global at 0x747A50, or by the hit points)
        // ================================================================================================================
        // A: jump table 0x43ed10, emNo 0x202..0x27e; out of range: group 0
        constexpr uint8_t kA[0x7d] = {1, 1, 0, 8, 8, 8, 8, 9, 3, 3, 3, 3, 3, 2, 2, 2, 0, 0, 0, 0, 1, 0, 3, 0, 12, 12, 12, 12, 12, 9, 10, 10, 10, 11, 8, 12, 2, 0, 0, 1, 1, 0, 12, 12, 12, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 3, 3, 3, 12, 12, 0, 1, 12, 12, 12, 3, 4, 4, 12, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 5, 0, 0, 0, 6, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0};
        constexpr uint32_t kADefault = 0u;
        // B: jump table 0x43ef10, emNo 0x202..0x27e; out of range: group 0
        constexpr uint8_t kB[0x7d] = {1, 1, 0, 8, 8, 8, 8, 9, 3, 3, 3, 3, 3, 2, 2, 2, 0, 0, 0, 0, 1, 0, 3, 0, 12, 12, 12, 12, 12, 9, 10, 10, 10, 11, 8, 12, 2, 0, 0, 1, 1, 0, 12, 12, 12, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 3, 3, 3, 12, 12, 0, 1, 12, 12, 12, 3, 4, 4, 12, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 5, 0, 0, 0, 6, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0};
        constexpr uint32_t kBDefault = 0u;
        // C: jump table 0x43f110, emNo 0x202..0x27e; out of range: group 0
        constexpr uint8_t kC[0x7d] = {2, 2, 0, 9, 9, 9, 9, 10, 4, 4, 4, 4, 4, 3, 3, 3, 0, 0, 0, 0, 2, 0, 4, 0, 13, 13, 13, 13, 13, 10, 11, 11, 11, 12, 9, 13, 3, 0, 0, 2, 2, 0, 13, 13, 13, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 4, 4, 4, 13, 13, 0, 2, 13, 13, 13, 4, 4, 4, 13, 0, 0, 0, 1, 0, 0, 0, 13, 0, 0, 0, 0, 0, 6, 0, 0, 0, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 3, 3, 3, 0, 0, 0, 4, 5, 0, 0, 0, 0, 1};
        constexpr uint32_t kCDefault = 0u;
        // D: jump table 0x43f310, emNo 0x202..0x27e; out of range: group 0
        constexpr uint8_t kD[0x7d] = {1, 1, 0, 7, 7, 7, 7, 8, 3, 3, 3, 3, 3, 2, 2, 2, 0, 0, 0, 0, 1, 0, 3, 0, 11, 11, 11, 11, 11, 8, 9, 9, 9, 10, 7, 11, 2, 0, 0, 1, 1, 0, 11, 11, 11, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 3, 3, 3, 11, 11, 0, 1, 11, 11, 11, 3, 3, 3, 11, 0, 0, 0, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0};
        constexpr uint32_t kDDefault = 0u;
        // E: jump table 0x43f510, emNo 0x202..0x27e; out of range: group 0
        constexpr uint8_t kE[0x7d] = {2, 2, 0, 9, 9, 9, 9, 10, 4, 4, 4, 4, 4, 3, 3, 3, 0, 0, 0, 0, 2, 0, 4, 0, 13, 13, 13, 13, 13, 10, 11, 11, 11, 12, 9, 13, 3, 0, 0, 2, 2, 0, 13, 13, 13, 13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 4, 4, 4, 13, 13, 0, 2, 13, 13, 13, 4, 4, 4, 13, 0, 0, 0, 1, 0, 0, 0, 13, 0, 0, 0, 0, 0, 6, 0, 0, 0, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 3, 3, 3, 0, 0, 0, 4, 5, 0, 0, 0, 0, 1};
        constexpr uint32_t kEDefault = 0u;
        // F: jump table 0x43f710, emNo 0x202..0x27e; out of range: group 0
        constexpr uint8_t kF[0x7d] = {1, 1, 0, 7, 7, 7, 7, 8, 3, 3, 3, 3, 3, 2, 2, 2, 0, 0, 0, 0, 1, 0, 3, 0, 11, 11, 11, 11, 11, 8, 9, 9, 9, 10, 7, 11, 2, 0, 0, 1, 1, 0, 11, 11, 11, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 3, 3, 3, 11, 11, 0, 1, 11, 11, 11, 3, 3, 3, 11, 0, 0, 0, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0};
        constexpr uint32_t kFDefault = 0u;
        // G: jump table 0x43f910, emNo 0x205..0x279; out of range: group 0
        constexpr uint8_t kG[0x75] = {6, 6, 6, 6, 7, 1, 1, 1, 1, 1, 5, 5, 5, 0, 0, 0, 0, 0, 0, 1, 0, 10, 10, 10, 10, 10, 7, 8, 8, 8, 9, 6, 10, 5, 0, 0, 0, 0, 0, 10, 10, 10, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 1, 1, 1, 10, 10, 0, 0, 10, 10, 10, 1, 1, 1, 10, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 2, 0, 0, 0, 3, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 5, 5, 5, 5, 0, 0, 0, 1, 1};
        constexpr uint32_t kGDefault = 0u;
        // H: jump table 0x43faf0, emNo 0x205..0x279; out of range: group 0
        constexpr uint8_t kH[0x75] = {6, 6, 6, 6, 7, 1, 1, 1, 1, 1, 5, 5, 5, 0, 0, 0, 0, 0, 0, 1, 0, 10, 10, 10, 10, 10, 7, 8, 8, 8, 9, 6, 10, 5, 0, 0, 0, 0, 0, 10, 10, 10, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 1, 1, 1, 10, 10, 0, 0, 10, 10, 10, 1, 1, 1, 10, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 2, 0, 0, 0, 3, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 5, 5, 5, 5, 0, 0, 0, 1, 1};
        constexpr uint32_t kHDefault = 0u;

        constexpr uint32_t kNoRelease2[] = {0x227u, 0x228u, 0x229u, 0x22Au, 0x22Bu, 0x22Cu, 0x22Du, 0x22Eu, 0x22Fu, 0x23Au, 0x24Au, 0x24Bu, 0x25Au};
        constexpr float kHalfPi2 = std::bit_cast<float>(0x3FC90FDBu);
        constexpr float kEighthPi = std::bit_cast<float>(0x3EC90FDBu);

        template <class Env>
        struct S2508D8 : Step<Env, 0x90u>
        {
            using B = Step<Env, 0x90u>;
            using B::B;

            uint32_t blendFrames = 0;    // s4
            uint32_t recA = 0, recB = 0; // s3, s1

            void pickA(uint32_t group)
            {
                switch (group)
                {
                case 0: // 64 kinds 0x204 0x212 0x213 0x214 0x215 0x217 0x219 0x227 0x228 0x22b
                {
                    recA = this->record(0x570u);
                    recB = this->record(0x574u);
                    break;
                }
                case 1: // 6 kinds 0x202 0x203 0x216 0x229 0x22a 0x24b
                {
                    recA = this->record(0x570u);
                    recB = this->record(0x574u);
                    break;
                }
                case 2: // 9 kinds 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
                {
                    recA = this->record(0xE6Cu);
                    recB = this->record(0xE70u);
                    break;
                }
                case 3: // 12 kinds 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
                {
                    recA = this->record(0xA28u);
                    recB = this->record(0xA2Cu);
                    break;
                }
                case 4: // 2 kinds 0x250 0x251
                {
                    recA = this->record(0xA28u);
                    recB = this->record(0xA2Cu);
                    const uint32_t base = this->call(fn::kSeBase, 0x250B80u, {this->s()});
                    this->sound(0x250BACu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0x23u))));
                    break;
                }
                case 5: // 1 kinds 0x260
                {
                    recA = this->record(0x3164u);
                    recB = this->record(0x3168u);
                    break;
                }
                case 6: // 1 kinds 0x264
                {
                    const uint32_t sub740 = this->u32(0x740u);
                    recA = this->record(0x3338u);
                    recB = this->record(0x333Cu);
                    if (sub740 != 0u)
                    {
                        this->call(C::func_0027DB50, 0x250BECu, {word(sub740), word(0x0u)});
                    }
                    break;
                }
                case 7: // 1 kinds 0x265
                {
                    const uint32_t sub744 = this->u32(0x744u);
                    recA = this->record(0x3850u);
                    recB = this->record(0x3854u);
                    if (sub744 != 0u)
                    {
                        this->call(C::ForwardAnimParamPairByIndex, 0x250C1Cu, {word(sub744), word(0x2Au)});
                    }
                    break;
                }
                case 8: // 6 kinds 0x205 0x206 0x207 0x208 0x224 0x241
                {
                    recA = this->record(0x16D0u);
                    recB = this->record(0x16D4u);
                    break;
                }
                case 9: // 2 kinds 0x209 0x21f
                {
                    recA = this->record(0x16D0u);
                    recB = this->record(0x16D4u);
                    break;
                }
                case 10: // 3 kinds 0x220 0x221 0x222
                {
                    recA = this->record(0x570u);
                    recB = this->record(0x574u);
                    break;
                }
                case 11: // 1 kinds 0x223
                {
                    recA = this->record(0x2E84u);
                    recB = this->record(0x2E88u);
                    break;
                }
                case 12: // 17 kinds 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f
                {
                    recA = this->record(0x1298u);
                    recB = this->record(0x129Cu);
                    break;
                }
                default:
                    break;
                }
            }

            void pickB(uint32_t group)
            {
                switch (group)
                {
                case 0: // 64 kinds 0x204 0x212 0x213 0x214 0x215 0x217 0x219 0x227 0x228 0x22b
                {
                    recA = this->record(0x594u);
                    recB = this->record(0x598u);
                    break;
                }
                case 1: // 6 kinds 0x202 0x203 0x216 0x229 0x22a 0x24b
                {
                    recA = this->record(0x594u);
                    recB = this->record(0x598u);
                    break;
                }
                case 2: // 9 kinds 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
                {
                    recA = this->record(0xE8Cu);
                    recB = this->record(0xE90u);
                    break;
                }
                case 3: // 12 kinds 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
                {
                    recA = this->record(0xA48u);
                    recB = this->record(0xA4Cu);
                    break;
                }
                case 4: // 2 kinds 0x250 0x251
                {
                    recA = this->record(0xA48u);
                    recB = this->record(0xA4Cu);
                    const uint32_t base = this->call(fn::kSeBase, 0x250D38u, {this->s()});
                    this->sound(0x250D64u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0x23u))));
                    break;
                }
                case 5: // 1 kinds 0x260
                {
                    recA = this->record(0x3164u);
                    recB = this->record(0x3168u);
                    break;
                }
                case 6: // 1 kinds 0x264
                {
                    const uint32_t sub740 = this->u32(0x740u);
                    recA = this->record(0x3350u);
                    recB = this->record(0x3354u);
                    if (sub740 != 0u)
                    {
                        this->call(C::func_0027DB50, 0x250DA4u, {word(sub740), word(0x3u)});
                    }
                    break;
                }
                case 7: // 1 kinds 0x265
                {
                    const uint32_t sub744 = this->u32(0x744u);
                    recA = this->record(0x3868u);
                    recB = this->record(0x386Cu);
                    if (sub744 != 0u)
                    {
                        this->call(C::ForwardAnimParamPairByIndex, 0x250DD4u, {word(sub744), word(0x2Du)});
                    }
                    break;
                }
                case 8: // 6 kinds 0x205 0x206 0x207 0x208 0x224 0x241
                {
                    recA = this->record(0x16F0u);
                    recB = this->record(0x16F4u);
                    break;
                }
                case 9: // 2 kinds 0x209 0x21f
                {
                    recA = this->record(0x16F0u);
                    recB = this->record(0x16F4u);
                    break;
                }
                case 10: // 3 kinds 0x220 0x221 0x222
                {
                    recA = this->record(0x594u);
                    recB = this->record(0x598u);
                    break;
                }
                case 11: // 1 kinds 0x223
                {
                    recA = this->record(0x2E84u);
                    recB = this->record(0x2E88u);
                    break;
                }
                case 12: // 17 kinds 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f
                {
                    recA = this->record(0x12B8u);
                    recB = this->record(0x12BCu);
                    break;
                }
                default:
                    break;
                }
            }

            void pickC(uint32_t group)
            {
                switch (group)
                {
                case 0: // 62 kinds 0x204 0x212 0x213 0x214 0x215 0x217 0x219 0x227 0x228 0x22b
                {
                    const uint32_t glob = static_cast<uint32_t>(this->template mem<uint16_t>(0x747A50u));
                    if (glob == 0x801u)
                    {
                        recA = this->record(0x578u);
                        recB = this->record(0x580u);
                    }
                    else
                    {
                        if (glob == 0x806u)
                        {
                            recA = this->record(0x578u);
                            recB = this->record(0x580u);
                        }
                        else
                        {
                            recA = this->record(0x578u);
                            recB = this->record(0x57Cu);
                        }
                    }
                    break;
                }
                case 1: // 2 kinds 0x256 0x27e
                {
                    const uint32_t glob = static_cast<uint32_t>(this->template mem<uint16_t>(0x747A50u));
                    if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                    {
                        if (glob == 0x801u)
                        {
                            recA = this->record(0x2C1Cu);
                            recB = this->record(0x2C24u);
                        }
                        else
                        {
                            if (glob == 0x806u)
                            {
                                recA = this->record(0x2C1Cu);
                                recB = this->record(0x2C24u);
                            }
                            else
                            {
                                recA = this->record(0x2C1Cu);
                                recB = this->record(0x2C20u);
                            }
                        }
                    }
                    else
                    {
                        if (glob == 0x801u)
                        {
                            recA = this->record(0x578u);
                            recB = this->record(0x580u);
                        }
                        else
                        {
                            if (glob == 0x806u)
                            {
                                recA = this->record(0x578u);
                                recB = this->record(0x580u);
                            }
                            else
                            {
                                recA = this->record(0x578u);
                                recB = this->record(0x57Cu);
                            }
                        }
                    }
                    break;
                }
                case 2: // 6 kinds 0x202 0x203 0x216 0x229 0x22a 0x24b
                {
                    recA = this->record(0x578u);
                    recB = this->record(0x57Cu);
                    break;
                }
                case 3: // 9 kinds 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
                {
                    recA = this->record(0xE74u);
                    recB = this->record(0xE78u);
                    break;
                }
                case 4: // 13 kinds 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
                {
                    recA = this->record(0xA30u);
                    recB = this->record(0xA34u);
                    break;
                }
                case 5: // 1 kinds 0x279
                {
                    recA = this->record(0x20ACu);
                    recB = this->record(0x20B0u);
                    break;
                }
                case 6: // 1 kinds 0x260
                {
                    recA = this->record(0x316Cu);
                    recB = this->record(0x3170u);
                    break;
                }
                case 7: // 1 kinds 0x264
                {
                    const uint32_t sub740 = this->u32(0x740u);
                    recA = this->record(0x3340u);
                    recB = this->record(0x3344u);
                    if (sub740 != 0u)
                    {
                        this->call(C::func_0027DB50, 0x251320u, {word(sub740), word(0x1u)});
                    }
                    break;
                }
                case 8: // 1 kinds 0x265
                {
                    const uint32_t sub744 = this->u32(0x744u);
                    if (sub744 != 0u)
                    {
                        recA = this->record(0x3858u);
                        recB = this->record(0x385Cu);
                        this->call(C::ForwardAnimParamPairByIndex, 0x2514C8u, {word(sub744), word(0x2Bu)});
                        this->call(C::func_00306200, 0x2514D8u, {this->s(), word(0x1u), word(0x2u)});
                        this->u32(0x16D4u) = static_cast<uint32_t>(this->u32(0x16D4u)) & 0xDFFFFFFFu;
                    }
                    else
                    {
                        recA = this->record(0x3858u);
                        recB = this->record(0x385Cu);
                        this->call(C::func_00306200, 0x2514D8u, {this->s(), word(0x1u), word(0x2u)});
                        this->u32(0x16D4u) = static_cast<uint32_t>(this->u32(0x16D4u)) & 0xDFFFFFFFu;
                    }
                    break;
                }
                case 9: // 6 kinds 0x205 0x206 0x207 0x208 0x224 0x241
                {
                    recA = this->record(0x16D8u);
                    recB = this->record(0x16DCu);
                    break;
                }
                case 10: // 2 kinds 0x209 0x21f
                {
                    recA = this->record(0x16D8u);
                    recB = this->record(0x16DCu);
                    break;
                }
                case 11: // 3 kinds 0x220 0x221 0x222
                {
                    const uint32_t glob = static_cast<uint32_t>(this->template mem<uint16_t>(0x747A50u));
                    if (glob == 0x801u)
                    {
                        recA = this->record(0x578u);
                        recB = this->record(0x580u);
                    }
                    else
                    {
                        if (glob == 0x806u)
                        {
                            recA = this->record(0x578u);
                            recB = this->record(0x580u);
                        }
                        else
                        {
                            recA = this->record(0x578u);
                            recB = this->record(0x57Cu);
                        }
                    }
                    break;
                }
                case 12: // 1 kinds 0x223
                {
                    recA = this->record(0x2E8Cu);
                    recB = this->record(0x2E90u);
                    break;
                }
                case 13: // 17 kinds 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f
                {
                    recA = this->record(0x12A0u);
                    recB = this->record(0x12A4u);
                    break;
                }
                default:
                    break;
                }
            }

            void pickD(uint32_t group)
            {
                switch (group)
                {
                case 0: // 64 kinds 0x204 0x212 0x213 0x214 0x215 0x217 0x219 0x227 0x228 0x22b
                {
                    const uint32_t glob = static_cast<uint32_t>(this->template mem<uint16_t>(0x747A50u));
                    if (glob == 0x801u)
                    {
                        recA = this->record(0x59Cu);
                        recB = this->record(0x5A4u);
                    }
                    else
                    {
                        if (glob == 0x806u)
                        {
                            recA = this->record(0x59Cu);
                            recB = this->record(0x5A4u);
                        }
                        else
                        {
                            recA = this->record(0x59Cu);
                            recB = this->record(0x5A0u);
                        }
                    }
                    break;
                }
                case 1: // 6 kinds 0x202 0x203 0x216 0x229 0x22a 0x24b
                {
                    recA = this->record(0x59Cu);
                    recB = this->record(0x5A0u);
                    break;
                }
                case 2: // 9 kinds 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
                {
                    recA = this->record(0xE94u);
                    recB = this->record(0xE98u);
                    break;
                }
                case 3: // 14 kinds 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
                {
                    recA = this->record(0xA50u);
                    recB = this->record(0xA54u);
                    break;
                }
                case 4: // 1 kinds 0x260
                {
                    recA = this->record(0x316Cu);
                    recB = this->record(0x3170u);
                    break;
                }
                case 5: // 1 kinds 0x264
                {
                    const uint32_t sub740 = this->u32(0x740u);
                    recA = this->record(0x3358u);
                    recB = this->record(0x335Cu);
                    if (sub740 != 0u)
                    {
                        this->call(C::func_0027DB50, 0x251494u, {word(sub740), word(0x4u)});
                    }
                    break;
                }
                case 6: // 1 kinds 0x265
                {
                    const uint32_t sub744 = this->u32(0x744u);
                    if (sub744 != 0u)
                    {
                        recA = this->record(0x3870u);
                        recB = this->record(0x3874u);
                        this->call(C::ForwardAnimParamPairByIndex, 0x2514C8u, {word(sub744), word(0x2Eu)});
                        this->call(C::func_00306200, 0x2514D8u, {this->s(), word(0x1u), word(0x2u)});
                        this->u32(0x16D4u) = static_cast<uint32_t>(this->u32(0x16D4u)) & 0xDFFFFFFFu;
                    }
                    else
                    {
                        recA = this->record(0x3870u);
                        recB = this->record(0x3874u);
                        this->call(C::func_00306200, 0x2514D8u, {this->s(), word(0x1u), word(0x2u)});
                        this->u32(0x16D4u) = static_cast<uint32_t>(this->u32(0x16D4u)) & 0xDFFFFFFFu;
                    }
                    break;
                }
                case 7: // 6 kinds 0x205 0x206 0x207 0x208 0x224 0x241
                {
                    recA = this->record(0x16F8u);
                    recB = this->record(0x16FCu);
                    break;
                }
                case 8: // 2 kinds 0x209 0x21f
                {
                    recA = this->record(0x16F8u);
                    recB = this->record(0x16FCu);
                    break;
                }
                case 9: // 3 kinds 0x220 0x221 0x222
                {
                    const uint32_t glob = static_cast<uint32_t>(this->template mem<uint16_t>(0x747A50u));
                    if (glob == 0x801u)
                    {
                        recA = this->record(0x59Cu);
                        recB = this->record(0x5A4u);
                    }
                    else
                    {
                        if (glob == 0x806u)
                        {
                            recA = this->record(0x59Cu);
                            recB = this->record(0x5A4u);
                        }
                        else
                        {
                            recA = this->record(0x59Cu);
                            recB = this->record(0x5A0u);
                        }
                    }
                    break;
                }
                case 10: // 1 kinds 0x223
                {
                    recA = this->record(0x2E8Cu);
                    recB = this->record(0x2E90u);
                    break;
                }
                case 11: // 17 kinds 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f
                {
                    recA = this->record(0x12C0u);
                    recB = this->record(0x12C4u);
                    break;
                }
                default:
                    break;
                }
            }

            void pickE(uint32_t group)
            {
                switch (group)
                {
                case 0: // 62 kinds 0x204 0x212 0x213 0x214 0x215 0x217 0x219 0x227 0x228 0x22b
                {
                    recA = this->record(0x584u);
                    recB = this->record(0x588u);
                    break;
                }
                case 1: // 2 kinds 0x256 0x27e
                {
                    if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                    {
                        recA = this->record(0x2C28u);
                        recB = this->record(0x2C2Cu);
                    }
                    else
                    {
                        recA = this->record(0x584u);
                        recB = this->record(0x588u);
                    }
                    break;
                }
                case 2: // 6 kinds 0x202 0x203 0x216 0x229 0x22a 0x24b
                {
                    recA = this->record(0x584u);
                    recB = this->record(0x588u);
                    break;
                }
                case 3: // 9 kinds 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
                {
                    recA = this->record(0xE7Cu);
                    recB = this->record(0xE80u);
                    break;
                }
                case 4: // 13 kinds 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
                {
                    recA = this->record(0xA38u);
                    recB = this->record(0xA3Cu);
                    break;
                }
                case 5: // 1 kinds 0x279
                {
                    if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                    {
                        recA = this->record(0x20B4u);
                        recB = this->record(0x20B8u);
                    }
                    else
                    {
                        recA = this->record(0x20BCu);
                        recB = this->record(0x20C0u);
                    }
                    break;
                }
                case 6: // 1 kinds 0x260
                {
                    if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                    {
                        recA = this->record(0x3174u);
                        recB = this->record(0x3178u);
                    }
                    else
                    {
                        recA = this->record(0x317Cu);
                        recB = this->record(0x3180u);
                    }
                    break;
                }
                case 7: // 1 kinds 0x264
                {
                    const uint32_t sub740 = this->u32(0x740u);
                    recA = this->record(0x3348u);
                    recB = this->record(0x334Cu);
                    if (sub740 != 0u)
                    {
                        this->call(C::func_0027DB50, 0x2517ECu, {word(sub740), word(0x2u)});
                    }
                    break;
                }
                case 8: // 1 kinds 0x265
                {
                    const uint32_t sub744 = this->u32(0x744u);
                    if (sub744 != 0u)
                    {
                        recA = this->record(0x3860u);
                        recB = this->record(0x3864u);
                        this->call(C::ForwardAnimParamPairByIndex, 0x251958u, {word(sub744), word(0x2Cu)});
                        this->call(C::func_00306200, 0x251968u, {this->s(), word(0x1u), word(0x2u)});
                    }
                    else
                    {
                        recA = this->record(0x3860u);
                        recB = this->record(0x3864u);
                        this->call(C::func_00306200, 0x251968u, {this->s(), word(0x1u), word(0x2u)});
                    }
                    break;
                }
                case 9: // 6 kinds 0x205 0x206 0x207 0x208 0x224 0x241
                {
                    recA = this->record(0x16E0u);
                    recB = this->record(0x16E4u);
                    break;
                }
                case 10: // 2 kinds 0x209 0x21f
                {
                    recA = this->record(0x16E0u);
                    recB = this->record(0x16E4u);
                    break;
                }
                case 11: // 3 kinds 0x220 0x221 0x222
                {
                    recA = this->record(0x584u);
                    recB = this->record(0x588u);
                    break;
                }
                case 12: // 1 kinds 0x223
                {
                    recA = this->record(0x2E94u);
                    recB = this->record(0x2E98u);
                    break;
                }
                case 13: // 17 kinds 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f
                {
                    recA = this->record(0x12A8u);
                    recB = this->record(0x12ACu);
                    break;
                }
                default:
                    break;
                }
            }

            void pickF(uint32_t group)
            {
                switch (group)
                {
                case 0: // 64 kinds 0x204 0x212 0x213 0x214 0x215 0x217 0x219 0x227 0x228 0x22b
                {
                    recA = this->record(0x5A8u);
                    recB = this->record(0x5ACu);
                    break;
                }
                case 1: // 6 kinds 0x202 0x203 0x216 0x229 0x22a 0x24b
                {
                    recA = this->record(0x5A8u);
                    recB = this->record(0x5ACu);
                    break;
                }
                case 2: // 9 kinds 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
                {
                    recA = this->record(0xE9Cu);
                    recB = this->record(0xEA0u);
                    break;
                }
                case 3: // 14 kinds 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
                {
                    recA = this->record(0xA58u);
                    recB = this->record(0xA5Cu);
                    break;
                }
                case 4: // 1 kinds 0x260
                {
                    if (static_cast<int16_t>(this->u16(0x54Au)) > 0)
                    {
                        recA = this->record(0x3174u);
                        recB = this->record(0x3178u);
                    }
                    else
                    {
                        recA = this->record(0x317Cu);
                        recB = this->record(0x3180u);
                    }
                    break;
                }
                case 5: // 1 kinds 0x264
                {
                    const uint32_t sub740 = this->u32(0x740u);
                    recA = this->record(0x3360u);
                    recB = this->record(0x3364u);
                    if (sub740 != 0u)
                    {
                        this->call(C::func_0027DB50, 0x251924u, {word(sub740), word(0x5u)});
                    }
                    break;
                }
                case 6: // 1 kinds 0x265
                {
                    const uint32_t sub744 = this->u32(0x744u);
                    if (sub744 != 0u)
                    {
                        recA = this->record(0x3878u);
                        recB = this->record(0x387Cu);
                        this->call(C::ForwardAnimParamPairByIndex, 0x251958u, {word(sub744), word(0x2Fu)});
                        this->call(C::func_00306200, 0x251968u, {this->s(), word(0x1u), word(0x2u)});
                    }
                    else
                    {
                        recA = this->record(0x3878u);
                        recB = this->record(0x387Cu);
                        this->call(C::func_00306200, 0x251968u, {this->s(), word(0x1u), word(0x2u)});
                    }
                    break;
                }
                case 7: // 6 kinds 0x205 0x206 0x207 0x208 0x224 0x241
                {
                    recA = this->record(0x1700u);
                    recB = this->record(0x1704u);
                    break;
                }
                case 8: // 2 kinds 0x209 0x21f
                {
                    recA = this->record(0x1700u);
                    recB = this->record(0x1704u);
                    break;
                }
                case 9: // 3 kinds 0x220 0x221 0x222
                {
                    recA = this->record(0x5A8u);
                    recB = this->record(0x5ACu);
                    break;
                }
                case 10: // 1 kinds 0x223
                {
                    recA = this->record(0x2E94u);
                    recB = this->record(0x2E98u);
                    break;
                }
                case 11: // 17 kinds 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f
                {
                    recA = this->record(0x12C8u);
                    recB = this->record(0x12CCu);
                    break;
                }
                default:
                    break;
                }
            }

            void pickG(uint32_t group)
            {
                switch (group)
                {
                case 0: // 62 kinds 0x212 0x213 0x214 0x215 0x216 0x217 0x219 0x227 0x228 0x229
                {
                    recA = this->record(0x58Cu);
                    recB = this->record(0x590u);
                    break;
                }
                case 1: // 14 kinds 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
                {
                    recA = this->record(0xA40u);
                    recB = this->record(0xA44u);
                    break;
                }
                case 2: // 1 kinds 0x260
                {
                    recA = this->record(0xA40u);
                    recB = this->record(0xA44u);
                    break;
                }
                case 3: // 1 kinds 0x264
                {
                    recA = this->record(0x3348u);
                    recB = this->record(0x334Cu);
                    break;
                }
                case 4: // 1 kinds 0x265
                {
                    recA = this->record(0x3860u);
                    recB = this->record(0x3864u);
                    break;
                }
                case 5: // 9 kinds 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
                {
                    recA = this->record(0xE84u);
                    recB = this->record(0xE88u);
                    break;
                }
                case 6: // 6 kinds 0x205 0x206 0x207 0x208 0x224 0x241
                {
                    recA = this->record(0x16E8u);
                    recB = this->record(0x16ECu);
                    break;
                }
                case 7: // 2 kinds 0x209 0x21f
                {
                    recA = this->record(0x16E8u);
                    recB = this->record(0x16ECu);
                    break;
                }
                case 8: // 3 kinds 0x220 0x221 0x222
                {
                    recA = this->record(0x58Cu);
                    recB = this->record(0x590u);
                    break;
                }
                case 9: // 1 kinds 0x223
                {
                    recA = this->record(0x2E9Cu);
                    recB = this->record(0x2EA0u);
                    break;
                }
                case 10: // 17 kinds 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f
                {
                    recA = this->record(0x12B0u);
                    recB = this->record(0x12B4u);
                    break;
                }
                default:
                    break;
                }
            }

            void pickH(uint32_t group)
            {
                switch (group)
                {
                case 0: // 62 kinds 0x212 0x213 0x214 0x215 0x216 0x217 0x219 0x227 0x228 0x229
                {
                    recA = this->record(0x5B0u);
                    recB = this->record(0x5B4u);
                    break;
                }
                case 1: // 14 kinds 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
                {
                    recA = this->record(0xA60u);
                    recB = this->record(0xA64u);
                    break;
                }
                case 2: // 1 kinds 0x260
                {
                    recA = this->record(0xA40u);
                    recB = this->record(0xA44u);
                    break;
                }
                case 3: // 1 kinds 0x264
                {
                    recA = this->record(0x3360u);
                    recB = this->record(0x3364u);
                    break;
                }
                case 4: // 1 kinds 0x265
                {
                    recA = this->record(0x3878u);
                    recB = this->record(0x387Cu);
                    break;
                }
                case 5: // 9 kinds 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
                {
                    recA = this->record(0xEA4u);
                    recB = this->record(0xEA8u);
                    break;
                }
                case 6: // 6 kinds 0x205 0x206 0x207 0x208 0x224 0x241
                {
                    recA = this->record(0x1708u);
                    recB = this->record(0x170Cu);
                    break;
                }
                case 7: // 2 kinds 0x209 0x21f
                {
                    recA = this->record(0x1708u);
                    recB = this->record(0x170Cu);
                    break;
                }
                case 8: // 3 kinds 0x220 0x221 0x222
                {
                    recA = this->record(0x5B0u);
                    recB = this->record(0x5B4u);
                    break;
                }
                case 9: // 1 kinds 0x223
                {
                    recA = this->record(0x2E9Cu);
                    recB = this->record(0x2EA0u);
                    break;
                }
                case 10: // 17 kinds 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f
                {
                    recA = this->record(0x12D0u);
                    recB = this->record(0x12D4u);
                    break;
                }
                default:
                    break;
                }
            }


            bool hpUp() const { return static_cast<int16_t>(this->u16(0x54Au)) > 0; }

            // +0x2F4 / +0x2F5 / +0x2F7 = 0 / +0x2F6 = 0
            void ending(uint8_t mode, uint8_t phase)
            {
                this->u8(0x2F7u) = uint8_t{0};
                this->u8(0x2F5u) = phase;
                this->u8(0x2F4u) = mode;
                this->u8(0x2F6u) = uint8_t{0};
            }
            // the death after the slide: the crushed flag (+0x16D4), the flag +0x1644, then func_0025FE30 picks the phase
            void ends(uint32_t raDie)
            {
                if ((this->u32(0x16D4u) & 0x100000u) != 0u)
                {
                    ending(2, 2);
                    return;
                }
                if ((this->u32(0x1644u) & 0x800000u) != 0u)
                {
                    ending(2, 3);
                    return;
                }
                if (this->call(C::func_0025FE30, raDie, {this->s(), word(0x1000000u), word(0u)}) == 0u)
                    ending(2, 1);
                else
                    ending(2, 2);
            }
            // the hit unit's aim, else the next
            void aim(uint32_t raAim, uint32_t raNext)
            {
                if (this->call(C::func_00274E98, raAim, {this->s()}) != 0u)
                    return;
                this->call(C::func_00274FE8, raNext, {this->s()});
            }

            // the speed (+0x5C0) x `scale` onto the null speed (+0x330), then the null speeds
            void slideBy(float scale, uint32_t raRotation, uint32_t raSpeed)
            {
                this->copy16(this->spAt(0x10u), this->self + 0x5C0u);
                this->scaleXyz(this->spAt(0x10u), scale);
                this->copy16(this->spAt(0x00u), this->spAt(0x10u));
                this->copy3(this->self + 0x330u, this->spAt(0x00u));
                this->nullSpeeds(raRotation, raSpeed);
            }

            // the sounds by kind
            void kindSounds()
            {
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                const bool single = no == 0x226u || (no >= 0x20Fu && no < 0x212u) || (no >= 0x270u && no < 0x275u);
                if (single)
                    this->sound(0x250F84u, 1u, 0x1Eu);
                else
                {
                    this->sound(0x250F30u, 0u, 0x2Bu);
                    this->sound(0x250F54u, 0u, 0x2Eu);
                }
            }

            // step 0
            void start()
            {
                if (this->u32(0x6ECu) != 0u)
                {
                    const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                    bool never = false;
                    for (const uint32_t kind : kNoRelease2)
                        never = never || kind == no;
                    if (!never && (this->irand(0x250974u) & 3u) == 0u)
                        this->call(C::ReleaseField6EC, 0x250988u, {this->s()});
                }
                const uint32_t striker = this->u32(0x698u);
                this->u32(0x1710u) = 0u;
                bool quick = striker == 0u || this->u8(0x2F7u) == 1u;
                if (!quick)
                {
                    if (this->u8(0x2F7u) == 0u)
                    {
                        this->copy16(this->spAt(0x00u), striker + 0x10u);
                        const float z = this->template local<float>(0x08u);
                        const float x = this->template local<float>(0x00u);
                        const float angle = this->callF(C::capVu0Atan2, 0x2509CCu, {}, {x, z});
                        const float yaw = this->f32(0x104u);
                        float turn = this->callF(C::Turn_dest_dir, 0x2509E0u, {}, {yaw, angle, kPi});
                        if (flt(turn, 0.0f))
                            turn = -turn;
                        if (flt(turn, kHalfPi2))
                        {
                            this->u8(0x2F7u) = uint8_t{1};
                            this->f32(0x104u) = angle;
                        }
                        else
                        {
                            const float sum = fadd(angle, kPi);
                            this->f32(0x104u) = sum;
                            const float turned = this->callF(C::Adjust_theta, 0x250A38u, {}, {sum});
                            this->f32(0x104u) = turned;
                        }
                    }
                    this->f32(0x604u) = 30.0f;
                    this->f32(0x5C8u) = 1.5f;
                    this->f32(0x5CCu) = 1.0f;
                }
                else
                {
                    this->f32(0x604u) = 5.0f;
                    this->f32(0x5C8u) = bitsToFloat(0x3E99999Au);
                    this->u8(0x2F7u) = uint8_t{1};
                }
                this->u32(0x5C0u) = 0u;
                this->u32(0x5C4u) = 0u;
                if (this->call(C::func_002740D8, 0x250A98u, {this->s()}) != 0u)
                {
                    const uint32_t roll = this->irand(0x250AA8u);
                    this->u8(0x17C3u) = static_cast<uint8_t>((roll & 1u) != 0u ? 1u : 0u);
                }
                blendFrames = this->blend(0x250AC8u);
                const uint32_t mode = this->u8(0x2F7u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u)) - 0x202u;
                if (mode == 1u)
                {
                    pickB(no < 0x7Du ? kB[no] : kBDefault);
                    this->startMotion(0x250E50u, recA, recB, 3u, 0.0f, blendFrames);
                }
                else if (mode == 2u)
                {
                    this->f32(0x5C8u) = -this->f32(0x5C8u);
                    this->moveMotion(0x250E68u);
                }
                else
                {
                    pickA(no < 0x7Du ? kA[no] : kADefault);
                    this->startMotion(0x250C98u, recA, recB, 3u, 0.0f, blendFrames);
                    this->f32(0x5C8u) = -this->f32(0x5C8u);
                }
                this->u32(0x600u) = 0u;
                this->u32(0x5F4u) = 0u;
                const uint32_t base = this->call(fn::kSeBase, 0x250E80u, {this->s()});
                this->sound(0x250EACu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xCu))));
                this->call(C::func_00292E80, 0x250EB8u, {word(kEmManage)});
                this->call(C::func_002717D0, 0x250EC0u, {this->s()});
                kindSounds();
                this->call(C::InitRenderStruct, 0x250FA0u, {this->s(), word(0x58u), word(4u), word(0u), word(2u), word(0u)});
                this->call(C::InitRenderStruct, 0x250FBCu, {this->s(), word(0x58u), word(8u), word(0u), word(2u), word(0u)});
                this->nextStepInto(); // [fr]
            }

            // the first part's yaw (+0x108) turns toward Gene's head for the mode 2's flight
            uint32_t firstPart()
            {
                const uint32_t count = this->u8(0x2B4u);
                this->template local<uint32_t>(0u) = count;
                if (count == 0u)
                    return 0u;
                const uint32_t children = this->u32(0x278u);
                return static_cast<uint32_t>(this->template mem<uint32_t>(children));
            }

            // step 1
            void fly()
            {
                const uint32_t mode = this->u8(0x2F7u);
                bool moved = true;
                if (mode == 2u)
                {
                    const uint32_t pos = this->playerPos(0x250FE0u);
                    this->call(C::SetTgtTurn, 0x250FF8u, {this->s(), word(pos)}, {kEighthPi});
                    if (this->u8(0x2F7u) == mode)
                    {
                        const uint32_t part = firstPart();
                        const float step = fmul(this->f32(0x5A8u), kSixthPi);
                        const float sum = fadd(this->template mem<float>(part + 0x108u), step);
                        this->template mem<float>(part + 0x108u) = sum;
                        const float turned = this->callF(C::Adjust_theta, 0x251048u, {}, {sum});
                        this->template mem<float>(part + 0x108u) = turned;
                        moved = false;
                    }
                }
                if (moved)
                    this->moveMotion(0x251058u);
                // v *= 1 per rate, the null speed: at 60 FPS the same
                slideBy(this->f32(0x5A8u), 0x2510BCu, 0x2510C8u);
                if (flt(this->f32(0x54Cu), 3.0f))
                    this->f32(0x54Cu) = 3.0f;
                this->call(C::func_00262750, 0x2510F0u, {this->s(), word(1u)});
                const uint32_t wall = this->call(C::func_00271EB0, 0x2510F8u, {this->s()});
                if (wall != 0u && wall < 3u)
                    return;
                const float reach = this->callF(C::capVu0MagnitudeSqXZ, 0x251114u, {word(this->self + 0x490u), word(this->u32(0xF0u))}, {});
                const float rate = this->f32(0x5A8u);
                if (flt(reach, fmul(rate, rate)))
                {
                    const int32_t before = this->i32(0x5F4u);
                    const int32_t n = this->held() ? before : static_cast<int32_t>(static_cast<uint32_t>(before) + 1u); // [fr] km_fps60_countup_self
                    this->i32(0x5F4u) = n;
                    if (n >= 6)
                    {
                        this->u8(0x2F6u) = uint8_t{2};
                        return;
                    }
                }
                const float timer = fadd(this->f32(0x600u), this->f32(0x5A8u));
                const float limit = this->f32(0x604u);
                this->f32(0x600u) = timer;
                if (fle(limit, timer) && (this->u32(0x16D0u) & 0x4000000u) != 0u)
                {
                    this->u8(0x2F6u) = uint8_t{6};
                    return;
                }
                if (flt(90.0f, this->f32(0x600u)))
                {
                    this->u8(0x2F7u) = uint8_t{1};
                    this->u8(0x2F5u) = uint8_t{2};
                    this->u8(0x2F4u) = uint8_t{2};
                    this->u8(0x2F6u) = uint8_t{0};
                }
            }

            // step 2
            void landStart()
            {
                blendFrames = this->blend(0x2511C4u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u)) - 0x202u;
                if (this->u8(0x2F7u) == 0u)
                    pickC(no < 0x7Du ? kC[no] : kCDefault);
                else
                    pickD(no < 0x7Du ? kD[no] : kDDefault);
                if (this->u32(0x6F4u) != 0u)
                {
                    const int32_t whole = static_cast<int16_t>(this->u16(0x548u));
                    const int32_t half = (whole + (whole < 0 ? 1 : 0)) >> 1;
                    if (!(half < static_cast<int16_t>(this->u16(0x54Au))))
                    {
                        if ((this->irand(0x2515A8u) & 1u) != 0u)
                        {
                            this->call(C::func_001CF4A8, 0x2515BCu, {word(this->u32(0x6F4u))});
                            this->u32(0x6F4u) = 0u;
                        }
                    }
                }
                this->startMotion(0x2515E4u, recA, recB, 3u, 0.0f, blendFrames);
                if (flt(this->f32(0x54Cu), 8.0f))
                    this->f32(0x54Cu) = 8.0f;
                this->u32(0x600u) = 0u;
                this->u32(0x5FCu) = 0u;
                this->nextStepInto(); // [fr]
            }

            // step 3
            void landMove()
            {
                this->u16(0x434u) = static_cast<uint16_t>(static_cast<uint32_t>(this->u16(0x434u)) | 8u);
                if (this->moveMotion(0x251628u))
                    this->u32(0x5FCu) = 1u;
                if ((static_cast<uint32_t>(this->seqFlags()) & 0x10u) != 0u)
                    this->u32(0x5FCu) = 1u;
                if (this->u32(0x5FCu) != 0u && (this->u32(0x16D0u) & 0x4000000u) != 0u)
                    this->u8(0x2F6u) = uint8_t{4};
                this->nullSpeeds(0x25167Cu, 0x251688u);
                const float timer = fadd(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = timer;
                if (flt(60.0f, timer))
                {
                    this->u8(0x2F5u) = uint8_t{2};
                    this->u8(0x2F7u) = uint8_t{1};
                    this->u8(0x2F4u) = uint8_t{2};
                    this->u8(0x2F6u) = uint8_t{0};
                }
                this->call(C::func_00262750, 0x2516D0u, {this->s(), word(4u)});
            }

            // step 4
            void thirdStart()
            {
                blendFrames = this->blend(0x2516E0u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u)) - 0x202u;
                if (this->u8(0x2F7u) == 0u)
                    pickE(no < 0x7Du ? kE[no] : kEDefault);
                else
                    pickF(no < 0x7Du ? kF[no] : kFDefault);
                this->startMotion(0x2519E4u, recA, recB, 3u, 0.0f, blendFrames);
                this->u16(0x56Eu) = uint16_t{1};
                this->nextStepInto(); // [fr]
            }

            // the kinds whose grounded slide does not look at the pending flag
            static bool settledKind(uint32_t no)
            {
                if (no < 0x266u)
                {
                    if (no >= 0x264u || no == 0x256u)
                        return true;
                    if (no < 0x257u)
                        return no >= 0x220u && no < 0x224u;
                    return no == 0x260u;
                }
                if (no == 0x279u)
                    return true;
                if (no < 0x27Au)
                    return no == 0x26Au;
                return no == 0x27Eu;
            }

            // step 5
            void thirdMove()
            {
                if (this->moveMotion(0x251A00u))
                {
                    const uint32_t no = static_cast<uint32_t>(this->i32(0x564u));
                    if (no == 0x264u || no == 0x265u)
                    {
                        if (hpUp())
                            this->recover(0x251AE8u);
                        else
                        {
                            this->u8(0x2F7u) = uint8_t{0};
                            this->u8(0x2F4u) = uint8_t{2};
                            this->u8(0x2F5u) = uint8_t{0};
                            this->u8(0x2F6u) = uint8_t{0};
                        }
                        return;
                    }
                    if (!hpUp())
                    {
                        ends(0x251A98u);
                        return;
                    }
                    if (no == 0x260u)
                    {
                        this->recover(0x251AE8u);
                        return;
                    }
                    if (no == 0x256u || no == 0x279u || no == 0x27Eu)
                    {
                        if (this->u8(0x2F7u) == 0u)
                            this->recover(0x251AE8u);
                        else
                            this->call(C::func_00274FE8, 0x251F20u, {this->s()});
                        return;
                    }
                    aim(0x251F10u, 0x251F20u);
                    return;
                }
                this->nullSpeeds(0x251B00u, 0x251B0Cu);
                if ((static_cast<uint32_t>(this->seqFlags()) & 0x10u) == 0u)
                    return;
                if (!hpUp())
                {
                    ends(0x251B78u);
                    return;
                }
                if (settledKind(static_cast<uint32_t>(this->i32(0x564u))))
                    return;
                if (this->u8(0x17C1u) == 0u)
                    return;
                if (static_cast<int16_t>(this->u16(0x56Eu)) == 0)
                    return;
                if (this->call(C::func_0026F1D8, 0x251C14u, {this->s()}) != 0u)
                    return;
                const float depth = this->f32(0x618u);
                this->u16(0x56Eu) = uint16_t{0};
                if (!flt(depth, 4.0f))
                    return;
                if ((this->irand(0x251C44u) & 3u) == 0u)
                {
                    const uint32_t level = this->call(C::cCoreSave_getGameLevel, 0x251C58u, {word(kCoreSave)});
                    if (static_cast<int32_t>(level) < 3)
                        return;
                }
                this->u8(0x2F4u) = uint8_t{1};
                this->f32(0x54Cu) = 5.0f;
                this->u8(0x2F5u) = uint8_t{0x14};
                this->u8(0x2F6u) = uint8_t{0};
                this->u8(0x2F7u) = uint8_t{0};
            }

            // step 6
            void fourthStart()
            {
                blendFrames = this->blend(0x251C94u);
                const uint32_t no = static_cast<uint32_t>(this->i32(0x564u)) - 0x205u;
                if (this->u8(0x2F7u) == 0u)
                    pickG(no < 0x75u ? kG[no] : kGDefault);
                else
                    pickH(no < 0x75u ? kH[no] : kHDefault);
                this->startMotion(0x251E7Cu, recA, recB, 5u, 0.0f, blendFrames);
                this->nextStepInto(); // [fr]
            }

            // step 7
            void fourthMove()
            {
                if (this->moveMotion(0x251E90u))
                {
                    if (hpUp())
                        aim(0x251F10u, 0x251F20u);
                    else
                        ends(0x251EF0u);
                    return;
                }
                // z x 0.95, the speed a frame: at 60 FPS z x root, the speed's share d k / (r + .. + r^k)
                const float z = this->f32(0x5C8u);
                const float d = bitsToFloat(0x3F733333u);
                const float r = rate::root(d);
                float sum = 0.0f, power = 1.0f;
                for (uint32_t i = 0; i < rate::k(); ++i)
                    sum += power *= r;
                const float scale = this->f32(0x5A8u) * (sum > 0.0f ? d * static_cast<float>(rate::k()) / sum : 1.0f); // [fr] km_rate_em_slide_rate
                this->f32(0x5C8u) = z * rate::root(d); // [fr] km_rate_em_root_f0f0f1
                slideBy(scale, 0x251FA0u, 0x251FACu);
                if ((static_cast<uint32_t>(this->seqFlags()) & 0x10u) == 0u)
                    return;
                if (hpUp())
                    return;
                ends(0x252018u);
            }

            void run()
            {
                const uint32_t flags = this->u32(0x16D0u);
                const uint32_t step = this->step();
                this->u32(0x16D0u) = flags | 0x1000u;
                switch (step)
                {
                case 0:
                    start();
                    fly();
                    break;
                case 1:
                    fly();
                    break;
                case 2:
                    landStart();
                    landMove();
                    break;
                case 3:
                    landMove();
                    break;
                case 4:
                    thirdStart();
                    thirdMove();
                    break;
                case 5:
                    thirdMove();
                    break;
                case 6:
                    fourthStart();
                    fourthMove();
                    break;
                case 7:
                    fourthMove();
                    break;
                default:
                    break;
                }
            }
        };

        template <class Env, template <class> class Fn>
        bool hit(Env &env, R5900Context *ctx)
        {
            Fn<Env> h(env, ctx);
            if (!h.begin())
                return false;
            h.run();
            return h.leave();
        }
        template <template <class> class Fn>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(
                handlerNative(name, address, size, "em_hits_f", true, &guest::onFiber<&hit<RealEnv, Fn>>, &hit<ShadowEnv, Fn>));
        }
    }

    // Family "em_hits_f" (KAMITE_NATIVE_OFF=em_hits_f: the recompiled functions with their hooks).
    void registerHitsFNatives()
    {
        add<S24A0B0>("func_0024A0B0", 0x24A0B0u, 0x468u);
        add<S259548>("func_00259548", 0x259548u, 0x540u);
        add<S256898>("func_00256898", 0x256898u, 0xCC8u);
        add<S253048>("func_00253048", 0x253048u, 0xDA0u);
        add<S24F638>("func_0024F638", 0x24F638u, 0x12A0u);
        add<S2508D8>("func_002508D8", 0x2508D8u, 0x1798u);
    }
}
