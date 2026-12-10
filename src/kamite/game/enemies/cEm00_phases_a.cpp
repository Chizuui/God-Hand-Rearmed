// Mode 0's phase handlers, part A, native (family "em_phases_a"). The decomp has not matched any of them; they are written from the
// disassembly. Each is a step machine on the step byte (+0x2F6), one update a call: an even step starts a motion and falls into
// the odd one that plays it (the jump table's entry is the step's label, so the start runs on into its play).
//   func_002299C0  a leap away from Gene's side (a throw to a random spot), then the wait
//   func_0022E6A0  a hop toward Gene's spot, kinds 0x270 - 0x273 offset it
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

        // A step machine that works with the object the enemy holds at +0x6B4 (read at the entry, before the first call: it may be 0)
        template <class Env, uint32_t Frame>
        struct Chase : Step<Env, Frame>
        {
            using B = Step<Env, Frame>;
            using B::B;
            uint32_t other = 0;

            uint32_t otherPos() const { return this->template mem<uint32_t>(other + 0xF0u); }
            // the other object's step byte (+0x2F4) is set: go on to step 8
            void watch() const
            {
                if (other != 0u && this->template mem<uint8_t>(other + 0x2F4u) != 0u)
                    this->step() = uint8_t{8};
            }
        };

        // ================================================================================================================
        // func_002299C0: step 0 starts the motion and throws the enemy a random way, to the side Gene's is not on (the speed
        // +0x5C0 is a random point in Gene's frame x 0.0588; the line from near Gene to 10 ahead tells which side is free);
        // step 1 plays it and moves the enemy by that speed x rate, until the motion ends (31 frames of the timer +0x600)
        // ================================================================================================================
        template <class Env>
        struct S2299C0 : Step<Env, 0x120u>
        {
            using B = Step<Env, 0x120u>;
            using B::B;
            static constexpr uint32_t kBox = 0x70u, kA = 0x80u, kB = 0x90u, kRot = 0x30u, kMove = 0xA0u, kMoveRate = 0xB0u;
            static constexpr float kShare = std::bit_cast<float>(0x3D70F0F1u);

            void throwAway()
            {
                const uint32_t b = this->blend(0x229A20u);
                this->play(0x229A4Cu, 0x3740u, b);
                const uint32_t part = this->u32(0x744u);
                if (part != 0u)
                    this->call(C::ForwardAnimParamPairByIndex, 0x229A60u, {word(part), word(6u)});
                this->f32(0x54Cu) = 5.0f;
                this->template local<float>(kB + 4u) = 0.5f;
                this->template local<float>(kA) = 0.0f;
                this->template local<float>(kA + 4u) = 0.5f;
                this->template local<float>(kA + 8u) = 0.0f;
                this->template local<float>(kB) = 0.0f;
                this->template local<float>(kB + 8u) = 10.0f;
                const uint32_t gene = this->player(0x229AA0u);
                this->apply(0x229AB0u, this->spAt(kA), gene + 0x80u, this->spAt(kA));
                const uint32_t gene2 = this->player(0x229AB8u);
                this->apply(0x229AC8u, this->spAt(kB), gene2 + 0x80u, this->spAt(kB));
                const uint32_t hit = this->chkLine(0x229B00u, this->spAt(kA), this->spAt(kB), 0u, 7u, 1u);
                const bool clear = hit == 1u;
                const uint32_t gene3 = this->player(0x229B0Cu);
                const float yaw = this->template mem<float>(gene3 + 0x104u);
                this->call(C::MtxInitRotY, 0x229B18u, {word(this->spAt(kRot))}, {yaw});
                float x;
                if (clear)
                {
                    const float r = this->callF(C::fRand1_1, 0x229B28u, {}, {});
                    x = fadd(r, r);
                    this->template local<float>(kBox + 4u) = 0.0f;
                    this->template local<float>(kBox + 8u) = -10.0f;
                }
                else
                {
                    const float r = this->callF(C::fRand1_1, 0x229B48u, {}, {});
                    x = fmul(r, 5.0f);
                    this->template local<float>(kBox + 4u) = 0.0f;
                    this->template local<float>(kBox + 8u) = 10.0f;
                }
                this->template local<float>(kBox) = x;
                this->apply(0x229B68u, this->spAt(kBox), this->spAt(kRot), this->spAt(kBox));
                this->scaleXyz(this->spAt(kBox), kShare);
                this->copy3(this->self + 0x5C0u, this->spAt(kBox));
                this->call(C::StoreMotionParamsBoth, 0x229BC8u, {this->s(), word(0x32u), word(0x3Au), word(0x45u), word(1u), word(0x28u)});
                this->f32(0x600u) = 31.0f;
                this->nextStepInto(); // [fr]
            }

            void play1()
            {
                const float timer = this->f32(0x600u);
                if (flt(0.0f, timer))
                {
                    const float rate = this->f32(0x5A8u);
                    this->orFlags(0x800000u);
                    this->f32(0x600u) = fsub(timer, rate);
                }
                if (this->moveMotion(0x229C1Cu))
                    this->recover(0x229C2Cu);
                if (static_cast<uint32_t>(this->seqFlags()) & 0x20u)
                {
                    this->solidsOff(0x229C4Cu);
                    this->turnToGene(0x229C54u, 0x229C74u, kPi16);
                    const float rate = this->f32(0x5A8u);
                    this->copy16(this->spAt(kMoveRate), this->self + 0x5C0u);
                    this->scaleXyz(this->spAt(kMoveRate), rate);
                    this->copy16(this->spAt(kMove), this->spAt(kMoveRate));
                    this->addXyz(this->u32(0xF0u), this->spAt(kMove));
                }
                this->nullSpeeds(0x229CD0u, 0x229CDCu);
                this->call(C::func_00260B30, 0x229CE4u, {this->s()});
            }

            void run()
            {
                this->setLocalVec(kBox, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kA, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                this->u8(0x186Au) = uint8_t{2};
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    throwAway();
                    [[fallthrough]];
                case 1:
                    play1();
                    return;
                default:
                    return;
                }
            }
        };

        // ================================================================================================================
        // func_0022E6A0 / func_0022F698: a hop toward Gene's spot (step 0 aims it, 1 plays it: the aim eases the hop's speed +0x590
        // to 0.04 of the way, the hop moves by it x rate while the motion's seq bit 2 is set, then it turns toward Gene's spot;
        // kinds 0x270 - 0x273 land beside him, 4, -4, 2, -2 in his frame). The first ends the move back at step 0 of phase 0x38;
        // the second goes on: step 2 starts a second motion with a wait of 120 - 179 frames, 3 turns toward Gene until he is near.
        // ================================================================================================================
        // the return addresses of the shared parts
        struct HopSitesE
        {
            static constexpr uint32_t solids = 0x22E6C8u, play = 0x22E72Cu, turnHop = 0x22E7DCu, player = 0x22E844u, atan2 = 0x22E898u;
            static constexpr uint32_t rotY = 0x22E8A4u, apply = 0x22E92Cu, player2 = 0x22E934u, turnSide = 0x22E968u, turnIdle = 0x22E98Cu;
            static constexpr uint32_t move = 0x22E994u, rotation = 0x22E9C4u, speed = 0x22E9D0u;
        };
        struct HopSitesF
        {
            static constexpr uint32_t solids = 0x22F6C0u, play = 0x22F744u, turnHop = 0x22F7F4u, player = 0x22F85Cu, atan2 = 0x22F8B0u;
            static constexpr uint32_t rotY = 0x22F8BCu, apply = 0x22F944u, player2 = 0x22F94Cu, turnSide = 0x22F980u, turnIdle = 0x22F9A4u;
            static constexpr uint32_t move = 0x22F9ACu, rotation = 0x22F9D4u, speed = 0x22F9E0u;
        };

        template <class Env, class S>
        struct Hop : Step<Env, 0xA0u>
        {
            using B = Step<Env, 0xA0u>;
            using B::B;
            static constexpr uint32_t kOut = 0x00u, kTmp = 0x10u, kRot = 0x20u, kDiff = 0x60u;
            static constexpr float kEase = std::bit_cast<float>(0x3D23D70Au); // 0.04
            // the side of Gene's spot by the kind - 0x270 (the jump tables 0x438DC0 / 0x438E70: the same four entries, the fifth the default)
            static constexpr float kSide[5] = {4.0f, -4.0f, 2.0f, -2.0f, 0.0f};

            void start()
            {
                this->u8(0x1864u) = uint8_t{0};
                this->play(S::play, 0x215Cu, 0u);
                this->setLocalVec(kTmp, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t pos = this->u32(0xF0u);
                this->subXyz(this->spAt(kTmp), this->self + 0x580u, pos);
                this->copy16(this->spAt(kOut), this->spAt(kTmp));
                this->copy3(this->self + 0x590u, this->spAt(kOut));
                this->scaleXyz(this->self + 0x590u, kEase);
                this->u32(0x5F0u) = 0u;
                this->nextStepInto(); // [fr]
            }

            // the turn toward the spot beside Gene
            void sideSpot()
            {
                this->setLocalVec(kOut, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t genePos = this->playerPos(S::player);
                const uint32_t pos = this->u32(0xF0u);
                this->setLocalVec(kDiff, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kDiff), genePos, pos);
                this->copy16(this->spAt(kTmp), this->spAt(kDiff));
                this->copy3(this->spAt(kOut), this->spAt(kTmp));
                const float dx = this->template local<float>(kOut);
                const float dz = this->template local<float>(kOut + 8u);
                const float angle = this->callF(C::capVu0Atan2, S::atan2, {}, {dx, dz});
                this->call(C::MtxInitRotY, S::rotY, {word(this->spAt(kRot))}, {angle});
                const uint32_t kind = static_cast<uint32_t>(this->em().emNo()) - 0x270u;
                this->template local<float>(kOut) = 0.0f;
                this->template local<float>(kOut + 4u) = 0.0f;
                this->template local<float>(kOut + 8u) = 0.0f;
                if (kind < 4u)
                    this->template local<float>(kOut) = kSide[kind];
                this->apply(S::apply, this->spAt(kOut), this->spAt(kRot), this->spAt(kOut));
                const uint32_t spot = this->playerPos(S::player2);
                this->addXyz(this->spAt(kOut), spot);
                this->turnTo(S::turnSide, this->spAt(kOut), kSixthPi);
            }

            // the hop; true when its motion has ended
            bool hop()
            {
                this->f32(0x54Cu) = 2.0f;
                if (static_cast<uint32_t>(this->seqFlags()) & 0x4u)
                {
                    this->turnTo(S::turnHop, this->self + 0x580u, kSixthPi);
                    const float rate = this->f32(0x5A8u);
                    this->copy16(this->spAt(kTmp), this->self + 0x590u);
                    this->scaleXyz(this->spAt(kTmp), rate);
                    this->copy16(this->spAt(kOut), this->spAt(kTmp));
                    this->addXyz(this->u32(0xF0u), this->spAt(kOut));
                    this->u32(0x5F0u) = 1u;
                }
                else if (this->u32(0x5F0u) == 0u)
                    this->turnTo(S::turnIdle, this->self + 0x580u, kSixthPi);
                else
                    sideSpot();
                return this->moveMotion(S::move);
            }

            void prologue()
            {
                this->solidsOff(S::solids);
                this->i32(0x16D4u) = static_cast<int32_t>(static_cast<uint32_t>(this->i32(0x16D4u)) | 4u);
                this->f32(0x1724u) = 300.0f;
            }
        };

        template <class Env>
        struct S22E6A0 : Hop<Env, HopSitesE>
        {
            using B = Hop<Env, HopSitesE>;
            using B::B;

            void run()
            {
                this->prologue();
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    this->start();
                    [[fallthrough]];
                case 1:
                    if (this->hop())
                    {
                        this->u8(0x2F5u) = uint8_t{0x38};
                        this->u8(0x2F7u) = uint8_t{1};
                        this->u8(0x2F4u) = uint8_t{0};
                        this->u8(0x2F6u) = uint8_t{0};
                    }
                    this->nullSpeeds(HopSitesE::rotation, HopSitesE::speed);
                    return;
                default:
                    return;
                }
            }
        };

        template <class Env>
        struct S22F698 : Hop<Env, HopSitesF>
        {
            using B = Hop<Env, HopSitesF>;
            using B::B;

            void run()
            {
                this->prologue();
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    this->start();
                    [[fallthrough]];
                case 1:
                    if (this->hop())
                        this->stepAdd1();
                    this->nullSpeeds(HopSitesF::rotation, HopSitesF::speed);
                    return;
                case 2:
                {
                    this->startMotion(0x22FA14u, this->record(0x2154u), this->record(0x2158u), 10u, 0.0f, 0u);
                    this->f32(0x600u) = 150.0f;
                    const uint32_t roll = this->irand(0x22FA24u);
                    this->nextStepInto(); // [fr]
                    this->u32(0x5F4u) = roll % 60u + 0x78u;
                }
                    [[fallthrough]];
                case 3:
                    this->turnToGene(0x22FA54u, 0x22FA7Cu, kPi32);
                    this->moveMotion(0x22FA84u);
                    this->nullSpeeds(0x22FA90u, 0x22FA9Cu);
                    if (flt(this->f32(0x618u), 12.25f))
                    {
                        this->u8(0x2F7u) = uint8_t{0};
                        this->u8(0x2F5u) = uint8_t{0x37};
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
        // func_0022D938: the hop of 0x22E6A0 toward the object at +0x6B4 (steps 0, 1: the same aim and hop, toward that object's
        // spot when it has one), then 2 / 3 start toward its spot and turn it away (its yaw +0x104 = ours + pi), 4 / 5 turn toward
        // Gene, 6 / 7 wait (+0x600, shown by +0x5F0) and keep turning toward him while he is far, 8 / 9 a last motion
        // ================================================================================================================
        template <class Env>
        struct S22D938 : Chase<Env, 0xC0u>
        {
            using B = Chase<Env, 0xC0u>;
            using B::B;
            static constexpr uint32_t kOut = 0x00u, kTmp = 0x10u, kRot = 0x20u, kSum = 0x60u;
            static constexpr float kEase = std::bit_cast<float>(0x3D23D70Au); // 0.04
            static constexpr float kForty = std::bit_cast<float>(0x3F32B8C2u); // 40 degrees

            // the end of every step: the sequence's bit 0 sets the motion's parameters and closes the update
            void finish()
            {
                if (static_cast<uint32_t>(this->seqFlags()) & 0x1u)
                {
                    this->call(C::StoreMotionParamsBoth, 0x22DFC8u, {this->s(), word(0x28u), word(0u), word(0x3Eu), word(0xFFFFFFFFu), word(0u)});
                    this->call(C::func_00260B30, 0x22DFD0u, {this->s()});
                }
            }
            void moveOn()
            {
                if (this->moveMotion(0x22DCA0u))
                    this->stepAdd1();
                this->nullSpeeds(0x22DCC8u, 0x22DCD4u);
            }

            void start0()
            {
                this->u8(0x1864u) = uint8_t{0};
                this->play(0x22D9E4u, 0x215Cu, 0u, 1.0f);
                this->setLocalVec(kTmp, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t pos = this->u32(0xF0u);
                this->subXyz(this->spAt(kTmp), this->self + 0x580u, pos);
                this->copy16(this->spAt(kOut), this->spAt(kTmp));
                this->copy3(this->self + 0x590u, this->spAt(kOut));
                this->scaleXyz(this->self + 0x590u, kEase);
                this->u32(0x5F0u) = 0u;
                this->nextStepInto(); // [fr]
            }
            void hop()
            {
                this->f32(0x54Cu) = 2.0f;
                if (static_cast<uint32_t>(this->seqFlags()) & 0x4u)
                {
                    this->turnTo(0x22DA94u, this->self + 0x580u, kSixthPi);
                    const float rate = this->f32(0x5A8u);
                    this->copy16(this->spAt(kTmp), this->self + 0x590u);
                    this->scaleXyz(this->spAt(kTmp), rate);
                    this->copy16(this->spAt(kOut), this->spAt(kTmp));
                    this->addXyz(this->u32(0xF0u), this->spAt(kOut));
                    this->u32(0x5F0u) = 1u;
                }
                else if (this->u32(0x5F0u) != 0u && this->other != 0u)
                    this->turnTo(0x22DB14u, this->otherPos(), kSixthPi);
                else
                    this->turnTo(0x22DB38u, this->self + 0x580u, kSixthPi);
            }
            void start2()
            {
                this->startMotion(0x22DB74u, this->record(0x2164u), this->record(0x2168u), 3u, 0.0f, 0u);
                const uint32_t pos = this->u32(0xF0u);
                this->copy3(this->self + 0x580u, pos);
                if (this->other != 0u)
                {
                    this->setLocalVec(kOut, 0.0f, 0.0f, 0.0f, 1.0f);
                    const uint32_t theirs = this->otherPos();
                    const uint32_t ours = this->u32(0xF0u);
                    const float yaw = this->f32(0x104u);
                    const float turn = this->callF(C::Turn_dest, 0x22DBC4u, {word(ours), word(theirs)}, {yaw, kPi});
                    const float turned = fadd(this->f32(0x104u), turn);
                    this->f32(0x104u) = turned;
                    const float ours1 = this->callF(C::Adjust_theta, 0x22DBD8u, {}, {turned});
                    const float away = fadd(ours1, kPi);
                    this->f32(0x104u) = ours1;
                    this->template mem<float>(this->other + 0x104u) = away;
                    const float theirs1 = this->callF(C::Adjust_theta, 0x22DBECu, {}, {away});
                    this->template mem<float>(this->other + 0x104u) = theirs1;
                    const float yaw2 = this->f32(0x104u);
                    this->call(C::MtxInitRotY, 0x22DC00u, {word(this->spAt(kRot))}, {yaw2});
                    this->template local<float>(kOut) = std::bit_cast<float>(0xBE8816F0u);
                    this->template local<float>(kOut + 4u) = 0.0f;
                    this->template local<float>(kOut + 8u) = std::bit_cast<float>(0x406E17C2u);
                    this->apply(0x22DC34u, this->spAt(kOut), this->spAt(kRot), this->spAt(kOut));
                    const uint32_t pos2 = this->u32(0xF0u);
                    this->copy16(this->spAt(kSum), pos2);
                    this->addXyz(this->spAt(kSum), this->spAt(kOut));
                    this->copy16(this->spAt(kTmp), this->spAt(kSum));
                    this->copy3(this->self + 0x580u, this->spAt(kTmp));
                }
                this->nextStepInto(); // [fr]
            }
            void start4()
            {
                const float yaw = fadd(this->f32(0x104u), kForty);
                this->f32(0x104u) = yaw;
                const float adjusted = this->callF(C::Adjust_theta, 0x22DD00u, {}, {yaw});
                this->f32(0x104u) = adjusted;
                this->startMotion(0x22DD30u, this->record(0x218Cu), this->record(0x2190u), 0u, 0.0f, 0u);
                this->nextStepInto(); // [fr]
            }
            void start6()
            {
                this->startMotion(0x22DDD4u, this->record(0x2174u), this->record(0x2178u), 0u, 0.0f, 0u);
                this->f32(0x600u) = 60.0f;
                this->f32(0x604u) = std::bit_cast<float>(0x3E99999Au); // 0.3
                this->u32(0x5F0u) = 1u;
                const uint32_t level = this->call(C::cCoreSave_getGameLevel, 0x22DE04u, {word(kCoreSave)});
                if (level == 5u)
                {
                    this->f32(0x604u) = 0.5f;
                    this->f32(0x600u) = 45.0f;
                }
                this->nextStepInto(); // [fr]
            }
            void start8()
            {
                const float yaw = fadd(this->f32(0x104u), kSixthPi);
                const uint32_t first = this->record(0x2184u);
                const uint32_t second = this->record(0x2188u);
                this->f32(0x104u) = yaw;
                const float adjusted = this->callF(C::Adjust_theta, 0x22DF38u, {}, {yaw});
                this->f32(0x104u) = adjusted;
                this->startMotion(0x22DF5Cu, first, second, 0u, 0.0f, 0u);
                this->nextStepInto(); // [fr]
            }

            void run()
            {
                const uint32_t flags = this->u32(0x16D4u);
                this->other = this->u32(0x6B4u);
                this->u32(0x16D4u) = flags | 4u;
                this->solidsOff(0x22D97Cu);
                this->f32(0x1720u) = 300.0f;
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start0();
                    [[fallthrough]];
                case 1:
                    hop();
                    moveOn();
                    break;
                case 2:
                    start2();
                    [[fallthrough]];
                case 3:
                    this->f32(0x54Cu) = 2.0f;
                    moveOn();
                    break;
                case 4:
                    start4();
                    [[fallthrough]];
                case 5:
                    this->turnToGene(0x22DD44u, 0x22DD64u, kPi16);
                    if (this->moveMotion(0x22DD6Cu))
                        this->stepAdd1();
                    this->nullSpeeds(0x22DD94u, 0x22DDA0u);
                    this->watch();
                    break;
                case 6:
                    start6();
                    [[fallthrough]];
                case 7:
                {
                    const float dist = this->f32(0x618u);
                    if (flt(36.0f, dist) && this->u32(0x5F0u) != 0u)
                        this->turnToGene(0x22DE68u, 0x22DE88u, kPi16);
                    else
                        this->u32(0x5F0u) = 0u;
                    this->moveMotion(0x22DE98u);
                    const float rate = this->f32(0x5A8u);
                    const float scale = this->f32(0x604u);
                    this->f32(0x338u) = fmul(scale, rate);
                    this->nullSpeeds(0x22DEB4u, 0x22DEC0u);
                    const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                    this->f32(0x600u) = left;
                    if (fle(left, 0.0f))
                        this->step() = uint8_t{8};
                    this->watch();
                    break;
                }
                case 8:
                    start8();
                    [[fallthrough]];
                case 9:
                    if (this->moveMotion(0x22DF70u))
                        this->call(C::func_00274FE8, 0x22DF80u, {this->s()});
                    this->nullSpeeds(0x22DF94u, 0x22DFA0u);
                    break;
                default:
                    break;
                }
                finish();
            }
        };

        // ================================================================================================================
        // func_0022DFF0: like 0x22D938 but the object at +0x6B4 is something to walk up to: 0 / 1 the hop toward it; 2 / 3 start
        // the second motion, the hop's speed +0x590 set to the way to a spot beside the enemy (its frame), eased by 0.1 a step and
        // taken off as it is used, the enemy put on the other's spot when the motion ends; 4 / 5 and 6 / 7 follow its spot and yaw
        // (7 waits, +0x600); 8 / 9 a last motion. The other's step byte +0x2F4 sends step 5 and 7 to step 8.
        // ================================================================================================================
        template <class Env>
        struct S22DFF0 : Chase<Env, 0xC0u>
        {
            using B = Chase<Env, 0xC0u>;
            using B::B;
            static constexpr uint32_t kOut = 0x00u, kOne = 0x10u, kTwo = 0x20u, kThree = 0x30u;
            static constexpr float kEase = std::bit_cast<float>(0x3D23D70Au);  // 0.04
            static constexpr float kTenth = std::bit_cast<float>(0x3DCCCCCDu); // 0.1

            void moveOn()
            {
                if (this->moveMotion(0x22E1FCu))
                    this->stepAdd1();
                this->nullSpeeds(0x22E4C0u, 0x22E4CCu);
            }
            // the enemy on the other's spot with its yaw
            void snap()
            {
                if (this->other == 0u)
                    return;
                const uint32_t ours = this->u32(0xF0u);
                const uint32_t theirs = this->otherPos();
                this->copy3(ours, theirs);
                this->f32(0x104u) = this->template mem<float>(this->other + 0x104u);
            }

            void start0()
            {
                this->u8(0x1864u) = uint8_t{0};
                this->play(0x22E098u, 0x215Cu, 0u);
                const uint32_t pos = this->u32(0xF0u);
                this->setLocalVec(kTwo, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kTwo), this->self + 0x580u, pos);
                this->copy16(this->spAt(kOne), this->spAt(kTwo));
                this->copy3(this->self + 0x590u, this->spAt(kOne));
                this->scaleXyz(this->self + 0x590u, kEase);
                this->u32(0x5F0u) = 0u;
                this->nextStepInto(); // [fr]
            }
            void hop()
            {
                this->f32(0x54Cu) = 2.0f;
                if (static_cast<uint32_t>(this->seqFlags()) & 0x4u)
                {
                    this->turnTo(0x22E14Cu, this->self + 0x580u, kSixthPi);
                    const float rate = this->f32(0x5A8u);
                    this->copy16(this->spAt(kTwo), this->self + 0x590u);
                    this->scaleXyz(this->spAt(kTwo), rate);
                    this->copy16(this->spAt(kOne), this->spAt(kTwo));
                    this->addXyz(this->u32(0xF0u), this->spAt(kOne));
                    this->u32(0x5F0u) = 1u;
                }
                else if (this->u32(0x5F0u) != 0u && this->other != 0u)
                    this->turnTo(0x22E1D0u, this->otherPos(), kSixthPi);
                else
                    this->turnTo(0x22E1F4u, this->self + 0x580u, kSixthPi);
            }
            void start2()
            {
                this->startMotion(0x22E240u, this->record(0x216Cu), this->record(0x2170u), 3u, 0.0f, 0u);
                this->f32(0x590u) = 0.0f;
                this->f32(0x594u) = 0.0f;
                this->f32(0x598u) = 0.0f;
                if (this->other != 0u)
                {
                    const float yaw = this->f32(0x104u);
                    this->call(C::MtxInitRotY, 0x22E260u, {word(this->spAt(kThree))}, {yaw});
                    this->template local<float>(kOut) = std::bit_cast<float>(0xBE8816F0u);
                    this->template local<float>(kOut + 4u) = 0.0f;
                    this->template local<float>(kOut + 8u) = std::bit_cast<float>(0x406E17C2u);
                    this->apply(0x22E294u, this->spAt(kOut), this->spAt(kThree), this->spAt(kOut));
                    const uint32_t pos = this->u32(0xF0u);
                    this->addXyz(this->spAt(kOut), pos);
                    const uint32_t theirs = this->otherPos();
                    this->setLocalVec(kTwo, 0.0f, 0.0f, 0.0f, 1.0f);
                    this->subXyz(this->spAt(kTwo), theirs, this->spAt(kOut));
                    this->copy16(this->spAt(kOne), this->spAt(kTwo));
                    this->copy3(this->self + 0x590u, this->spAt(kOne));
                }
                this->nextStepInto(); // [fr]
            }
            // step 3: the walk by the eased speed
            void walk()
            {
                this->f32(0x54Cu) = 2.0f;
                if (static_cast<uint32_t>(this->seqFlags()) & 0x4u)
                {
                    this->copy16(this->spAt(kThree), this->self + 0x590u);
                    this->scaleXyz(this->spAt(kThree), kTenth);
                    this->copy16(this->spAt(kTwo), this->spAt(kThree));
                    const float rate = this->f32(0x5A8u);
                    this->copy16(this->spAt(kThree), this->spAt(kTwo));
                    this->scaleXyz(this->spAt(kThree), rate);
                    this->copy16(this->spAt(kOne), this->spAt(kThree));
                    this->copy3(this->spAt(kOut), this->spAt(kOne));
                    this->addXyz(this->u32(0xF0u), this->spAt(kOut));
                    this->subXyz(this->self + 0x590u, this->self + 0x590u, this->spAt(kOut));
                }
                if (this->moveMotion(0x22E3C4u))
                {
                    if (this->other != 0u)
                    {
                        const uint32_t theirs = this->otherPos();
                        const uint32_t ours = this->u32(0xF0u);
                        this->copy3(ours, theirs);
                    }
                    this->stepAdd1();
                }
                this->nullSpeeds(0x22E4C0u, 0x22E4CCu);
            }
            void start4()
            {
                this->startMotion(0x22E434u, this->record(0x2194u), this->record(0x2198u), 0u, 0.0f, 0u);
                this->nextStepInto(); // [fr]
            }
            void start6()
            {
                this->startMotion(0x22E500u, this->record(0x217Cu), this->record(0x2180u), 0u, 0.0f, 0u);
                this->f32(0x600u) = 60.0f;
                const uint32_t level = this->call(C::cCoreSave_getGameLevel, 0x22E518u, {word(kCoreSave)});
                if (level == 5u)
                    this->f32(0x600u) = 45.0f;
                this->nextStepInto(); // [fr]
            }
            void start8()
            {
                const float yaw = fadd(this->f32(0x104u), std::bit_cast<float>(0xBF060A92u)); // - pi / 6
                const uint32_t first = this->record(0x2184u);
                const uint32_t second = this->record(0x2188u);
                this->f32(0x104u) = yaw;
                const float adjusted = this->callF(C::Adjust_theta, 0x22E618u, {}, {yaw});
                this->f32(0x104u) = adjusted;
                this->startMotion(0x22E63Cu, first, second, 0u, 0.0f, 0u);
                this->nextStepInto(); // [fr]
            }

            void run()
            {
                this->other = this->u32(0x6B4u);
                this->setLocalVec(kOut, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t flags = this->u32(0x16D4u);
                this->u32(0x16D4u) = flags | 4u;
                this->solidsOff(0x22E034u);
                this->f32(0x1720u) = 300.0f;
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start0();
                    [[fallthrough]];
                case 1:
                    hop();
                    moveOn();
                    break;
                case 2:
                    start2();
                    [[fallthrough]];
                case 3:
                    walk();
                    break;
                case 4:
                    start4();
                    [[fallthrough]];
                case 5:
                    snap();
                    if (this->moveMotion(0x22E480u))
                        this->stepAdd1();
                    this->watch();
                    this->nullSpeeds(0x22E4C0u, 0x22E4CCu);
                    break;
                case 6:
                    start6();
                    [[fallthrough]];
                case 7:
                {
                    snap();
                    this->moveMotion(0x22E588u);
                    this->nullSpeeds(0x22E594u, 0x22E5A0u);
                    const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                    this->f32(0x600u) = left;
                    if (fle(left, 0.0f))
                        this->step() = uint8_t{8};
                    this->watch();
                    break;
                }
                case 8:
                    start8();
                    [[fallthrough]];
                case 9:
                    if (this->moveMotion(0x22E650u))
                        this->call(C::func_00274FE8, 0x22E660u, {this->s()});
                    this->nullSpeeds(0x22E674u, 0x22E680u);
                    break;
                default:
                    break;
                }
            }
        };

        // ================================================================================================================
        // func_002294E0: a charge that ends against Gene (kinds 0x221, 0x222 start a different sound / render set): step 0 starts
        // the run, 1 turns toward Gene while it plays; 2 / 3 the run, 4 / 5 go on to a far-away spot (99999) and are fetched back
        // by the speed +0x5C0 (+0x330 = x rate); a hit, Gene's catch or sorry, or the spot reached for 2 updates ends it at
        // step 6; 6 / 7 the stop. The tail runs the sequence's bit 0 / 1 (+0x3AC): the hit window, the flag +0x5FC.
        // ================================================================================================================
        template <class Env>
        struct S2294E0 : Step<Env, 0x70u>
        {
            using B = Step<Env, 0x70u>;
            using B::B;
            static constexpr uint32_t kOut = 0x00u, kTmp = 0x10u;
            static constexpr float kFar = std::bit_cast<float>(0x47C34FF3u); // 99999

            void chase()
            {
                this->turnToGene(0x229658u, 0x229678u, kPi16);
                if (this->moveMotion(0x229680u))
                    this->stepAdd1();
                this->nullSpeeds(0x2296A8u, 0x2296B4u);
            }

            void start0()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t b = this->blend(0x229548u);
                const int32_t no = this->em().emNo();
                this->f32(0x5C8u) = 0.5f;
                this->f32(0x5CCu) = 1.0f;
                this->u32(0x5C0u) = 0u;
                this->u32(0x5C4u) = 0u;
                if (no == 0x222)
                    this->call(C::StoreMotionParamsBoth, 0x2295B8u, {this->s(), word(0x3Cu), word(0xAu), word(0x41u), word(0xFFFFFFFFu), word(0u)});
                else
                    this->call(C::StoreMotionParamsBoth, 0x229594u, {this->s(), word(0x32u), word(0xAu), word(0x41u), word(0xFFFFFFFFu), word(0u)});
                this->startMotion(0x2295E4u, this->record(0x1C50u), this->record(0x1C54u), 0xAu, 0.0f, b);
                this->u32(0x5FCu) = 0u;
                this->nextStepInto(); // [fr]
            }
            void start2()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t b = this->blend(0x229604u);
                this->startMotion(0x229630u, this->record(0x1C58u), this->record(0x1C5Cu), 2u, 0.0f, b);
                this->nextStepInto(); // [fr]
            }
            void start4()
            {
                const uint32_t b = this->blend(0x2296C4u);
                this->startMotion(0x2296F0u, this->record(0x1C60u), this->record(0x1C64u), 2u, 0.0f, b);
                if (this->em().emNo() == 0x221)
                    this->call(C::InitRenderStruct, 0x22971Cu, {this->s(), word(0x58u), word(0x38u), word(0u), word(2u), word(0u)});
                this->u32(0x5F4u) = 0u;
                this->f32(0x5D8u) = kFar;
                this->nextStepInto(); // [fr]
                this->f32(0x5D0u) = kFar;
                this->f32(0x5D4u) = kFar;
            }
            void start6()
            {
                const uint32_t b = this->blend(0x2298D4u);
                this->call(C::StoreMotionParamsBoth, 0x2298F4u, {this->s(), word(0x28u), word(0xAu), word(0x3Eu), word(0xFFFFFFFFu), word(0u)});
                this->startMotion(0x229920u, this->record(0x1C68u), this->record(0x1C6Cu), 2u, 0.0f, b);
                this->u32(0x5F0u) = 5u;
                this->nextStepInto(); // [fr]
            }

            // step 5: the move by the speed, and the reasons to stop (step 6)
            void fetch()
            {
                this->u8(0x1865u) = uint8_t{2};
                this->f32(0x17D4u) = 4.0f;
                if (this->moveMotion(0x229760u))
                {
                    const int32_t left = static_cast<int32_t>(static_cast<uint32_t>(this->i32(0x5F0u)) - 1u);
                    this->i32(0x5F0u) = left;
                    if (left <= 0)
                    {
                        this->step() = uint8_t{6};
                        return;
                    }
                }
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kTmp), this->self + 0x5C0u);
                this->scaleXyz(this->spAt(kTmp), rate);
                this->copy16(this->spAt(kOut), this->spAt(kTmp));
                this->copy3(this->self + 0x330u, this->spAt(kOut));
                this->nullSpeeds(0x2297E8u, 0x2297F4u);
                const uint32_t record = this->u32(0x670u);
                if (this->contact(record) != 0u) // [fr] km_rate_em_attack_hit_v1
                    this->step() = uint8_t{6};
                if (this->u8(0x1864u) != 0u)
                    this->step() = uint8_t{6};
                if (this->geneHeld(0x229828u, 0x229838u))
                    this->step() = uint8_t{6};
                const float reach = this->callF(C::capVu0MagnitudeSqXZ, 0x229858u, {word(this->self + 0x5D0u), word(this->self + 0x490u)}, {});
                const float half = Enemy<Env>::mulShare(this->f32(0x5C8u), 0.5f); // [fr] km_rate_em_mul_f1f1f2
                const float limit = fmul(half, half);
                if (flt(reach, limit))
                {
                    const int32_t before = this->i32(0x5F4u);
                    const int32_t n = this->held() ? before : static_cast<int32_t>(static_cast<uint32_t>(before) + 1u); // [fr] km_fps60_countup_self
                    this->i32(0x5F4u) = n;
                    if (n >= 2)
                        this->step() = uint8_t{6};
                }
                else
                    this->u32(0x5F4u) = 0u;
                this->copy3(this->self + 0x5D0u, this->self + 0x490u);
                this->call(C::func_00262750, 0x2298C4u, {this->s(), word(1u)});
            }

            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                const uint32_t flags = this->u32(0x16D4u);
                this->u32(0x16D4u) = flags | 0x400u;
                this->call(C::CheckSlots, 0x229514u, {this->s()});
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start0();
                    [[fallthrough]];
                case 1:
                    chase();
                    break;
                case 2:
                    start2();
                    [[fallthrough]];
                case 3:
                    this->u8(0x1865u) = uint8_t{2};
                    this->f32(0x17D4u) = 4.0f;
                    chase();
                    break;
                case 4:
                    start4();
                    [[fallthrough]];
                case 5:
                    fetch();
                    break;
                case 6:
                    start6();
                    [[fallthrough]];
                case 7:
                    if (this->moveMotion(0x22993Cu))
                    {
                        this->recover(0x22994Cu);
                        return;
                    }
                    break;
                default:
                    break;
                }
                this->closeUpdate(0x22995Cu);
            }
        };

        // ================================================================================================================
        // func_00224090: a charge that runs into a hit (kinds 0x250 / 0x251, 0x260, 0x264 start their own motions: the pack's
        // records differ with the kind and, for some, the game level): step 0 starts it (and an effect), 1 turns, 2 starts the run
        // from a far-away spot (99999) and 3 turns toward Gene by an angle the level sets while he is more than 16 away,
        // ending at step 4 when the attack hits, Gene is hurt or caught, or the wait +0x5F0 runs out; 4 / 5 the stop
        // ================================================================================================================
        template <class Env>
        struct S224090 : Step<Env, 0xE0u>
        {
            using B = Step<Env, 0xE0u>;
            using B::B;
            static constexpr float kFar = std::bit_cast<float>(0x47C34FF3u); // 99999
            // The turn a step by the level (the jump tables 0x4383A0 / 0x4383C0 / 0x4383E0: level 1..5, any other: the first)
            // jump table 0x438420 (level 1..5; any other: the first): the second record of the run's motion
            static constexpr uint32_t kRunSecond[5] = {0x960u, 0x960u, 0x964u, 0x964u, 0x968u};
            static constexpr float kTurnNear[5] = {std::bit_cast<float>(0x3C490FDBu), std::bit_cast<float>(0x3CC90FDBu),
                                                   std::bit_cast<float>(0x3D490FDBu), std::bit_cast<float>(0x3DC90FDBu),
                                                   std::bit_cast<float>(0x3DC90FDBu)};
            static constexpr float kTurnWall[5] = {std::bit_cast<float>(0x3CC90FDBu), std::bit_cast<float>(0x3D490FDBu),
                                                   std::bit_cast<float>(0x3DC90FDBu), std::bit_cast<float>(0x3E490FDBu),
                                                   std::bit_cast<float>(0x3E490FDBu)};

            uint32_t level(uint32_t ra) { return this->call(C::cCoreSave_getGameLevel, ra, {word(kCoreSave)}); }
            static uint32_t at(uint32_t level, uint32_t first) { return level - 1u < 5u ? level - 1u : first; } // the jump table's index
            void effect(uint32_t ra, uint32_t id)
            {
                this->call(C::SetEffect, ra, {word(0x58u), word(id), this->s(), word(this->spAt(0u)), word(0xFFFFFFFFu), word(0xFFFFFFFFu)});
            }

            // the effect's parameters (SetEffect's a3 = the frame's start)
            void prepare()
            {
                for (const uint32_t o : {0x00u, 0x04u, 0x08u, 0x0Cu, 0x30u, 0x34u, 0x38u, 0x3Cu})
                    this->template local<float>(o) = 1.0f;
                this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<float>(0x40u) = 1.0f;
                this->template local<uint8_t>(0x4Cu) = uint8_t{0xFF};
                this->template local<uint8_t>(0x4Fu) = uint8_t{0xFF};
                this->template local<uint32_t>(0x44u) = 0u;
                this->template local<uint32_t>(0x48u) = 0u;
                this->template local<uint8_t>(0x4Du) = uint8_t{0};
                this->template local<uint8_t>(0x4Eu) = uint8_t{0};
                this->template local<uint32_t>(0x50u) = 0u;
                this->setLocalVec(0x60u, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t flags = this->u32(0x16D4u);
                const float scale = this->f32(0x114u);
                this->u8(0x186Au) = uint8_t{2};
                this->template local<float>(0x40u) = scale;
                this->u32(0x16D4u) = flags | 0x400u;
                this->template local<uint16_t>(0x70u) = uint16_t{0};
                this->template local<uint16_t>(0x72u) = uint16_t{0};
                this->template local<uint8_t>(0x74u) = uint8_t{0};
                this->template local<uint32_t>(0x78u) = 0u;
            }

            void start0()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t b = this->blend(0x224178u);
                const int32_t no = this->em().emNo();
                if (no == 0x260)
                {
                    this->call(C::StoreMotionParamsBoth, 0x22423Cu, {this->s(), word(0x3Cu), word(0x32u), word(0x43u), word(0u), word(0xF5u)});
                    this->startMotion(0x224268u, this->record(0x3104u), this->record(0x3108u), 0xAu, 0.0f, b);
                }
                else if (no == 0x264)
                {
                    this->call(C::StoreMotionParamsBoth, 0x224288u, {this->s(), word(0x6Eu), word(0x33u), word(0x43u), word(0u), word(0xF5u)});
                    const uint32_t first = this->record(0x3298u);
                    uint32_t second = this->record(0x329Cu);
                    if (level(0x2242A8u) == 5u)
                        second = this->record(0x32A0u);
                    this->startMotion(0x2242E0u, first, second, 0xAu, 0.0f, b);
                    const uint32_t part = this->u32(0x740u);
                    if (part != 0u)
                        this->call(C::func_0027DD10, 0x2242FCu, {word(part)}, {90.0f});
                }
                else
                {
                    this->call(C::StoreMotionParamsBoth, 0x2241ACu, {this->s(), word(0x28u), word(0xAu), word(0x42u), word(0u), word(0xF5u)});
                    const uint32_t first = this->record(0x950u);
                    uint32_t second = this->record(0x954u);
                    if (static_cast<uint32_t>(this->em().emNo()) - 0x250u < 2u)
                        second = this->record(0x958u);
                    this->startMotion(0x2241F8u, first, second, 0xAu, 0.0f, b);
                    effect(0x224218u, 0x1Au);
                }
                this->u32(0x5FCu) = 0u;
                this->nextStepInto(); // [fr]
            }
            // step 1: the turn toward Gene, a motion; true when it ends
            void turn1()
            {
                this->turnToGene(0x224314u, 0x224334u, kPi32);
                if (this->moveMotion(0x22433Cu))
                    this->stepAdd1();
                this->nullSpeeds(0x224364u, 0x224370u);
            }
            void start2()
            {
                const uint32_t b = this->blend(0x224380u);
                const int32_t no = this->em().emNo();
                uint32_t first, second;
                if (no == 0x260)
                {
                    first = this->record(0x310Cu);
                    second = this->record(0x3110u);
                }
                else if (no == 0x264)
                {
                    first = this->record(0x32A4u);
                    second = this->record(0x32A8u);
                    if (level(0x224468u) == 5u)
                        second = this->record(0x32ACu);
                }
                else
                {
                    const uint32_t lv = level(0x2243A4u);
                    first = this->record(0x95Cu);
                    second = this->record(kRunSecond[at(lv, 0u)]);
                    if (static_cast<uint32_t>(this->em().emNo()) - 0x250u < 2u)
                    {
                        first = this->record(0x95Cu);
                        second = this->record(0x968u);
                    }
                }
                this->startMotion(0x2244A0u, first, second, 3u, 0.0f, b);
                this->u32(0x5F0u) = 8u;
                this->f32(0x5D8u) = kFar;
                this->nextStepInto(); // [fr]
                this->u32(0x5F4u) = 0u;
                this->f32(0x5D0u) = kFar;
                this->f32(0x5D4u) = kFar;
            }
            // step 3: the run toward Gene; true when the update ends here (no tail: the enemy goes to another phase)
            bool run3()
            {
                const uint32_t ours = this->u32(0xF0u);
                const uint32_t theirs = this->playerPos(0x2244D8u);
                const float yaw = this->f32(0x104u);
                const float turn = this->callF(C::Turn_dest, 0x2244F4u, {word(ours), word(theirs)}, {yaw, kPi});
                const float off = this->magnitude(turn);
                const bool wall = this->em().emNo() == 0x260;
                if (flt(off, kSixthPi) && flt(16.0f, this->f32(0x618u)))
                {
                    const uint32_t lv = level(wall ? 0x224638u : 0x224560u);
                    const float angle = wall ? kTurnWall[at(lv, 0u)] : kTurnNear[at(lv, 0u)];
                    this->turnToGene(wall ? 0x2246B0u : 0x2245D8u, wall ? 0x2246C4u : 0x2245ECu, angle);
                }
                if (flt(this->f32(0x618u), 16.0f) && this->i32(0x5F0u) >= 3)
                    this->i32(0x5F0u) = 2;
                const uint32_t record = this->u32(0x670u);
                if (this->contact(record) != 0u) // [fr] km_rate_em_attack_hit_v1
                    this->step() = uint8_t{4};
                if (this->geneHeld(0x224720u, 0x224730u))
                    this->step() = uint8_t{4};
                if (this->moveMotion(0x224744u))
                {
                    const int32_t left = static_cast<int32_t>(static_cast<uint32_t>(this->i32(0x5F0u)) - 1u);
                    this->i32(0x5F0u) = left;
                    if (left <= 0)
                        this->step() = uint8_t{4};
                    if (this->i32(0x5F0u) < 4)
                    {
                        const int32_t no = this->em().emNo();
                        if (no == 0x20A || no == 0x245)
                        {
                            const uint32_t roll = this->irand(0x224790u);
                            if (roll % 3u == 0u)
                            {
                                this->u8(0x2F7u) = uint8_t{1};
                                this->u8(0x2F5u) = uint8_t{0x66};
                                this->u8(0x2F4u) = uint8_t{0};
                                this->u8(0x2F6u) = uint8_t{0};
                                return true;
                            }
                        }
                    }
                }
                if (this->em().emNo() == 0x260)
                {
                    this->f32(0x338u) = fmul(this->f32(0x5A8u), std::bit_cast<float>(0x3E99999Au)); // 0.3
                    if (level(0x2247FCu) == 5u)
                        this->f32(0x338u) = fmul(this->f32(0x5A8u), 0.5f);
                }
                this->nullSpeeds(0x224834u, 0x224840u);
                const int32_t no = this->em().emNo();
                const float reach = no == 0x260 ? 3.0f : no == 0x264 ? 5.0f : 2.0f;
                if (this->call(C::func_00275888, 0x224888u, {this->s()}, {reach}) != 0u)
                    this->step() = uint8_t{4};
                this->call(C::func_00262750, 0x2248A0u, {this->s(), word(1u)});
                return false;
            }
            void start4()
            {
                const uint32_t b = this->blend(0x2248B0u);
                const int32_t no = this->em().emNo();
                uint32_t first, second;
                if (no == 0x260)
                {
                    first = this->record(0x3114u);
                    second = this->record(0x3118u);
                }
                else if (no == 0x264)
                {
                    const uint32_t part = this->u32(0x740u);
                    first = this->record(0x32B0u);
                    second = this->record(0x32B4u);
                    if (part != 0u)
                        this->call(C::func_0027DD10, 0x224948u, {word(part)}, {2.0f});
                }
                else
                {
                    first = this->record(0x96Cu);
                    second = this->record(0x970u);
                    effect(0x2248FCu, 0x1Cu);
                }
                this->startMotion(0x224968u, first, second, 3u, 0.0f, b);
                this->u32(0x5F0u) = 5u;
                this->nextStepInto(); // [fr]
            }

            void run()
            {
                prepare();
                this->call(C::CheckSlots, 0x224144u, {this->s()});
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start0();
                    [[fallthrough]];
                case 1:
                    turn1();
                    break;
                case 2:
                    start2();
                    [[fallthrough]];
                case 3:
                    if (run3())
                        return;
                    break;
                case 4:
                    start4();
                    [[fallthrough]];
                case 5:
                    if (this->moveMotion(0x224984u))
                        this->recover(0x224994u);
                    this->nullSpeeds(0x2249A8u, 0x2249B4u);
                    break;
                default:
                    break;
                }
                this->closeUpdate(0x2249BCu);
            }
        };

        // ================================================================================================================
        // func_0022CBC8: two enemies working together (the enemy manager's flag bytes +0x5A0 .. +0x5A4 are the handshake; the
        // partner is the manager's +0x560, or +0x564 for kind 0x214): 0 / 1 and 2 / 3 walk to the partner's side, 4 / 5 wait,
        // 6 / 7 step to the spot beside it (the partner's frame), 8 / 9, 10 / 11 and 12 .. 17 the finishing moves
        // ================================================================================================================
        template <class Env>
        struct S22CBC8 : Step<Env, 0xF0u>
        {
            using B = Step<Env, 0xF0u>;
            using B::B;
            // the frame: the vector the steps build (+0), the rotation matrix (+0x10), the work vectors
            static constexpr uint32_t kOut = 0x00u, kRot = 0x10u, kWork = 0x50u, kMid = 0x60u, kBig = 0x70u;
            static constexpr float kTenth = std::bit_cast<float>(0x3DCCCCCDu); // 0.1
            static constexpr float kSlide = std::bit_cast<float>(0x3E99999Au); // 0.3

            uint32_t partner = 0;   // the manager's +0x560 / +0x564, read at the entry
            bool inPhase = false;   // the partner's +0x2F4 / +0x2F5 = 0, 0x3B

            uint32_t partnerPos() const { return this->template mem<uint32_t>(partner + 0xF0u); }
            uint8_t flagByte(uint32_t offset) const { return this->template mem<uint8_t>(kEmManage + offset); }
            void orByte(uint32_t function, uint32_t ra, uint32_t bits) { this->call(function, ra, {word(kEmManage), word(bits)}); }

            // the partner went (or the wait ran out): the manager's flags 0x5A0 .. 0x5A3 cleared, the enemy recovers
            void timeout()
            {
                this->call(C::Obj293_ClearBytes_5A0_5A3, 0x22CF70u, {word(kEmManage)});
                this->recover(0x22CF78u);
            }
            // the end of the closing steps (9, 11): the seq bit 0 sets the motion's parameters and the sound, the flag +0x617 is
            // set, and without a partner in its phase the enemy goes on to mode 1 phase 3
            void finishRun(uint32_t params)
            {
                if (static_cast<uint32_t>(this->seqFlags()) & 0x1u)
                {
                    this->call(C::StoreMotionParamsBoth, 0x22D480u, {this->s(), word(params), word(0u), word(0x3Eu), word(0xFFFFFFFFu), word(0u)});
                    this->call(C::func_00260B30, 0x22D488u, {this->s()});
                }
                this->u8(0x617u) = uint8_t{1};
                if (!inPhase)
                {
                    this->u8(0x2F5u) = uint8_t{3};
                    this->u8(0x2F7u) = uint8_t{1};
                    this->u8(0x2F4u) = uint8_t{1};
                    this->u8(0x2F6u) = uint8_t{0};
                }
            }
            // the speed (+0x590) eased by 0.1 and taken off as the position moves by it x rate (step 7)
            void ease()
            {
                this->copy16(this->spAt(kBig), this->self + 0x590u);
                this->scaleXyz(this->spAt(kBig), kTenth);
                this->copy16(this->spAt(kMid), this->spAt(kBig));
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kBig), this->spAt(kMid));
                this->scaleXyz(this->spAt(kBig), rate);
                this->copy16(this->spAt(kWork), this->spAt(kBig));
                this->copy3(this->spAt(kOut), this->spAt(kWork));
                this->addXyz(this->u32(0xF0u), this->spAt(kOut));
                this->subXyz(this->self + 0x590u, this->self + 0x590u, this->spAt(kOut));
            }
            // steps 13 / 15: the timer +0x600 turns the yaw by 0.3 of it x rate and the position moves by the speed x rate
            void drift()
            {
                const float timer = this->f32(0x600u);
                const float rate = this->f32(0x5A8u);
                const float yaw = this->f32(0x104u);
                const float part = fmul(fmul(timer, kSlide), rate);
                this->f32(0x600u) = fsub(timer, part);
                this->f32(0x104u) = fadd(yaw, part);
                this->copy16(this->spAt(kMid), this->self + 0x590u);
                this->scaleXyz(this->spAt(kMid), rate);
                this->copy16(this->spAt(kWork), this->spAt(kMid));
                this->addXyz(this->u32(0xF0u), this->spAt(kWork));
            }
            // the partner's spot (+ a frame offset) as the speed to reach it, in steps 6 and 8
            void aim(uint32_t raRot, uint32_t raApply, uint32_t raAdjust, bool toward)
            {
                const float yaw = this->template mem<float>(partner + 0x104u);
                this->call(C::MtxInitRotY, raRot, {word(this->spAt(kRot))}, {yaw});
                const float scaleX = this->f32(0x110u);
                const float scaleZ = this->f32(0x118u);
                const float x = toward ? fmul(scaleX, std::bit_cast<float>(0x3DB8BAC7u)) : fmul(scaleX, 0.0f);
                const float z = toward ? fmul(scaleZ, std::bit_cast<float>(0x3FE9FF2Eu)) : fmul(scaleZ, 0.0f);
                this->template local<float>(kOut + 4u) = 0.0f;
                this->template local<float>(kOut) = x;
                this->template local<float>(kOut + 8u) = z;
                this->apply(raApply, this->spAt(kOut), this->spAt(kRot), this->spAt(kOut));
                const uint32_t theirs = this->partnerPos();
                this->copy16(this->spAt(kMid), theirs);
                this->addXyz(this->spAt(kMid), this->spAt(kOut));
                this->copy16(this->spAt(kWork), this->spAt(kMid));
                if (toward)
                {
                    this->copy3(this->spAt(kOut), this->spAt(kWork));
                    const uint32_t own = this->u32(0xF0u);
                    this->setLocalVec(kMid, 0.0f, 0.0f, 0.0f, 1.0f);
                    this->subXyz(this->spAt(kMid), this->spAt(kOut), own);
                    this->copy16(this->spAt(kWork), this->spAt(kMid));
                    this->copy3(this->self + 0x590u, this->spAt(kWork));
                    this->f32(0x594u) = 0.0f;
                }
                else
                {
                    const uint32_t own = this->u32(0xF0u);
                    this->copy3(own, this->spAt(kWork));
                }
                const float ownYaw = this->f32(0x104u);
                const float adjusted = this->callF(C::Adjust_theta, raAdjust, {}, {ownYaw});
                this->f32(0x104u) = adjusted;
            }

            void step0()
            {
                this->u8(0x1864u) = uint8_t{0};
                this->startMotion(0x22CCE0u, this->record(0x10C0u), this->record(0x10C8u), 0xAu, 0.0f, 0u);
                const uint32_t base = this->call(fn::kSeBase, 0x22CCF0u, {this->s()});
                this->sound(0x22CD1Cu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xAu))));
                this->f32(0x600u) = 150.0f;
                this->nextStepInto(); // [fr]
            }
            void step1()
            {
                this->turnTo(0x22CD60u, this->self + 0x580u, kPi16);
                this->moveMotion(0x22CD68u);
                this->nullSpeeds(0x22CD74u, 0x22CD80u);
                const uint32_t own = this->u32(0xF0u);
                const float reach = this->callF(C::capVu0MagnitudeSqXZ, 0x22CD8Cu, {word(this->self + 0x580u), word(own)}, {});
                if (flt(reach, 1.0f))
                    this->stepAdd1();
                const float timer = this->f32(0x600u);
                const float left = fsub(timer, this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (partner == 0u || fle(left, 0.0f))
                    timeout();
            }
            void step2()
            {
                const uint32_t first = this->record(0x1A98u);
                this->startMotion(0x22CE04u, first, first, 0xAu, 0.0f, 0u);
                if (this->em().emNo() == 0x214)
                    orByte(C::Obj293_OrByte_5A3, 0x22CE1Cu, 1u);
                else
                    orByte(C::Obj293_OrByte_5A3, 0x22CE2Cu, 2u);
                this->f32(0x600u) = 90.0f;
                this->nextStepInto(); // [fr]
            }
            void step3()
            {
                if (partner != 0u)
                    this->turnTo(0x22CE6Cu, this->partnerPos(), kPi16);
                this->moveMotion(0x22CE7Cu);
                this->nullSpeeds(0x22CE88u, 0x22CE94u);
                const float timer = this->f32(0x600u);
                const float left = fsub(timer, this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (partner == 0u || fle(left, 0.0f))
                    timeout();
                else if (flagByte(0x5A0u) != 0u)
                    this->stepAdd1();
            }
            void step4()
            {
                const uint32_t level = this->call(C::cCoreSave_getGameLevel, 0x22CEE0u, {word(kCoreSave)});
                this->f32(0x600u) = level == 5u ? 16.0f : 45.0f;
                this->nextStepInto(); // [fr]
            }
            void step5()
            {
                if (partner != 0u)
                    this->turnTo(0x22CF38u, this->partnerPos(), kPi16);
                this->moveMotion(0x22CF48u);
                this->nullSpeeds(0x22CF54u, 0x22CF60u);
                if (partner == 0u)
                {
                    timeout();
                    return;
                }
                const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = left;
                if (fle(left, 0.0f))
                    this->stepAdd1();
            }
            void step6()
            {
                this->startMotion(0x22CFD4u, this->record(0x1AA8u), this->record(0x1AACu), 3u, 0.0f, 0u);
                this->f32(0x590u) = 0.0f;
                this->f32(0x594u) = 0.0f;
                this->f32(0x598u) = 0.0f;
                if (partner != 0u)
                    aim(0x22CFF4u, 0x22D038u, 0x22D0CCu, true);
                this->nextStepInto(); // [fr]
            }
            void step7()
            {
                ease();
                if (this->moveMotion(0x22D18Cu))
                    this->recover(0x22D19Cu);
                this->nullSpeeds(0x22D1B0u, 0x22D1BCu);
                if (flagByte(0x5A1u) != 0u)
                {
                    this->u8(0x617u) = uint8_t{1};
                    this->stepAdd1();
                }
                else if (static_cast<uint32_t>(this->seqFlags()) & 0x1u)
                {
                    if (this->em().emNo() == 0x214)
                        orByte(C::Obj293_OrByte_5A4, 0x22D204u, 1u);
                    else
                        orByte(C::Obj293_OrByte_5A4, 0x22D214u, 2u);
                }
            }
            void step8()
            {
                this->startMotion(0x22D24Cu, this->record(0x1AB8u), this->record(0x1ABCu), 0u, 0.0f, 0u);
                if (partner != 0u)
                    aim(0x22D260u, 0x22D28Cu, 0x22D2E0u, false);
                this->nextStepInto(); // [fr]
            }
            void step9()
            {
                if (this->moveMotion(0x22D2F8u))
                    this->stepAdd1();
                this->nullSpeeds(0x22D320u, 0x22D32Cu);
                finishRun(0x1Eu);
            }
            void step10()
            {
                this->startMotion(0x22D370u, this->record(0x1AC8u), this->record(0x1ACCu), 0u, 0.0f, 0u);
                this->f32(0x604u) = 1.0f;
                this->f32(0x608u) = 30.0f;
                this->nextStepInto(); // [fr]
            }
            void step11()
            {
                const float rate = this->f32(0x5A8u);
                const float grown = fadd(this->f32(0x604u), fmul(rate, std::bit_cast<float>(0x3CA3D70Au)));
                this->f32(0x604u) = grown;
                if (flt(2.0f, grown))
                    this->f32(0x604u) = 2.0f;
                const float theirs = this->template mem<float>(partner + 0x5A8u);
                const float motion = this->f32(0x604u);
                this->call(C::SetMotionStep, 0x22D3E8u, {this->s()}, {fmul(theirs, motion)});
                this->moveMotion(0x22D3F0u);
                this->nullSpeeds(0x22D3FCu, 0x22D408u);
                const float left = this->f32(0x608u);
                if (flt(0.0f, left))
                {
                    const float next = fsub(left, this->f32(0x5A8u));
                    this->f32(0x608u) = next;
                    if (fle(next, 0.0f))
                        this->call(C::InitRenderStruct, 0x22D458u, {this->s(), word(0x58u), word(0x28u), word(0u), word(0u), word(0u)});
                }
                finishRun(0x28u);
            }
            void step12()
            {
                this->f32(0x104u) = this->template mem<float>(kEmManage + 0x59Cu);
                this->startMotion(0x22D4ECu, this->record(0x1AD8u), this->record(0x1ADCu), 0u, 0.0f, 0u);
                const uint32_t own = this->u32(0xF0u);
                const uint32_t gene = this->playerPos(0x22D4F4u);
                const float yaw = this->f32(0x104u);
                const float turn = this->callF(C::Turn_dest, 0x22D510u, {word(own), word(gene)}, {yaw, std::bit_cast<float>(0x3F490FDBu)});
                const float yaw2 = this->f32(0x104u);
                this->f32(0x600u) = turn;
                const float adjusted = this->callF(C::Adjust_theta, 0x22D520u, {}, {fadd(yaw2, turn)});
                this->call(C::MtxInitRotY, 0x22D52Cu, {word(this->spAt(kRot))}, {adjusted});
                this->template local<float>(kOut + 4u) = 0.0f;
                this->template local<float>(kOut + 8u) = 0.5f;
                this->template local<float>(kOut) = 0.0f;
                const uint32_t level = this->call(C::cCoreSave_getGameLevel, 0x22D54Cu, {word(kCoreSave)});
                this->template local<float>(kOut + 8u) = level == 5u ? 2.0f : 1.0f; // jump table 0x438D40: level 1..4 and others 1, 5: 2
                this->copy16(this->spAt(kMid), this->spAt(kOut));
                this->apply(0x22D5E0u, this->spAt(kMid), this->spAt(kRot), this->spAt(kMid));
                this->copy16(this->spAt(kWork), this->spAt(kMid));
                this->copy3(this->self + 0x590u, this->spAt(kWork));
                this->nextStepInto(); // [fr]
            }
            void step13()
            {
                if (static_cast<uint32_t>(this->seqFlags()) & 0x10u)
                    drift();
                if (this->moveMotion(0x22D6A0u))
                    this->stepAdd1();
                this->nullSpeeds(0x22D6C8u, 0x22D6D4u);
                if (static_cast<uint32_t>(this->seqFlags()) & 0x1u)
                {
                    this->call(C::StoreMotionParamsBoth, 0x22D6FCu, {this->s(), word(0x28u), word(0u), word(0x3Eu), word(0xFFFFFFFFu), word(0u)});
                    this->call(C::func_00260B30, 0x22D704u, {this->s()});
                    if (this->u8(0x1864u) != 0u)
                        this->step() = uint8_t{0x10};
                }
                else
                    this->u8(0x1864u) = uint8_t{0};
            }
            void step14()
            {
                this->u8(0x1864u) = uint8_t{0};
                this->startMotion(0x22D744u, this->record(0x1AE0u), this->record(0x1AE4u), 0u, 0.0f, 0u);
                this->f32(0x604u) = 25.0f;
                this->nextStepInto(); // [fr]
            }
            void step15()
            {
                this->moveMotion(0x22D76Cu);
                this->nullSpeeds(0x22D778u, 0x22D784u);
                drift();
                const float left = fsub(this->f32(0x604u), this->f32(0x5A8u));
                this->f32(0x604u) = left;
                if (fle(left, 0.0f))
                    this->step() = uint8_t{0x10};
                if (this->u8(0x1864u) != 0u)
                    this->step() = uint8_t{0x10};
                if (static_cast<uint32_t>(this->seqFlags()) & 0x1u)
                {
                    this->call(C::StoreMotionParamsBoth, 0x22D858u, {this->s(), word(0x28u), word(0u), word(0x3Eu), word(0xFFFFFFFFu), word(0u)});
                    this->call(C::func_00260B30, 0x22D860u, {this->s()});
                }
                if (this->call(C::func_00275888, 0x22D870u, {this->s()}, {2.5f}) != 0u)
                    this->step() = uint8_t{0x10};
            }
            void step16()
            {
                this->startMotion(0x22D8ACu, this->record(0x1AE8u), this->record(0x1AECu), 3u, 0.0f, 0u);
                this->nextStepInto(); // [fr]
            }
            void step17()
            {
                if (this->moveMotion(0x22D8C0u))
                    this->recover(0x22D8D0u);
                this->nullSpeeds(0x22D8E4u, 0x22D8F0u);
            }

            void run()
            {
                this->setLocalVec(kOut, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t flags = this->u32(0x16D4u);
                const int32_t no = this->em().emNo();
                this->u32(0x16D4u) = flags | 4u;
                partner = this->template mem<uint32_t>(kEmManage + (no == 0x214 ? 0x564u : 0x560u));
                inPhase = partner != 0u && this->template mem<uint16_t>(partner + 0x2F4u) == 0x3B00u;
                this->call(C::CheckSlots, 0x22CC64u, {this->s()});
                if (this->step() == 0xBu && flagByte(0x5A2u) != 0u)
                    this->stepInto(0xCu); // [fr]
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
                case 12:
                    step12();
                    [[fallthrough]];
                case 13:
                    step13();
                    break;
                case 14:
                    step14();
                    [[fallthrough]];
                case 15:
                    step15();
                    break;
                case 16:
                    step16();
                    [[fallthrough]];
                case 17:
                    step17();
                    break;
                default:
                    break;
                }
                if (static_cast<uint32_t>(this->seqFlags()) & 0x20u)
                    this->solidsOff(0x22D910u);
            }
        };

        // ================================================================================================================
        // func_0022E9E8: the hop of 0x22DFF0, for the enemies that fight beside another (+0x6B4 = its partner; the sub-phase +0x2F7
        // is 0 alone, 1 .. 4 beside it): 0 / 1 aim and hop toward the spot (the partner's, when there is one), 2 / 3 the
        // second motion's walk (the speed +0x590 eased by the sub-phase), 4 / 5 the landing (+0x604 = how far above the partner's
        // spot), 6 / 7 the circle (the yaw +0x608 turned toward Gene, a sound every 10), 8 / 9 the end. A partner that has gone to
        // another phase sends the pair back to sub-phase 1 of phase 3, turned by 0.87 / 1.75 on either side.
        // ================================================================================================================
        template <class Env>
        struct S22E9E8 : Chase<Env, 0xD0u>
        {
            using B = Chase<Env, 0xD0u>;
            using B::B;
            static constexpr uint32_t kOut = 0x00u, kOne = 0x10u, kTwo = 0x20u, kRot = 0x30u;
            static constexpr float kEase = std::bit_cast<float>(0x3D23D70Au); // 0.04
            // jump table 0x4401E0 (the sub-phase 0 .. 4, any other: 0): the second motion's records
            static constexpr uint32_t kWalkFirst[5] = {0x219Cu, 0x21ACu, 0x21B4u, 0x21BCu, 0x21C4u};
            static constexpr uint32_t kWalkSecond[5] = {0x21A0u, 0x21B0u, 0x21B8u, 0x21C0u, 0x21C8u};
            // jump table 0x440200: the speed's share of the way (sub-phase 1 .. 4; 0 and any other: none)
            static constexpr float kShare[5] = {0.0f, std::bit_cast<float>(0x3DBA2E8Cu), std::bit_cast<float>(0x3D924925u),
                                                std::bit_cast<float>(0x3D70F0F1u), std::bit_cast<float>(0x3D579436u)};
            // jump table 0x440250: the turn when the partner has gone (sub-phase 1 .. 4; 0 and any other: none)
            static constexpr float kTurnAway[5] = {0.0f, std::bit_cast<float>(0x3F5F66F3u), std::bit_cast<float>(0xBF5F66F3u),
                                                   std::bit_cast<float>(0x3FDF66F3u), std::bit_cast<float>(0xBFDF66F3u)};

            // beside the partner: the sub-phase is set and there is one
            bool paired() const { return this->u8(0x2F7u) != 0u && this->other != 0u; }
            void markPair() const
            {
                if (paired())
                    this->u32(0x16D0u) = static_cast<uint32_t>(this->u32(0x16D0u)) | 0x10000u;
            }
            // x += the speed x rate (the seq bit 2 of the hop's steps), +0x5F0 = 1
            void slide()
            {
                const float rate = this->f32(0x5A8u);
                this->copy16(this->spAt(kOne), this->self + 0x590u);
                this->scaleXyz(this->spAt(kOne), rate);
                this->copy16(this->spAt(kOut), this->spAt(kOne));
                this->addXyz(this->u32(0xF0u), this->spAt(kOut));
                this->u32(0x5F0u) = 1u;
            }
            // the height over the partner's spot, +0x604
            void heightOver()
            {
                const uint32_t theirs = this->otherPos();
                const uint32_t ours = this->u32(0xF0u);
                const float over = this->template mem<float>(theirs + 4u);
                const float own = this->template mem<float>(ours + 4u);
                this->f32(0x604u) = fsub(own, over);
            }
            // the enemy placed on the partner's spot, raised by +0x604
            void stand()
            {
                const uint32_t ours = this->u32(0xF0u);
                const uint32_t theirs = this->otherPos();
                this->copy3(ours, theirs);
                const uint32_t pos = this->u32(0xF0u);
                const float y = this->template mem<float>(pos + 4u);
                this->template mem<float>(pos + 4u) = fadd(y, this->f32(0x604u));
            }

            void start0()
            {
                this->u8(0x1864u) = uint8_t{0};
                this->play(0x22EAB4u, 0x215Cu, 0u, 1.0f);
                const uint32_t pos = this->u32(0xF0u);
                this->setLocalVec(kOne, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kOne), this->self + 0x580u, pos);
                this->copy16(this->spAt(kOut), this->spAt(kOne));
                this->copy3(this->self + 0x590u, this->spAt(kOut));
                this->scaleXyz(this->self + 0x590u, kEase);
                this->u32(0x5F0u) = 0u;
                if (this->other == 0u)
                    this->u8(0x2F7u) = uint8_t{0};
                this->nextStepInto(); // [fr]
            }
            void hop()
            {
                this->f32(0x54Cu) = 2.0f;
                if (static_cast<uint32_t>(this->seqFlags()) & 0x4u)
                {
                    this->turnTo(0x22EB6Cu, this->self + 0x580u, kSixthPi);
                    slide();
                }
                else if (this->u32(0x5F0u) == 0u)
                    this->turnToGene(0x22EC2Cu, 0x22EC4Cu, kSixthPi);
                else if (paired())
                    this->turnTo(0x22EC1Cu, this->otherPos(), kSixthPi);
                else
                    this->turnToGene(0x22EBE4u, 0x22EC1Cu, kSixthPi);
                if (this->moveMotion(0x22EC54u))
                    this->stepAdd1();
            }
            void start2()
            {
                const uint32_t kind = this->u8(0x2F7u) < 5u ? this->u8(0x2F7u) : 0u;
                this->startMotion(0x22ED00u, this->record(kWalkFirst[kind]), this->record(kWalkSecond[kind]), 3u, 0.0f, 0u);
                const uint32_t pos = this->u32(0xF0u);
                this->copy3(this->self + 0x580u, pos);
                if (this->u8(0x2F7u) != 0u && this->other != 0u)
                    this->copy3(this->self + 0x580u, this->otherPos());
                const uint32_t own = this->u32(0xF0u);
                this->setLocalVec(kOne, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kOne), this->self + 0x580u, own);
                this->copy16(this->spAt(kOut), this->spAt(kOne));
                this->copy3(this->self + 0x590u, this->spAt(kOut));
                const uint32_t sub = this->u8(0x2F7u);
                if (sub - 1u < 4u)
                    this->scaleXyz(this->self + 0x590u, kShare[sub]);
                this->u32(0x5F0u) = 0u;
                this->nextStepInto(); // [fr]
            }
            // step 3: the walk beside the partner
            void walk()
            {
                markPair();
                this->f32(0x54Cu) = 2.0f;
                if (!paired())
                    this->turnToGene(0x22EE7Cu, 0x22EE9Cu, kSixthPi);
                if (static_cast<uint32_t>(this->seqFlags()) & 0x4u)
                    slide();
                else if (paired())
                {
                    if (this->u32(0x5F0u) == 0u)
                        this->turnTo(0x22EFFCu, this->self + 0x580u, kSixthPi);
                    else
                    {
                        const float limit = fmul(this->f32(0x5A8u), kSixthPi);
                        const float yaw = this->f32(0x104u);
                        const float theirYaw = this->template mem<float>(this->other + 0x104u);
                        const float turn = this->callF(C::Turn_dest_dir, 0x22EF34u, {}, {yaw, theirYaw, limit});
                        const float turned = fadd(this->f32(0x104u), turn);
                        this->f32(0x104u) = turned;
                        const float adjusted = this->callF(C::Adjust_theta, 0x22EF48u, {}, {turned});
                        this->f32(0x104u) = adjusted;
                        this->setLocalVec(kOut, 0.0f, 0.0f, 0.0f, 1.0f);
                        const uint32_t theirs = this->otherPos();
                        const uint32_t own = this->u32(0xF0u);
                        this->setLocalVec(kTwo, 0.0f, 0.0f, 0.0f, 1.0f);
                        this->subXyz(this->spAt(kTwo), theirs, own);
                        this->copy16(this->spAt(kOne), this->spAt(kTwo));
                        this->copy3(this->spAt(kOut), this->spAt(kOne));
                        const float share = fmul(this->f32(0x5A8u), std::bit_cast<float>(0x3DCCCCCDu));
                        this->template local<uint32_t>(kOut + 4u) = 0u;
                        this->scaleXyz(this->spAt(kOut), share);
                        this->addXyz(this->u32(0xF0u), this->spAt(kOut));
                    }
                }
                if (this->moveMotion(0x22F004u))
                {
                    this->u32(0x604u) = 0u;
                    if (paired())
                        heightOver();
                    this->step() = uint8_t{4};
                }
            }
            void start4()
            {
                uint32_t first, second;
                if (this->template field<int16_t>(0x568u) != 0)
                {
                    first = this->record(0x21ECu);
                    second = this->record(0x21F0u);
                }
                else
                {
                    first = this->record(0x21CCu);
                    second = first;
                }
                this->u32(0x604u) = 0u;
                if (paired())
                    heightOver();
                this->startMotion(0x22F0B8u, first, second, 3u, 0.0f, 0u);
                this->nextStepInto(); // [fr]
            }
            void land()
            {
                markPair();
                if (this->moveMotion(0x22F0ECu))
                    this->stepAdd1();
                if (paired())
                {
                    if (this->template field<int16_t>(0x568u) != 0)
                        this->turnToGene(0x22F128u, 0x22F148u, kPi16);
                    stand();
                }
            }
            void start6()
            {
                uint32_t first, second;
                if (this->template field<int16_t>(0x568u) != 0)
                {
                    first = this->record(0x21E4u);
                    second = this->record(0x21E8u);
                }
                else
                {
                    first = this->record(0x21D4u);
                    second = this->record(0x21D8u);
                }
                this->startMotion(0x22F1F0u, first, second, 3u, 0.0f, 0u);
                const float yaw = this->f32(0x104u);
                this->f32(0x600u) = 180.0f;
                this->f32(0x608u) = yaw;
                this->f32(0x598u) = std::bit_cast<float>(0x3E19999Au); // 0.15
                this->f32(0x60Cu) = 0.0f;
                this->nextStepInto(); // [fr]
                this->f32(0x590u) = 0.0f;
                this->f32(0x594u) = 0.0f;
            }
            // step 7: the circle, by the yaw +0x608 (the partner's: the enemy is put on its spot)
            void circle()
            {
                markPair();
                if (!paired())
                {
                    if (flt(16.0f, this->f32(0x618u)))
                    {
                        const uint32_t ours = this->u32(0xF0u);
                        const uint32_t gene = this->player(0x22F288u);
                        const float rate = this->f32(0x5A8u);
                        const uint32_t genePos = this->template mem<uint32_t>(gene + 0xF0u);
                        const float limit = fmul(rate, std::bit_cast<float>(0x3E20D97Cu));
                        const float yaw = this->f32(0x608u);
                        const float turn = this->callF(C::Turn_dest, 0x22F2ACu, {word(ours), word(genePos)}, {yaw, limit});
                        const float turned = fadd(this->f32(0x608u), turn);
                        this->f32(0x608u) = turned;
                        const float adjusted = this->callF(C::Adjust_theta, 0x22F2C0u, {}, {turned});
                        this->f32(0x608u) = adjusted;
                    }
                    const float left = fsub(this->f32(0x60Cu), this->f32(0x5A8u));
                    this->f32(0x60Cu) = left;
                    if (fle(left, 0.0f))
                    {
                        this->f32(0x60Cu) = 10.0f;
                        this->sound(0x22F318u, 1u, 0x26u);
                    }
                }
                bool free = !paired();
                if (!free)
                {
                    if (this->template field<int16_t>(0x568u) != 0)
                        this->turnToGene(0x22F340u, 0x22F360u, kPi16);
                    stand();
                    free = this->u8(0x2F7u) == 0u; // read again after the turn's calls (22F39C)
                }
                if (free)
                {
                    this->setLocalVec(kOut, 0.0f, 0.0f, 0.0f, 1.0f);
                    const float yaw = this->f32(0x608u);
                    this->call(C::MtxInitRotY, 0x22F3C4u, {word(this->spAt(kRot))}, {yaw});
                    this->copy16(this->spAt(kTwo), this->self + 0x590u);
                    this->apply(0x22F3E4u, this->spAt(kTwo), this->spAt(kRot), this->spAt(kTwo));
                    this->copy16(this->spAt(kOne), this->spAt(kTwo));
                    this->copy3(this->spAt(kOut), this->spAt(kOne));
                    const float rate = this->f32(0x5A8u);
                    this->scaleXyz(this->spAt(kOut), rate);
                    this->addXyz(this->u32(0xF0u), this->spAt(kOut));
                }
                this->moveMotion(0x22F448u);
                this->nullSpeeds(0x22F454u, 0x22F460u);
                if (!paired())
                {
                    const float left = fsub(this->f32(0x600u), this->f32(0x5A8u));
                    this->f32(0x600u) = left;
                    if (fle(left, 0.0f))
                        this->step() = uint8_t{8};
                }
            }
            void start8()
            {
                this->startMotion(0x22F4CCu, this->record(0x21DCu), this->record(0x21E0u), 0u, 0.0f, 0u);
                this->u32(0x5B4u) = 99999u;
                this->call(C::func_0026F120, 0x22F4E0u, {this->s()});
                this->nextStepInto(); // [fr]
            }

            // the end of every update: the idle sound params, then the pair's hand-over when the partner has gone on
            void closeOut()
            {
                if (this->u8(0x2F7u) == 0u && (static_cast<uint32_t>(this->seqFlags()) & 0x1u) != 0u)
                {
                    this->call(C::StoreMotionParamsBoth, 0x22F568u, {this->s(), word(0x50u), word(0x25u), word(0x3Eu), word(0xFFFFFFFFu), word(0u)});
                    this->call(C::func_00260B30, 0x22F570u, {this->s()});
                }
                if (this->other == 0u || static_cast<uint32_t>(this->step()) < 3u || this->u8(0x2F7u) == 0u)
                    return;
                const bool gone = this->template mem<uint8_t>(this->other + 0x2F4u) != 0u ||
                                  (this->template mem<uint16_t>(this->other + 0x2F4u) == 0x4000u && this->template mem<uint8_t>(this->other + 0x2F6u) >= 8u);
                if (!gone)
                    return;
                const uint32_t sub = this->u8(0x2F7u);
                if (sub - 1u < 4u)
                {
                    const float turned = fadd(this->f32(0x104u), kTurnAway[sub]);
                    this->f32(0x104u) = turned;
                    const float adjusted = this->callF(C::Adjust_theta, 0x22F65Cu, {}, {turned});
                    this->f32(0x104u) = adjusted;
                }
                this->u8(0x2F7u) = uint8_t{1};
                this->u8(0x2F5u) = uint8_t{3};
                this->u8(0x2F4u) = uint8_t{1};
                this->u8(0x2F6u) = uint8_t{0};
            }

            void run()
            {
                this->f32(0x1724u) = 300.0f;
                const uint32_t flags = this->u32(0x16D4u);
                this->other = this->u32(0x6B4u);
                this->u32(0x16D4u) = flags | 4u;
                this->solidsOff(0x22EA3Cu);
                if (this->u8(0x2F7u) != 0u)
                {
                    this->u8(0x617u) = uint8_t{1};
                    this->f32(0x54Cu) = 2.0f;
                }
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    start0();
                    [[fallthrough]];
                case 1:
                    hop();
                    this->nullSpeeds(0x22F198u, 0x22F1A4u);
                    break;
                case 2:
                    start2();
                    [[fallthrough]];
                case 3:
                    walk();
                    this->nullSpeeds(0x22F198u, 0x22F1A4u);
                    break;
                case 4:
                    start4();
                    [[fallthrough]];
                case 5:
                    land();
                    this->nullSpeeds(0x22F198u, 0x22F1A4u);
                    break;
                case 6:
                    start6();
                    [[fallthrough]];
                case 7:
                    circle();
                    break;
                case 8:
                    start8();
                    [[fallthrough]];
                case 9:
                    this->call(C::SetActive, 0x22F4FCu, {word(kSolids), this->s(), word(1u)});
                    if (this->moveMotion(0x22F504u))
                        this->call(C::func_00270C78, 0x22F514u, {this->s()});
                    this->nullSpeeds(0x22F528u, 0x22F534u);
                    break;
                default:
                    break;
                }
                closeOut();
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
                handlerNative(name, address, size, "em_phases_a", true, &guest::onFiber<&phase<RealEnv, Fn>>, &phase<ShadowEnv, Fn>));
        }
    }

    // Family "em_phases_a" (KAMITE_NATIVE_OFF=em_phases_a: the recompiled functions with their hooks).
    void registerPhasesANatives()
    {
        add<S2299C0>("func_002299C0", 0x2299C0u, 0x348u);
        add<S22E6A0>("func_0022E6A0", 0x22E6A0u, 0x348u);
        add<S22F698>("func_0022F698", 0x22F698u, 0x448u);
        add<S22D938>("func_0022D938", 0x22D938u, 0x6B8u);
        add<S22DFF0>("func_0022DFF0", 0x22DFF0u, 0x6B0u);
        add<S2294E0>("func_002294E0", 0x2294E0u, 0x4E0u);
        add<S224090>("func_00224090", 0x224090u, 0x998u);
        add<S22CBC8>("func_0022CBC8", 0x22CBC8u, 0xD70u);
        add<S22E9E8>("func_0022E9E8", 0x22E9E8u, 0xCB0u);
    }
}
