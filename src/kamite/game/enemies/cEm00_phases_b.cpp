// Mode 0's phase handlers, part B, native (family "em_phases_b"). The decomp has not matched any of them; they are written from the
// disassembly. Each is a step machine on the step byte (+0x2F6), one update a call: an even step starts a motion and falls into
// the odd one that plays it (the jump table's entry is the step's label, so the start runs on into its play).
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they are what the fps60 hooks
// of the recompiled functions did (recomp/kamite.toml): the step stores the step hold reads (stepInto), the countdowns that step
// once a 30 FPS frame, the attack's contact and the rates.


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
            void stepAdd1() const { step() = static_cast<uint8_t>(static_cast<uint32_t>(step()) + 1u); } // a plain store (no hook)

            float callF(uint32_t target, uint32_t ra, std::initializer_list<Arg> args, std::initializer_list<float> floats)
            {
                this->call(target, ra, args, floats);
                return this->f0();
            }

            uint32_t blend(uint32_t ra) { return this->call(C::Obj0000_Get_Byte_17C3, ra, {this->s()}) & 0xFFFFu; }
            void recover(uint32_t ra) { this->call(C::func_002705D8, ra, {this->s()}); }
            void solidsOff(uint32_t ra) { this->call(C::SetActive, ra, {word(kSolids), this->s(), word(0u)}); }
            // The pair of records at `offset` / `offset + 4` of the pack, started as a motion
            void play(uint32_t ra, uint32_t offset, uint32_t blendFrames, float start = 0.0f)
            {
                this->startMotion(ra, this->record(offset), this->record(offset + 4u), 3u, start, blendFrames);
            }
            // Getplayer(), then its position pointer
            uint32_t player(uint32_t ra) { return this->call(C::Getplayer, ra, {}); }
            uint32_t playerPos(uint32_t ra)
            {
                const uint32_t gene = player(ra);
                return static_cast<uint32_t>(mem<uint32_t>(gene + 0xF0u));
            }
            // the turn of a step toward Gene's position: rate x step
            void turnToGene(uint32_t raPlayer, uint32_t raTurn, float stepRad)
            {
                const uint32_t pos = playerPos(raPlayer);
                this->turnTo(raTurn, pos, stepRad);
            }

            // The end of the common phases' update: func_00260B30, then the sequence's bits 0 / 1 (+0x3AC) open the hit window
            // (+0x16F8 = 10, flag +0x1000 and +0x5FC) and +0x5FC closes the flag +0x400 of +0x16D4
            void closeUpdate(uint32_t ra)
            {
                this->call(C::func_00260B30, ra, {this->s()});
                if (static_cast<uint32_t>(seqFlags()) & 0x3u)
                {
                    const uint32_t flags = u32(0x16D0u);
                    u32(0x16F8u) = 0xAu;
                    u32(0x5FCu) = 1u;
                    u32(0x16D0u) = flags | 0x1000u;
                }
                if (u32(0x5FCu) != 0u)
                    u32(0x16D4u) = static_cast<uint32_t>(u32(0x16D4u)) & 0xFFFFFBFFu;
            }
            // Gene hurt (cEmManage_CkPlSorry) or caught (CkPlCatched) by anyone
            bool geneHeld(uint32_t raSorry, uint32_t raCatched)
            {
                if (this->call(C::cEmManage_CkPlSorry, raSorry, {word(kEmManage)}) != 0u)
                    return true;
                return this->call(C::cEmManage_CkPlCatched, raCatched, {word(kEmManage)}) != 0u;
            }
            static float magnitude(float x) { return flt(x, 0.0f) ? -x : x; }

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
            // sceVu0ApplyMatrix(dst, matrix, src)
            void apply(uint32_t ra, uint32_t dst, uint32_t matrix, uint32_t src)
            {
                this->call(C::sceVu0ApplyMatrix, ra, {word(dst), word(matrix), word(src)});
            }
            // ChkLine(from, to, hit, 0, flags, 0, 0, 0) with the stack words 0, 0, 0, 0, `last`
            uint32_t chkLine(uint32_t ra, uint32_t from, uint32_t to, uint32_t hit, uint32_t flags, uint32_t last)
            {
                for (const uint32_t o : {0x00u, 0x08u, 0x10u, 0x18u})
                    local<uint32_t>(o) = 0u;
                local<uint32_t>(0x20u) = last;
                return this->call(C::ChkLine, ra, {word(from), word(to), word(hit), word(0u), word(flags), word(0u), word(0u), word(0u)});
            }
        };

        constexpr float kPi64 = std::bit_cast<float>(0x3D490FDBu); // pi / 64
        constexpr uint32_t kFunc260890 = 0x260890u;                // func_00260890(self, n)
        constexpr float kEighthPi = std::bit_cast<float>(0x3EC90FDBu); // pi / 8
        constexpr float kThirdPi = std::bit_cast<float>(0x3F860A92u);  // pi / 3
        constexpr uint32_t kVecLength = 0x101E28u;                     // the length of the vector (xyz) at a0, in f0
        constexpr uint32_t kAttackDecision = 0x262AA8u;                // func_00262AA8(self): nonzero when it chose an action
        constexpr uint32_t kSin = 0x1F7EF0u;           // sin(f12) in f0
        constexpr uint32_t kLengthSq = 0x1F7E28u;      // the squared length (xyz) of the vector at a0, in f0
        constexpr uint32_t kHeld26F328 = 0x26F328u;    // func_0026F328(self)
        constexpr uint32_t kFunc147C40 = 0x147C40u;    // func_00147C40(matrix, vector)
        constexpr uint32_t kRand01 = 0x31D000u;        // a float in f0
        constexpr uint32_t kFunc26E7A8 = 0x26E7A8u;    // func_0026E7A8(self, position)
        constexpr float kTwelfthPi = std::bit_cast<float>(0x3E860A92u); // pi / 12
        constexpr uint32_t kFunc270DB0 = 0x270DB0u;    // func_00270DB0(self): nonzero when the hit ends the phase
        constexpr uint32_t kFunc129718 = 0x129718u;    // func_00129718(gene, self, n)
        constexpr uint32_t kRand31CEF8 = 0x31CEF8u;    // a random integer in v0
        constexpr uint32_t kFunc1D0560 = 0x1D0560u;    // func_001D0560(other, flag)
        constexpr uint32_t kFunc26F1D8 = 0x26F1D8u;    // func_0026F1D8(self)
        constexpr uint32_t kFunc271148 = 0x271148u;    // func_00271148(self)
        constexpr uint32_t kFunc271298 = 0x271298u;    // func_00271298(self)

        // ================================================================================================================
        // func_00241908: step 0 starts a motion (record pair +0x10A8, 10 frames) and the timer +0x600 (by the game level: 750,
        // 600 at level 2, 450 at 3 - 5), step 1 turns the enemy toward yaw 0 (the rate x pi / 32 a frame) and plays it; when the
        // timer has run out, or the flag +0x20000000 is up, or either of the manager's two objects (+0x56C, +0x568) is missing
        // or has no health (halfword +0x54A not above 0) it goes on to step 2 (a 60 frame wait, step 3), after which it hands the
        // enemy on to the phase 0x75 with its speeds and angles at the values the next phase starts from.
        // ================================================================================================================
        template <class Env>
        struct S241908 : Step<Env, 0x30u>
        {
            using B = Step<Env, 0x30u>;
            using B::B;

            void start()
            {
                const uint32_t b = this->blend(0x241964u);
                this->startMotion(0x241990u, this->record(0x10A8u), this->record(0x10ACu), 10u, 0.0f, b);
                const uint32_t level = this->call(C::cCoreSave_getGameLevel, 0x24199Cu, {word(kCoreSave)});
                const uint32_t index = level - 1u;
                float timer = 750.0f;
                if (index < 5u)
                    timer = index == 0u ? 750.0f : index == 1u ? 600.0f : 450.0f;
                this->f32(0x600u) = timer;
                this->nextStepInto(); // [fr]
            }

            // the plain part of the motion's frames: both go on with the flags +0x30000 and the speeds nulled
            void playMotion(uint32_t raMove, uint32_t raRotation, uint32_t raSpeed)
            {
                this->moveMotion(raMove);
                this->nullSpeeds(raRotation, raSpeed);
            }

            void play1()
            {
                const float limit = fmul(this->f32(0x5A8u), kPi32);
                const float yaw = this->f32(0x104u);
                this->u8(0x617u) = uint8_t{1};
                const float turn = this->callF(C::Turn_dest_dir, 0x241A34u, {}, {yaw, 0.0f, limit});
                const float turned = fadd(this->f32(0x104u), turn);
                this->f32(0x104u) = turned;
                const float adjusted = this->callF(C::Adjust_theta, 0x241A48u, {}, {turned});
                this->f32(0x104u) = adjusted;
                this->f32(0x54Cu) = 3.0f;
                this->orFlags(0x30000u);
                playMotion(0x241A78u, 0x241A84u, 0x241A90u);
                bool over = (static_cast<uint32_t>(this->emFlags()) & 0x20000000u) != 0u;
                const uint32_t first = this->template mem<uint32_t>(kEmManage + 0x56Cu);
                if (first == 0u || !(static_cast<int32_t>(this->template mem<int16_t>(first + 0x54Au)) > 0))
                    over = true;
                const uint32_t second = this->template mem<uint32_t>(kEmManage + 0x568u);
                if (second == 0u || !(static_cast<int32_t>(this->template mem<int16_t>(second + 0x54Au)) > 0))
                    over = true;
                const float timer = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = timer;
                if (fle(timer, 0.0f))
                    over = true;
                if (over)
                    this->step() = uint8_t{2};
            }

            void start2()
            {
                this->f32(0x600u) = 60.0f;
                this->nextStepInto(); // [fr]
            }

            void play3()
            {
                this->orFlags(0x30000u);
                this->f32(0x54Cu) = 3.0f;
                this->u8(0x617u) = uint8_t{1};
                playMotion(0x241B7Cu, 0x241B88u, 0x241B94u);
                const float timer = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = timer;
                if (!fle(timer, 0.0f))
                    return;
                this->f32(0x1748u) = 300.0f;
                this->f32(0x6D0u) = std::bit_cast<float>(0x3FFA1CACu);
                this->f32(0x6D4u) = 4.0f;
                this->f32(0x6D8u) = std::bit_cast<float>(0xC16DF3B6u);
                this->f32(0x6E0u) = 0.0f;
                this->u8(0x2F5u) = uint8_t{0x75};
                this->u8(0x2F7u) = uint8_t{0};
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
            }

            void run()
            {
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start();
                    [[fallthrough]];
                case 1:
                    play1();
                    return;
                case 2:
                    start2();
                    [[fallthrough]];
                case 3:
                    play3();
                    return;
                default:
                    return;
                }
            }
        };

        // ================================================================================================================
        // func_00245A18: step 0 starts a motion (pack +0x3538) and a render mark, step 1 turns toward Gene and plays it; at the
        // sequence's bit 0 it picks a sub-phase +0x2F7 (by the game level: 2, 3 or 5 of them; one in two leaves for step 4 when
        // Gene is near) and a wait +0x16E4; step 2 sets a sway speed +0x600 by the sub-phase, step 3 plays the motion at that
        // speed until +0x604 has run out, step 4 starts the last motion (the 15 frame countdown +0x5F0 scaled by the level)
        // and step 5 turns toward Gene while it counts down.
        // ================================================================================================================
        template <class Env>
        struct S245A18 : Step<Env, 0x80u>
        {
            using B = Step<Env, 0x80u>;
            using B::B;

            uint32_t level(uint32_t ra) { return this->call(C::cCoreSave_getGameLevel, ra, {word(kCoreSave)}); }
            void render(uint32_t ra, uint32_t kind)
            {
                const uint32_t part = this->u32(0x704u);
                this->call(C::InitRenderStruct, ra, {this->s(), word(0x77u), word(kind), word(0u), word(2u), word(part)});
            }

            void step0()
            {
                this->u8(0x1864u) = uint8_t{0};
                this->startMotion(0x245AACu, this->record(0x3538u), this->record(0x353Cu), 3u, 0.0f, 0u);
                render(0x245AC8u, 8u);
                this->f32(0x600u) = 15.0f;
                this->nextStepInto(); // [fr]
            }

            void step1()
            {
                this->turnToGene(0x245AE8u, 0x245B08u, kPi16);
                this->f32(0x54Cu) = 3.0f;
                if (this->moveMotion(0x245B1Cu))
                    this->recover(0x245B2Cu);
                this->nullSpeeds(0x245B40u, 0x245B4Cu);
                if (!(static_cast<uint32_t>(this->seqFlags()) & 0x1u))
                    return;
                if (flt(this->f32(0x618u), 16.0f))
                {
                    const uint32_t roll = this->irand(0x245B84u);
                    if (roll & 1u)
                    {
                        this->step() = uint8_t{4};
                        return;
                    }
                }
                const uint32_t index = level(0x245BA8u) - 1u;
                const uint32_t count = index < 5u ? (index == 0u ? 2u : index == 1u ? 3u : 5u) : 2u;
                const uint32_t roll = this->irand(0x245BECu);
                this->u8(0x2F7u) = static_cast<uint8_t>(roll % count);
                for (uint32_t i = 0; i < count; ++i)
                {
                    if (static_cast<uint32_t>(this->u8(0x2F7u)) != i)
                        this->call(kFunc260890, 0x245C18u, {this->s(), word(i)});
                    if (i + 1u < count)
                        backEdge(this->env);
                }
                this->step() = uint8_t{2};
                const uint32_t wait = level(0x245C38u) - 1u;
                this->f32(0x16E4u) = wait < 5u ? (wait == 0u ? 1800.0f : wait == 4u ? 900.0f : 1350.0f) : 1800.0f;
            }

            void step2()
            {
                static constexpr uint32_t kSway[5] = {0x00000000u, 0x3E4CCCCDu, 0xBE4CCCCDu, 0x3ECCCCCDu, 0xBECCCCCDu};
                const uint32_t sub = this->u8(0x2F7u);
                this->f32(0x600u) = sub < 5u ? std::bit_cast<float>(kSway[sub]) : 0.0f;
                if (static_cast<uint32_t>(this->u32(0x16D4u)) & 0x100000u)
                    render(0x245D40u, 9u);
                this->f32(0x604u) = 30.0f;
                this->nextStepInto(); // [fr]
            }

            void step3()
            {
                this->turnToGene(0x245D60u, 0x245D80u, kPi64);
                this->f32(0x54Cu) = 3.0f;
                if (this->moveMotion(0x245D94u))
                    this->startMotion(0x245DC4u, this->record(0x3418u), this->record(0x341Cu), 3u, 0.0f, 0u);
                this->f32(0x330u) = fmul(this->f32(0x600u), this->f32(0x5A8u));
                this->nullSpeeds(0x245DE8u, 0x245DF4u);
                const float left = fsub(this->f32(0x604u), this->f32(0x5A8u));
                this->f32(0x604u) = left;
                if (fle(left, 0.0f))
                    this->recover(0x245E1Cu);
            }

            // the last motion's start: the record pair by the level (level 5: another second record), the countdown of 15 frames
            // x 0.75 / 0.8 / 0.9 by the level (none at level 5), the turn's start yaw (+0x600 = +0x104); then step 5 at once
            void step4()
            {
                const uint32_t first = this->record(0x3544u);
                uint32_t second = this->record(0x3548u);
                const uint32_t lvl = level(0x245E50u);
                if (lvl == 5u)
                    second = this->record(0x354Cu);
                this->startMotion(0x245E84u, first, second, 3u, 0.0f, 0u);
                const uint32_t again = level(0x245E8Cu);
                render(again == 5u ? 0x245EACu : 0x245ECCu, 0xAu);
                this->u32(0x5F0u) = 15u;
                const uint32_t index = level(0x245EDCu) - 1u;
                if (index != 4u)
                {
                    const float factor = index >= 5u || index == 0u ? 0.75f : index == 1u ? std::bit_cast<float>(0x3F4CCCCDu) : std::bit_cast<float>(0x3F666666u);
                    this->i32(0x5F0u) = FPU_CVT_W_S(fmul(FPU_CVT_S_W(static_cast<int32_t>(this->i32(0x5F0u))), factor));
                }
                this->f32(0x600u) = this->f32(0x104u);
                this->nextStepInto(); // [fr]
                step5();
            }

            void step5()
            {
                const uint32_t left = this->exactLoad(0x5F0u); // km_fps60_em_cd_s1_5f0
                if (left != 0u)
                {
                    const uint32_t own = this->u32(0xF0u);
                    this->u32(0x5F0u) = left - 1u;
                    const uint32_t geneAt = this->playerPos(0x245F88u);
                    const float rate = this->f32(0x5A8u);
                    const float step = fmul(rate, kPi16);
                    const float turn = this->callF(C::Turn_dest, 0x245FACu, {word(own), word(geneAt)}, {this->f32(0x600u), step});
                    const float sum = fadd(this->f32(0x600u), turn);
                    this->f32(0x600u) = sum;
                    const float adjusted = this->callF(C::Adjust_theta, 0x245FC4u, {}, {sum});
                    this->f32(0x600u) = adjusted;
                    const float yaw = fadd(this->f32(0x104u), turn);
                    this->f32(0x104u) = yaw;
                    const float yawAdjusted = this->callF(C::Adjust_theta, 0x245FDCu, {}, {yaw});
                    this->f32(0x104u) = yawAdjusted;
                }
                if (this->moveMotion(0x245FE8u))
                    this->recover(0x245FF8u);
                this->nullSpeeds(0x24600Cu, 0x246018u);
                if (this->u8(0x1864u) == 0u)
                    this->call(C::func_00260B30, 0x24602Cu, {this->s()});
            }

            void run()
            {
                this->solidsOff(0x245A54u);
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    step0();
                    [[fallthrough]];
                case 1:
                    step1();
                    break;
                case 2:
                    step2();
                    [[fallthrough]];
                case 3:
                    step3();
                    break;
                case 4:
                    step4();
                    break;
                case 5:
                    step5();
                    break;
                default:
                    break;
                }
                if (static_cast<uint32_t>(this->seqFlags()) & 0x3u)
                    this->u32(0x5FCu) = 1u;
                if (this->u32(0x5FCu) != 0u)
                    this->u32(0x16D4u) = static_cast<uint32_t>(this->u32(0x16D4u)) & 0xFFFFFBFFu;
            }
        };

        // ================================================================================================================
        // The dash shared by func_00248738 and func_00248058 (the second has the same steps behind a wait): a speed vector
        // kept at +0x580. pick() chooses it (a random direction away from Gene's way when he is within 36, else toward him, 2.5
        // or 5 long, the long ones off to a side at random) with a 5 frame timer; dash() moves the enemy by the vector x the
        // rate until the timer is out; brake() sets the vector to unit length x 0.5 and the timer by the level; slow() moves
        // on, the vector shrinking by 0.15 x rate an update, and tells when its timer is out.
        // ================================================================================================================
        // The return addresses of the calls of one copy (what the original passes in ra)
        struct RushRas
        {
            uint32_t rand, adjust, rot, apply;                       // the near pick
            uint32_t gene, squared, irandA, irandB, adjustSide, rotSide, rotShort, applyFar; // the far pick
            uint32_t digGene, digTurn, digMove, digRot, digSpeed;    // dash
            uint32_t length, level;                                  // brake
            uint32_t slowGene, slowTurn, slowMove, slowRot, slowSpeed, decide; // slow
        };

        template <class Env>
        struct Rush : Step<Env, 0xC0u>
        {
            using B = Step<Env, 0xC0u>;
            using B::B;
            static constexpr uint32_t kRot = 0x00u, kBox = 0x40u, kOut = 0x50u, kMove = 0x60u;
            static constexpr uint32_t kSpeed = 0x580u;
            static constexpr float kFifth = std::bit_cast<float>(0x3E4CCCCDu);
            static constexpr float kShrink = std::bit_cast<float>(0x3E19999Au);

            // +0x580 = the box's xyz (the three words as they are)
            void takeBox(uint32_t raApply)
            {
                this->apply(raApply, this->spAt(kBox), this->spAt(kRot), this->spAt(kBox));
                this->copy3(this->self + kSpeed, this->spAt(kBox));
            }

            void pick(const RushRas &r)
            {
                if (flt(this->f32(0x618u), 36.0f))
                {
                    const float roll = this->callF(C::fRand1_1, r.rand, {}, {});
                    const float yaw = this->f32(0x104u);
                    const float turned = fadd(fadd(yaw, kPi), fmul(roll, kSixthPi));
                    const float angle = this->callF(C::Adjust_theta, r.adjust, {}, {turned});
                    this->call(C::MtxInitRotY, r.rot, {word(this->spAt(kRot))}, {angle});
                    this->template local<float>(kBox) = 0.0f;
                    this->template local<float>(kBox + 4u) = 0.0f;
                    this->template local<float>(kBox + 8u) = 1.0f;
                    takeBox(r.apply);
                    this->u8(0x2F7u) = uint8_t{1};
                }
                else
                {
                    const uint32_t gene = this->player(r.gene);
                    const uint32_t geneAt = this->template mem<uint32_t>(gene + 0xF0u);
                    const uint32_t own = this->u32(0xF0u);
                    const float squared = this->callF(C::capVu0MagnitudeSqXZ, r.squared, {word(geneAt), word(own)}, {});
                    float reach = fsub(ps2FpuSqrt(this->ctx->fcr31, squared), 3.0f);
                    float angle = 0.0f;
                    uint32_t raMatrix = r.rotShort;
                    if (flt(5.0f, reach))
                    {
                        reach = 5.0f;
                        raMatrix = r.rotSide;
                        const uint32_t first = this->irand(r.irandA);
                        if ((first & 1u) == 0u)
                            angle = this->f32(0x104u);
                        else
                        {
                            const uint32_t second = this->irand(r.irandB);
                            reach = 2.5f;
                            const float yaw = this->f32(0x104u);
                            const float aside = (second & 1u) != 0u ? fadd(yaw, kThirdPi) : fsub(yaw, kThirdPi);
                            angle = this->callF(C::Adjust_theta, r.adjustSide, {}, {aside});
                        }
                    }
                    else
                        angle = this->f32(0x104u);
                    this->call(C::MtxInitRotY, raMatrix, {word(this->spAt(kRot))}, {angle});
                    this->template local<float>(kBox) = 0.0f;
                    this->template local<float>(kBox + 4u) = 0.0f;
                    this->template local<float>(kBox + 8u) = fmul(reach, kFifth);
                    takeBox(r.applyFar);
                    this->u8(0x2F7u) = uint8_t{0};
                }
                this->f32(0x600u) = 5.0f;
            }

            // the enemy moves by the vector x the rate
            void advance()
            {
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kMove), this->self + kSpeed);
                this->scaleXyz(this->spAt(kMove), rate);
                this->copy16(this->spAt(kOut), this->spAt(kMove));
                this->addXyz(this->u32(0xF0u), this->spAt(kOut));
            }

            void dash(const RushRas &r)
            {
                advance();
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (fle(left, 0.0f))
                    this->stepAdd1();
                this->turnToGene(r.digGene, r.digTurn, kEighthPi);
                this->moveMotion(r.digMove);
                this->nullSpeeds(r.digRot, r.digSpeed);
            }

            void brake(const RushRas &r)
            {
                this->setLocalVec(kMove, 0.0f, 0.0f, 0.0f, 1.0f);
                const float length = this->callF(kVecLength, r.length, {word(this->self + kSpeed)}, {});
                if (flt(0.0f, length))
                {
                    const float inverse = FPU_DIV_S(1.0f, length);
                    this->template local<float>(kMove) = fmul(this->f32(kSpeed), inverse);
                    this->template local<float>(kMove + 4u) = fmul(this->f32(kSpeed + 4u), inverse);
                    this->template local<float>(kMove + 8u) = fmul(this->f32(kSpeed + 8u), inverse);
                    this->template local<float>(kMove + 12u) = this->f32(kSpeed + 12u);
                }
                this->copy16(this->spAt(kOut), this->spAt(kMove));
                this->copy3(this->self + kSpeed, this->spAt(kOut));
                this->scaleXyz(this->self + kSpeed, 0.5f);
                const float distance = this->f32(0x618u);
                this->f32(0x600u) = 10.0f;
                if (flt(distance, 12.25f))
                {
                    const uint32_t index = this->call(C::cCoreSave_getGameLevel, r.level, {word(kCoreSave)}) - 1u;
                    this->f32(0x600u) = index < 5u ? (index == 0u ? 30.0f : index == 1u ? 20.0f : 10.0f) : 30.0f;
                }
                this->nextStepInto(); // [fr]
            }

            // true when the timer is out and the attack decision (func_00262AA8) chose nothing
            bool slow(const RushRas &r)
            {
                advance();
                const float shrink = fsub(1.0f, fmul(this->f32(0x5A8u), kShrink));
                this->scaleXyz(this->self + kSpeed, shrink);
                this->turnToGene(r.slowGene, r.slowTurn, kEighthPi);
                this->moveMotion(r.slowMove);
                this->nullSpeeds(r.slowRot, r.slowSpeed);
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (!fle(left, 0.0f))
                    return false;
                return this->call(kAttackDecision, r.decide, {this->s()}) == 0u;
            }
        };

        // ================================================================================================================
        // func_00248738: the dash from step 0 (it starts a motion, pack +0x38B8, 10 frames), the brake in step 2, the slow-down in
        // step 3, which hands over to the phase 0x9C (keeping +0x2F7) unless the decision chose.
        // ================================================================================================================
        template <class Env>
        struct S248738 : Rush<Env>
        {
            using B = Rush<Env>;
            using B::B;
            static constexpr RushRas kRas{0x2487D8u, 0x248804u, 0x248810u, 0x248834u, 0x248870u, 0x24887Cu, 0x2488B4u, 0x2488C8u, 0x24890Cu, 0x248918u,
                                          0x248928u, 0x248954u, 0x248A44u, 0x248A6Cu, 0x248A74u, 0x248A80u, 0x248A8Cu, 0x248AA8u, 0x248B74u,
                                          0x248C5Cu, 0x248C7Cu, 0x248C84u, 0x248C90u, 0x248C9Cu, 0x248CC4u};

            void start()
            {
                this->pick(kRas);
                const uint32_t b = this->blend(0x248990u);
                this->startMotion(0x2489BCu, this->record(0x38B8u), this->record(0x38BCu), 10u, 0.0f, b);
                this->nextStepInto(); // [fr]
            }

            void run()
            {
                this->setLocalVec(B::kBox, 0.0f, 0.0f, 0.0f, 1.0f);
                this->orFlags(0x400u);
                this->u32(0x250u) = static_cast<uint32_t>(this->u32(0x250u)) | 0x40000u;
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start();
                    [[fallthrough]];
                case 1:
                    this->dash(kRas);
                    return;
                case 2:
                    this->brake(kRas);
                    [[fallthrough]];
                case 3:
                    if (this->slow(kRas))
                    {
                        const uint8_t sub = this->u8(0x2F7u);
                        this->u8(0x2F5u) = uint8_t{0x9C};
                        this->u8(0x2F7u) = sub;
                        this->u8(0x2F4u) = uint8_t{0};
                        this->u8(0x2F6u) = uint8_t{0};
                    }
                    return;
                default:
                    return;
                }
            }
        };

        // ================================================================================================================
        // func_00248058: a wait first (step 0 starts the motion, pack +0x38B8, once: +0x2F7 marks it; 60 frames of +0x600; step
        // 1 turns toward Gene and, when the timer is out, goes on to the dash at step 2 (far: over 16 and the speed +0x1768 up),
        // or hands over to the phase 0x9F, or (the decision chose nothing and the angle +0x760 is over pi / 2) to the phase 8),
        // the dash is then steps 2 - 5 (the brake in 4, the slow-down in 5, which ends at step 0).
        // ================================================================================================================
        template <class Env>
        struct S248058 : Rush<Env>
        {
            using B = Rush<Env>;
            using B::B;
            static constexpr RushRas kRas{0x248250u, 0x24827Cu, 0x248288u, 0x2482ACu, 0x2482ECu, 0x2482F8u, 0x248330u, 0x248344u, 0x248388u, 0x248394u,
                                          0x2483A4u, 0x2483D0u, 0x24848Cu, 0x2484B4u, 0x2484BCu, 0x2484C8u, 0x2484D4u, 0x2484F0u, 0x2485BCu,
                                          0x2486A4u, 0x2486C4u, 0x2486CCu, 0x2486D8u, 0x2486E4u, 0x24870Cu};

            void toPhase(uint8_t phase)
            {
                this->u8(0x2F5u) = phase;
                this->u8(0x2F7u) = uint8_t{0};
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
            }

            void start0()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t b = this->blend(0x2480BCu);
                if (this->u8(0x2F7u) == 0u)
                {
                    this->startMotion(0x2480F4u, this->record(0x38B8u), this->record(0x38BCu), 10u, 0.0f, b);
                    this->u8(0x2F7u) = uint8_t{1};
                }
                this->f32(0x600u) = 60.0f;
                this->nextStepInto(); // [fr]
            }

            void wait1()
            {
                this->turnToGene(0x24811Cu, 0x248144u, kPi32);
                this->moveMotion(0x24814Cu);
                this->nullSpeeds(0x248158u, 0x248164u);
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (fle(left, 0.0f))
                {
                    if (flt(16.0f, this->f32(0x618u)) && fle(this->f32(0x1768u), 0.0f))
                        toPhase(uint8_t{0x9F});
                    else
                        this->stepAdd1();
                    return;
                }
                if (this->call(kAttackDecision, 0x2481E0u, {this->s()}) != 0u)
                    return;
                if (!flt(std::bit_cast<float>(0x3FC90FDBu), this->f32(0x760u)))
                    return;
                const uint32_t flags = this->u32(0x16D4u);
                this->u8(0x2F5u) = uint8_t{8};
                this->u8(0x2F7u) = uint8_t{0};
                this->u32(0x16D4u) = flags | 1u;
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
            }

            void run()
            {
                this->setLocalVec(B::kBox, 0.0f, 0.0f, 0.0f, 1.0f);
                this->u32(0x250u) = static_cast<uint32_t>(this->u32(0x250u)) | 0x40000u;
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start0();
                    [[fallthrough]];
                case 1:
                    wait1();
                    return;
                case 2:
                    this->pick(kRas);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    this->dash(kRas);
                    return;
                case 4:
                    this->brake(kRas);
                    [[fallthrough]];
                case 5:
                    if (this->slow(kRas))
                        this->u8(0x2F6u) = uint8_t{0};
                    return;
                default:
                    return;
                }
            }
        };

        // ================================================================================================================
        // func_00242B68: a flight to one of seven spots (the table at 0x585040) at step 0 - 5. Step 0 starts a motion (pack +0x2464)
        // and picks the spot nearest the enemy (+0x56E); step 1 turns toward Gene and waits 15 frames; step 2 picks the spot
        // to fly to (+0x56C: by the nearest, one of its neighbours, or none) and the vector +0x590 toward it (unit x 0.3, no
        // height), 90 frames, two sounds; step 3 flies (the vector x the rate) turning toward the spot until it is within 3 or
        // the timer is out, or else eases the height to +0x1738; step 4 starts the next motion; step 5 turns toward Gene,
        // slows the vector and, when it is almost still, leaves by a phase (0x80 - 0x82 / 0x83 at the end of its time).
        // Every update ends with the hover (the height bobs by a sine of +0x60C) unless step 3 eased the height.
        // ================================================================================================================
        template <class Env>
        struct S242B68 : Step<Env, 0x90u>
        {
            using B = Step<Env, 0x90u>;
            using B::B;
            static constexpr uint32_t kBox = 0x00u, kCopy = 0x10u, kVec = 0x20u;
            static constexpr uint32_t kSpots = 0x585040u, kGoal = 0x580u, kFlight = 0x590u;

            // step 0: the motion, and the spot nearest the enemy
            void start()
            {
                const uint32_t b = this->blend(0x242BECu);
                this->startMotion(0x242C1Cu, this->record(0x2464u), this->record(0x2468u), 3u, 0.0f, b);
                this->u16(0x56Eu) = uint16_t{0};
                float best = std::bit_cast<float>(0x5368D4A1u);
                uint32_t spot = kSpots;
                for (uint32_t i = 0; i < 7u; ++i)
                {
                    const uint32_t own = this->u32(0xF0u);
                    const float squared = this->callF(C::capVu0MagnitudeSqXZ, 0x242C34u, {word(spot), word(own)}, {});
                    if (!flt(best, squared))
                    {
                        this->u16(0x56Eu) = static_cast<uint16_t>(i);
                        best = squared;
                    }
                    spot += 0x10u;
                    if (i + 1u < 7u)
                        backEdge(this->env);
                }
                this->f32(0x600u) = 15.0f;
                this->u32(0x60Cu) = 0u;
                this->nextStepInto(); // [fr]
            }

            void turn1()
            {
                this->turnToGene(0x242C80u, 0x242CA8u, kPi32);
                this->moveMotion(0x242CB0u);
                this->nullSpeeds(0x242CBCu, 0x242CC8u);
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (fle(left, 0.0f))
                    this->stepAdd1();
            }

            // +0x56C = the spot to fly to: the table's rows for the nearest spot (a roll of three; row 0 and spots past the table
            // roll of six), half the time none
            void chooseSpot()
            {
                static constexpr uint8_t kNeighbours[7][3] = {{0, 0, 0}, {0, 2, 3}, {0, 1, 3}, {0, 1, 2}, {0, 5, 6}, {0, 4, 6}, {0, 4, 5}};
                static constexpr uint32_t kRolls[7] = {0x242D30u, 0x242D58u, 0x242D98u, 0x242DC8u, 0x242E08u, 0x242E48u, 0x242E88u};
                const uint32_t nearest = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(this->u16(0x56Eu))));
                if (nearest >= 7u || nearest == 0u)
                {
                    const uint32_t roll = this->irand(0x242D30u);
                    this->u16(0x56Cu) = static_cast<uint16_t>(roll % 6u + 1u);
                    return;
                }
                const uint32_t roll = this->irand(kRolls[nearest]);
                if (nearest == 2u && roll % 3u != 1u)
                    backEdge(this->env); // 0x242DB0: back to the test above it
                this->u16(0x56Cu) = uint16_t{kNeighbours[nearest][roll % 3u]};
                const uint32_t coin = this->irand(0x242ECCu);
                if (coin & 1u)
                    this->u16(0x56Cu) = uint16_t{0};
            }

            void aim()
            {
                this->blend(0x242D00u);
                chooseSpot();
                if (static_cast<int32_t>(static_cast<int16_t>(this->u16(0x56Cu))) >= 7)
                    this->u16(0x56Cu) = uint16_t{6};
                const uint32_t index = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(this->u16(0x56Cu))));
                const uint32_t spot = kSpots + (index << 4);
                this->copy3(this->self + kGoal, spot);
                const uint32_t own = this->u32(0xF0u);
                this->setLocalVec(kVec, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kVec), this->self + kGoal, own);
                this->copy16(this->spAt(kCopy), this->spAt(kVec));
                this->copy3(this->self + kFlight, this->spAt(kCopy));
                this->u32(kFlight + 4u) = 0u;
                this->setLocalVec(kVec, 0.0f, 0.0f, 0.0f, 1.0f);
                const float length = this->callF(kVecLength, 0x242F80u, {word(this->self + kFlight)}, {});
                if (flt(0.0f, length))
                {
                    const float inverse = FPU_DIV_S(1.0f, length);
                    this->template local<float>(kVec) = fmul(this->f32(kFlight), inverse);
                    this->template local<float>(kVec + 4u) = fmul(this->f32(kFlight + 4u), inverse);
                    this->template local<float>(kVec + 8u) = fmul(this->f32(kFlight + 8u), inverse);
                    this->template local<float>(kVec + 12u) = this->f32(kFlight + 12u);
                }
                this->copy16(this->spAt(kCopy), this->spAt(kVec));
                this->copy3(this->self + kFlight, this->spAt(kCopy));
                this->scaleXyz(this->self + kFlight, std::bit_cast<float>(0x3E99999Au));
                this->f32(0x600u) = 90.0f;
                this->sound(0x243058u, 1u, 0x20u);
                this->sound(0x24307Cu, 1u, 0x24u);
                this->nextStepInto(); // [fr]
            }

            // the enemy moves by the flight vector x the rate
            void move()
            {
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kVec), this->self + kFlight);
                this->scaleXyz(this->spAt(kVec), rate);
                this->copy16(this->spAt(kCopy), this->spAt(kVec));
                this->copy3(this->spAt(kBox), this->spAt(kCopy));
                this->addXyz(this->u32(0xF0u), this->spAt(kBox));
            }

            // false: the height was eased (no hover this update)
            bool fly()
            {
                move();
                this->turnTo(0x243110u, this->self + kGoal, kPi16);
                this->moveMotion(0x243118u);
                const uint32_t own = this->u32(0xF0u);
                const float squared = this->callF(C::capVu0MagnitudeSqXZ, 0x243124u, {word(this->self + kGoal), word(own)}, {});
                if (flt(squared, 9.0f))
                {
                    this->u8(0x2F6u) = uint8_t{4};
                    return true;
                }
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (fle(left, 0.0f))
                {
                    this->u8(0x2F6u) = uint8_t{4};
                    return true;
                }
                // the height eases toward +0x1738: y = y x keep + that x share (keep 0.9 a frame) [fr] km_rate_em_keep_f2f3
                const uint32_t pos = this->u32(0xF0u);
                const float ground = this->f32(0x1738u);
                const float y = this->template mem<float>(pos + 4u);
                float keep = std::bit_cast<float>(0x3F666666u);
                float share = std::bit_cast<float>(0x3DCCCCCDu);
                if (rate::k() != 1u)
                {
                    keep = rate::root(keep);
                    share = 1.0f - keep;
                }
                this->template mem<float>(pos + 4u) = fadd(fmul(y, keep), fmul(ground, share));
                return false;
            }

            void step4()
            {
                this->blend(0x2431A8u);
                this->nextStepInto(); // [fr]
            }

            // a break: Gene is down or held by someone, or the flight is over and the roll said no
            void step5()
            {
                this->turnToGene(0x2431BCu, 0x2431DCu, kPi32);
                move();
                const float rate = this->f32(0x5A8u);
                this->scaleXyz(this->self + kFlight, fsub(1.0f, fmul(rate, std::bit_cast<float>(0x3DCCCCCDu))));
                const float still = this->callF(kLengthSq, 0x24327Cu, {word(this->self + kFlight)}, {});
                if (flt(still, std::bit_cast<float>(0x39D1B717u)))
                {
                    const uint32_t roll = this->irand(0x2432A4u);
                    bool go = false;
                    if (roll & 1u)
                        go = true;
                    else if (this->u8(0x2F7u) != 0u)
                        go = true;
                    const uint32_t gene = this->player(0x2432C4u);
                    const int32_t health = this->template mem<int16_t>(gene + 0x54Au);
                    if (!(0 < health))
                        go = false;
                    if (this->call(C::cEmManage_CkPlSorry, 0x2432DCu, {word(kEmManage)}) != 0u)
                        go = false;
                    if (this->call(C::cEmManage_CkPlCatched, 0x2432E8u, {word(kEmManage)}) != 0u)
                        go = false;
                    if (!go)
                    {
                        this->u8(0x2F6u) = uint8_t{0};
                        const uint8_t count = this->u8(0x2F7u);
                        this->u8(0x2F7u) = static_cast<uint8_t>(count + 1u);
                    }
                    else
                    {
                        uint8_t phase = 0x82;
                        bool decided = false;
                        if (this->call(kHeld26F328, 0x2432FCu, {this->s()}) != 0u)
                        {
                            const uint32_t first = this->irand(0x24330Cu);
                            decided = (first & 1u) != 0u;
                        }
                        if (!decided)
                        {
                            const uint32_t second = this->irand(0x243320u);
                            phase = (second & 1u) != 0u ? uint8_t{0x80} : uint8_t{0x81};
                        }
                        this->u8(0x2F4u) = uint8_t{0};
                        this->u8(0x2F5u) = phase;
                        this->u8(0x2F6u) = uint8_t{0};
                        this->u8(0x2F7u) = uint8_t{0};
                    }
                }
                this->moveMotion(0x243358u);
            }

            // the end of every update: the time is up (phase 0x83) or the height bobs
            void hover()
            {
                if (fle(this->f32(0x172Cu), 0.0f))
                {
                    this->u8(0x2F7u) = uint8_t{0};
                    this->u8(0x2F5u) = uint8_t{0x83};
                    this->u8(0x2F4u) = uint8_t{0};
                    this->u8(0x2F6u) = uint8_t{0};
                    return;
                }
                const float sine = this->callF(kSin, 0x243390u, {}, {this->f32(0x60Cu)});
                const float stepSize = fmul(this->f32(0x5A8u), std::bit_cast<float>(0x3E32B8C2u));
                const float phase = this->f32(0x60Cu);
                float lift = fmul(sine, std::bit_cast<float>(0x3CA3D70Au));
                const float next = fadd(phase, stepSize);
                this->f32(0x60Cu) = next;
                const float wrapped = this->callF(C::Adjust_theta, 0x2433CCu, {}, {next});
                const float rate = this->f32(0x5A8u);
                this->f32(0x60Cu) = wrapped;
                const uint32_t pos = this->u32(0xF0u);
                lift = fmul(lift, rate);
                this->template mem<float>(pos + 4u) = fadd(this->template mem<float>(pos + 4u), lift);
            }

            void run()
            {
                this->setLocalVec(kBox, 0.0f, 0.0f, 0.0f, 1.0f);
                this->solidsOff(0x242BA0u);
                this->orFlags(0x10000u);
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start();
                    [[fallthrough]];
                case 1:
                    turn1();
                    break;
                case 2:
                    aim();
                    [[fallthrough]];
                case 3:
                    if (!fly())
                        return;
                    break;
                case 4:
                    step4();
                    [[fallthrough]];
                case 5:
                    step5();
                    break;
                default:
                    break;
                }
                hover();
            }
        };

        // ================================================================================================================
        // func_00231300: a twelve step phase of the common enemies (the enemy numbers 0x21A - 0x25A of the table below, the
        // "alt" group, use other motions and a shorter test): 0 / 1 and 2 / 3 start and play motions (pack +0x73C, +0x744),
        // step 3 waits (300 frames, +0x600) and goes to step 4 when Gene is close and in front of it (or +0x618 under 4), or to
        // step 10 when he is far, the time is out or +0x16EC is up; 4 / 5 start the strike (pack +0x74C, the motion's record
        // pair) and play it while +0x5F0 counts down (a hit sets +0x5F4); 6 / 7 the end (pack +0x754); 8 / 9 a recoil (+0x75C or
        // +0x764); 10 / 11 the way out (+0x76C). Every update ends in func_00260B30.
        // ================================================================================================================
        // The enemy numbers (-0x21A) of the alt group; every switch of the function has this table (jump tables 0x439280,
        // 0x439390, 0x4394A0, 0x4395B0, 0x4396C0, 0x4397D0).
        constexpr uint8_t kAlt[0x41] = {1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1};

        template <class Env>
        struct S231300 : Step<Env, 0x60u>
        {
            using B = Step<Env, 0x60u>;
            using B::B;

            bool alt() const
            {
                const uint32_t index = static_cast<uint32_t>(this->i32(0x564u)) - 0x21Au;
                return index < 0x41u && kAlt[index] != 0u;
            }
            // the motion of the pack's record pair, `blendFrames` of its blend
            void motion(uint32_t ra, uint32_t first, uint32_t second, uint32_t n, float start, uint32_t blendFrames)
            {
                this->startMotion(ra, this->record(first), this->record(second), n, start, blendFrames);
            }
            void idle(uint32_t raRotation, uint32_t raSpeed) { this->nullSpeeds(raRotation, raSpeed); }

            void start0()
            {
                const uint32_t b = this->blend(0x231350u);
                const bool other = alt();
                if (other)
                    motion(0x2313C4u, 0x1218u, 0x121Cu, 10u, 0.0f, b);
                else
                    motion(0x2313C4u, 0x73Cu, 0x740u, 10u, 0.0f, b);
                this->u8(0x2F7u) = uint8_t{0};
                this->nextStepInto(); // [fr]
            }
            void play1()
            {
                this->orFlags(0x40400u);
                this->turnToGene(0x2313ECu, 0x23140Cu, kPi16);
                if (this->moveMotion(0x231414u))
                    this->stepAdd1();
                idle(0x2319C4u, 0x2319D0u);
            }
            void start2()
            {
                const uint32_t b = this->blend(0x231434u);
                const bool other = alt();
                if (other)
                    motion(0x2314A8u, 0x1220u, 0x1224u, 10u, 0.0f, b);
                else
                    motion(0x2314A8u, 0x744u, 0x748u, 10u, 0.0f, b);
                this->f32(0x600u) = 300.0f;
                this->nextStepInto(); // [fr]
            }
            void play3()
            {
                this->orFlags(0x40400u);
                this->moveMotion(0x2314E4u);
                idle(0x2314F0u, 0x2314FCu);
                if (!alt())
                {
                    this->turnToGene(0x231530u, 0x231550u, kPi64);
                    if (flt(this->f32(0x618u), std::bit_cast<float>(0x3FB851ECu)))
                    {
                        const uint32_t own = this->u32(0xF0u);
                        const uint32_t geneAt = this->playerPos(0x23157Cu);
                        const float yaw = this->f32(0x104u);
                        const float turn = this->callF(C::Turn_dest, 0x231598u, {word(own), word(geneAt)}, {yaw, kPi});
                        const float away = flt(turn, 0.0f) ? -turn : turn;
                        if (flt(away, kSixthPi))
                            this->step() = uint8_t{4};
                    }
                }
                else if (flt(this->f32(0x618u), 2.25f))
                    this->step() = uint8_t{4};
                if (flt(225.0f, this->f32(0x618u)))
                    this->step() = uint8_t{10};
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (fle(left, 0.0f))
                    this->step() = uint8_t{10};
                if (static_cast<int32_t>(this->i32(0x16ECu)) > 0)
                    this->step() = uint8_t{10};
            }
            void start4()
            {
                const uint32_t b = this->blend(0x231660u);
                uint32_t first, second;
                float start = 0.0f;
                if (!alt())
                {
                    first = this->record(0x74Cu);
                    second = this->record(0x750u);
                    this->u32(0x5F0u) = 7u;
                    this->u32(0x5F4u) = 0u;
                    this->call(C::StoreMotionParamsBoth, 0x2316CCu, {this->s(), word(0x3E7u), word(0x11u), word(0x4Eu), word(0xFFFFFFFFu), word(0u)});
                }
                else
                {
                    this->call(C::StoreMotionParamsBoth, 0x2316F4u, {this->s(), word(0x1Eu), word(0x1Cu), word(0x3Eu), word(0xFFFFFFFFu), word(0u)});
                    first = this->record(0x1230u);
                    second = this->record(0x1234u);
                    start = 5.0f;
                    this->u32(0x5F4u) = 1u;
                    this->u32(0x5F0u) = 0u;
                }
                this->startMotion(0x231738u, first, second, 3u, start, b);
                // the chance of the second branch of the strike: 7, 5, 3, 1 or 0 in 10 by +0x2F7
                uint32_t chance = 0u;
                switch (static_cast<uint32_t>(this->u8(0x2F7u)))
                {
                case 0:
                    chance = 7u;
                    break;
                case 1:
                    chance = 5u;
                    break;
                case 2:
                    chance = 3u;
                    break;
                case 3:
                    chance = 1u;
                    break;
                default:
                    break;
                }
                const uint32_t roll = this->irand(0x23179Cu);
                this->u32(0x5F8u) = roll % 10u < chance ? 1u : 0u;
                this->nextStepInto(); // [fr]
            }
            void play5()
            {
                const uint32_t attack = this->u32(0x670u);
                if (this->contact(attack) != 0u) // [fr] km_rate_em_attack_hit_v1
                    this->u32(0x5F4u) = 1u;
                const uint32_t left = this->exactLoad(0x5F0u); // [fr] km_fps60_em_cd_s1_5f0
                if (left != 0u)
                {
                    this->u32(0x5F0u) = left - 1u;
                    this->turnToGene(0x2317FCu, 0x23181Cu, kPi16);
                }
                if (this->moveMotion(0x231824u))
                {
                    if (alt())
                        this->recover(0x231884u);
                    else if (this->u32(0x5F4u) != 0u)
                        this->step() = uint8_t{8};
                    else
                        this->recover(0x231874u);
                }
                idle(0x231898u, 0x2318A4u);
                if (static_cast<uint32_t>(this->seqFlags()) & 0x10u)
                {
                    if (this->u32(0x5F4u) == 0u && this->u32(0x5F8u) != 0u)
                        this->step() = uint8_t{6};
                }
            }
            void start6()
            {
                const uint32_t b = this->blend(0x2318DCu);
                motion(0x231908u, 0x754u, 0x758u, 3u, 0.0f, b);
                this->nextStepInto(); // [fr]
            }
            void play7()
            {
                if (this->moveMotion(0x23191Cu))
                    this->step() = uint8_t{2};
                idle(0x2319C4u, 0x2319D0u);
            }
            void start8()
            {
                const uint32_t b = this->blend(0x231934u);
                const uint32_t pick = this->irand(0x23193Cu);
                if (pick & 1u)
                    motion(0x231984u, 0x75Cu, 0x760u, 3u, 0.0f, b);
                else
                    motion(0x231984u, 0x764u, 0x768u, 3u, 0.0f, b);
                this->u32(0x5F0u) = 7u;
                this->nextStepInto(); // [fr]
            }
            void play9()
            {
                if (this->moveMotion(0x2319A0u))
                    this->recover(0x2319B0u);
                idle(0x2319C4u, 0x2319D0u);
            }
            void start10()
            {
                const uint32_t b = this->blend(0x2319E0u);
                const bool other = alt();
                if (other)
                    motion(0x231A54u, 0x1228u, 0x122Cu, 3u, 0.0f, b);
                else
                    motion(0x231A54u, 0x76Cu, 0x770u, 3u, 0.0f, b);
                this->nextStepInto(); // [fr]
            }
            void play11()
            {
                if (this->moveMotion(0x231A68u))
                    this->recover(0x231A78u);
                idle(0x231A8Cu, 0x231A98u);
            }

            void run()
            {
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start0();
                    [[fallthrough]];
                case 1:
                    play1();
                    break;
                case 2:
                    start2();
                    [[fallthrough]];
                case 3:
                    play3();
                    break;
                case 4:
                    start4();
                    [[fallthrough]];
                case 5:
                    play5();
                    break;
                case 6:
                    start6();
                    [[fallthrough]];
                case 7:
                    play7();
                    break;
                case 8:
                    start8();
                    [[fallthrough]];
                case 9:
                    play9();
                    break;
                case 10:
                    start10();
                    [[fallthrough]];
                case 11:
                    play11();
                    break;
                default:
                    break;
                }
                this->call(C::func_00260B30, 0x231AA0u, {this->s()});
            }
        };

        // ================================================================================================================
        // func_0023E6B0: step 0 starts the phase's motion (two record pairs of the pack, picked by the enemy number and some
        // rolls, with its start frame, a flag in the blend and sometimes a render mark), clears the two linked objects
        // (+0x6F0, +0x708), takes the spot of the hit object of the attack record (+0x698) into +0x5D0 (+0x5F0 = 10) and goes on
        // to step 1: it turns toward the spot while +0x5F0 counts down and plays the motion; when it ends (or the sequence's bit 4
        // is up) it sets +0x17CA = 30 and leaves by a phase picked by the enemy number and level (0x15, 0x16, 0xA, 0x47). Every update
        // ends in func_00260B30 unless it left by a phase.
        // ================================================================================================================
        // kPick: jump table 0x43b530, index 0x202..0x27e; out of range: the default
        //   group 0: 0x23e784: 0x205 0x206 0x207 0x208 0x209 0x20a 0x20b 0x20c 0x20d 0x20e 0x20f 0x210 0x211 0x212 0x213 0x214 0x215 0x217 0x218 0x219 0x21a 0x21b 0x21c 0x21d 0x21e 0x220 0x221 0x222 0x223 0x224 0x225 0x226 0x227 0x228 0x229 0x22a 0x22b 0x22c 0x22d 0x22e 0x22f 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x241 0x245 0x246 0x247 0x248 0x249 0x24a 0x24b 0x24c 0x24d 0x24e 0x24f 0x252 0x253 0x254 0x255 0x257 0x258 0x259 0x25a 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x264 0x265 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x270 0x271 0x272 0x273 0x274 0x275 0x276 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1: 0x23e7f0: 0x202 0x203 0x216
        //   group 2: 0x23e808: 0x204
        //   group 3: 0x23e8cc: 0x25b
        //   group 4: 0x23ea00: 0x242 0x243 0x244
        //   group 5: 0x23ea2c: 0x250 0x251
        //   group 6: 0x23ea3c: 0x260
        //   group 7: 0x23ea4c: 0x256
        //   group 8: 0x23eb04: 0x27e
        //   group 9: 0x23ec44: 0x21f
        //   group 10: 0x23ec90: 0x278 0x279
        constexpr uint8_t kPick[0x7d] = {1, 1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 5, 0, 0, 0, 0, 7, 0, 0, 0, 0, 3, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 10, 0, 0, 0, 0, 8};
        // kEnd: jump table 0x43b730, index 0x200..0x27e; out of range: the default
        //   group 0: 0x23ee04: 0x200 0x201 0x202 0x203 0x204 0x20c 0x213 0x214 0x215 0x216 0x217 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x227 0x228 0x229 0x22a 0x22b 0x22c 0x22d 0x22e 0x22f 0x23a 0x23b 0x240 0x242 0x243 0x244 0x248 0x249 0x24a 0x24b 0x24c 0x24d 0x24e 0x24f 0x252 0x25a 0x25b
        //   group 1: 0x23ee60: 0x256 0x27e
        //   group 2: 0x23ee88: 0x250 0x251
        //   group 3: 0x23eef8: 0x260
        //   group 4: 0x23ef68: 0x275 0x276
        //   group 5: 0x23ef9c: 0x205 0x206 0x207 0x208 0x209 0x20a 0x20b 0x20d 0x20e 0x20f 0x210 0x211 0x212 0x218 0x219 0x21f 0x220 0x221 0x222 0x223 0x224 0x226 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23c 0x23d 0x23e 0x23f 0x241 0x245 0x246 0x247 0x253 0x254 0x255 0x257 0x258 0x259 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x264 0x265 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x270 0x271 0x272 0x273 0x274 0x277 0x278 0x279 0x27a 0x27b 0x27c 0x27d
        constexpr uint8_t kEnd[0x7f] = {0, 0, 0, 0, 0, 5, 5, 5, 5, 5, 5, 5, 0, 5, 5, 5, 5, 5, 5, 0, 0, 0, 0, 0, 5, 5, 0, 0, 0, 0, 0, 5, 5, 5, 5, 5, 5, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 0, 0, 5, 5, 5, 5, 0, 5, 0, 0, 0, 5, 5, 5, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 0, 5, 5, 5, 1, 5, 5, 5, 0, 0, 5, 5, 5, 5, 3, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4, 5, 5, 5, 5, 5, 5, 5, 1};

        template <class Env>
        struct S23E6B0 : Step<Env, 0xA0u>
        {
            using B = Step<Env, 0xA0u>;
            using B::B;
            static constexpr uint32_t kStoreMotionParams = 0x2609E0u;  // (self, a, b, c, -1, 0)
            static constexpr uint32_t kSetFields = 0x2609F8u;          // Set_Fields_1884_1894(self, a, b, c, -1, 0)
            static constexpr uint32_t kReleaseField6EC = 0x26B1E8u;    // ReleaseField6ECByTag564(self)
            static constexpr uint32_t kClearState6 = 0x1D04D0u;
            static constexpr uint32_t kClearState7 = 0x1D05C0u;
            static constexpr uint32_t kFunc26EE40 = 0x26EE40u;

            // the picked motion: its two records, start frame, the blend's flag bits, the render mark (s4, s3, s6, s7)
            uint32_t first = 0, second = 0, flag = 0;
            float startFrame = 0.0f;
            uint32_t markKind = 0x4E2u, markA = 1u, markB = 0u, markC = 0u;

            uint32_t level(uint32_t ra) { return this->call(C::cCoreSave_getGameLevel, ra, {word(kCoreSave)}); }
            static bool below(uint32_t value, int32_t limit) { return static_cast<int32_t>(value) < limit; }
            void records(uint32_t a, uint32_t b)
            {
                first = this->record(a);
                second = this->record(b);
            }
            void storeParams(uint32_t target, uint32_t ra, uint32_t a, uint32_t b, uint32_t c)
            {
                this->call(target, ra, {this->s(), word(a), word(b), word(c), word(0xFFFFFFFFu), word(0u)});
            }
            // one of three record pairs by a roll of three (1: the second, 0: the first, 2: the third)
            void threeWays(uint32_t roll, uint32_t a0, uint32_t a1, uint32_t b0, uint32_t b1, uint32_t c0, uint32_t c1)
            {
                switch (roll % 3u)
                {
                case 1:
                    records(b0, b1);
                    break;
                case 2:
                    records(c0, c1);
                    break;
                default:
                    records(a0, a1);
                    break;
                }
            }

            void pickByNumber()
            {
                const uint32_t index = static_cast<uint32_t>(this->i32(0x564u)) - 0x202u;
                const uint32_t group = index < 0x7Du ? kPick[index] : 0u;
                switch (group)
                {
                case 0:
                {
                    bool plain = this->u32(0x6ECu) != 0u;
                    if (!plain)
                        plain = (this->irand(0x23E798u) & 1u) != 0u;
                    if (!plain)
                        plain = below(level(0x23E7B0u), 3);
                    if (plain)
                        records(0x3ACu, 0x3B0u);
                    else
                    {
                        records(0x3B4u, 0x3B8u);
                        this->f32(0x54Cu) = 10.0f;
                    }
                    startFrame = 2.0f;
                    break;
                }
                case 1:
                    records(0x3ACu, 0x3B0u);
                    startFrame = 2.0f;
                    break;
                case 2:
                {
                    bool deep = false;
                    if (this->u8(0x2F7u) == 0u)
                        deep = !below(level(0x23E81Cu), 2);
                    if (deep)
                    {
                        records(0x15Cu, 0x160u);
                        this->f32(0x54Cu) = 10.0f;
                        startFrame = 3.0f;
                    }
                    else
                    {
                        const uint32_t roll = this->irand(0x23E830u);
                        threeWays(roll, 0x29Cu, 0x2A0u, 0x2A4u, 0x2A8u, 0x2ACu, 0x2B0u);
                    }
                    storeParams(C::StoreMotionParamsBoth, 0x23EBD8u, 0x1Eu, 0u, 0x3Eu);
                    break;
                }
                case 3:
                {
                    bool deep = false;
                    if (this->u8(0x2F7u) == 0u)
                        deep = !below(level(0x23E8E0u), 2);
                    if (!deep)
                    {
                        const uint32_t roll = this->irand(0x23E8F4u);
                        threeWays(roll, 0x29Cu, 0x2A0u, 0x2A4u, 0x2A8u, 0x2ACu, 0x2B0u);
                        break;
                    }
                    const uint32_t coin = this->irand(0x23E954u);
                    if (coin & 1u)
                    {
                        storeParams(kStoreMotionParams, 0x23E978u, 0xFu, 3u, 0x37u);
                        storeParams(kSetFields, 0x23E994u, 0xFu, 0u, 0x37u);
                        records(0x2D0Cu, 0x2D10u);
                    }
                    else
                    {
                        storeParams(C::StoreMotionParamsBoth, 0x23E9CCu, 0x1Eu, 3u, 0x3Eu);
                        records(0x2D18u, 0x2D1Cu);
                    }
                    this->f32(0x54Cu) = 10.0f;
                    flag = this->u8(0x17C3u) == 0u ? 2u : 0u;
                    break;
                }
                case 4:
                    records(0x3690u, 0x3694u);
                    this->f32(0x54Cu) = 10.0f;
                    startFrame = 3.0f;
                    break;
                case 5:
                case 6:
                    records(0x1A10u, 0x1A14u);
                    break;
                case 7:
                {
                    bool deep = false;
                    if (this->u8(0x2F7u) == 0u)
                        deep = !below(level(0x23EA60u), 2);
                    if (deep)
                    {
                        records(0x2AC8u, 0x2ACCu);
                        this->f32(0x54Cu) = 10.0f;
                    }
                    else
                    {
                        const uint32_t roll = this->irand(0x23EA74u);
                        startFrame = 2.0f;
                        threeWays(roll, 0x27D8u, 0x27DCu, 0x27E0u, 0x27E4u, 0x27E8u, 0x27ECu);
                    }
                    storeParams(C::StoreMotionParamsBoth, 0x23EBD8u, 0x14u, 3u, 0x44u);
                    break;
                }
                case 8:
                {
                    bool deep = false;
                    if (this->u8(0x2F7u) == 0u)
                        deep = !below(level(0x23EB18u), 2);
                    if (!deep)
                    {
                        const uint32_t roll = this->irand(0x23EB2Cu);
                        startFrame = 2.0f;
                        threeWays(roll, 0x27D8u, 0x27DCu, 0x27E0u, 0x27E4u, 0x27E8u, 0x27ECu);
                        break;
                    }
                    const uint32_t coin = this->irand(0x23EB94u);
                    if (coin & 1u)
                    {
                        records(0x2AC8u, 0x2ACCu);
                        this->f32(0x54Cu) = 10.0f;
                        storeParams(C::StoreMotionParamsBoth, 0x23EBD8u, 0x14u, 3u, 0x44u);
                    }
                    else
                    {
                        records(0x2B50u, 0x2B54u);
                        this->f32(0x54Cu) = 10.0f;
                        storeParams(kStoreMotionParams, 0x23EC18u, 0x14u, 3u, 0x37u);
                        startFrame = 4.0f;
                        storeParams(kSetFields, 0x23EC3Cu, 0x1Eu, 0u, 0x44u);
                    }
                    break;
                }
                case 9:
                {
                    markC = this->u32(0x704u);
                    markKind = 0x77u;
                    storeParams(C::StoreMotionParamsBoth, 0x23EC68u, 0x14u, 0x16u, 0x37u);
                    markA = 0x1Bu;
                    markB = 2u;
                    records(0x35B8u, 0x35BCu);
                    this->f32(0x54Cu) = 10.0f;
                    break;
                }
                default:
                    this->call(kReleaseField6EC, 0x23EC98u, {this->s()});
                    records(0x20C4u, 0x20C8u);
                    break;
                }
            }

            void start()
            {
                this->f32(0x54Cu) = 5.0f;
                this->u8(0x1864u) = uint8_t{0};
                storeParams(C::StoreMotionParamsBoth, 0x23E758u, 0x14u, 0u, 0x37u);
                pickByNumber();
                const uint32_t b = this->blend(0x23ECB4u);
                this->startMotion(0x23ECD8u, first, second, 2u, startFrame, b | flag);
                if (markKind != 0x4E2u)
                    this->call(C::InitRenderStruct, 0x23ECFCu, {this->s(), word(markKind), word(markA), word(0u), word(markB), word(markC)});
                const uint32_t linkA = this->u32(0x6F0u);
                if (linkA != 0u)
                    this->call(kClearState6, 0x23ED10u, {word(linkA)});
                const uint32_t linkB = this->u32(0x708u);
                if (linkB != 0u)
                    this->call(kClearState7, 0x23ED24u, {word(linkB)});
                const uint32_t attack = this->u32(0x698u);
                this->u32(0x5F0u) = 0u;
                if (attack != 0u)
                {
                    const uint32_t hit = this->template mem<uint32_t>(attack + 0x34u);
                    if (hit != 0u)
                    {
                        this->u32(0x5F0u) = 10u;
                        const uint32_t spot = this->template mem<uint32_t>(hit + 0xF0u);
                        this->copy3(this->self + 0x5D0u, spot);
                    }
                }
                this->nextStepInto(); // [fr]
            }

            // the phase to leave by: its bytes set, and the update ends there
            void toPhase(uint8_t phase)
            {
                this->u8(0x2F7u) = uint8_t{0};
                this->u8(0x2F5u) = phase;
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
            }

            // the +0x6EC test every ending falls back to: false = left by a phase and the update is over
            bool fallBack()
            {
                if (this->u32(0x6ECu) != 0u)
                {
                    toPhase(uint8_t{0x47});
                    return false;
                }
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F5u) = uint8_t{0x15};
                this->u8(0x2F6u) = uint8_t{0};
                this->u8(0x2F7u) = uint8_t{0};
                return true;
            }

            // the level and a roll against a mask / a modulus: leave by 0x16 on a zero, else fall back
            bool chance(uint32_t roll, bool modulo)
            {
                const bool zero = modulo ? roll % 3u == 0u : (roll & 7u) == 0u;
                if (zero)
                {
                    toPhase(uint8_t{0x16});
                    return false;
                }
                return fallBack();
            }

            // false: the update is over (left by a phase)
            bool finish()
            {
                this->u16(0x17CAu) = uint16_t{0x1E};
                this->call(kFunc26EE40, 0x23EDD8u, {this->s(), word(0u), word(0u)});
                const uint32_t index = static_cast<uint32_t>(this->i32(0x564u)) - 0x200u;
                const uint32_t group = index < 0x7Fu ? kEnd[index] : 5u;
                switch (group)
                {
                case 0:
                {
                    const uint32_t lvl = level(0x23EE10u);
                    if (below(lvl, 5))
                    {
                        if (below(lvl, 2))
                            return fallBack();
                        const uint32_t roll = this->irand(0x23EE4Cu);
                        if (roll & 3u)
                            return fallBack();
                        toPhase(uint8_t{0x16});
                        return false;
                    }
                    if (lvl == 5u)
                    {
                        toPhase(uint8_t{0x16});
                        return false;
                    }
                    return fallBack();
                }
                case 1:
                {
                    const uint32_t roll = this->irand(0x23EE68u);
                    if (roll & 1u)
                    {
                        toPhase(uint8_t{0x16});
                        return false;
                    }
                    this->u8(0x2F7u) = uint8_t{1};
                    this->u8(0x2F5u) = uint8_t{0xA};
                    this->u8(0x2F4u) = uint8_t{0};
                    this->u8(0x2F6u) = uint8_t{0};
                    return false;
                }
                case 2:
                case 3:
                {
                    const bool second = group == 3u;
                    const uint32_t lvl = level(second ? 0x23EF04u : 0x23EE94u);
                    const int32_t signedLevel = static_cast<int32_t>(lvl);
                    if (signedLevel >= 3 && signedLevel < 6)
                    {
                        const uint32_t roll = this->irand(second ? 0x23EF44u : 0x23EED4u);
                        return chance(roll, true);
                    }
                    const uint32_t roll = this->irand(second ? 0x23EF28u : 0x23EEB8u);
                    return chance(roll, false);
                }
                case 4:
                {
                    if (static_cast<uint32_t>(this->u32(0x16D4u)) & 0x10380u)
                    {
                        toPhase(uint8_t{0x15});
                        return false;
                    }
                    const uint32_t roll = this->irand(0x23EF88u);
                    toPhase((roll & 1u) != 0u ? uint8_t{0x16} : uint8_t{0x15});
                    return false;
                }
                default:
                    return fallBack();
                }
            }

            void play1()
            {
                const uint32_t left = this->exactLoad(0x5F0u); // [fr] km_fps60_em_cd_s0_5f0
                if (left != 0u)
                {
                    this->u32(0x5F0u) = left - 1u;
                    this->turnTo(0x23EDA4u, this->self + 0x5D0u, kEighthPi);
                }
                bool ended = this->moveMotion(0x23EDACu);
                if (!ended)
                    ended = (static_cast<uint32_t>(this->seqFlags()) & 0x10u) != 0u;
                if (ended && !finish())
                    return;
                this->nullSpeeds(0x23EFE4u, 0x23EFF0u);
                this->call(C::func_00260B30, 0x23EFF8u, {this->s()});
            }

            void run()
            {
                this->orFlags(0x400u);
                this->u32(0x16D4u) = static_cast<uint32_t>(this->u32(0x16D4u)) | 0x40000u;
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start();
                    [[fallthrough]];
                case 1:
                    play1();
                    return;
                default:
                    this->call(C::func_00260B30, 0x23EFF8u, {this->s()});
                    return;
                }
            }
        };
        // kPair: jump table 0x43bc70, index 0x205..0x279; out of range: the default
        //   group 0: 0x23fb58: 0x212 0x213 0x214 0x215 0x216 0x217 0x219 0x220 0x221 0x222 0x227 0x228 0x229 0x22a 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x242 0x243 0x244 0x24a 0x24b 0x253 0x254 0x255 0x256 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x264 0x265 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x275 0x276 0x277
        //   group 1: 0x23fb68: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 2: 0x23fb78: 0x250 0x251
        //   group 3: 0x23fb88: 0x260
        //   group 4: 0x23fb98: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 5: 0x23fba8: 0x205 0x206 0x207 0x208 0x224 0x241
        //   group 6: 0x23fbb8: 0x209 0x21f
        //   group 7: 0x23fbc8: 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        //   group 8: 0x23fbd8: 0x223
        constexpr uint8_t kPair[0x75] = {5, 5, 5, 5, 6, 1, 1, 1, 1, 1, 4, 4, 4, 0, 0, 0, 0, 0, 0, 1, 0, 7, 7, 7, 7, 7, 6, 0, 0, 0, 8, 5, 7, 4, 0, 0, 0, 0, 0, 7, 7, 7, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 1, 1, 1, 7, 7, 0, 0, 7, 7, 7, 1, 2, 2, 7, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 0, 0, 0, 1, 1};

        // ================================================================================================================
        // func_0023FA88: twelve steps by +0x2F6 (step 0 with an enemy number 0x220 - 0x222 (+0x564) starts at step 6; a sub-phase
        // +0x2F7 != 0 sets the sway +0x54C = 3.0 and holds the hit flags). Steps 0, 2 and 4 start a pack motion pair picked by the
        // enemy number (nine groups, one offset table a step), step 1 and 7 play it; step 2 also sets a vector toward the
        // spot (+0x590) and a timer (+0x600) with its speed (+0x604), step 3 moves the enemy by it (a ground line for the
        // sub-phase 0), step 5 plays the last motion and ends the sub-phase (to the phase 0x78); steps 6 - 9 play a motion with a
        // sound and move the enemy by +0x580 / 3 for the timer, steps 10 and 11 a last motion with the blend +0x24C.
        // ================================================================================================================
        template <class Env>
        struct S23FA88 : Step<Env, 0x110u>
        {
            using B = Step<Env, 0x110u>;
            using B::B;

            // the first record offset of the pair (+4 is the second) by the table (0: step 0, 1: step 2, 2: step 4) and group
            static constexpr uint16_t kOffsets[3][9] = {{0xF4u, 0x874u, 0x1954u, 0x1954u, 0xD50u, 0x15ACu, 0x15ACu, 0x10FCu, 0x2E14u},
                                                        {0xFCu, 0x87Cu, 0x195Cu, 0x195Cu, 0xD58u, 0x15B4u, 0x15B4u, 0x1104u, 0x2E1Cu},
                                                        {0x10Cu, 0x88Cu, 0x196Cu, 0x196Cu, 0xD68u, 0x15C4u, 0x15C4u, 0x1114u, 0x2E24u}};
            static constexpr uint32_t kA = 0x30u, kB = 0x40u, kC = 0x50u, kD = 0x60u, kE = 0x80u, kF = 0x90u;

            uint32_t group()
            {
                const uint32_t index = static_cast<uint32_t>(this->u32(0x564u)) - 0x205u;
                return index < 0x75u ? static_cast<uint32_t>(kPair[index]) : 0u;
            }

            // the pair of the table; the second one dropped (0) by the sub-phase when `drop`
            void startPicked(uint32_t ra, uint32_t table, uint32_t blendFrames, bool drop)
            {
                const uint32_t offset = kOffsets[table][group()];
                const uint32_t first = this->record(offset);
                uint32_t second = this->record(offset + 4u);
                if (drop && this->u8(0x2F7u) != 0u)
                    second = 0u;
                this->startMotion(ra, first, second, 3u, 0.0f, blendFrames);
            }

            // moveMotion (a step on at its end), then both nullings by 1.0
            void tail()
            {
                if (this->moveMotion(0x240228u))
                    this->stepAdd1();
                this->nullSpeeds(0x240250u, 0x24025Cu);
            }

            void soundAt(uint32_t raBase, uint32_t raSound, uint32_t add)
            {
                const uint32_t base = this->call(fn::kSeBase, raBase, {this->s()});
                this->sound(raSound, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + add))));
            }

            void step0()
            {
                const uint32_t frames = this->blend(0x23FB28u);
                startPicked(0x23FC00u, 0u, frames, false);
                this->nextStepInto(); // [fr]
            }

            void step1()
            {
                this->u8(0x617u) = uint8_t{1};
                tail();
            }

            void step2()
            {
                const uint32_t frames = this->blend(0x23FC24u);
                startPicked(0x23FD08u, 1u, frames, true);
                const float turn = this->f32(0x6E0u);
                this->call(C::MtxInitRotY, 0x23FD18u, {word(this->spAt(kB))}, {turn});
                this->template local<float>(kA) = 0.0f;
                this->template local<float>(kA + 8u) = std::bit_cast<float>(0xBF99999Au);
                this->template local<float>(kA + 4u) = 0.0f;
                this->apply(0x23FD44u, this->spAt(kA), this->spAt(kB), this->spAt(kA));
                this->addXyz(this->spAt(kA), this->self + 0x6D0u);
                this->setLocalVec(kF, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kF), this->spAt(kA), this->u32(0xF0u));
                this->copy16(this->spAt(kE), this->spAt(kF));
                this->copy3(this->self + 0x590u, this->spAt(kE));
                const float lift = fadd(this->f32(0x594u), 0.5f);
                const float timer = fmul(lift, std::bit_cast<float>(0x3BF0F0F1u));
                const float yaw = this->f32(0x6E0u);
                this->f32(0x594u) = 0.0f;
                this->f32(0x104u) = yaw;
                const float speed = fmul(timer, 16.0f);
                this->nextStepInto(); // [fr]
                this->f32(0x600u) = timer;
                this->f32(0x604u) = speed;
            }

            void step3()
            {
                this->orFlags(0x31000u);
                this->moveMotion(0x23FE10u);
                const float rate = this->f32(0x5A8u);
                const uint32_t pos = this->u32(0xF0u);
                this->template mem<float>(pos + 4u) = fadd(this->template mem<float>(pos + 4u), fmul(this->f32(0x604u), rate));
                this->f32(0x604u) = fsub(this->f32(0x604u), fmul(this->f32(0x600u), rate));
                this->copy16(this->spAt(kD), this->self + 0x590u);
                this->scaleXyz(this->spAt(kD), std::bit_cast<float>(0x3DCCCCCDu));
                this->copy16(this->spAt(kC), this->spAt(kD));
                this->copy16(this->spAt(kD), this->spAt(kC));
                this->scaleXyz(this->spAt(kD), rate);
                this->copy16(this->spAt(kB), this->spAt(kD));
                this->copy3(this->spAt(kA), this->spAt(kB));
                this->addXyz(this->u32(0xF0u), this->spAt(kA));
                this->subXyz(this->self + 0x590u, this->self + 0x590u, this->spAt(kA));
                this->nullSpeeds(0x23FEFCu, 0x23FF10u, 1.0f, std::bit_cast<float>(0x3F99999Au));
                if (!fle(this->f32(0x604u), 0.0f))
                {
                    this->u8(0x617u) = uint8_t{1};
                    return;
                }
                if (this->u8(0x2F7u) != 0u)
                {
                    const uint32_t own = this->u32(0xF0u);
                    const float floor = this->f32(0x6D4u);
                    if (flt(this->template mem<float>(own + 4u), floor))
                    {
                        this->template mem<float>(own + 4u) = floor;
                        this->u8(0x2F6u) = uint8_t{4};
                    }
                    return;
                }
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kD, 0.0f, 0.0f, 0.0f, 1.0f);
                this->copy3(this->spAt(kB), this->self + 0x490u);
                this->copy3(this->spAt(kC), this->u32(0xF0u));
                this->template local<float>(kB + 4u) = fadd(this->template local<float>(kB + 4u), 0.5f);
                if (this->chkLine(0x240008u, this->spAt(kB), this->spAt(kC), this->spAt(kD), 2u, 1u) != 1u)
                    return;
                const float hitY = this->template local<float>(kD + 4u);
                const uint32_t after = this->u32(0xF0u);
                this->template mem<float>(after + 4u) = hitY;
                this->u8(0x2F6u) = uint8_t{4};
            }

            void step4()
            {
                const uint32_t frames = this->blend(0x240038u);
                startPicked(0x240118u, 2u, frames, true);
                this->nextStepInto(); // [fr]
            }

            void step5()
            {
                if (this->u8(0x2F7u) != 0u)
                    this->orFlags(0x31000u);
                if (this->moveMotion(0x240150u))
                {
                    if (this->u8(0x2F7u) != 0u && this->u8(0x1650u) == 0xCu)
                    {
                        this->u8(0x2F7u) = uint8_t{0};
                        this->u8(0x2F5u) = uint8_t{0x78};
                        this->u8(0x2F4u) = uint8_t{0};
                        this->u8(0x2F6u) = uint8_t{0};
                        return;
                    }
                    this->recover(0x24018Cu);
                }
                this->nullSpeeds(0x240250u, 0x24025Cu);
            }

            void step6()
            {
                const uint32_t frames = this->blend(0x24019Cu);
                const uint32_t first = this->record(0x1BE8u);
                const uint32_t second = this->record(0x1BECu);
                this->startMotion(0x2401C8u, first, second, 3u, 0.0f, frames);
                soundAt(0x2401D8u, 0x240204u, 0xAu);
                this->nextStepInto(); // [fr]
            }

            void step7()
            {
                this->f32(0x54Cu) = 3.0f;
                tail();
            }

            void step8()
            {
                const uint32_t flags = this->u32(0x250u);
                this->u32(0x24Cu) = 0u;
                this->u32(0x250u) = flags | 0x10u;
                this->blend(0x24027Cu);
                this->f32(0x104u) = this->f32(0x6E0u);
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kC), this->self + 0x6D0u, this->u32(0xF0u));
                this->copy16(this->spAt(kB), this->spAt(kC));
                this->copy3(this->self + 0x580u, this->spAt(kB));
                this->scaleXyz(this->self + 0x580u, std::bit_cast<float>(0x3EAAAAABu));
                this->f32(0x600u) = 3.0f;
                soundAt(0x24030Cu, 0x240338u, 0x21u);
                this->nextStepInto(); // [fr]
            }

            void step9()
            {
                this->orFlags(0x08031000u);
                this->f32(0x54Cu) = 3.0f;
                this->moveMotion(0x24037Cu);
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kC), this->self + 0x580u);
                this->scaleXyz(this->spAt(kC), rate);
                this->copy16(this->spAt(kB), this->spAt(kC));
                this->copy3(this->spAt(kA), this->spAt(kB));
                this->addXyz(this->u32(0xF0u), this->spAt(kA));
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (!fle(left, 0.0f))
                    return;
                this->copy3(this->u32(0xF0u), this->self + 0x6D0u);
                this->stepAdd1();
            }

            void step10()
            {
                const uint32_t frames = this->blend(0x240444u);
                const uint32_t first = this->record(0x1BF0u);
                const uint32_t second = this->record(0x1BF4u);
                this->startMotion(0x240470u, first, second, 3u, 0.0f, frames);
                this->nextStepInto(); // [fr]
            }

            void step11()
            {
                const float scaled = fmul(this->f32(0x5A8u), std::bit_cast<float>(0x3E4CCCCDu));
                const float blendNow = fadd(this->f32(0x24Cu), scaled);
                const uint32_t flags = this->u32(0x250u) | 0x10u;
                this->u32(0x250u) = flags;
                this->f32(0x24Cu) = blendNow;
                if (flt(1.0f, blendNow))
                {
                    this->f32(0x24Cu) = 1.0f;
                    this->u32(0x250u) = flags & 0xFFFFFFEFu;
                }
                if (this->u8(0x2F7u) != 0u)
                    this->orFlags(0x31000u);
                if (this->moveMotion(0x2404FCu))
                    this->recover(0x24050Cu);
                this->nullSpeeds(0x240518u, 0x240524u);
            }

            void run()
            {
                this->setLocalVec(kA, 0.0f, 0.0f, 0.0f, 1.0f);
                if (this->u8(0x2F7u) != 0u)
                    this->f32(0x54Cu) = 3.0f;
                if (this->u8(0x2F6u) == 0u)
                {
                    const int32_t number = this->i32(0x564u);
                    if (number < 0x223 && !(number < 0x220))
                        this->stepInto(uint8_t{6});
                }
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    step0();
                    [[fallthrough]];
                case 1:
                    step1();
                    break;
                case 2:
                    step2();
                    [[fallthrough]];
                case 3:
                    step3();
                    break;
                case 4:
                    step4();
                    [[fallthrough]];
                case 5:
                    step5();
                    break;
                case 6:
                    step6();
                    [[fallthrough]];
                case 7:
                    step7();
                    break;
                case 8:
                    step8();
                    [[fallthrough]];
                case 9:
                    step9();
                    break;
                case 10:
                    step10();
                    [[fallthrough]];
                case 11:
                    step11();
                    break;
                default:
                    break;
                }
            }
        };

        // ================================================================================================================
        // func_00240548: ten steps by +0x2F6 (step 0 with an enemy number 0x220 - 0x222 (+0x564) starts at step 4). Step 0 / 2
        // start a pack motion pair picked by the enemy number (nine groups, an offset table a step; the vector +0x580 to the
        // spot, the turn +0x104); step 1 moves the enemy by it (when the sequence's bit 4 is set, a ground line); step 3 plays
        // and, at its end, rolls the wait +0x16E4; step 4 starts a motion at the ground under the spot with a sound, step 5
        // plays it, steps 6 and 7 are the move by +0x580 / 3 for the timer +0x600 (a sound), steps 8 and 9 the last motion
        // with the blend +0x24C.
        // ================================================================================================================
        template <class Env>
        struct S240548 : Step<Env, 0x140u>
        {
            using B = Step<Env, 0x140u>;
            using B::B;

            // the first record offset of the pair (+4 is the second) by the table (0: step 0, 1: step 2) and group
            static constexpr uint16_t kOffsets[2][9] = {{0x104u, 0x884u, 0x1964u, 0x1964u, 0xD60u, 0x15BCu, 0x15BCu, 0x110Cu, 0x2E2Cu},
                                                        {0x10Cu, 0x88Cu, 0x196Cu, 0x196Cu, 0xD68u, 0x15C4u, 0x15C4u, 0x1114u, 0x2E24u}};
            static constexpr uint32_t kA = 0x30u, kB = 0x40u, kC = 0x50u, kD = 0x60u, kM = 0x70u;

            uint32_t group()
            {
                const uint32_t index = static_cast<uint32_t>(this->u32(0x564u)) - 0x205u;
                return index < 0x75u ? static_cast<uint32_t>(kPair[index]) : 0u;
            }

            void soundAt(uint32_t raBase, uint32_t raSound, uint32_t add)
            {
                const uint32_t base = this->call(fn::kSeBase, raBase, {this->s()});
                this->sound(raSound, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + add))));
            }

            // +0x580 = the spot - own position, +0x104 = +0x6E0 (the vector's w from the zeroed box at 0x50)
            void toSpot()
            {
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kC), this->self + 0x6D0u, this->u32(0xF0u));
                this->copy16(this->spAt(kB), this->spAt(kC));
                this->copy3(this->self + 0x580u, this->spAt(kB));
            }

            // a ground line from the enemy's feet (+0x490, up 0.5) to its position, the hit's height written back
            // (the hit vector at 0x60); true: the line hit
            bool groundLine(uint32_t ra)
            {
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kD, 0.0f, 0.0f, 0.0f, 1.0f);
                this->copy3(this->spAt(kB), this->self + 0x490u);
                this->copy3(this->spAt(kC), this->u32(0xF0u));
                this->template local<float>(kB + 4u) = fadd(this->template local<float>(kB + 4u), 0.5f);
                return this->chkLine(ra, this->spAt(kB), this->spAt(kC), this->spAt(kD), 2u, 1u) == 1u;
            }

            void step0()
            {
                const uint32_t frames = this->blend(0x2405D4u);
                const uint32_t offset = kOffsets[0][group()];
                const uint32_t first = this->record(offset);
                const uint32_t second = this->record(offset + 4u);
                toSpot();
                this->f32(0x104u) = this->f32(0x6E0u);
                this->startMotion(0x24070Cu, first, second, 3u, 0.0f, frames);
                this->f32(0x600u) = 30.0f;
                this->nextStepInto(); // [fr]
            }

            void step1()
            {
                const uint32_t flags = this->u32(0x16D0u) | 0x1000u;
                this->u32(0x16D0u) = flags;
                this->call(C::func_00262750, 0x24073Cu, {this->s(), word(2u)});
                const float timer = this->f32(0x600u);
                if (flt(0.0f, timer))
                {
                    const float rate = this->f32(0x5A8u);
                    this->u8(0x617u) = uint8_t{1};
                    this->f32(0x600u) = fsub(timer, rate);
                }
                this->orFlags(0x30000u);
                this->copy16(this->spAt(kD), this->self + 0x580u);
                this->scaleXyz(this->spAt(kD), std::bit_cast<float>(0x3DCCCCCDu));
                this->copy16(this->spAt(kC), this->spAt(kD));
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kD), this->spAt(kC));
                this->scaleXyz(this->spAt(kD), rate);
                this->copy16(this->spAt(kB), this->spAt(kD));
                this->copy3(this->spAt(kA), this->spAt(kB));
                this->addXyz(this->u32(0xF0u), this->spAt(kA));
                this->subXyz(this->self + 0x580u, this->self + 0x580u, this->spAt(kA));
                if (this->moveMotion(0x240834u))
                    this->u8(0x2F6u) = uint8_t{2};
                this->nullSpeeds(0x240854u, 0x240860u);
                if (!(static_cast<uint32_t>(this->seqFlags()) & 0x10u))
                    return;
                if (!groundLine(0x240914u))
                    return;
                const float hitY = this->template local<float>(kD + 4u);
                const uint32_t own = this->u32(0xF0u);
                this->template mem<float>(own + 4u) = hitY;
                this->u8(0x2F6u) = uint8_t{2};
            }

            void step2()
            {
                const uint32_t frames = this->blend(0x24093Cu);
                const uint32_t offset = kOffsets[1][group()];
                const uint32_t first = this->record(offset);
                const uint32_t second = this->record(offset + 4u);
                const uint32_t at = this->u32(0xF0u);
                this->call(kFunc26E7A8, 0x240A0Cu, {this->s(), word(at)});
                toSpot();
                this->f32(0x104u) = this->f32(0x6E0u);
                this->startMotion(0x240A80u, first, second, 3u, 0.0f, frames);
                this->nextStepInto(); // [fr]
            }

            void step3()
            {
                if (this->moveMotion(0x240A94u))
                {
                    const float roll = this->callF(kRand01, 0x240AA4u, {}, {});
                    this->f32(0x16E4u) = fadd(fmul(fmul(roll, 5.0f), 30.0f), 150.0f);
                    this->recover(0x240AD4u);
                }
                this->nullSpeeds(0x240AE4u, 0x240AF4u, 1.0f, 1.5f);
            }

            void step4()
            {
                const uint32_t frames = this->blend(0x240B04u);
                const uint32_t first = this->record(0x1BE8u);
                const uint32_t second = this->record(0x1BECu);
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kD, 0.0f, 0.0f, 0.0f, 1.0f);
                const float turn = this->f32(0x6E0u);
                this->call(C::MtxInitRotY, 0x240B3Cu, {word(this->spAt(kM))}, {turn});
                this->call(kFunc147C40, 0x240B4Cu, {word(this->spAt(kM)), word(this->self + 0x6D0u)});
                this->template local<float>(kB + 4u) = 1.0f;
                this->template local<float>(kC + 4u) = std::bit_cast<float>(0xC1F00000u);
                this->template local<float>(kC + 8u) = 2.0f;
                this->template local<float>(kB) = 0.0f;
                this->template local<float>(kB + 8u) = 2.0f;
                this->template local<float>(kC) = 0.0f;
                this->apply(0x240B8Cu, this->spAt(kB), this->spAt(kM), this->spAt(kB));
                this->apply(0x240B9Cu, this->spAt(kC), this->spAt(kM), this->spAt(kC));
                if (this->chkLine(0x240BD8u, this->spAt(kB), this->spAt(kC), this->spAt(kD), 2u, 1u) == 1u)
                    this->copy3(this->self + 0x6D0u, this->spAt(kD));
                this->startMotion(0x240C1Cu, first, second, 3u, 0.0f, frames);
                soundAt(0x240C2Cu, 0x240C58u, 0xAu);
                this->nextStepInto(); // [fr]
            }

            void step5()
            {
                this->f32(0x54Cu) = 3.0f;
                if (this->moveMotion(0x240C78u))
                    this->stepAdd1();
                this->nullSpeeds(0x240CA0u, 0x240CACu);
            }

            void step6()
            {
                const uint32_t flags = this->u32(0x250u);
                this->u32(0x24Cu) = 0u;
                this->u32(0x250u) = flags | 0x10u;
                this->blend(0x240CCCu);
                this->f32(0x104u) = this->f32(0x6E0u);
                this->setLocalVec(kC, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kC), this->self + 0x6D0u, this->u32(0xF0u));
                this->copy16(this->spAt(kB), this->spAt(kC));
                this->copy3(this->self + 0x580u, this->spAt(kB));
                this->scaleXyz(this->self + 0x580u, std::bit_cast<float>(0x3EAAAAABu));
                this->f32(0x600u) = 3.0f;
                soundAt(0x240D5Cu, 0x240D88u, 0x21u);
                this->nextStepInto(); // [fr]
            }

            void step7()
            {
                this->orFlags(0x08031000u);
                this->f32(0x54Cu) = 3.0f;
                this->moveMotion(0x240DCCu);
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kC), this->self + 0x580u);
                this->scaleXyz(this->spAt(kC), rate);
                this->copy16(this->spAt(kB), this->spAt(kC));
                this->copy3(this->spAt(kA), this->spAt(kB));
                this->addXyz(this->u32(0xF0u), this->spAt(kA));
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (!fle(left, 0.0f))
                    return;
                this->copy3(this->u32(0xF0u), this->self + 0x6D0u);
                this->stepAdd1();
            }

            void step8()
            {
                const uint32_t frames = this->blend(0x240E94u);
                const uint32_t first = this->record(0x1BF0u);
                const uint32_t second = this->record(0x1BF4u);
                this->startMotion(0x240EC0u, first, second, 3u, 0.0f, frames);
                this->nextStepInto(); // [fr]
            }

            void step9()
            {
                const float scaled = fmul(this->f32(0x5A8u), std::bit_cast<float>(0x3E4CCCCDu));
                const float blendNow = fadd(this->f32(0x24Cu), scaled);
                const uint32_t flags = this->u32(0x250u) | 0x10u;
                this->u32(0x250u) = flags;
                this->f32(0x24Cu) = blendNow;
                if (flt(1.0f, blendNow))
                {
                    this->f32(0x24Cu) = 1.0f;
                    this->u32(0x250u) = flags & 0xFFFFFFEFu;
                }
                if (this->u8(0x2F7u) != 0u)
                    this->orFlags(0x31000u);
                if (this->moveMotion(0x240F4Cu))
                    this->recover(0x240F5Cu);
                this->nullSpeeds(0x240F68u, 0x240F74u);
            }

            void run()
            {
                this->setLocalVec(kA, 0.0f, 0.0f, 0.0f, 1.0f);
                if (this->u8(0x2F6u) == 0u)
                {
                    const int32_t number = this->i32(0x564u);
                    if (number < 0x223 && !(number < 0x220))
                        this->stepInto(uint8_t{4});
                }
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    step0();
                    [[fallthrough]];
                case 1:
                    step1();
                    break;
                case 2:
                    step2();
                    [[fallthrough]];
                case 3:
                    step3();
                    break;
                case 4:
                    step4();
                    [[fallthrough]];
                case 5:
                    step5();
                    break;
                case 6:
                    step6();
                    [[fallthrough]];
                case 7:
                    step7();
                    break;
                case 8:
                    step8();
                    [[fallthrough]];
                case 9:
                    step9();
                    break;
                default:
                    break;
                }
            }
        };
        // kCase: jump table 0x439dc0, index 0x202..0x27e; out of range: the default
        //   group 0: 0x234de0: 0x204 0x205 0x206 0x207 0x208 0x209 0x212 0x219 0x21f 0x224 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1: 0x234e24: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2: 0x234e68: 0x256 0x27e
        //   group 3: 0x234eac: 0x242 0x243 0x244
        //   group 4: 0x234ef0: 0x20a 0x20b 0x20c 0x20d 0x20e 0x245 0x24f
        //   group 5: 0x234f38: 0x278 0x279
        //   group 6: 0x235044: 0x250 0x251
        //   group 7: 0x23508c: 0x260
        //   group 8: 0x2350ac: 0x264
        //   group 9: 0x2350f4: 0x265
        //   group 10: 0x23513c: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 11: 0x235160: 0x220 0x221 0x222
        //   group 12: 0x23525c: 0x223
        //   group 13: 0x2352a0: 0x275 0x276
        //   group 14: 0x235338: 0x214 0x215
        //   group 15: 0x23537c: 0x21c
        //   group 16: 0x235400: 0x21b 0x22d
        //   group 17: 0x235444: 0x21a 0x21d 0x21e 0x22c 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x25a
        //   group 18: 0x23547c: 0x252
        //   group 19: 0x2354e4: 0x225 0x24d
        //   group 20: 0x235534: 0x218 0x246 0x247
        //   group 21: 0x23557c: 0x241
        constexpr uint8_t kCase[0x7d] = {1, 1, 0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 10, 10, 10, 0, 1, 14, 14, 1, 1, 20, 0, 17, 16, 15, 17, 17, 0, 11, 11, 11, 12, 0, 19, 10, 0, 0, 1, 1, 0, 17, 16, 17, 17, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 21, 3, 3, 3, 4, 20, 20, 17, 17, 0, 1, 17, 19, 17, 4, 6, 6, 18, 0, 0, 0, 2, 0, 0, 0, 17, 0, 0, 0, 0, 0, 7, 0, 0, 0, 8, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 10, 10, 10, 10, 13, 13, 0, 5, 5, 0, 0, 0, 0, 2};
        // kDone: jump table 0x439fe0, index 0x202..0x27e; out of range: the default
        //   group 0: 0x2358a8: 0x205 0x206 0x207 0x208 0x209 0x212 0x219 0x21f 0x224 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1: 0x2358d4: 0x202 0x203 0x204 0x213 0x214 0x216 0x217 0x229 0x22a 0x24b 0x25b
        //   group 2: 0x235900: 0x256 0x27e
        //   group 3: 0x23593c: 0x20a 0x20b 0x20c 0x20d 0x20e 0x245 0x24f
        //   group 4: 0x235968: 0x250 0x251 0x260
        //   group 5: 0x235994: 0x264
        //   group 6: 0x2359c0: 0x265
        //   group 7: 0x2359ec: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 8: 0x235a18: 0x220 0x221 0x222
        //   group 9: 0x235a44: 0x223
        //   group 10: 0x235a70: 0x275 0x276
        //   group 11: 0x235a9c: 0x215
        //   group 12: 0x235ac8: 0x278
        //   group 13: 0x235afc: 0x279
        //   group 14: 0x235b5c: 0x242 0x243 0x244
        //   group 15: 0x235b88: 0x21a 0x21b 0x21d 0x21e 0x225 0x22d 0x248 0x249 0x24c 0x24d 0x24e 0x252
        //   group 16: 0x235bc0: 0x22c 0x22e 0x22f 0x25a
        //   group 17: 0x235c20: 0x21c
        //   group 18: 0x235c4c: 0x218 0x246
        //   group 19: 0x235c78: 0x241
        //   group 20: 0x235ca4: 0x247
        constexpr uint8_t kDone[0x7d] = {1, 1, 1, 0, 0, 0, 0, 0, 3, 3, 3, 3, 3, 7, 7, 7, 0, 1, 1, 11, 1, 1, 18, 0, 15, 15, 17, 15, 15, 0, 8, 8, 8, 9, 0, 15, 7, 0, 0, 1, 1, 0, 16, 15, 16, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 19, 14, 14, 14, 3, 18, 20, 15, 15, 0, 1, 15, 15, 15, 3, 4, 4, 15, 0, 0, 0, 2, 0, 0, 0, 16, 1, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 7, 7, 7, 7, 10, 10, 0, 12, 13, 0, 0, 0, 0, 2};

        // ================================================================================================================
        // func_00234D30: step 0 picks by the enemy number (+0x564, 22 groups) the countdown +0x5F0 (and +0x5F4), the pair of
        // pack records (a second record of the pair swapped at game level 5), scales +0x5F0 by the level and starts the motion
        // (10 frames); step 1 moves the enemy by a tenth of +0x580 x the rate (+0x580 shrinks by it), turns toward Gene
        // while +0x5F0 counts down, raises the flag 0x800000 while +0x5F4 does, and at the motion's end recovers (or plays
        // the follow-up phase func_00274FE8). Then, from step 1 on, the sequence's bits 0 / 1 (+0x3AC) end the phase with
        // func_00129718 (a phase byte +0x2F5 by the number, 21 groups; some go on to the common end).
        // ================================================================================================================
        template <class Env>
        struct S234D30 : Step<Env, 0xC0u>
        {
            using B = Step<Env, 0xC0u>;
            using B::B;
            static constexpr uint32_t kS = 0x00u, kT = 0x10u, kU = 0x20u, kV = 0x30u;

            uint32_t first = 0u;  // the pair of records the motion starts with
            uint32_t second = 0u;

            uint32_t level(uint32_t ra) { return this->call(C::cCoreSave_getGameLevel, ra, {word(kCoreSave)}); }

            // +0x5F0 / +0x5F4 set, the pair of records, the second swapped (at game level 5) for the third; `ra` is the level call's
            void pairCase(uint32_t ra, uint32_t cooldown, uint32_t timer, uint32_t offA, uint32_t offB, uint32_t offB5)
            {
                this->u32(0x5F0u) = cooldown;
                this->u32(0x5F4u) = timer;
                first = this->record(offA);
                second = this->record(offB);
                const uint32_t lvl = level(ra);
                if (lvl == 5u)
                    second = this->record(offB5);
            }

            // as pairCase, the two countdowns stored after the level call and the record read (case 13's order)
            void pairCaseLate(uint32_t ra, uint32_t cooldown, uint32_t timer, uint32_t offA, uint32_t offB, uint32_t offB5)
            {
                first = this->record(offA);
                second = this->record(offB);
                const uint32_t lvl = level(ra);
                if (lvl == 5u)
                    second = this->record(offB5);
                this->u32(0x5F4u) = timer;
                this->u32(0x5F0u) = cooldown;
            }

            void plainCase(uint32_t cooldown, uint32_t timer, uint32_t offA, uint32_t offB)
            {
                this->u32(0x5F0u) = cooldown;
                this->u32(0x5F4u) = timer;
                first = this->record(offA);
                second = this->record(offB);
            }

            void caseNear() // the 0x1460 records, the sub-phase 0
            {
                pairCase(0x2354C4u, 0x14u, 0u, 0x1460u, 0x1464u, 0x1468u);
                this->u8(0x2F7u) = uint8_t{0};
            }

            void caseFar() // the 0x1494 records, the sub-phase 1
            {
                pairCase(0x235510u, 0x14u, 0u, 0x1494u, 0x1498u, 0x149Cu);
                this->u8(0x2F7u) = uint8_t{1};
            }

            void case5()
            {
                if (flt(9.0f, this->f32(0x618u)))
                {
                    pairCase(0x234F84u, 0x14u, 0x1Eu, 0x210Cu, 0x2110u, 0x2114u);
                    this->u32(0x5F8u) = 1u;
                    return;
                }
                const uint32_t roll = this->irand(0x234FA4u);
                if (roll & 1u)
                {
                    pairCase(0x234FDCu, 0x28u, 0x1Eu, 0x20CCu, 0x20D0u, 0x20D4u);
                    return;
                }
                pairCase(0x235020u, 0x28u, 0x1Eu, 0x20F0u, 0x20F4u, 0x20F8u);
                this->u32(0x5F8u) = 1u;
            }

            // Gene's side of the line: the vector (0, 0, -1) turned by Gene's matrix and taken from the enemy's position; when
            // it is shorter than 1.5, it is +0x580
            void case11()
            {
                this->u32(0x5F0u) = 0x19u;
                this->u32(0x5F4u) = 0u;
                first = this->record(0x1D90u);
                second = this->record(0x1D94u);
                this->template local<float>(kS + 8u) = -1.0f;
                this->template local<uint32_t>(kS) = 0u;
                this->template local<uint32_t>(kS + 4u) = 0u;
                const uint32_t gene = this->player(0x235198u);
                this->apply(0x2351A8u, this->spAt(kS), gene + 0x80u, this->spAt(kS));
                this->setLocalVec(kU, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kU), this->spAt(kS), this->u32(0xF0u));
                this->copy16(this->spAt(kT), this->spAt(kU));
                this->copy3(this->spAt(kS), this->spAt(kT));
                this->template local<uint32_t>(kS + 4u) = 0u;
                const float squared = this->callF(kLengthSq, 0x2351F8u, {word(this->spAt(kS))}, {});
                const float length = ps2FpuSqrt(this->ctx->fcr31, squared); // sqrt.s; the sqrtf call after it needs a NaN, which the EE has none
                if (flt(length, 1.5f))
                    this->copy3(this->self + 0x580u, this->spAt(kS));
            }

            void case13()
            {
                if (flt(this->f32(0x618u), 4.0f))
                    pairCaseLate(0x2352DCu, 0xFu, 0u, 0x2400u, 0x2404u, 0x2408u);
                else
                    pairCaseLate(0x235310u, 0xFu, 0u, 0x2414u, 0x2418u, 0x241Cu);
            }

            void case15()
            {
                pairCase(0x2353B0u, 0x14u, 0u, 0x1544u, 0x1548u, 0x154Cu);
                if (this->u32(0x6F0u) == 0u)
                    return;
                const uint32_t lvl = level(0x2353D8u);
                const uint32_t other = this->u32(0x6F0u);
                if (lvl == 5u)
                    this->call(kFunc1D0560, 0x2353E8u, {word(other), word(1u)});
                else
                    this->call(kFunc1D0560, 0x2353F8u, {word(other), word(0u)});
            }

            void start(uint32_t group)
            {
                switch (group)
                {
                case 0:
                    pairCase(0x234E0Cu, 0x14u, 0u, 0x50Cu, 0x510u, 0x514u);
                    break;
                case 1:
                    pairCase(0x234E50u, 0x14u, 0u, 0x7CCu, 0x7D0u, 0x7D4u);
                    break;
                case 2:
                    pairCase(0x234E94u, 0x14u, 0u, 0x2BD8u, 0x2BDCu, 0x2BE0u);
                    break;
                case 3:
                    pairCase(0x234ED8u, 0x14u, 0u, 0x36C4u, 0x36C8u, 0x36CCu);
                    break;
                case 4:
                    pairCase(0x234F20u, 0x28u, 0x1Eu, 0xC5Cu, 0xC60u, 0xC64u);
                    break;
                case 5:
                    case5();
                    break;
                case 6:
                    pairCase(0x235074u, 0x28u, 0x1Eu, 0x1A58u, 0x1A5Cu, 0x1A60u);
                    break;
                case 7:
                    plainCase(0x28u, 0x1Eu, 0x30F0u, 0x30F4u);
                    break;
                case 8:
                    pairCase(0x2350DCu, 0x28u, 0x1Eu, 0x33C0u, 0x33C4u, 0x33C8u);
                    break;
                case 9:
                    pairCase(0x235124u, 0x28u, 0x1Eu, 0x39D0u, 0x39D4u, 0x39D8u);
                    break;
                case 10:
                    plainCase(0x32u, 0u, 0xFECu, 0xFF0u);
                    break;
                case 11:
                    case11();
                    break;
                case 12:
                    pairCase(0x235288u, 0x1Eu, 0u, 0x2EECu, 0x2EF0u, 0x2EF4u);
                    break;
                case 13:
                    case13();
                    break;
                case 14:
                    pairCase(0x235364u, 0x1Eu, 0u, 0x1B4Cu, 0x1B50u, 0x1B54u);
                    break;
                case 15:
                    case15();
                    break;
                case 16:
                    pairCase(0x23542Cu, 0x14u, 0u, 0x1460u, 0x1464u, 0x1468u);
                    break;
                case 17:
                    if (flt(this->f32(0x618u), 9.0f) || this->u8(0x186Bu) < 4u)
                        caseNear();
                    else
                        caseFar();
                    break;
                case 18:
                    if (flt(this->f32(0x618u), 9.0f))
                        caseNear();
                    else
                        caseFar();
                    break;
                case 19:
                    caseFar();
                    break;
                case 20:
                    pairCase(0x235564u, 0x28u, 0x1Eu, 0x3BCCu, 0x3BD0u, 0x3BD4u);
                    break;
                default:
                    pairCase(0x2355ACu, 0x28u, 0x1Eu, 0x3B2Cu, 0x3B30u, 0x3B34u);
                    break;
                }
            }

            void step0()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t frames = this->blend(0x234D98u);
                const uint32_t index = static_cast<uint32_t>(this->u32(0x564u)) - 0x202u;
                this->u32(0x5F8u) = 0u;
                this->u32(0x5F0u) = 0xFu;
                this->u32(0x580u) = 0u;
                this->u32(0x584u) = 0u;
                this->u32(0x588u) = 0u;
                start(index < 0x7Du ? static_cast<uint32_t>(kCase[index]) : 0u);
                const uint32_t lvl = level(0x2355D0u);
                const uint32_t scale = lvl - 1u;
                if (scale != 4u)
                {
                    const float factor = scale >= 5u || scale == 0u ? 0.75f : scale == 1u ? std::bit_cast<float>(0x3F4CCCCDu) : std::bit_cast<float>(0x3F666666u);
                    this->i32(0x5F0u) = FPU_CVT_W_S(fmul(FPU_CVT_S_W(static_cast<int32_t>(this->i32(0x5F0u))), factor));
                }
                this->startMotion(0x235674u, first, second, 0xAu, 0.0f, frames);
                this->u32(0x60Cu) = 0u;
                this->u32(0x5FCu) = 0u;
                this->nextStepInto(); // [fr]
            }

            void step1()
            {
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kV), this->self + 0x580u);
                this->scaleXyz(this->spAt(kV), rate);
                this->copy16(this->spAt(kU), this->spAt(kV));
                this->copy16(this->spAt(kV), this->spAt(kU));
                this->scaleXyz(this->spAt(kV), std::bit_cast<float>(0x3DCCCCCDu));
                this->copy16(this->spAt(kT), this->spAt(kV));
                this->copy3(this->spAt(kS), this->spAt(kT));
                this->addXyz(this->u32(0xF0u), this->spAt(kS));
                this->subXyz(this->self + 0x580u, this->self + 0x580u, this->spAt(kS));
                const uint32_t left = this->exactLoad(0x5F0u); // km_fps60_em_cd_s0_5f0
                if (left != 0u)
                {
                    this->u32(0x5F0u) = left - 1u;
                    this->turnToGene(0x235744u, 0x235764u, kTwelfthPi);
                }
                if (this->u32(0x5F4u) != 0u)
                {
                    this->countDown(this->u32(0x5F4u)); // [fr] km_fps60_countdown_a0
                    this->orFlags(0x800000u);
                }
                if (this->moveMotion(0x23578Cu))
                {
                    const int32_t number = this->i32(0x564u);
                    if (number == 0x226 || (number >= 0x20F && number < 0x212) || (number >= 0x270 && number < 0x275))
                        this->call(C::func_00274FE8, 0x2357ECu, {this->s()});
                    else
                        this->recover(0x2357DCu);
                }
                if (flt(this->f32(0x618u), std::bit_cast<float>(0x3FD851EAu)))
                    this->f32(0x338u) = fmul(this->f32(0x338u), std::bit_cast<float>(0x3E4CCCCDu));
                this->nullSpeeds(0x235840u, 0x23584Cu);
            }

            // the end of the phase: the sub-phase and step cleared, the phase byte +0x2F5, func_00129718(gene, self, n)
            void finish(uint32_t gene, uint32_t ra, uint8_t phase, uint32_t arg)
            {
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
                this->u8(0x2F7u) = uint8_t{0};
                this->u8(0x2F5u) = phase;
                this->call(kFunc129718, ra, {word(gene), this->s(), word(arg)});
            }

            // the common end: the sequence's bits 0 / 1 raise +0x5FC; with +0x5FC the flag 0x400 is cleared
            void close()
            {
                if (static_cast<uint32_t>(this->seqFlags()) & 0x3u)
                    this->u32(0x5FCu) = 1u;
                if (this->u32(0x5FCu) != 0u)
                    this->u32(0x16D4u) = static_cast<uint32_t>(this->u32(0x16D4u)) & 0xFFFFFBFFu;
            }

            void tail2()
            {
                const int32_t number = this->i32(0x564u);
                if (number >= 0x220 && number < 0x223)
                {
                    this->call(kFunc271148, 0x235D40u, {this->s()});
                    close();
                    return;
                }
                if (number >= 0x223 && number == 0x264)
                {
                    if (static_cast<uint32_t>(this->seqFlags()) & 0x10u)
                        this->call(kFunc271298, 0x235D5Cu, {this->s()});
                    close();
                    return;
                }
                const uint32_t lvl = level(0x235CF8u);
                if (static_cast<int32_t>(lvl) >= 3)
                {
                    const uint32_t held = this->call(kFunc26F1D8, 0x235D0Cu, {this->s()});
                    if (held == 0u && (static_cast<uint32_t>(this->seqFlags()) & 0x10u))
                    {
                        if (this->call(kAttackDecision, 0x235D28u, {this->s()}) != 0u)
                            return;
                    }
                }
                close();
            }

            void tail1()
            {
                if (!(static_cast<uint32_t>(this->seqFlags()) & 0x3u))
                {
                    tail2();
                    return;
                }
                this->u32(0x5F4u) = 0u;
                if (this->call(kFunc270DB0, 0x235868u, {this->s()}) == 0u)
                {
                    tail2();
                    return;
                }
                const uint32_t gene = this->player(0x235878u);
                const uint32_t index = static_cast<uint32_t>(this->u32(0x564u)) - 0x202u;
                switch (index < 0x7Du ? static_cast<uint32_t>(kDone[index]) : 0u)
                {
                case 0:
                    finish(gene, 0x2358CCu, uint8_t{0x4D}, 2u);
                    break;
                case 1:
                    finish(gene, 0x2358F8u, uint8_t{0x4E}, 3u);
                    break;
                case 2:
                {
                    this->u8(0x2F4u) = uint8_t{0};
                    this->u8(0x2F6u) = uint8_t{0};
                    this->u8(0x2F7u) = uint8_t{0};
                    this->u8(0x2F5u) = uint8_t{0x5A};
                    const uint32_t roll = this->call(kRand31CEF8, 0x235918u, {});
                    this->u8(0x2F7u) = static_cast<uint8_t>(roll & 1u);
                    this->call(kFunc129718, 0x235930u, {word(gene), this->s(), word(0x13u)});
                    const uint8_t mark = this->u8(0x2F7u);
                    this->template mem<uint8_t>(gene + 0x2F7u) = mark;
                    break;
                }
                case 3:
                    finish(gene, 0x235960u, uint8_t{0x4C}, 0u);
                    break;
                case 4:
                    finish(gene, 0x23598Cu, uint8_t{0x4C}, 1u);
                    break;
                case 5:
                    finish(gene, 0x2359B8u, uint8_t{0x5D}, 0x15u);
                    break;
                case 6:
                    finish(gene, 0x2359E4u, uint8_t{0x5E}, 0x17u);
                    break;
                case 7:
                    finish(gene, 0x235A10u, uint8_t{0x4F}, 4u);
                    break;
                case 8:
                    finish(gene, 0x235A3Cu, uint8_t{0x50}, 5u);
                    tail2();
                    break;
                case 9:
                    finish(gene, 0x235A68u, uint8_t{0x51}, 6u);
                    tail2();
                    break;
                case 10:
                    finish(gene, 0x235A94u, uint8_t{0x53}, 8u);
                    tail2();
                    break;
                case 11:
                    finish(gene, 0x235AC0u, uint8_t{0x52}, 7u);
                    tail2();
                    break;
                case 12:
                    if (this->u32(0x5F8u) != 0u)
                        finish(gene, 0x235AF4u, uint8_t{0x55}, 0xDu);
                    else
                        finish(gene, 0x235B54u, uint8_t{0x54}, 0xCu);
                    break;
                case 13:
                    if (this->u32(0x5F8u) != 0u)
                        finish(gene, 0x235B28u, uint8_t{0x56}, 0xEu);
                    else
                        finish(gene, 0x235B54u, uint8_t{0x54}, 0xCu);
                    break;
                case 14:
                    finish(gene, 0x235B80u, uint8_t{0x5B}, 0x14u);
                    break;
                case 15:
                    if (this->u8(0x2F7u) != 0u)
                        finish(gene, 0x235BECu, uint8_t{0x59}, 0x11u);
                    else
                        finish(gene, 0x235BB8u, uint8_t{0x58}, 0x10u);
                    break;
                case 16:
                    if (this->u8(0x2F7u) == 0u)
                        finish(gene, 0x235C18u, uint8_t{0x61}, 0x1Au);
                    else
                        finish(gene, 0x235BECu, uint8_t{0x59}, 0x11u);
                    break;
                case 17:
                    finish(gene, 0x235C44u, uint8_t{0x57}, 0xFu);
                    break;
                case 18:
                    finish(gene, 0x235C70u, uint8_t{0x5F}, 0x18u);
                    break;
                case 19:
                    finish(gene, 0x235C9Cu, uint8_t{0x60}, 0x19u);
                    break;
                default:
                    finish(gene, 0x235CC8u, uint8_t{0x62}, 0x1Bu);
                    break;
                }
            }

            void run()
            {
                this->setLocalVec(kS, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t flags = this->u32(0x16D4u);
                this->u8(0x186Au) = uint8_t{2};
                this->u32(0x16D4u) = flags | 0x400u;
                const uint32_t phase = this->u8(0x2F6u);
                if (phase == 0u)
                    step0();
                if (phase <= 1u)
                    step1();
                tail1();
            }
        };

        template <class Env, template <class> class Fn>
        bool phase(Env &env, R5900Context *ctx)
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
                handlerNative(name, address, size, "em_phases_b", true, &guest::onFiber<&phase<RealEnv, Fn>>, &phase<ShadowEnv, Fn>));
        }
    }

    // Family "em_phases_b" (KAMITE_NATIVE_OFF=em_phases_b: the recompiled functions with their hooks).
    void registerPhasesBNatives()
    {
        add<S241908>("func_00241908", 0x241908u, 0x310u);
        add<S245A18>("func_00245A18", 0x245A18u, 0x670u);
        add<S248738>("func_00248738", 0x248738u, 0x5C8u);
        add<S248058>("func_00248058", 0x248058u, 0x6E0u);
        add<S242B68>("func_00242B68", 0x242B68u, 0x8A0u);
        add<S23FA88>("func_0023FA88", 0x23FA88u, 0xAC0u);
        add<S240548>("func_00240548", 0x240548u, 0xA58u);
        add<S234D30>("func_00234D30", 0x234D30u, 0x1088u);
        add<S231300>("func_00231300", 0x231300u, 0x7C0u);
        add<S23E6B0>("func_0023E6B0", 0x23E6B0u, 0x978u);
    }
}
