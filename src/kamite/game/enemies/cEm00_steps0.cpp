// Mode 0's common sub-steps, native (family "em_steps0"). The decomp has not matched any of them; they are written from the
// disassembly. Each is a step machine on the step byte (+0x2F6), one update a call: an even step starts a motion and falls into
// the odd one that plays it (the jump table's entry is the step's label, so the start runs on into its play).
//   func_00211C08  sub-step 0, the idle chooser every enemy kind shares
//   func_00216078  a hop: the leap up, the arc (y += vy x rate; the ground and the ceiling are traced), the landing
//   func_00216760  sub-step 13: a turn toward Gene, a motion, then closing in
//   func_00217560  sub-step 17: the turn toward Gene, a step toward the queue spot
//   func_00217980  sub-step 18
//   func_00218C48
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they are what the fps60 hooks
// of the recompiled functions did (recomp/kamite.toml): the step stores the step hold reads (stepInto), the countdowns that step
// once a 30 FPS frame (exactLoad, countDown), the arc's y correction (air_step) and the enemy view's turned facing and wider cone.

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
            constexpr uint32_t cCoreSave_getGameLevel = 0x1FA010u;
            constexpr uint32_t Turn_dest = 0x2DA038u;
            constexpr uint32_t capVu0MagnitudeSqXZ = 0x1F7EB0u;
            constexpr uint32_t StoreMotionParamsBoth = 0x2609A8u;
            constexpr uint32_t func_00260B30 = 0x260B30u;
            constexpr uint32_t func_002705D8 = 0x2705D8u;
            constexpr uint32_t func_00026AA30 = 0x26AA30u;
            constexpr uint32_t func_0026B240 = 0x26B240u;
            constexpr uint32_t ChkLine = 0x131E10u;
            constexpr uint32_t capVu0Atan2 = 0x1F8180u;
            constexpr uint32_t Adjust_theta = 0x1F7D48u;
            constexpr uint32_t MtxInitRotY = 0x147988u;
            constexpr uint32_t Turn_dest_dir = 0x2DA1F8u;
            constexpr uint32_t sceVu0ApplyMatrix = 0x30A2B0u;
            constexpr uint32_t SetTgtTurn = 0x2A7498u;
            constexpr uint32_t irand = 0x31CFE0u;
            constexpr uint32_t frand_31D000 = 0x31D000u; // a float in f0
            constexpr uint32_t frand_31D020 = 0x31D020u; // a float in f0
            constexpr uint32_t capVu0SqMagnitude = 0x1F7E28u;
            constexpr uint32_t cVec_length = 0x101E28u;
            constexpr uint32_t func_00270D00 = 0x270D00u;
            constexpr uint32_t cEm00_wallJump = 0x24BB68u;
            constexpr uint32_t cEm00_jumpPointJump = 0x24BDA0u;
            constexpr uint32_t func_00262AA8 = 0x262AA8u; // the attack decision
        } // namespace C

        constexpr uint32_t kCoreSave = 0x569B70u; // D_00569B70
        constexpr float kPi = std::bit_cast<float>(0x40490FDBu);
        constexpr float kPi8 = std::bit_cast<float>(0x3EC90FDBu);   // pi / 8
        constexpr float kPi16 = std::bit_cast<float>(0x3E490FDBu);  // pi / 16
        constexpr float kPi32 = std::bit_cast<float>(0x3DC90FDBu);  // pi / 32
        constexpr float kThirtyDegrees = std::bit_cast<float>(0x3F060A92u);
        constexpr float kGravity = std::bit_cast<float>(0x3BE56042u); // the hop's pull on vy a frame
        constexpr float kHopSpeed = std::bit_cast<float>(0x3DE56042u); // vy at the start of the hop's arc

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

            uint32_t level(uint32_t ra) { return this->call(C::cCoreSave_getGameLevel, ra, {word(kCoreSave)}); }
            uint32_t blend(uint32_t ra) { return this->call(C::Obj0000_Get_Byte_17C3, ra, {this->s()}) & 0xFFFFu; }
            void recover(uint32_t ra) { this->call(C::func_002705D8, ra, {this->s()}); }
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

            // The Modern camera's enemy view widens a cone (km_em_wedge / km_em_hold_*) and judges in front / behind by the free
            // camera's yaw (km_em_facing*): its reads go through the env [fr]
            float cone(float angle) const { return kamite::enemy_view::cone(angle, this->em().playerDist()); }
            float facing(float geneYaw) const
            {
                const auto read32 = [this](uint32_t address) { return static_cast<uint32_t>(mem<uint32_t>(address)); };
                return kamite::enemy_view::facingYaw(kamite::enemy_view::view(), read32, this->self, geneYaw);
            }
            // Turn_dest(Gene's position, the enemy's position, Gene's yaw as the enemy sees it, pi): how far the enemy's facing is from
            // Gene's. Two Getplayer calls: the position is read after the first, the yaw after the second.
            float turnFromGene(uint32_t raFirst, uint32_t raSecond, uint32_t raTurn)
            {
                const uint32_t pos = playerPos(raFirst);
                const uint32_t gene = player(raSecond);
                const float yaw = facing(mem<float>(gene + 0x104u)); // km_em_facing_s1
                const uint32_t own = u32(0xF0u);
                return callF(C::Turn_dest, raTurn, {word(pos), word(own)}, {yaw, kPi});
            }
            // The enemies' speed rate read as a state (km_fps60_em_rate_f1_*): x k for an enemy in cEmManage's list [fr]
            bool listed(uint32_t obj) const
            {
                uint32_t slot = mem<uint32_t>(0x5864F0u + 0x500u);
                for (int guard = 0; guard < 128 && slot >= 0x100000u && slot < 0x2000000u - 16u; ++guard)
                {
                    if (mem<uint32_t>(slot + 8u) == obj)
                        return obj != 0u;
                    slot = mem<uint32_t>(slot + 4u);
                }
                return false;
            }
            float stateRate() const
            {
                const float rate = this->em().speedRate();
                return rate::k() > 1u && listed(this->self) ? rate * rate::updates() : rate;
            }
            static float magnitude(float x) { return flt(x, 0.0f) ? -x : x; }

            // the turn of a step toward Gene's position: rate x step
            void turnToGene(uint32_t raPlayer, uint32_t raTurn, float stepRad)
            {
                const uint32_t pos = playerPos(raPlayer);
                this->turnTo(raTurn, pos, stepRad);
            }

            // ---- the arc of a hop (steps 3 and 7 of func_00216078) ----
            // vy = after [fr] km_fps60_air_step_f0_s1: at k > 1 the y step is corrected to the 30 FPS arc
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
                float y = mem<float>(pos + 4u);
                y += (before - after) * rate * (rate::updates() - 1.0f) * 0.5f; // x (k - 1) / 2
                mem<float>(pos + 4u) = y;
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
            // the three words x, y, z of a vector copied as they are (cVec_copy3: nothing when it is the same vector)
            void copy3(uint32_t to, uint32_t from) const
            {
                if (to == from)
                    return;
                for (uint32_t i = 0; i < 12u; i += 4u)
                    mem<uint32_t>(to + i) = static_cast<uint32_t>(mem<uint32_t>(from + i));
            }
            void sqrtDone() const {}

            // ChkLine(from, to, hit, 0, flags, 0, 0, 0) with the stack words 0, 0, 0, 0, `last`
            uint32_t chkLine(uint32_t ra, uint32_t from, uint32_t to, uint32_t hit, uint32_t flags, uint32_t last)
            {
                for (const uint32_t o : {0x00u, 0x08u, 0x10u, 0x18u})
                    local<uint32_t>(o) = 0u;
                local<uint32_t>(0x20u) = last;
                return this->call(C::ChkLine, ra, {word(from), word(to), word(hit), word(0u), word(flags), word(0u), word(0u), word(0u)});
            }
        };

        // ================================================================================================================
        // func_00216760 (sub-step 13): turn toward Gene, a motion; steps 0/1 and 2/3 and 4/5 and 6/7 pair up
        // ================================================================================================================
        template <class Env>
        struct S216760 : Step<Env, 0x60u>
        {
            using B = Step<Env, 0x60u>;
            using B::B;

            void run()
            {
                this->orFlags(0x400u);
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                {
                    const uint32_t roll = this->irand(0x2167C0u);
                    this->u32(0x17D0u) = roll % 5u;
                    const uint32_t b = this->blend(0x2167E0u);
                    this->play(0x21680Cu, 0x1644u, b);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    this->turnToGene(0x216820u, 0x216840u, kPi8);
                    if (this->moveMotion(0x216848u))
                        this->stepAdd1();
                    this->nullSpeeds(0x216AA0u, 0x216AACu);
                    break;
                case 2:
                {
                    const uint32_t b = this->blend(0x216864u);
                    const uint32_t first = this->record(0x164Cu);
                    uint32_t second = this->record(0x1650u);
                    if (this->level(0x216888u) == 5u)
                        second = this->record(0x1654u);
                    this->startMotion(0x2168C0u, first, second, 3u, 0.0f, b);
                    this->f32(0x600u) = 3.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 3:
                {
                    const float timer = this->f32(0x600u);
                    if (flt(0.0f, timer))
                    {
                        const float rate = this->f32(0x5A8u);
                        this->f32(0x600u) = fsub(timer, rate);
                        this->turnToGene(0x216904u, 0x216924u, kPi8);
                    }
                    this->u16(0x434u) = static_cast<uint16_t>(static_cast<uint32_t>(this->u16(0x434u)) | 8u);
                    if (this->moveMotion(0x216938u))
                        this->step() = uint8_t{6};
                    this->nullSpeeds(0x216958u, 0x216964u);
                    if (static_cast<uint32_t>(this->seqFlags()) & 0x10u)
                    {
                        const float turn = this->turnFromGene(0x21697Cu, 0x216984u, 0x2169A0u);
                        if (flt(this->magnitude(turn), kThirtyDegrees))
                        {
                            const uint32_t gene = this->playerPos(0x2169DCu);
                            const uint32_t own = this->u32(0xF0u);
                            const float d = this->callF(C::capVu0MagnitudeSqXZ, 0x2169E8u, {word(gene), word(own)}, {});
                            if (flt(d, 1.0f))
                                this->step() = uint8_t{4};
                        }
                    }
                    break;
                }
                case 4:
                {
                    const uint32_t b = this->blend(0x216A08u);
                    const uint32_t first = this->record(0x1658u), second = this->record(0x165Cu);
                    this->call(C::StoreMotionParamsBoth, 0x216A3Cu, {this->s(), word(5u), word(0u), word(0x3Du), word(0u), word(0xF0u)});
                    this->startMotion(0x216A5Cu, first, second, 3u, 0.0f, b);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 5:
                    if (this->moveMotion(0x216A70u) || (static_cast<uint32_t>(this->seqFlags()) & 0x10u) != 0u)
                        this->step() = uint8_t{6};
                    this->nullSpeeds(0x216AA0u, 0x216AACu);
                    break;
                case 6:
                {
                    const uint32_t b = this->blend(0x216ABCu);
                    this->startMotion(0x216AE8u, this->record(0x15C4u), this->record(0x15C8u), 3u, 0.0f, b);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 7:
                    if (this->moveMotion(0x216AFCu))
                        this->recover(0x216B0Cu);
                    this->nullSpeeds(0x216B20u, 0x216B2Cu);
                    break;
                default:
                    break;
                }
                this->call(C::func_00260B30, 0x216B34u, {this->s()});
            }
        };

        // ================================================================================================================
        // func_00217560 (sub-step 17): step 0 picks the turn's motion by the side Gene is on, 1 turns toward the queue spot
        // (+0x16A0) until the motion's seq bit; 2 / 3 the same with the other motion and the sound's flag (+0x1864)
        // ================================================================================================================
        template <class Env>
        struct S217560 : Step<Env, 0x50u>
        {
            using B = Step<Env, 0x50u>;
            using B::B;

            // the turn toward the queue spot and the motion's end, the null speeds
            void walkOn(uint32_t raTurn, uint32_t raMove, uint32_t raRecover, uint32_t raRotation, uint32_t raSpeed)
            {
                this->turnTo(raTurn, this->self + 0x16A0u, kPi32);
                if (this->moveMotion(raMove))
                    this->recover(raRecover);
                this->nullSpeeds(raRotation, raSpeed);
            }
            void step0()
            {
                const uint32_t b = this->blend(0x2175C4u);
                const float turn = this->turnFromGene(0x2175CCu, 0x2175D4u, 0x2175F0u);
                const int32_t no = this->em().emNo();
                const uint32_t flag = this->u8(0x17C3u);
                uint32_t first, second;
                if (no == 0x256 || no == 0x27E)
                {
                    const bool pick = flt(0.0f, turn) ? flag == 0u : flag != 0u; // the records' pair
                    first = this->record(pick ? 0x25C4u : 0x25BCu);
                    second = this->record(pick ? 0x25C8u : 0x25C0u);
                }
                else
                {
                    const bool pick = flt(0.0f, turn) ? flag != 0u : flag == 0u;
                    first = this->record(pick ? 0x1670u : 0x1660u);
                    second = this->record(pick ? 0x1674u : 0x1664u);
                }
                this->startMotion(0x2176CCu, first, second, 3u, 0.0f, b);
                this->f32(0x54Cu) = 5.0f;
                this->nextStepInto(); // [fr]
            }

            void run()
            {
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    step0();
                    [[fallthrough]];
                case 1:
                {
                    this->walkOn(0x217704u, 0x21770Cu, 0x21771Cu, 0x217730u, 0x21773Cu);
                    if (!(static_cast<uint32_t>(this->seqFlags()) & 0x10u))
                        return;
                    const int32_t no = this->em().emNo();
                    if (no == 0x256 || no == 0x27E)
                    {
                        const float dist = this->em().playerDist();
                        if (flt(dist, 4.0f) || flt(dist, 25.0f))
                        {
                            this->u8(0x2F7u) = uint8_t{0};
                            this->u8(0x2F5u) = flt(dist, 4.0f) ? uint8_t{0x16} : uint8_t{0x17};
                            this->u8(0x2F4u) = uint8_t{0};
                            this->step() = uint8_t{0};
                        }
                        else
                            this->call(0x262AA8u, 0x217828u, {this->s()});
                        return;
                    }
                    const float turn = this->turnFromGene(0x217768u, 0x217770u, 0x21778Cu);
                    if (flt(this->magnitude(turn), kThirtyDegrees))
                        this->step() = uint8_t{2};
                    return;
                }
                case 2:
                {
                    const uint32_t b = this->blend(0x217838u);
                    this->u8(0x1864u) = uint8_t{0};
                    this->turnFromGene(0x217844u, 0x21784Cu, 0x217868u); // the turn itself is not used
                    this->startMotion(0x217894u, this->record(0x1668u), this->record(0x166Cu), 3u, 0.0f, b);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 3:
                {
                    this->walkOn(0x2178C0u, 0x2178C8u, 0x2178D8u, 0x2178ECu, 0x2178F8u);
                    if ((static_cast<uint32_t>(this->seqFlags()) & 0x3u) == 0u)
                        return;
                    if (this->u8(0x1864u) != 0u)
                        return;
                    this->u8(0x1864u) = uint8_t{1};
                    const uint32_t first = this->call(C::func_00026AA30, 0x217928u, {this->s(), word(0x365u)});
                    if (first != 0u)
                        this->call(C::func_0026B240, 0x217940u, {this->s(), word(first), word(0x365u), word(0xAu)});
                    const uint32_t second = this->call(C::func_00026AA30, 0x21794Cu, {this->s(), word(0x365u)});
                    if (second != 0u)
                        this->call(C::func_0026B240, 0x217964u, {this->s(), word(second), word(0x365u), word(0x10u)});
                    return;
                }
                default:
                    return;
                }
            }
        };

        // ================================================================================================================
        // func_00216078: a hop. Step 0 / 1 turn toward Gene, 2 / 3 leap (vy = 0.1118, the y step vy x rate, vy -= rate x 0.0071;
        // the ground below is traced when vy is <= 0, the ceiling above when it is rising), 4 / 5 the landing, 6 / 7 the
        // fall (the same arc); the seq bits 1 and 2 (+0x3AC) each make a sound once (+0x5F8, +0x5FC are their latches)
        // ================================================================================================================
        template <class Env>
        struct S216078 : Step<Env, 0xB0u>
        {
            using B = Step<Env, 0xB0u>;
            using B::B;
            // the frame: the enemy's position twice (the trace's start and end), the trace's hit points
            static constexpr uint32_t kFrom = 0x30u, kTo = 0x40u, kHit = 0x50u, kHitUp = 0x60u;
            static constexpr float kLand = std::bit_cast<float>(0x3C23D70Au); // 0.01 above the ground counts as landed

            float posY() const { return this->template mem<float>(this->u32(0xF0u) + 4u); }
            void setPosY(float y) const { this->template mem<float>(this->u32(0xF0u) + 4u) = y; }

            // y += vy x rate; vy -= rate x gravity (stored as the arc's hook does) [fr]; returns the new vy
            float arc()
            {
                const float vy = this->f32(0x5C4u);
                const float rate = this->f32(0x5A8u);
                const float lift = fmul(vy, rate);
                this->setPosY(fadd(this->posY(), lift));
                const float rate2 = this->f32(0x5A8u);
                const float vy2 = this->f32(0x5C4u);
                const float next = fsub(vy2, fmul(rate2, kGravity));
                this->storeVy(next);
                return next;
            }

            // falling: a line from the position 0.5 above to 10 below; the ground within 0.01 of the enemy lands it (step 4)
            void groundCheck(uint32_t raChk, bool setFall)
            {
                const float ay = this->template local<float>(kFrom + 4u);
                if (setFall)
                    this->step() = uint8_t{6};
                this->template local<float>(kFrom + 4u) = fadd(ay, 0.5f);
                this->template local<float>(kTo + 4u) = fsub(this->posY(), 10.0f);
                const uint32_t hit = this->chkLine(raChk, this->spAt(kFrom), this->spAt(kTo), this->spAt(kHit), 2u, 1u);
                if (hit != 1u)
                    return;
                const float ground = this->template local<float>(kHit + 4u);
                const float top = fadd(ground, kLand);
                if (fle(this->posY(), top))
                {
                    this->setPosY(ground);
                    this->step() = uint8_t{4};
                }
            }
            // rising: a line from the position to 10 above; a ceiling within 1.5 stops the climb
            void ceilingCheck(uint32_t raChk)
            {
                this->setLocalVec(kHitUp, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<float>(kTo + 4u) = fadd(this->posY(), 10.0f);
                const uint32_t hit = this->chkLine(raChk, this->spAt(kFrom), this->spAt(kTo), this->spAt(kHitUp), 7u, 1u);
                if (hit != 1u)
                    return;
                const float ceiling = fsub(this->template local<float>(kHitUp + 4u), 1.5f);
                if (flt(ceiling, this->posY()))
                {
                    this->setPosY(ceiling);
                    this->f32(0x5C4u) = 0.0f;
                }
            }

            // the end of the moving steps: the null speeds, then the sounds the seq bits ask for
            void nullThenSounds(uint32_t raRotation, uint32_t raSpeed)
            {
                this->nullSpeeds(raRotation, raSpeed);
                sounds();
            }
            void sound(uint32_t bit, uint32_t latch, uint32_t raFind, uint32_t raSound, uint32_t arg)
            {
                if ((static_cast<uint32_t>(this->seqFlags()) & bit) == 0u)
                {
                    this->u32(latch) = 1u;
                    return;
                }
                if (this->u32(latch) == 0u)
                    return;
                this->u32(latch) = 0u;
                const uint32_t found = this->call(C::func_00026AA30, raFind, {this->s(), word(0x365u)});
                if (found != 0u)
                    this->call(C::func_0026B240, raSound, {this->s(), word(found), word(0x365u), word(arg)});
            }
            void sounds()
            {
                sound(1u, 0x5F8u, 0x2166D4u, 0x2166ECu, 0xAu);
                sound(2u, 0x5FCu, 0x216720u, 0x216738u, 0x10u);
            }

            void run()
            {
                const uint32_t pos = this->u32(0xF0u);
                this->storeVec(this->spAt(kFrom), this->loadVec(pos));
                this->storeVec(this->spAt(kTo), this->loadVec(pos));
                this->setLocalVec(kHit, 0.0f, 0.0f, 0.0f, 1.0f);
                this->orFlags(0x400u);
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                {
                    const uint32_t roll = this->irand(0x2160E4u);
                    this->u32(0x17D0u) = roll % 5u;
                    const uint32_t b = this->blend(0x216104u);
                    this->play(0x216130u, 0x161Cu, b);
                    this->u32(0x5F8u) = 0u;
                    this->u32(0x5FCu) = 0u;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    this->turnToGene(0x21614Cu, 0x21616Cu, kPi32);
                    if (this->moveMotion(0x216174u))
                        this->stepAdd1();
                    this->nullThenSounds(0x21643Cu, 0x216448u);
                    return;
                case 2:
                {
                    const uint32_t b = this->blend(0x216198u);
                    this->play(0x2161C4u, 0x1624u, b);
                    this->f32(0x5C8u) = 0.0f;
                    this->f32(0x5C4u) = kHopSpeed;
                    this->nextStepInto(); // [fr]
                    this->f32(0x5C0u) = 0.0f;
                }
                    [[fallthrough]];
                case 3:
                {
                    const float next = this->arc();
                    if (fle(next, 0.0f))
                        this->groundCheck(0x2162A4u, true);
                    else
                        this->ceilingCheck(0x216340u);
                    this->orFlags(0x10000u);
                    this->turnToGene(0x216394u, 0x2163B4u, kPi16);
                    this->u16(0x434u) = static_cast<uint16_t>(static_cast<uint32_t>(this->u16(0x434u)) | 8u);
                    this->moveMotion(0x2163C8u);
                    this->nullThenSounds(0x21643Cu, 0x216448u);
                    return;
                }
                case 4:
                {
                    const uint32_t b = this->blend(0x2163D8u);
                    this->play(0x216404u, 0x162Cu, b);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 5:
                    if (this->moveMotion(0x216418u))
                        this->recover(0x216428u);
                    this->nullThenSounds(0x21643Cu, 0x216448u);
                    return;
                case 6:
                {
                    const uint32_t b = this->blend(0x216458u);
                    const uint32_t first = this->record(0x1634u), second = this->record(0x1638u);
                    this->u32(0x5FCu) = 1u;
                    this->u32(0x5F8u) = 1u;
                    this->startMotion(0x216490u, first, second, 3u, 0.0f, b);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 7:
                    if (static_cast<uint32_t>(this->seqFlags()) & 0x10u)
                    {
                        this->arc();
                        const float vy = this->f32(0x5C4u); // the arc's own store is read back
                        if (fle(vy, 0.0f))
                            this->groundCheck(0x216574u, false);
                        else
                            this->ceilingCheck(0x216610u);
                    }
                    this->orFlags(0x10000u);
                    this->turnTo(0x216680u, this->self + 0x16A0u, kPi16);
                    this->u16(0x434u) = static_cast<uint16_t>(static_cast<uint32_t>(this->u16(0x434u)) | 8u);
                    this->moveMotion(0x216694u);
                    this->nullThenSounds(0x2166A0u, 0x2166ACu);
                    return;
                default:
                    sounds();
                    return;
                }
            }
        };


        // ================================================================================================================
        // func_00217980 (sub-step 18): the queue walk. Step 0 chooses the walk's goal (+0x5D0) and the first motion by the turn
        // between Gene and the goal; 1 turns toward Gene while it plays; 2 / 3 slide to the goal (home +0x5C0 is the way, scaled);
        // 4 / 5 the second motion and the turn; 6 / 7 the wait, its countdowns (+0x568, +0x56A) and what it then does
        // ================================================================================================================
        template <class Env>
        struct S217980 : Step<Env, 0x170u>
        {
            using B = Step<Env, 0x170u>;
            using B::B;
            // the frame: the rotation matrix (0x30), the goal in the making (0x70), a copy of Gene's offset (0x80), two vectors (0x90, 0xA0)
            static constexpr uint32_t kRot = 0x30u, kWork = 0x70u, kDiff = 0x80u, kA = 0x90u, kB = 0xA0u;
            static constexpr float kQuarter = std::bit_cast<float>(0x3F490FDBu);       // pi / 4
            static constexpr float kThreeQuarters = std::bit_cast<float>(0x4016CBE4u); // 3 pi / 4
            static constexpr uint32_t kPosB = 0x5D0u, kHome = 0x5C0u, kHome2 = 0x5E0u, kSpot = 0x1690u, kQueueSpot = 0x16A0u;

            float height = 0.0f; // f21: |Gene's y - the enemy's y|

            uint32_t at(uint32_t offset) const { return this->self + offset; }
            float yRate() const { return this->f32(0x5A8u); }

            // ---- step 0: the goal ----
            // a probe of the sidestep: the frame's start point (A, 0.5 above the enemy) to a point (x, 0, z) in the enemy's frame
            // (turned by the matrix, put at the enemy's place, 0.5 up). Returns ChkLine's.
            uint32_t probe(uint32_t raMatrix, uint32_t raChk, float x, float z)
            {
                this->template local<float>(kB) = x;
                this->template local<uint32_t>(kB + 4u) = 0u;
                this->template local<float>(kB + 8u) = z;
                this->call(C::sceVu0ApplyMatrix, raMatrix, {word(this->spAt(kB)), word(this->spAt(kRot)), word(this->spAt(kB))});
                const uint32_t pos = this->u32(0xF0u);
                this->addXyz(this->spAt(kB), pos);
                const float y = this->template local<float>(kB + 4u);
                this->template local<float>(kB + 4u) = fadd(y, 0.5f);
                return this->chkLine(raChk, this->spAt(kA), this->spAt(kB), 0u, 7u, 1u);
            }
            // the goal in the frame (kWork) to the world: the matrix, the enemy's place added, copied to posB
            void goalToWorld(uint32_t raMatrix)
            {
                this->call(C::sceVu0ApplyMatrix, raMatrix, {word(this->spAt(kWork)), word(this->spAt(kRot)), word(this->spAt(kWork))});
                const uint32_t pos = this->u32(0xF0u);
                this->addXyz(this->spAt(kWork), pos);
                this->copy3(this->at(kPosB), this->spAt(kWork));
            }
            void setWork(float x, float z)
            {
                this->template local<float>(kWork) = x;
                this->template local<uint32_t>(kWork + 4u) = 0u;
                this->template local<float>(kWork + 8u) = z;
            }

            // The enemy's own look at the sidestep: the turn toward the spot (+0x1690) gives a matrix; three probes (straight 4 ahead,
            // then 4 to the left, then to the right) say which side is free, and the goal goes 5 / 7 that way.
            void sidestep(float &startFrame)
            {
                this->setLocalVec(kA, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t pos = this->u32(0xF0u);
                this->copy3(this->spAt(kA), pos);
                const float ay = this->template local<float>(kA + 4u);
                this->template local<float>(kA + 4u) = fadd(ay, 0.5f);
                uint32_t found = 0u;
                if (probe(0x217B18u, 0x217B78u, 0.0f, -4.0f) == 1u)
                {
                    found = 1u;
                    if (probe(0x217BA8u, 0x217C00u, -4.0f, -2.0f) == 1u)
                    {
                        found = 2u;
                        if (probe(0x217C34u, 0x217C8Cu, 4.0f, -2.0f) == 1u)
                            found = 3u;
                    }
                }
                switch (found)
                {
                case 0:
                {
                    const float r = this->callF(C::frand_31D020, 0x217CC4u, {}, {});
                    setWork(fadd(r, r), -7.0f);
                    break;
                }
                case 1:
                    setWork(-5.0f, -7.0f);
                    this->u8(0x2F7u) = uint8_t{2};
                    break;
                case 2:
                    setWork(5.0f, -7.0f);
                    this->u8(0x2F7u) = uint8_t{3};
                    break;
                default:
                    setWork(0.0f, 7.0f);
                    this->u8(0x2F7u) = uint8_t{0};
                    break;
                }
                goalToWorld(0x217D40u);
                this->f32(0x54Cu) = 10.0f;
                startFrame = 2.0f;
            }

            // Away from the wall point: the goal is a spread beside or behind it, by the side Gene's on (the turn from the wall point to the
            // enemy's facing) and the distance (a random spread under 100)
            void spread()
            {
                const uint32_t gene = this->player(0x217D98u);
                const float geneYaw = this->template mem<float>(gene + 0x104u);
                const float yaw = this->facing(geneYaw); // km_em_facing_s1
                const uint32_t own = this->u32(0xF0u);
                const float turn = this->callF(C::Turn_dest, 0x217DACu, {word(this->at(kSpot)), word(own)}, {yaw, kPi});
                const float dist = this->em().playerDist();
                float x;
                if (flt(turn, 0.0f))
                {
                    if (flt(dist, 100.0f))
                    {
                        const float r = this->callF(C::frand_31D000, 0x217DE8u, {}, {});
                        x = fadd(fmul(r, -0.5f), -1.0f);
                    }
                    else
                    {
                        const float r = this->callF(C::frand_31D000, 0x217E0Cu, {}, {});
                        x = fadd(-r, -1.5f);
                    }
                    this->u8(0x2F7u) = uint8_t{2};
                }
                else
                {
                    if (flt(dist, 100.0f))
                    {
                        const float r = this->callF(C::frand_31D000, 0x217E58u, {}, {});
                        x = fadd(fmul(r, 0.5f), 1.0f);
                    }
                    else
                    {
                        const float r = this->callF(C::frand_31D000, 0x217E78u, {}, {});
                        x = fadd(r, 1.5f);
                    }
                    this->u8(0x2F7u) = uint8_t{3};
                }
                setWork(x, 6.0f);
                goalToWorld(0x217EB4u);
            }

            // returns the flag the step 0's tail stores in +0x568 (0, or 1 when the goal is by Gene's matrix)
            uint32_t goalNear(float &startFrame)
            {
                const float yaw = this->f32(0x104u);
                const uint32_t own = this->u32(0xF0u);
                const float turn = this->callF(C::Turn_dest, 0x217A88u, {word(own), word(this->at(kSpot))}, {yaw, kPi});
                const float adjusted = this->callF(C::Adjust_theta, 0x217A90u, {}, {fadd(yaw, turn)});
                this->call(C::MtxInitRotY, 0x217A9Cu, {word(this->spAt(kRot))}, {adjusted});
                if (static_cast<uint32_t>(this->u8(0x2F7u)) == 1u)
                {
                    sidestep(startFrame);
                    this->copy3(this->at(kHome2), this->at(kSpot));
                    return 0u;
                }
                spread();
                uint32_t flag = 0u;
                bool toQueueSpot = true;
                if (!flt(this->em().playerDist(), 49.0f))
                {
                    const uint32_t r = this->irand(0x217F14u);
                    toQueueSpot = (r & 1u) != 0u;
                }
                if (toQueueSpot)
                {
                    this->copy3(this->at(kPosB), this->at(kQueueSpot));
                    const uint32_t r = this->irand(0x217F50u);
                    if ((r & 3u) != 0u)
                        this->u8(0x2F7u) = uint8_t{0};
                    else
                    {
                        setWork(0.0f, -2.0f);
                        const uint32_t gene = this->player(0x217F74u);
                        this->call(C::sceVu0ApplyMatrix, 0x217F84u, {word(this->spAt(kWork)), word(gene + 0x80u), word(this->spAt(kWork))});
                        this->copy3(this->at(kPosB), this->spAt(kWork));
                        flag = 1u;
                        this->u8(0x2F7u) = uint8_t{0};
                    }
                }
                this->copy3(this->at(kHome2), this->at(kSpot));
                return flag;
            }
            // not near enough for a goal of its own: the queue spot is the goal
            void goalQueueSpot()
            {
                this->copy3(this->at(kPosB), this->at(kQueueSpot));
                this->copy3(this->at(kHome2), this->at(kQueueSpot));
            }

            void step0()
            {
                float startFrame = 0.0f; // f23: the first motion starts at 2.0 after a sidestep
                uint32_t flag = 0u;
                if ((static_cast<uint32_t>(this->emFlags()) & 0x200000u) != 0u && flt(height, 1.0f))
                    flag = goalNear(startFrame);
                else
                    goalQueueSpot();
                // the way to the goal (home), its yaw, and Gene's, and from them the first motion
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kB), this->at(kPosB), this->u32(0xF0u));
                this->storeVec(this->spAt(kA), this->loadVec(this->spAt(kB)));
                this->copy3(this->at(kHome), this->spAt(kA));
                const uint32_t flags = this->u32(0x250u);
                const float x = this->f32(kHome), z = this->f32(kHome + 8u);
                this->u16(0x568u) = static_cast<uint16_t>(flag);
                this->u32(0x250u) = flags & 0xFFFFFFEFu;
                this->f32(0x24Cu) = 1.0f;
                const float goalYaw = this->callF(C::capVu0Atan2, 0x218090u, {}, {x, z});
                const uint32_t gene = this->player(0x218098u);
                const uint32_t genePos = this->template mem<uint32_t>(gene + 0xF0u);
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kB), genePos, this->u32(0xF0u));
                this->storeVec(this->spAt(kA), this->loadVec(this->spAt(kB)));
                const float gx = this->template local<float>(kA), gy = this->template local<float>(kA + 4u), gz = this->template local<float>(kA + 8u);
                this->template local<float>(kDiff + 8u) = gz;
                this->template local<float>(kDiff + 4u) = gy;
                this->template local<float>(kDiff) = gx;
                const float geneYawFromHere = this->callF(C::capVu0Atan2, 0x2180E0u, {}, {gx, gz});
                const float turn = this->callF(C::Turn_dest_dir, 0x2180F8u, {}, {geneYawFromHere, goalYaw, kPi});
                const float size = this->magnitude(turn);
                uint32_t arg;
                if (flt(size, kQuarter))
                    arg = 0u;
                else if (flt(kThreeQuarters, size))
                    arg = 1u;
                else
                    arg = flt(turn, 0.0f) ? 2u : 3u;
                this->u8(0x2F7u) = static_cast<uint8_t>(arg);
                const uint32_t blendFrames = this->blend(0x218180u);
                const uint32_t kind = this->u8(0x2F7u);
                const uint32_t flag17C3 = this->u8(0x17C3u);
                uint32_t recA, recB;
                if (kind == 1u)
                    recA = 0x1BF8u, recB = 0x1BFCu;
                else if (kind == 2u)
                    recA = flag17C3 != 0u ? 0x1C18u : 0x1C08u, recB = recA + 4u;
                else if (kind == 3u)
                    recA = flag17C3 == 0u ? 0x1C18u : 0x1C08u, recB = recA + 4u;
                else
                    recA = 0x1BE8u, recB = 0x1BECu;
                this->startMotion(0x218224u, this->record(recA), this->record(recB), 2u, startFrame, blendFrames);
                const uint32_t base = this->call(fn::kSeBase, 0x218234u, {this->s()});
                this->sound(0x218260u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xAu))));
                this->nextStepInto(); // [fr]
            }

            // ---- steps 1 .. 7 ----
            void nullSpeedsSlow(uint32_t raRotation, uint32_t raSpeed) { this->nullSpeeds(raRotation, raSpeed, 1.0f, 0.75f); }

            // the turn toward Gene while the motion plays; the motion's end is the next step
            void step1()
            {
                this->turnToGene(0x218274u, 0x218294u, kPi8);
                if (this->moveMotion(0x21829Cu))
                    this->stepAdd1();
                nullSpeedsSlow(0x21888Cu, 0x21889Cu);
            }

            // The slide to the goal: the way (home) scaled to the distance (at most 10, or less 1 when +0x568 is set), then by a third
            void step2()
            {
                const uint32_t flags = this->u32(0x250u);
                this->u32(0x24Cu) = 0u;
                this->u32(0x250u) = flags | 0x10u;
                const uint32_t base = this->call(fn::kSeBase, 0x2182D0u, {this->s()});
                this->sound(0x2182FCu, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0x21u))));
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                this->subXyz(this->spAt(kB), this->at(kPosB), this->u32(0xF0u));
                this->storeVec(this->spAt(kA), this->loadVec(this->spAt(kB)));
                this->copy3(this->at(kHome), this->spAt(kA));
                this->u32(0x5C4u) = 0u;
                const float squared = this->callF(C::capVu0SqMagnitude, 0x218350u, {word(this->at(kHome))}, {});
                float reach = ps2FpuSqrt(this->ctx->fcr31, squared); // sqrt.s; the sqrtf call after it needs a NaN, which the EE has none
                if (static_cast<int16_t>(this->u16(0x568u)) == 0)
                {
                    if (flt(10.0f, reach))
                        reach = 10.0f;
                }
                else
                {
                    reach = fsub(reach, 1.0f);
                    if (flt(reach, 0.0f))
                        reach = 0.0f;
                }
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                const float length = this->callF(C::cVec_length, 0x2183DCu, {word(this->at(kHome))}, {});
                if (flt(0.0f, length))
                {
                    const float inverse = ps2FpuDivide(this->ctx->fcr31, 1.0f, length);
                    const float x = this->f32(kHome);
                    this->template local<float>(kB) = fmul(x, inverse);
                    const float y = this->f32(kHome + 4u);
                    this->template local<float>(kB + 4u) = fmul(y, inverse);
                    const float z = this->f32(kHome + 8u);
                    this->template local<float>(kB + 8u) = fmul(z, inverse);
                    this->template local<uint32_t>(kB + 12u) = this->u32(kHome + 12u);
                }
                this->storeVec(this->spAt(kA), this->loadVec(this->spAt(kB)));
                this->copy3(this->at(kHome), this->spAt(kA));
                this->scaleXyz(this->at(kHome), reach);
                this->f32(0x600u) = 3.0f;
                this->scaleXyz(this->at(kHome), std::bit_cast<float>(0x3EAAAAABu)); // a third
                this->nextStepInto(); // [fr]
            }

            // pos += home x rate; the snap turn toward Gene; the slide's timer (+0x600) runs out on the rate
            void step3()
            {
                const float rate = this->f32(0x5A8u);
                this->storeVec(this->spAt(kB), this->loadVec(this->at(kHome)));
                this->scaleXyz(this->spAt(kB), rate);
                this->storeVec(this->spAt(kA), this->loadVec(this->spAt(kB)));
                const uint32_t pos = this->u32(0xF0u);
                this->addXyz(pos, this->spAt(kA));
                const uint32_t gene = this->playerPos(0x2184F8u);
                this->call(C::SetTgtTurn, 0x218510u, {this->s(), word(gene)}, {kPi}); // a snap: the rate is not in it
                this->moveMotion(0x218518u);
                const float timer = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = timer;
                if (fle(timer, 0.0f))
                    this->stepAdd1();
            }

            // The second motion's records by the side (stepArg) and the flag +0x17C3, which a coin toss sets for the sides 0 and 1; the
            // blend frames of the sides 0 and 1 are the two blend calls' bits together
            void step4()
            {
                const uint32_t first = this->blend(0x218554u);
                const uint32_t arg = this->u8(0x2F7u);
                uint32_t blendFrames = first;
                uint32_t recA, recB;
                if (arg == 2u || arg == 3u)
                {
                    const uint32_t flag = this->u8(0x17C3u);
                    const bool other = arg == 2u ? flag == 0u : flag != 0u;
                    recA = other ? 0x1C10u : 0x1C20u;
                    recB = recA + 4u;
                }
                else if (arg == 1u)
                {
                    uint32_t keep = first;
                    if (this->em().emNo() != 0x221)
                    {
                        keep = 0u;
                        toss(0x2185F8u);
                    }
                    const uint32_t second = this->blend(0x218610u);
                    blendFrames = (keep | second) & 0xFFFFu;
                    recA = 0x1C00u, recB = 0x1C04u;
                }
                else
                {
                    uint32_t keep = first;
                    if (this->em().emNo() == 0x221)
                    {
                        const uint32_t flags = this->u32(0x16D0u);
                        this->u8(0x17C3u) = (flags & 0x10000000u) == 0u ? uint8_t{0} : uint8_t{1};
                    }
                    else
                    {
                        keep = 0u;
                        toss(0x218598u);
                    }
                    const uint32_t second = this->blend(0x2185C8u);
                    blendFrames = (keep | second) & 0xFFFFu;
                    recA = 0x1BF0u, recB = 0x1BF4u;
                }
                this->startMotion(0x218684u, this->record(recA), this->record(recB), 2u, 0.0f, blendFrames);
                this->nextStepInto(); // [fr]
            }
            // +0x17C3 = 1 on an even toss, else 0
            void toss(uint32_t ra)
            {
                const uint32_t r = this->irand(ra);
                this->u8(0x17C3u) = (r & 1u) == 0u ? uint8_t{1} : uint8_t{0};
            }

            // true when the enemy is at Gene's height (+0x16D0 bit 0x200000 and |dy| < 1): it turns toward him, else toward the queue spot
            bool beside() const { return (static_cast<uint32_t>(this->emFlags()) & 0x200000u) != 0u && flt(height, 1.0f); }
            // the blend factor +0x24C eases up by rate x 0.2 (flag 0x10 of +0x250 marks it running, off at 1.0)
            void easeBlend()
            {
                const float rate = this->f32(0x5A8u);
                const float add = fmul(rate, std::bit_cast<float>(0x3E4CCCCDu));
                const float now = this->f32(0x24Cu);
                const uint32_t flags = this->u32(0x250u);
                const float sum = fadd(now, add);
                const uint32_t on = flags | 0x10u;
                this->u32(0x250u) = on;
                this->f32(0x24Cu) = sum;
                if (flt(1.0f, sum))
                {
                    this->f32(0x24Cu) = 1.0f;
                    this->u32(0x250u) = on & 0xFFFFFFEFu;
                }
            }

            // The walk's turn and slide: the turn toward Gene or the queue spot, the blend, the motion's end; Gene's side and the walls
            // then decide the next step. Returns false when the step is over (the callers' end).
            void step5()
            {
                if (beside())
                {
                    const uint32_t gene = this->playerPos(0x2186C8u);
                    this->turnTo(0x2186E8u, gene, kPi8);
                }
                else
                    this->turnTo(0x21870Cu, this->at(kQueueSpot), kPi8);
                easeBlend();
                if (!this->moveMotion(0x218768u))
                {
                    nullSpeedsSlow(0x21888Cu, 0x21889Cu);
                    return;
                }
                if (this->call(C::cEm00_wallJump, 0x218778u, {this->s()}) != 0u)
                    return;
                if (this->call(C::cEm00_jumpPointJump, 0x218788u, {this->s()}) != 0u)
                    return;
                const float turn = this->turnFromGene(0x218798u, 0x2187A0u, 0x2187BCu);
                const float size = this->magnitude(turn);
                if (flt(this->em().playerDist(), 6.25f) && flt(height, std::bit_cast<float>(0x3DCCCCCDu)))
                {
                    if (this->call(C::func_00270D00, 0x21881Cu, {this->s()}) != 0u && flt(kThreeQuarters, size))
                    {
                        this->u8(0x2F4u) = uint8_t{0};
                        this->u8(0x2F6u) = uint8_t{0};
                        this->u8(0x2F7u) = uint8_t{0};
                        this->u8(0x2F5u) = uint8_t{0x4B};
                        this->nullSpeeds(0x218860u, 0x21886Cu);
                        return;
                    }
                }
                this->step() = uint8_t{6};
                nullSpeedsSlow(0x21888Cu, 0x21889Cu);
            }

            // the wait's motion and the countdown +0x568 by the game level (a longer wait on the lower levels), shorter again when near
            void step6()
            {
                static constexpr uint16_t kWait[5] = {0x2D, 0x23, 0xA, 0xA, 5}; // level 1 .. 5 (others 0x2D)
                static constexpr uint16_t kNear[5] = {0xF, 0xA, 5, 5, 0};       // (others 0xF)
                const uint32_t blendFrames = this->blend(0x2188B0u);
                this->startMotion(0x2188E0u, this->record(0x1BC0u), this->record(0x1BC4u), 0xAu, 0.0f, blendFrames);
                uint32_t index = this->level(0x2188E8u) - 1u;
                this->u16(0x568u) = index < 5u ? kWait[index] : uint16_t{0x2D};
                const uint32_t toss = this->irand(0x21893Cu);
                if ((toss & 1u) != 0u)
                    this->u16(0x568u) = uint16_t{0x1E};
                if (flt(this->em().playerDist(), 4.0f))
                {
                    index = this->level(0x218974u) - 1u;
                    this->u16(0x568u) = index < 5u ? kNear[index] : uint16_t{0xF};
                }
                this->u16(0x56Au) = uint16_t{0};
                this->nextStepInto(); // [fr]
            }

            // the wait: turn, the countdown +0x568 [fr] (counts once a 30 FPS frame), then +0x56A while Gene is within 25; at its end the
            // enemy attacks, closes in or goes back to the queue
            void step7()
            {
                if (beside())
                {
                    const uint32_t gene = this->playerPos(0x218A0Cu);
                    this->turnTo(0x218A2Cu, gene, kPi16);
                }
                else
                    this->turnTo(0x218A50u, this->at(kQueueSpot), kPi16);
                this->moveMotion(0x218A60u);
                this->nullSpeeds(0x218A6Cu, 0x218A78u);
                if (this->call(C::cEm00_wallJump, 0x218A80u, {this->s()}) != 0u)
                    return;
                if (this->call(C::cEm00_jumpPointJump, 0x218A90u, {this->s()}) != 0u)
                    return;
                easeBlend();
                const uint32_t left = this->u16(0x568u);
                const uint32_t counted = this->held() ? left : left - 1u; // [fr] km_fps60_countdown_self
                this->u16(0x568u) = static_cast<uint16_t>(counted);
                if (static_cast<int16_t>(static_cast<uint16_t>(counted)) > 0)
                    return;
                if (this->call(C::func_00262AA8, 0x218B00u, {this->s()}) != 0u)
                    return;
                const float dist = this->em().playerDist();
                if (flt(dist, 25.0f))
                {
                    const int32_t pending = this->guardLoad(static_cast<int16_t>(this->u16(0x56Au)), 1, 0x56Au); // [fr] cd_guard_s1_56a
                    if (pending != 0)
                    {
                        this->countDown(this->u16(0x56Au)); // [fr] km_fps60_countdown
                        return;
                    }
                }
                const uint32_t arg = this->u8(0x2F7u);
                if (arg != 1u)
                {
                    this->recover(0x218C08u);
                    return;
                }
                if (flt(dist, 100.0f))
                {
                    const uint32_t r = this->irand(0x218B74u);
                    if ((r & 1u) != 0u && this->template mem<uint8_t>(0x5CB010u) == 0u && !flt(this->stateRate(), 1.0f))
                    {
                        this->u8(0x2F7u) = uint8_t{1};
                        this->leaveTo(0x12u);
                        return;
                    }
                }
                if (flt(49.0f, this->em().playerDist()))
                {
                    const uint32_t r = this->irand(0x218BE0u);
                    if ((r & 1u) != 0u)
                    {
                        this->u8(0x2F7u) = uint8_t{0};
                        this->leaveTo(0x6Bu);
                        return;
                    }
                }
                this->recover(0x218C08u);
            }
            // mode 0, the phase, step 0
            void leaveTo(uint32_t phase)
            {
                this->u8(0x2F5u) = static_cast<uint8_t>(phase);
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
            }

            void run()
            {
                this->setLocalVec(kWork, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kDiff, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t gene = this->playerPos(0x2179D0u);
                const uint32_t own = this->u32(0xF0u);
                const float dy = fsub(this->template mem<float>(gene + 4u), this->template mem<float>(own + 4u));
                height = this->magnitude(dy);
                this->orFlags(0x8000400u);
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    step0();
                    [[fallthrough]];
                case 1:
                    step1();
                    return;
                case 2:
                    step2();
                    [[fallthrough]];
                case 3:
                    step3();
                    return;
                case 4:
                    step4();
                    [[fallthrough]];
                case 5:
                    step5();
                    return;
                case 6:
                    step6();
                    [[fallthrough]];
                case 7:
                    step7();
                    return;
                default:
                    return;
                }
            }
        };

        // ================================================================================================================
        // func_00218C48: the queue walk of the enemy kinds that stand in Gene's way. Step 0 / 1 pick the first motion and turn
        // toward the queue spot, 2 / 3 turn toward Gene, 4 / 5 slide to the goal, 6 / 7 the second motion, 8 / 9 the wait,
        // 10 / 11 the turn toward Gene again. Every step but 11 runs on into the tail: the goal reached or the timer out
        // (+0x16C0) sends the enemy on to its next phase by the mode (+0x16C4).
        // ================================================================================================================
        // The motion's pair of records by the enemy kind: how the pack's table is read
        //   A  the records at a, b; at the mode 0xE the second is the one at c
        //   B  the records at a, b
        //   S  as A, with the records (0x114, 0x118) or (0x660, 0x664) by the step argument
        //   Q  the records at a, b, and the sound of the object at +0x744 (c: its second argument)
        //   N  the records at a, b after a sound of the kind's base
        struct Pick
        {
            char kind;
            uint16_t a, b, c;
        };
        struct PickTable
        {
            const Pick *picks;
            const uint8_t *at; // by the kind (+0x564) - 0x202
            uint8_t fallback;  // past the table
        };
        constexpr Pick kPickA[] = {
            {'S', 0x0u, 0x0u, 0x0u},
            {'A', 0xC0u, 0xC4u, 0xC8u},
            {'A', 0x1578u, 0x157Cu, 0x1580u},
            {'A', 0x3430u, 0x3434u, 0x3438u},
            {'A', 0x840u, 0x844u, 0x848u},
            {'A', 0x1EC4u, 0x1EC8u, 0x1ECCu},
            {'B', 0xD10u, 0xD14u, 0x0u},
            {'B', 0xD38u, 0xD3Cu, 0x0u},
            {'B', 0x2454u, 0x2458u, 0x0u},
            {'A', 0x660u, 0x664u, 0x668u},
            {'A', 0x10C0u, 0x10C4u, 0x10C8u},
            {'N', 0x1BD0u, 0x1BD4u, 0x0u},
            {'B', 0x2D54u, 0x2D58u, 0x0u},
            {'B', 0x3CA0u, 0x3CA4u, 0x0u},
            {'B', 0xC0u, 0xC8u, 0x0u},
            {'B', 0x3A18u, 0x3A1Cu, 0x0u},
            {'B', 0x35E4u, 0x35E8u, 0x0u},
            {'A', 0x1908u, 0x190Cu, 0x1910u},
            {'B', 0x25ECu, 0x25F0u, 0x0u},
            {'B', 0x3050u, 0x3054u, 0x0u},
            {'B', 0x3274u, 0x3278u, 0x0u},
            {'Q', 0x3734u, 0x3738u, 0x4u},
            {'B', 0x2154u, 0x2158u, 0x0u},
            {'B', 0x228Cu, 0x2290u, 0x0u},
            {'A', 0x1FC8u, 0x1FCCu, 0x1FD0u},
        };
        constexpr uint8_t kPickAAt[0x7D] = {
            0, 0, 1, 2, 2, 2, 2, 3, 4, 4, 5, 4, 4, 6, 7, 8, 1, 9, 1, 1, 0, 9, 4, 1, 10,
            10, 10, 10, 10, 3, 11, 11, 11, 12, 2, 13, 7, 14, 14, 9, 9, 14, 10, 10, 10, 10, 1, 1, 1, 1,
            1, 1, 1, 1, 1, 1, 14, 1, 1, 1, 1, 1, 1, 15, 16, 16, 16, 4, 4, 4, 10, 10, 14, 9, 10,
            13, 10, 5, 17, 17, 10, 1, 1, 1, 18, 1, 1, 1, 10, 1, 1, 1, 1, 1, 19, 1, 1, 1, 20, 21,
            1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 22, 22, 22, 22, 22, 23, 23, 1, 24, 24, 1, 1, 1, 1, 18,
        };
        constexpr uint8_t kPickADefault = 1;
        constexpr Pick kPickB[] = {
            {'B', 0x650u, 0x654u, 0x0u},
            {'B', 0xB0u, 0xB4u, 0x0u},
            {'B', 0x1568u, 0x156Cu, 0x0u},
            {'B', 0x3420u, 0x3424u, 0x0u},
            {'B', 0x830u, 0x834u, 0x0u},
            {'B', 0x1EB4u, 0x1EB8u, 0x0u},
            {'B', 0xD00u, 0xD04u, 0x0u},
            {'B', 0x10B0u, 0x10B4u, 0x0u},
            {'N', 0x1BC8u, 0x1BCCu, 0x0u},
            {'B', 0x2D48u, 0x2D4Cu, 0x0u},
            {'B', 0x3C90u, 0x3C94u, 0x0u},
            {'B', 0x3A08u, 0x3A0Cu, 0x0u},
            {'B', 0x35D4u, 0x35D8u, 0x0u},
            {'B', 0x18F8u, 0x18FCu, 0x0u},
            {'B', 0x25DCu, 0x25E0u, 0x0u},
            {'B', 0x3040u, 0x3044u, 0x0u},
            {'B', 0x3274u, 0x3278u, 0x0u},
            {'Q', 0x3734u, 0x3738u, 0x4u},
            {'B', 0x227Cu, 0x2280u, 0x0u},
            {'B', 0x1FB8u, 0x1FBCu, 0x0u},
        };
        constexpr uint8_t kPickBAt[0x7D] = {
            0, 0, 1, 2, 2, 2, 2, 3, 4, 4, 5, 4, 4, 6, 6, 6, 1, 0, 7, 7, 0, 0, 4, 1, 7,
            7, 7, 7, 7, 3, 8, 8, 8, 9, 2, 10, 6, 1, 1, 0, 0, 1, 7, 7, 7, 7, 1, 1, 1, 1,
            1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 11, 12, 12, 12, 4, 4, 4, 7, 7, 1, 0, 7,
            10, 7, 5, 13, 13, 7, 1, 1, 1, 14, 1, 1, 1, 7, 1, 1, 1, 1, 1, 15, 1, 1, 1, 16, 17,
            1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 6, 6, 6, 6, 6, 18, 18, 1, 19, 19, 1, 1, 1, 1, 14,
        };
        constexpr uint8_t kPickBDefault = 1;
        constexpr Pick kPickC[] = {
            {'B', 0x114u, 0x118u, 0x0u},
            {'B', 0x1578u, 0x157Cu, 0x0u},
            {'B', 0x3430u, 0x3434u, 0x0u},
            {'B', 0x840u, 0x844u, 0x0u},
            {'B', 0x1EC4u, 0x1EC8u, 0x0u},
            {'B', 0xD10u, 0xD14u, 0x0u},
            {'B', 0xD38u, 0xD3Cu, 0x0u},
            {'B', 0x2454u, 0x2458u, 0x0u},
            {'B', 0x10C0u, 0x10C4u, 0x0u},
            {'N', 0x1BD0u, 0x1BD4u, 0x0u},
            {'B', 0x2D54u, 0x2D58u, 0x0u},
            {'B', 0x3CA0u, 0x3CA4u, 0x0u},
            {'B', 0x3A18u, 0x3A1Cu, 0x0u},
            {'B', 0x35E4u, 0x35E8u, 0x0u},
            {'B', 0x1908u, 0x190Cu, 0x0u},
            {'B', 0xC0u, 0xC4u, 0x0u},
            {'B', 0x3050u, 0x3054u, 0x0u},
            {'B', 0x3274u, 0x3278u, 0x0u},
            {'Q', 0x3734u, 0x3738u, 0x4u},
            {'B', 0x2154u, 0x2158u, 0x0u},
            {'B', 0x228Cu, 0x2290u, 0x0u},
            {'B', 0x1FC8u, 0x1FCCu, 0x0u},
        };
        constexpr uint8_t kPickCAt[0x7D] = {
            0, 0, 0, 1, 1, 1, 1, 2, 3, 3, 4, 3, 3, 5, 6, 7, 0, 0, 0, 0, 0, 0, 3, 0, 8,
            8, 8, 8, 8, 2, 9, 9, 9, 10, 1, 11, 6, 0, 0, 0, 0, 0, 8, 8, 8, 8, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 13, 13, 13, 3, 3, 3, 8, 8, 0, 0, 8,
            11, 8, 4, 14, 14, 8, 0, 0, 0, 15, 0, 0, 0, 8, 0, 0, 0, 0, 0, 16, 0, 0, 0, 17, 18,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 19, 19, 19, 19, 19, 20, 20, 0, 21, 21, 0, 0, 0, 0, 15,
        };
        constexpr uint8_t kPickCDefault = 0;
        constexpr Pick kPickD[] = {
            {'B', 0x648u, 0x64Cu, 0x0u},
            {'B', 0x98u, 0x9Cu, 0x0u},
            {'B', 0x1560u, 0x1564u, 0x0u},
            {'B', 0x3418u, 0x341Cu, 0x0u},
            {'B', 0x828u, 0x82Cu, 0x0u},
            {'B', 0x1EACu, 0x1EB0u, 0x0u},
            {'B', 0xCF8u, 0xCFCu, 0x0u},
            {'B', 0x244Cu, 0x2450u, 0x0u},
            {'B', 0x10A8u, 0x10ACu, 0x0u},
            {'B', 0x1BC0u, 0x1BC4u, 0x0u},
            {'B', 0x2D38u, 0x2D3Cu, 0x0u},
            {'B', 0x3C88u, 0x3C8Cu, 0x0u},
            {'B', 0x3A00u, 0x3A04u, 0x0u},
            {'B', 0x35CCu, 0x35D0u, 0x0u},
            {'B', 0x18F0u, 0x18F4u, 0x0u},
            {'B', 0x24ECu, 0x24F0u, 0x0u},
            {'B', 0x25ACu, 0x25B0u, 0x0u},
            {'B', 0x3038u, 0x303Cu, 0x0u},
            {'B', 0x326Cu, 0x3270u, 0x0u},
            {'Q', 0x3724u, 0x3728u, 0x0u},
            {'B', 0x2274u, 0x2278u, 0x0u},
            {'B', 0x1FB0u, 0x1FB4u, 0x0u},
        };
        constexpr uint8_t kPickDAt[0x7D] = {
            0, 0, 1, 2, 2, 2, 2, 3, 4, 4, 5, 4, 4, 6, 6, 7, 1, 0, 8, 8, 0, 0, 4, 1, 8,
            8, 8, 8, 8, 3, 9, 9, 9, 10, 2, 11, 6, 1, 1, 0, 0, 1, 8, 8, 8, 8, 1, 1, 1, 1,
            1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 12, 13, 13, 13, 4, 4, 4, 8, 8, 1, 0, 8,
            11, 8, 5, 14, 14, 15, 1, 1, 1, 16, 1, 1, 1, 8, 1, 1, 1, 1, 1, 17, 1, 1, 1, 18, 19,
            1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 6, 6, 6, 6, 6, 20, 20, 1, 21, 21, 1, 1, 1, 1, 16,
        };
        constexpr uint8_t kPickDDefault = 1;
        constexpr PickTable kTableA{kPickA, kPickAAt, kPickADefault}; // the first motion, the modes but 1, 3, 5, 7
        constexpr PickTable kTableB{kPickB, kPickBAt, kPickBDefault}; // the modes 1, 3, 5
        constexpr PickTable kTableC{kPickC, kPickCAt, kPickCDefault}; // the mode 7
        constexpr PickTable kTableD{kPickD, kPickDAt, kPickDDefault}; // the step 10's
        constexpr float kHalfPi = std::bit_cast<float>(0x3FC90FDBu);
        constexpr float kFifth = std::bit_cast<float>(0x3E4CCCCDu);
        constexpr float kThird = std::bit_cast<float>(0x3EAAAAABu);

        template <class Env>
        struct S218C48 : Step<Env, 0xB0u>
        {
            using B = Step<Env, 0xB0u>;
            using B::B;
            // the frame's vectors: the way (0x30), a copy of it (0x40); the ChkLine's stack words at 0 .. 0x20
            static constexpr uint32_t kA = 0x30u, kB = 0x40u;
            struct Pair
            {
                uint32_t first, second;
            };

            uint32_t at(uint32_t offset) const { return this->self + offset; }

            // ---- the motions' records ----
            Pair resolve(const Pick &p)
            {
                switch (p.kind)
                {
                case 'S':
                {
                    const bool second = this->u8(0x2F7u) != 0u;
                    Pair r{this->record(second ? 0x114u : 0x660u), this->record(second ? 0x118u : 0x664u)};
                    if (this->u32(0x16C4u) == 0xEu)
                        r.second = this->record(0x668u);
                    return r;
                }
                case 'A':
                {
                    Pair r{this->record(p.a), this->record(p.b)};
                    if (this->u32(0x16C4u) == 0xEu)
                        r.second = this->record(p.c);
                    return r;
                }
                case 'Q':
                {
                    const uint32_t link = this->u32(0x744u);
                    const Pair r{this->record(p.a), this->record(p.b)};
                    if (link != 0u)
                        this->call(0x27EA50u, p.c == 4u ? 0x219270u : 0x219CECu, {word(link), word(p.c)});
                    return r;
                }
                case 'N':
                {
                    const bool low = p.a == 0x1BC8u;
                    const uint32_t base = this->call(fn::kSeBase, low ? 0x219100u : 0x2192F8u, {this->s()});
                    this->sound(low ? 0x21912Cu : 0x219324u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0xAu))));
                    return {this->record(p.a), this->record(p.b)};
                }
                default:
                    return {this->record(p.a), this->record(p.b)};
                }
            }
            static const Pick &lookup(const PickTable &table, uint32_t kind)
            {
                const uint32_t i = kind - 0x202u;
                return table.picks[i < 0x7Du ? table.at[i] : table.fallback];
            }

            // ---- the way home: (the goal at +0x5D0) - (the position), through the frame's two vectors, into +0x5C0 ----
            void homeToGoal()
            {
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t own = this->u32(0xF0u);
                this->subXyz(this->spAt(kB), at(0x5D0u), own);
                this->storeVec(this->spAt(kA), this->loadVec(this->spAt(kB)));
                this->copy3(at(0x5C0u), this->spAt(kA));
            }
            // the speed lines' (+0x24C) ease: + rate / 5 to 1, the flag +0x250 bit 0x10 set while it is under
            void ease()
            {
                const float rate = this->f32(0x5A8u);
                const float cur = this->f32(0x24Cu);
                const float term = fmul(rate, kFifth);
                const uint32_t flags = this->u32(0x250u);
                const uint32_t with = flags | 0x10u;
                const float next = fadd(cur, term);
                this->u32(0x250u) = with;
                this->f32(0x24Cu) = next;
                if (flt(1.0f, next))
                {
                    this->f32(0x24Cu) = 1.0f;
                    this->u32(0x250u) = with & ~0x10u;
                }
            }
            // the countdown +0x568 [fr] (once a 30 FPS frame): its value as a signed short
            int16_t countdown()
            {
                const uint32_t left = this->u16(0x568u);
                const uint32_t counted = this->held() ? left : left - 1u; // km_fps60_countdown_self
                this->u16(0x568u) = static_cast<uint16_t>(counted);
                return static_cast<int16_t>(static_cast<uint16_t>(counted));
            }
            void clearStep()
            {
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
            }
            void leaveRecover()
            {
                const uint32_t v = this->u32(0x16D4u);
                this->u32(0x16D4u) = v | 1u;
                this->recover(0x219F34u);
            }
            // phase 0x13, step 0xA (the step argument kept)
            void leaveWait()
            {
                const uint32_t arg = this->u8(0x2F7u);
                this->u8(0x2F5u) = uint8_t{0x13};
                this->u8(0x2F7u) = static_cast<uint8_t>(arg);
                this->u8(0x2F6u) = uint8_t{0xA};
                this->u8(0x2F4u) = uint8_t{0};
            }
            // phase 1, the flag 0x20000000 cleared
            void leaveFlee()
            {
                const uint32_t v = this->u32(0x16D0u) & 0xDFFFFFFFu;
                this->u32(0x16D0u) = v;
                this->u8(0x1650u) = uint8_t{4};
                this->u8(0x2F5u) = uint8_t{1};
                this->u8(0x2F7u) = uint8_t{0};
                clearStep();
            }

            // ---- steps ----
            void step0()
            {
                const uint32_t b = this->blend(0x218CD8u);
                const uint32_t mode = this->u32(0x16C4u);
                const PickTable &table = (mode == 1u || mode == 3u || mode == 5u) ? kTableB : mode == 7u ? kTableC : kTableA;
                const uint32_t kind = static_cast<uint32_t>(this->em().emNo());
                Pair pair = resolve(lookup(table, kind));
                const uint32_t held = this->u32(0x6EC);
                if (held != 0u)
                {
                    const uint32_t id = this->template mem<uint16_t>(held + 0x2FEu);
                    pair = {this->record(0x4B8u), this->record(0x4BCu)};
                    if (id == 0x3B7u)
                        pair = {this->record(0x4F4u), this->record(0x4F8u)};
                }
                this->startMotion(0x2193B8u, pair.first, pair.second, 0xAu, 0.0f, b);
                this->u32(0x5F0u) = 0x5Au;
                this->nextStepInto(); // [fr]
            }
            // the turn toward the queue spot (+0x16A0; the leader's, +0x16B0, in the mode 0xC); a wide one restarts the phase
            void step1()
            {
                const bool lead = this->u32(0x16C4u) == 0xCu;
                const uint32_t own = this->u32(0xF0u);
                const uint32_t target = at(lead ? 0x16B0u : 0x16A0u);
                const float yaw = this->f32(0x104u);
                const float turn = this->magnitude(this->callF(C::Turn_dest, 0x2193FCu, {word(own), word(target)}, {yaw, kPi}));
                if (flt(kHalfPi, turn))
                {
                    const uint32_t flags = this->u32(0x16D4u);
                    this->u8(0x2F5u) = uint8_t{8};
                    this->u8(0x2F7u) = uint8_t{1};
                    this->u32(0x16D4u) = flags | 1u;
                    this->u8(0x2F4u) = uint8_t{0};
                    this->u8(0x2F6u) = uint8_t{0};
                }
                else if (this->u32(0x16C4u) == 0xCu)
                    this->turnTo(0x219488u, at(0x16B0u), kPi8);
                else
                    this->turnTo(0x2194ACu, at(0x16A0u), kPi8);
                this->moveMotion(0x2194BCu);
                this->nullSpeeds(0x2199C4u, 0x2199D0u);
                tail();
            }
            void step2()
            {
                this->copy3(at(0x5D0u), at(0x16A0u));
                this->copy3(at(0x5E0u), at(0x16A0u));
                homeToGoal();
                const uint32_t flags = this->u32(0x250u);
                this->f32(0x24Cu) = 1.0f;
                this->u32(0x250u) = flags & ~0x10u;
                const uint32_t b = this->blend(0x21957Cu);
                this->startMotion(0x2195A8u, this->record(0x1BE8u), this->record(0x1BECu), 2u, 0.0f, b);
                this->nextStepInto(); // [fr]
            }
            void step3()
            {
                this->orFlags(0x8000000u);
                this->turnToGene(0x2195C8u, 0x2195E8u, kPi8);
                if (this->moveMotion(0x2195F0u))
                    this->stepAdd1();
                this->nullSpeeds(0x2199C4u, 0x2199D0u);
                tail();
            }
            // the slide's way: toward the goal, a third of the distance (at most 10) a step
            void step4()
            {
                const uint32_t flags = this->u32(0x250u);
                this->u32(0x24Cu) = 0u;
                this->u32(0x250u) = flags | 0x10u;
                const uint32_t base = this->call(fn::kSeBase, 0x219634u, {this->s()});
                this->sound(0x219660u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + 0x21u))));
                homeToGoal();
                this->u32(0x5C4u) = 0u;
                const float squared = this->callF(C::capVu0SqMagnitude, 0x2196B8u, {word(at(0x5C0u))}, {});
                float reach = ps2FpuSqrt(this->ctx->fcr31, squared); // sqrt.s; the sqrtf call after it needs a NaN, which the EE has none
                if (flt(10.0f, reach))
                    reach = 10.0f;
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                const float length = this->callF(C::cVec_length, 0x219708u, {word(at(0x5C0u))}, {});
                if (flt(0.0f, length))
                {
                    const float inverse = ps2FpuDivide(this->ctx->fcr31, 1.0f, length);
                    const float x = this->f32(0x5C0u);
                    this->template local<float>(kB) = fmul(x, inverse);
                    const float y = this->f32(0x5C4u);
                    this->template local<float>(kB + 4u) = fmul(y, inverse);
                    const float z = this->f32(0x5C8u);
                    this->template local<float>(kB + 8u) = fmul(z, inverse);
                    this->template local<uint32_t>(kB + 12u) = this->u32(0x5CCu);
                }
                this->storeVec(this->spAt(kA), this->loadVec(this->spAt(kB)));
                this->copy3(at(0x5C0u), this->spAt(kA));
                this->scaleXyz(at(0x5C0u), reach);
                this->f32(0x600u) = 3.0f;
                this->scaleXyz(at(0x5C0u), kThird);
                this->nextStepInto(); // [fr]
            }
            // pos += way x rate, a turn toward Gene; the timer (+0x600) runs out on the rate
            void step5()
            {
                this->orFlags(0x8000000u);
                this->turnToGene(0x2197E8u, 0x219808u, kPi8);
                this->moveMotion(0x219810u);
                const float rate = this->f32(0x5A8u);
                this->storeVec(this->spAt(kB), this->loadVec(at(0x5C0u)));
                this->scaleXyz(this->spAt(kB), rate);
                this->storeVec(this->spAt(kA), this->loadVec(this->spAt(kB)));
                const uint32_t pos = this->u32(0xF0u);
                this->addXyz(pos, this->spAt(kA));
                const float timer = fsub(this->f32(0x600u), this->f32(0x5A8u));
                this->f32(0x600u) = timer;
                if (fle(timer, 0.0f))
                    this->stepAdd1();
                tail();
            }
            // the second motion; the flag +0x17C3 by a coin toss, except for the kind 0x221
            void step6()
            {
                uint32_t b = this->blend(0x219890u);
                if (this->em().emNo() != 0x221)
                {
                    const uint32_t r = this->irand(0x2198A8u);
                    this->u8(0x17C3u) = (r & 1u) != 0u ? uint8_t{1} : uint8_t{0};
                    b = this->blend(0x2198C8u);
                }
                this->startMotion(0x2198F8u, this->record(0x1BF0u), this->record(0x1BF4u), 2u, 0.0f, b);
                this->nextStepInto(); // [fr]
            }
            void step7()
            {
                this->orFlags(0x8000000u);
                this->turnToGene(0x219920u, 0x219940u, kPi8);
                ease();
                if (this->moveMotion(0x219994u))
                {
                    if (this->call(C::func_00262AA8, 0x2199A4u, {this->s()}) != 0u)
                    {
                        tail();
                        return;
                    }
                    this->stepAdd1();
                }
                this->nullSpeeds(0x2199C4u, 0x2199D0u);
                tail();
            }
            // the wait's motion and its length by the game's level (+0x568: 30, 20, 10, 10, 5; a coin toss makes it 30, near Gene 15)
            void step8()
            {
                const uint32_t b = this->blend(0x2199E0u);
                this->startMotion(0x219A0Cu, this->record(0x1BC0u), this->record(0x1BC4u), 0xAu, 0.0f, b);
                const uint32_t game = this->level(0x219A18u);
                static constexpr uint16_t kWait[5] = {0x1E, 0x14, 0xA, 0xA, 5};
                const uint32_t i = game - 1u;
                this->u16(0x568u) = i < 5u ? kWait[i] : uint16_t{0x1E};
                const uint32_t r = this->irand(0x219A6Cu);
                if ((r & 1u) != 0u)
                    this->u16(0x568u) = uint16_t{0x1E};
                const float dist = this->f32(0x618u);
                if (flt(dist, 4.0f))
                    this->u16(0x568u) = uint16_t{0xF};
                this->nextStepInto(); // [fr]
            }
            void step9()
            {
                this->orFlags(0x8000000u);
                this->turnToGene(0x219AC8u, 0x219AE8u, kPi16);
                this->moveMotion(0x219AF0u);
                this->nullSpeeds(0x219AFCu, 0x219B08u);
                ease();
                if (countdown() <= 0)
                    this->step() = uint8_t{2};
                tail();
            }
            void step10()
            {
                const uint32_t flags = this->u32(0x16D0u);
                this->u32(0x16D0u) = (flags | 2u) & 0xFFFF7FFFu;
                const uint32_t b = this->blend(0x219B94u);
                const uint32_t kind = static_cast<uint32_t>(this->em().emNo());
                Pair pair = resolve(lookup(kTableD, kind));
                const uint32_t held = this->u32(0x6EC);
                if (held != 0u)
                    pair = {this->record(0x44Cu), this->record(0x450u)};
                this->startMotion(0x219D88u, pair.first, pair.second, 0xAu, 0.0f, b);
                this->u16(0x568u) = uint16_t{0x96};
                this->nextStepInto(); // [fr]
            }
            // the turn toward Gene while the wait runs; its end sends the enemy on, the queue's timer restarts the step
            void step11()
            {
                this->turnToGene(0x219DA4u, 0x219DCCu, kPi32);
                this->orFlags(0x400u);
                this->moveMotion(0x219DE0u);
                this->nullSpeeds(0x219DECu, 0x219DF8u);
                if (countdown() < 0)
                {
                    leaveRecover();
                    return;
                }
                const float timer = this->f32(0x16C0u);
                if (flt(0.0f, timer))
                    this->step() = uint8_t{0};
            }

            // ---- the tail: the goal reached (s0 1) or the timer out (s0 2) leaves by the mode; else the jumps ----
            void tail()
            {
                uint32_t reached = 0u;
                const uint32_t own = this->u32(0xF0u);
                const float flat = this->callF(C::capVu0MagnitudeSqXZ, 0x219E40u, {word(at(0x16B0u)), word(own)}, {});
                if (flt(flat, 1.0f))
                {
                    const uint32_t pos = this->u32(0xF0u);
                    const float high = fsub(this->f32(0x16B4u), this->template mem<float>(pos + 4u));
                    if (flt(this->magnitude(high), 1.0f))
                        reached = 1u;
                }
                if (fle(this->f32(0x16C0u), 0.0f))
                    reached = 2u;
                if (reached != 0u)
                {
                    exitBy(reached);
                    return;
                }
                const uint32_t mode = this->u32(0x16C4u);
                if (mode >= 2u && mode < 4u)
                {
                    const float dist = this->f32(0x618u);
                    if (flt(dist, 25.0f))
                        probe();
                }
                if (this->call(C::cEm00_wallJump, 0x21A1E4u, {this->s()}) != 0u)
                    return;
                this->call(C::cEm00_jumpPointJump, 0x21A1F4u, {this->s()});
            }
            // Gene in sight? (a line 0.5 up from the enemy to 0.5 up from Gene) - else the enemy goes on to its next phase
            void probe()
            {
                this->setLocalVec(kA, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kB, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t own = this->u32(0xF0u);
                this->copy3(this->spAt(kA), own);
                const uint32_t gene = this->player(0x21A134u);
                const uint32_t from = static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u));
                this->copy3(this->spAt(kB), from);
                const float y = fadd(this->template local<float>(kA + 4u), 0.5f);
                const float yy = fadd(this->template local<float>(kB + 4u), 0.5f);
                this->template local<float>(kA + 4u) = y;
                this->template local<float>(kB + 4u) = yy;
                if (this->chkLine(0x21A1B4u, this->spAt(kA), this->spAt(kB), 0u, 7u, 1u) != 0u)
                    return;
                const uint32_t flags = this->u32(0x16D0u);
                const uint32_t more = this->u32(0x16D4u);
                this->f32(0x16C0u) = 0.0f;
                this->u32(0x16D0u) = flags | 2u;
                this->u32(0x16D4u) = more | 1u;
                this->recover(0x21A1DCu);
            }
            // the phase to go to by the mode; `reached` 1 is the goal's, 2 the timer's
            void exitBy(uint32_t reached)
            {
                const uint32_t mode = this->u32(0x16C4u);
                this->f32(0x16C0u) = 0.0f;
                if (mode >= 0x11u)
                {
                    leaveRecover();
                    return;
                }
                const uint32_t kind = static_cast<uint32_t>(this->em().emNo());
                switch (mode)
                {
                case 4:
                case 5:
                case 0xC:
                    leaveWait();
                    return;
                case 6:
                {
                    const uint32_t flags = this->u32(0x16D0u) & ~2u;
                    this->u8(0x2F5u) = uint8_t{3};
                    this->u32(0x16D0u) = flags;
                    this->u8(0x2F7u) = uint8_t{0};
                    clearStep();
                    return;
                }
                case 8:
                    if (reached != 1u)
                    {
                        leaveRecover();
                        return;
                    }
                    this->u8(0x2F7u) = uint8_t{0};
                    this->u8(0x2F5u) = uint8_t{0x73};
                    clearStep();
                    return;
                case 9:
                    if (kind == 0x20Au || kind == 0x245u)
                    {
                        this->u8(0x2F7u) = uint8_t{2};
                        this->u8(0x2F5u) = uint8_t{0x66};
                        clearStep();
                    }
                    else
                        leaveWait();
                    return;
                case 0xA:
                    if (kind == 0x226u || (kind >= 0x20Fu && kind < 0x212u) || (kind >= 0x270u && kind < 0x275u))
                        leaveFlee();
                    else
                        leaveWait();
                    return;
                case 0xB:
                {
                    const uint32_t flags = this->u32(0x16D0u) & 0xDFFFFFFFu;
                    this->u8(0x2F5u) = uint8_t{0x14};
                    this->u32(0x16D0u) = flags;
                    this->u8(0x2F7u) = uint8_t{0};
                    clearStep();
                    return;
                }
                case 0xD:
                    if (reached == 1u)
                    {
                        const uint32_t index = this->u8(0x17B1u);
                        const uint32_t found = this->call(0x2948C8u, 0x21A02Cu, {word(0x5864F0u), word(index)});
                        if (found != 0u)
                        {
                            const uint32_t link = this->u32(0x6EC);
                            if (link != 0u)
                            {
                                const uint32_t busy = this->call(0x1B8640u, 0x21A04Cu, {word(found)});
                                if (busy == 0u)
                                {
                                    const uint32_t again = this->u32(0x6EC);
                                    const uint32_t id = this->template mem<uint16_t>(again + 0x2FEu);
                                    if (id == 0x3B7u)
                                    {
                                        this->u8(0x2F7u) = uint8_t{0};
                                        this->u8(0x2F5u) = uint8_t{0x85};
                                        clearStep();
                                        return;
                                    }
                                }
                            }
                        }
                    }
                    this->recover(0x21A0ACu);
                    return;
                case 0xF:
                case 0x10:
                {
                    const uint32_t flags = this->u32(0x16D0u) & 0xDFFFFFFFu;
                    const uint32_t pos = this->u32(0xF0u);
                    this->u32(0x16D0u) = flags;
                    const uint32_t found = this->call(0x292DC8u, 0x21A09Cu, {word(0x5864F0u), word(pos)}, {3.0f});
                    if (found == 0u)
                    {
                        this->recover(0x21A0ACu);
                        return;
                    }
                    this->u8(0x2F7u) = uint8_t{1};
                    this->u8(0x2F5u) = uint8_t{0x71};
                    clearStep();
                    return;
                }
                default: // 0 .. 3, 7, 0xE
                    leaveRecover();
                    return;
                }
            }

            void run()
            {
                const uint32_t flags = this->u32(0x16D0u);
                const uint32_t first = this->u8(0x2F6u);
                this->u32(0x16D0u) = (flags | 0x400u) & 0xFFFF7FFFu;
                if (first == 0u)
                {
                    const int32_t kind = this->em().emNo();
                    if (kind >= 0x220 && kind < 0x223)
                        this->stepInto(2); // [fr] step_ft
                }
                switch (static_cast<uint32_t>(this->step()))
                {
                case 0:
                    step0();
                    [[fallthrough]];
                case 1:
                    step1();
                    return;
                case 2:
                    step2();
                    [[fallthrough]];
                case 3:
                    step3();
                    return;
                case 4:
                    step4();
                    [[fallthrough]];
                case 5:
                    step5();
                    return;
                case 6:
                    step6();
                    [[fallthrough]];
                case 7:
                    step7();
                    return;
                case 8:
                    step8();
                    [[fallthrough]];
                case 9:
                    step9();
                    return;
                case 10:
                    step10();
                    [[fallthrough]];
                case 11:
                    step11();
                    return;
                default:
                    tail();
                    return;
                }
            }
        };

        // ================================================================================================================
        // func_00211C08: sub-step 0, the idle chooser. Step 0 / 1 start the standing motion and watch for its end, 2 / 3 the
        // turn toward Gene's side; every other step is the tail: the wait (turn, countdown +0x5F4, the distance to Gene
        // against a limit by the game's level and the rank +0x16D8), which sends the enemy on to its next phase.
        // ================================================================================================================
        constexpr float kSixtyDegrees = std::bit_cast<float>(0x3F860A92u);
        constexpr float kTwentyDegrees = std::bit_cast<float>(0x3EB2B8C2u);
        constexpr float kFiveDegrees = std::bit_cast<float>(0x3DB2B8C2u);
        constexpr float kNear = std::bit_cast<float>(0x404F5C28u); // 3.24
        constexpr Pick kPickS0[] = {
            {'B', 0x648u, 0x64Cu, 0x0u},
            {'B', 0x98u, 0x9Cu, 0x0u},
            {'B', 0x1560u, 0x1564u, 0x0u},
            {'B', 0x3418u, 0x341Cu, 0x0u},
            {'B', 0x828u, 0x82Cu, 0x0u},
            {'B', 0x1EACu, 0x1EB0u, 0x0u},
            {'B', 0xCF8u, 0xCFCu, 0x0u},
            {'B', 0x244Cu, 0x2450u, 0x0u},
            {'B', 0x10A8u, 0x10ACu, 0x0u},
            {'F', 0x3418u, 0x341Cu, 0x0u},
            {'B', 0x1BC0u, 0x1BC4u, 0x0u},
            {'B', 0x2D38u, 0x2D3Cu, 0x0u},
            {'B', 0x3C88u, 0x3C8Cu, 0x0u},
            {'B', 0x3A00u, 0x3A04u, 0x0u},
            {'B', 0x35CCu, 0x35D0u, 0x0u},
            {'B', 0x18F0u, 0x18F4u, 0x0u},
            {'B', 0x24ECu, 0x24F0u, 0x0u},
            {'B', 0x25ACu, 0x25B0u, 0x0u},
            {'B', 0x3038u, 0x303Cu, 0x0u},
            {'B', 0x326Cu, 0x3270u, 0x0u},
            {'C', 0x0u, 0x0u, 0x0u},
            {'B', 0x3D34u, 0x3D38u, 0x0u},
            {'B', 0x2274u, 0x2278u, 0x0u},
            {'M', 0x1FB0u, 0x1FB4u, 0x0u},
        };
        constexpr uint8_t kPickS0At[0x7D] = {
            0, 0, 1, 2, 2, 2, 2, 3, 4, 4, 5, 4, 4, 6, 6, 7, 1, 0, 8, 8, 0, 0, 4, 1, 8,
            8, 8, 8, 8, 9, 10, 10, 10, 11, 2, 12, 6, 1, 1, 0, 0, 1, 8, 8, 8, 8, 1, 1, 1, 1,
            1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 13, 14, 14, 14, 4, 4, 4, 8, 8, 1, 0, 8,
            12, 8, 5, 15, 15, 16, 1, 1, 1, 17, 1, 1, 1, 8, 1, 1, 1, 1, 1, 18, 1, 1, 1, 19, 20,
            1, 1, 1, 1, 21, 1, 1, 1, 1, 1, 6, 6, 6, 6, 6, 22, 22, 1, 23, 23, 1, 1, 1, 1, 17,
        };
        constexpr uint8_t kPickS0Default = 1;
        constexpr Pick kPickS2L[] = {
            {'B', 0x650u, 0x654u, 0x0u},
            {'B', 0xB0u, 0xB4u, 0x0u},
            {'B', 0x1568u, 0x156Cu, 0x0u},
            {'B', 0x3420u, 0x3424u, 0x0u},
            {'B', 0x830u, 0x834u, 0x0u},
            {'B', 0x1EB4u, 0x1EB8u, 0x0u},
            {'B', 0xD18u, 0xD1Cu, 0x0u},
            {'B', 0x10B0u, 0x10B4u, 0x0u},
            {'B', 0x1BC8u, 0x1BCCu, 0x0u},
            {'B', 0x2D48u, 0x2D4Cu, 0x0u},
            {'B', 0x3C90u, 0x3C94u, 0x0u},
            {'B', 0x3A08u, 0x3A0Cu, 0x0u},
            {'B', 0x35D4u, 0x35D8u, 0x0u},
            {'B', 0x18F8u, 0x18FCu, 0x0u},
            {'B', 0x25DCu, 0x25E0u, 0x0u},
            {'B', 0x3040u, 0x3044u, 0x0u},
            {'B', 0x3274u, 0x3278u, 0x0u},
            {'Q', 0x3734u, 0x3738u, 0x4u},
            {'B', 0x3D34u, 0x3D38u, 0x0u},
            {'B', 0x227Cu, 0x2280u, 0x0u},
            {'B', 0x1FB8u, 0x1FBCu, 0x0u},
        };
        constexpr uint8_t kPickS2LAt[0x7D] = {
            0, 0, 1, 2, 2, 2, 2, 3, 4, 4, 5, 4, 4, 6, 6, 6, 1, 0, 7, 7, 0, 0, 4, 1, 7,
            7, 7, 7, 7, 3, 8, 8, 8, 9, 2, 10, 6, 1, 1, 0, 0, 1, 7, 7, 7, 7, 1, 1, 1, 1,
            1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 11, 12, 12, 12, 4, 4, 4, 7, 7, 1, 0, 7,
            10, 7, 5, 13, 13, 7, 1, 1, 1, 14, 1, 1, 1, 7, 1, 1, 1, 1, 1, 15, 1, 1, 1, 16, 17,
            1, 1, 1, 1, 18, 1, 1, 1, 1, 1, 6, 6, 6, 6, 6, 19, 19, 1, 20, 20, 1, 1, 1, 1, 14,
        };
        constexpr uint8_t kPickS2LDefault = 1;
        constexpr Pick kPickS2R[] = {
            {'B', 0x650u, 0x654u, 0x0u},
            {'B', 0xB0u, 0xB4u, 0x0u},
            {'B', 0x1568u, 0x156Cu, 0x0u},
            {'B', 0x3420u, 0x3424u, 0x0u},
            {'B', 0x830u, 0x834u, 0x0u},
            {'B', 0x1EB4u, 0x1EB8u, 0x0u},
            {'B', 0xD20u, 0xD24u, 0x0u},
            {'B', 0x10B0u, 0x10B4u, 0x0u},
            {'B', 0x1BC8u, 0x1BCCu, 0x0u},
            {'B', 0x2D48u, 0x2D4Cu, 0x0u},
            {'B', 0x3C90u, 0x3C94u, 0x0u},
            {'B', 0x3A08u, 0x3A0Cu, 0x0u},
            {'B', 0x35D4u, 0x35D8u, 0x0u},
            {'B', 0x18F8u, 0x18FCu, 0x0u},
            {'B', 0x25DCu, 0x25E0u, 0x0u},
            {'B', 0x3040u, 0x3044u, 0x0u},
            {'B', 0x3274u, 0x3278u, 0x0u},
            {'Q', 0x3734u, 0x3738u, 0x4u},
            {'B', 0x3D34u, 0x3D38u, 0x0u},
            {'B', 0x227Cu, 0x2280u, 0x0u},
            {'B', 0x1FB8u, 0x1FBCu, 0x0u},
        };
        constexpr uint8_t kPickS2RAt[0x7D] = {
            0, 0, 1, 2, 2, 2, 2, 3, 4, 4, 5, 4, 4, 6, 6, 6, 1, 0, 7, 7, 0, 0, 4, 1, 7,
            7, 7, 7, 7, 3, 8, 8, 8, 9, 2, 10, 6, 1, 1, 0, 0, 1, 7, 7, 7, 7, 1, 1, 1, 1,
            1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 11, 12, 12, 12, 4, 4, 4, 7, 7, 1, 0, 7,
            10, 7, 5, 13, 13, 7, 1, 1, 1, 14, 1, 1, 1, 7, 1, 1, 1, 1, 1, 15, 1, 1, 1, 16, 17,
            1, 1, 1, 1, 18, 1, 1, 1, 1, 1, 6, 6, 6, 6, 6, 19, 19, 1, 20, 20, 1, 1, 1, 1, 14,
        };
        constexpr uint8_t kPickS2RDefault = 1;
        constexpr PickTable kTableS0{kPickS0, kPickS0At, kPickS0Default};   // step 0
        constexpr PickTable kTableS2L{kPickS2L, kPickS2LAt, kPickS2LDefault}; // step 2, Gene on the left
        constexpr PickTable kTableS2R{kPickS2R, kPickS2RAt, kPickS2RDefault}; // step 2, Gene on the right

        template <class Env>
        struct S211C08 : Step<Env, 0x80u>
        {
            using B = Step<Env, 0x80u>;
            using B::B;
            static constexpr uint32_t kManage = 0x5864F0u; // cEmManage's table (D_005864F0)
            // the frame: a vector (0) and its copy (0x10), ApplyMatrix's
            static constexpr uint32_t kVec = 0x0u, kCopy = 0x10u;
            struct Pair
            {
                uint32_t first, second;
            };

            uint32_t at(uint32_t offset) const { return this->self + offset; }
            static const Pick &lookup(const PickTable &table, uint32_t kind)
            {
                const uint32_t i = kind - 0x202u;
                return table.picks[i < 0x7Du ? table.at[i] : table.fallback];
            }

            // The motion's pair of records by the enemy kind; the held object (+0x6EC) has its own pair (first, second)
            //   M  the pair, and for the kind 0x279 a call that lets go of the held object
            //   F  the pair, or (0x350C, 0x3510) with the flag 0x100000 of +0x16D4
            //   C  a coin toss: (0x3724, 0x3728) and a call with 0, or (0x372C, 0x3730) and a call with 1
            //   Q  the pair and a call with 4
            Pair pick(const PickTable &table, uint32_t first, uint32_t second)
            {
                const int32_t no = this->em().emNo();
                const Pick &p = lookup(table, static_cast<uint32_t>(no));
                Pair r{0u, 0u};
                switch (p.kind)
                {
                case 'M':
                    r = {this->record(p.a), this->record(p.b)};
                    if (no == 0x279)
                        this->call(0x26B1E8u, 0x211D64u, {this->s()});
                    break;
                case 'F':
                {
                    const uint32_t flags = this->u32(0x16D4u);
                    r = {this->record(p.a), this->record(p.b)};
                    if ((flags & 0x100000u) != 0u)
                        r = {this->record(0x350Cu), this->record(0x3510u)};
                    break;
                }
                case 'C':
                {
                    const uint32_t coin = this->irand(0x211E1Cu);
                    const uint32_t link = this->u32(0x744u);
                    const bool odd = (coin & 1u) != 0u;
                    r = odd ? Pair{this->record(0x3724u), this->record(0x3728u)} : Pair{this->record(0x372Cu), this->record(0x3730u)};
                    if (link != 0u)
                        this->call(0x27EA50u, odd ? 0x211E4Cu : 0x211E78u, {word(link), word(odd ? 0u : 1u)});
                    break;
                }
                case 'Q':
                {
                    const uint32_t link = this->u32(0x744u);
                    r = {this->record(p.a), this->record(p.b)};
                    if (link != 0u)
                        this->call(0x27EA50u, 0x2124BCu, {word(link), word(4u)});
                    break;
                }
                default:
                    r = {this->record(p.a), this->record(p.b)};
                    break;
                }
                if (this->u32(0x6EC) != 0u)
                    r = {this->record(first), this->record(second)};
                return r;
            }

            // Turn_dest(the enemy's position, Gene's, the enemy's yaw, pi): Getplayer's call is `raPlayer`
            float turnDist(uint32_t raPlayer, uint32_t raTurn)
            {
                const uint32_t own = this->u32(0xF0u);
                const uint32_t gene = this->player(raPlayer);
                const uint32_t pos = static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u));
                const float yaw = this->f32(0x104u);
                return this->callF(C::Turn_dest, raTurn, {word(own), word(pos)}, {yaw, kPi});
            }
            // the phase `phase`, step argument `arg`, step 0 of the mode 0
            void settle(uint32_t phase, uint32_t arg)
            {
                this->u8(0x2F7u) = static_cast<uint8_t>(arg);
                this->u8(0x2F5u) = static_cast<uint8_t>(phase);
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F6u) = uint8_t{0};
            }

            // ---- steps ----
            void step0(uint32_t flags)
            {
                this->u32(0x16D0u) = (flags | 0x402u) & 0xFFFF7FFFu;
                const uint32_t b = this->blend(0x211C8Cu);
                const Pair pair = pick(kTableS0, 0x44Cu, 0x450u);
                this->startMotion(0x211F24u, pair.first, pair.second, 0xAu, 0.0f, b);
                this->nextStepInto(); // [fr]
            }
            // the motion's end: some kinds may go to the queue or the next phase, then the usual
            void step1()
            {
                if (this->moveMotion(0x211F38u))
                {
                    const uint32_t gene = this->player(0x211F48u);
                    const int16_t life = static_cast<int16_t>(this->template mem<int16_t>(gene + 0x54Au));
                    if (life <= 0)
                    {
                        tail();
                        return;
                    }
                    const int32_t no = this->em().emNo();
                    if (no == 0x20A || no == 0x245)
                        tryHold();
                    else if (no == 0x205 || no == 0x207 || no == 0x241 || no == 0x224)
                        tryQueue();
                }
                afterMove();
            }
            // phase 0x67 by a coin toss, when nothing is held
            void tryHold()
            {
                const uint32_t coin = this->irand(0x211FB8u);
                if ((coin & 1u) == 0u)
                    return;
                if (this->u32(0x6EC) != 0u)
                    return;
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F5u) = uint8_t{0x67};
                this->u8(0x2F6u) = uint8_t{0};
                this->u8(0x2F7u) = uint8_t{0};
            }
            // phase 0xC or 0x11 (a coin toss) when nothing is held, nobody is queued (294A78), two coin tosses fall right and Gene is over 16 away
            void tryQueue()
            {
                const uint32_t first = this->irand(0x211FE0u);
                if ((first & 1u) == 0u)
                    return;
                if (this->u32(0x6EC) != 0u)
                    return;
                const uint32_t queued = this->call(0x294A78u, 0x212004u, {word(kManage)});
                if (queued != 0u)
                    return;
                const uint32_t second = this->irand(0x212014u);
                if ((second & 1u) == 0u)
                    return;
                const float dist = this->f32(0x618u);
                if (!flt(16.0f, dist))
                    return;
                this->template mem<uint8_t>(kManage + 0x541u) = uint8_t{0x5A};
                const uint32_t side = this->irand(0x212048u);
                this->u8(0x2F4u) = uint8_t{0};
                this->u8(0x2F5u) = (side & 1u) != 0u ? uint8_t{0x11} : uint8_t{0xC};
                this->u8(0x2F6u) = uint8_t{0};
                this->u8(0x2F7u) = uint8_t{0};
            }
            // 0x212070: the speeds, the turn toward Gene (a wide one restarts at step 2), the checks of the queue's manager
            void afterMove()
            {
                this->nullSpeeds(0x212084u, 0x212090u);
                const int32_t no = this->em().emNo();
                if (no != 0x264 && no != 0x265)
                {
                    const float turn = this->magnitude(turnDist(0x2120ACu, 0x2120C8u));
                    if (flt(kTwentyDegrees, turn))
                    {
                        this->step() = uint8_t{2};
                        tail();
                        return;
                    }
                }
                const int32_t again = this->em().emNo();
                if (again == 0x20F)
                {
                    const float dist = this->f32(0x618u);
                    if (flt(dist, 16.0f))
                    {
                        this->u8(0x2F5u) = uint8_t{7};
                        this->u8(0x2F7u) = uint8_t{1};
                        this->u8(0x2F4u) = uint8_t{0};
                        this->u8(0x2F6u) = uint8_t{0};
                    }
                }
                const uint32_t sorry = this->call(0x293120u, 0x212160u, {word(kManage)});
                if (sorry != 0u)
                {
                    const float dist = this->f32(0x618u);
                    if (flt(9.0f, dist))
                    {
                        settle(0x6Cu, 1u);
                        return;
                    }
                }
                const uint32_t catched = this->call(0x293100u, 0x2121A0u, {word(kManage)});
                if (catched != 0u)
                {
                    const float dist = this->f32(0x618u);
                    if (flt(dist, 16.0f))
                    {
                        this->u8(0x2F5u) = uint8_t{7};
                        this->u8(0x2F7u) = uint8_t{1};
                        this->u8(0x2F4u) = uint8_t{0};
                        this->u8(0x2F6u) = uint8_t{0};
                    }
                }
                tail();
            }
            // the turn's motion by the side Gene is on
            void step2()
            {
                const uint32_t b = this->blend(0x2121E4u);
                const float turn = turnDist(0x2121F0u, 0x21220Cu);
                const PickTable &table = flt(turn, 0.0f) ? kTableS2L : kTableS2R;
                const Pair pair = pick(table, 0x454u, 0x458u);
                this->startMotion(0x212558u, pair.first, pair.second, 0xAu, 0.0f, b);
                this->nextStepInto(); // [fr]
            }
            void step3()
            {
                this->turnToGene(0x21256Cu, 0x21258Cu, kPi32);
                this->moveMotion(0x212594u);
                const float turn = this->magnitude(turnDist(0x21259Cu, 0x2125B8u));
                if (flt(turn, kFiveDegrees))
                    this->step() = uint8_t{0};
                tail();
            }

            // ---- the tail ----
            // Gene alive and no one catching him: a look at the wide cone, else the wait
            void tail()
            {
                const uint32_t gene = this->player(0x212600u);
                const int16_t life = static_cast<int16_t>(this->template mem<int16_t>(gene + 0x54Au));
                if (life <= 0)
                    return;
                const uint32_t locked = this->template mem<uint8_t>(kManage + 0x5B5u);
                if (locked != 0u)
                    return;
                if (this->call(0x293100u, 0x212624u, {word(kManage)}) != 0u)
                    return;
                if (this->call(C::func_00262AA8, 0x212634u, {this->s()}) != 0u)
                    return;
                const int32_t no = this->em().emNo();
                const bool stand = (no >= 0x220 && no < 0x223) || (no >= 0x264 && no < 0x266);
                if (!stand && glance())
                    return;
                idle();
            }
            // phase 9 (the argument 1 by the side of +0x764) when Gene is in the cone at the turn's flag, near and the enemy's rank is low
            bool glance()
            {
                const uint32_t flags = this->u32(0x16D4u);
                if ((flags & 0x8000000u) == 0u)
                    return false;
                const uint32_t rank = this->u32(0x16D8u);
                if (rank >= 3u)
                    return false;
                const float dist = this->f32(0x618u);
                if (!flt(dist, 16.0f))
                    return false;
                const float seen = this->f32(0x768u);
                const float edge = this->cone(kSixtyDegrees); // km_em_wedge
                if (!fle(edge, seen))
                    return false;
                const float side = this->f32(0x764u);
                settle(9u, flt(0.0f, side) ? 1u : 0u);
                return true;
            }
            // the wait: Gene beyond the limit (by the level and the rank): the countdown, then the walk to the queue or the phases
            void idle()
            {
                const uint32_t game = this->level(0x212714u);
                const uint32_t i = game - 1u;
                const uint32_t rank = this->u32(0x16D8u);
                float limit = 25.0f;
                const bool low = i == 1u ? rank < 2u : (i >= 2u && i < 5u) ? rank < 3u : rank == 0u;
                if (low)
                    limit = kNear;
                if (!(rank < 3u))
                    limit = 64.0f;
                if (!(rank < 6u))
                    limit = 144.0f;
                if (rank < 3u)
                {
                    const float seen = this->f32(0x768u);
                    const float edge = this->cone(kSixtyDegrees); // km_em_wedge
                    this->u32(0x5F4u) = 0u;
                    if (fle(edge, seen))
                        limit = 0.0f;
                }
                const int32_t no = this->em().emNo();
                if (no == 0x264)
                {
                    const float x = this->f32(0x75Cu);
                    limit = 4.0f;
                    if (flt(x, kTwentyDegrees))
                        limit = 16.0f;
                }
                else if (no == 0x265)
                    limit = 4.0f;
                const float dist = this->f32(0x618u);
                if (!flt(limit, dist))
                {
                    const uint32_t roll = this->irand(0x2129A4u);
                    this->u32(0x5F4u) = 60u + (roll % 10u) * 20u;
                }
                else
                {
                    const uint32_t left = this->exactLoad(0x5F4u); // km_fps60_em_cd_s2_5f4
                    if (left != 0u)
                        this->u32(0x5F4u) = left - 1u;
                    else if (approach(no))
                        return;
                }
                settleIn();
            }
            // the countdown is out: close in on the queue's spot (or leave by a phase), true when the phase was set
            bool approach(int32_t no)
            {
                if (no == 0x211)
                    return false;
                if (no > 0x211 && no >= 0x220 && no < 0x223)
                {
                    settle(0x12u, 0u);
                    return true;
                }
                const uint32_t own = this->u32(0xF0u);
                const float yaw = this->f32(0x104u);
                const float turn = this->magnitude(this->callF(C::Turn_dest, 0x2128B0u, {word(own), word(at(0x16A0u))}, {yaw, kPi}));
                if (flt(kHalfPi, turn))
                {
                    const uint32_t flags = this->u32(0x16D4u);
                    this->u8(0x2F5u) = uint8_t{8};
                    this->u8(0x2F7u) = uint8_t{0};
                    this->u32(0x16D4u) = flags | 1u;
                    this->u8(0x2F4u) = uint8_t{0};
                    this->u8(0x2F6u) = uint8_t{0};
                    return true;
                }
                const float dist = this->f32(0x618u);
                bool toss = !flt(36.0f, dist);
                if (toss)
                {
                    const uint32_t coin = this->irand(0x212930u);
                    toss = (coin & 1u) == 0u;
                }
                if (toss)
                {
                    const int32_t watch = static_cast<int32_t>(this->u32(0x16ECu));
                    if (watch <= 0)
                    {
                        const uint32_t flags = this->u32(0x16D4u);
                        settle((flags & 0x4000000u) != 0u ? 6u : 5u, 0u);
                        return true;
                    }
                }
                const int32_t kind = this->em().emNo();
                if (static_cast<uint32_t>(kind) - 0x250u < 2u)
                {
                    const float wide = this->f32(0x618u);
                    settle(flt(64.0f, wide) ? 0xBu : 6u, 0u);
                }
                else
                    settle(6u, 0u);
                return true;
            }
            // 0x2129C8: the second limit (9, none when the rank is low) against the distance: the phase 7 / 0x12; else the probe
            void settleIn()
            {
                const uint32_t game = this->level(0x2129D8u);
                const uint32_t i = game - 1u;
                const uint32_t rank = this->u32(0x16D8u);
                float limit = 9.0f;
                const bool none = i == 1u ? rank < 2u : (i == 2u || i == 3u) ? rank < 3u : i == 4u ? rank < 0x64u : rank == 0u;
                if (none)
                    limit = 0.0f;
                const float dist = this->f32(0x618u);
                if (flt(dist, limit))
                {
                    const int32_t no = this->em().emNo();
                    if (no >= 0x220 && no < 0x223)
                        settle(0x12u, 1u);
                    else
                        settle(7u, 0u);
                    return;
                }
                const int32_t no = this->em().emNo();
                if (!(no >= 0x220 && no < 0x223))
                {
                    const uint32_t flags = this->u32(0x16D4u);
                    if ((flags & 0x8000000u) != 0u && thinksNow() && probe())
                        return;
                }
                finish();
            }
            // the staggered think: D_007476B0 & 7 is the enemy's slot (+0x17D0 & 7) [fr] km_fps60_think_v0_v1
            bool thinksNow()
            {
                const uint32_t slot = this->u32(0x17D0u);
                uint32_t clock = this->template mem<uint32_t>(0x7476B0u);
                if (rate::k() > 1u)
                    clock = this->held() ? slot + 1u : rate::frame30At(frameCounter(this->env));
                return (clock & 7u) == (slot & 7u);
            }
            // a point 0.1 ahead of the enemy (its matrix at +0x80); the enemy seen there (291010); its virtual call gives the point to
            // turn toward: phase 9, the argument 1 for a left turn
            bool probe()
            {
                this->setLocalVec(kVec, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<float>(kVec + 8u) = 0.1f;
                this->call(C::sceVu0ApplyMatrix, 0x212AF8u, {word(this->spAt(kVec)), word(at(0x80u)), word(this->spAt(kVec))});
                this->storeVec(this->spAt(kCopy), this->loadVec(this->spAt(kVec)));
                const float yaw = this->f32(0x104u);
                const uint32_t found = this->call(0x291010u, 0x212B30u, {word(kManage), word(this->spAt(kCopy)), word(0u), word(0u), word(0u)},
                                                  {yaw, 1.5f, kSixtyDegrees});
                if (found == 0u)
                    return false;
                const uint32_t table = static_cast<uint32_t>(this->template mem<uint32_t>(found + 0x214u));
                const uint32_t own = this->u32(0xF0u);
                const uint32_t where = callEntryOf(found, table + 0x68u, 0x212B54u);
                const float yawAfter = this->f32(0x104u);
                const float turn = this->callF(C::Turn_dest, 0x212B70u, {word(own), word(where)}, {yawAfter, kPi});
                settle(9u, flt(turn, 0.0f) ? 1u : 0u);
                return true;
            }
            // a virtual call of `object` through the entry {delta, index, function} at `entry`
            uint32_t callEntryOf(uint32_t object, uint32_t entry, uint32_t ra)
            {
                const int32_t delta = static_cast<int32_t>(this->template mem<int16_t>(entry));
                const uint32_t target = static_cast<uint32_t>(this->template mem<uint32_t>(entry + 4u));
                kamite::native::ee::setLow64(this->ctx, kamite::native::ee::a0, word(object + static_cast<uint32_t>(delta)).v);
                this->env.callGuest(this->ctx, target, kamite::native::Ra{ra}, true, 1, 0);
                return kamite::native::ee::u32(this->ctx, kamite::native::ee::v0);
            }
            // 0x212BB4: the jumps
            void finish()
            {
                const int32_t no = this->em().emNo();
                if (no == 0x211)
                    if (this->call(0x26E7D8u, 0x212BC8u, {this->s()}) != 0u)
                        return;
                if (this->call(C::cEm00_wallJump, 0x212BD8u, {this->s()}) != 0u)
                    return;
                this->call(C::cEm00_jumpPointJump, 0x212BE8u, {this->s()});
            }

            void run()
            {
                const uint32_t flags = this->u32(0x16D0u);
                const uint32_t current = this->u8(0x2F6u);
                this->u32(0x16D0u) = flags | 0x400u;
                switch (current)
                {
                case 0:
                    step0(flags);
                    [[fallthrough]];
                case 1:
                    step1();
                    return;
                case 2:
                    step2();
                    [[fallthrough]];
                case 3:
                    step3();
                    return;
                default:
                    tail();
                    return;
                }
            }
        };

        template <class Env, template <class> class Fn>
        bool step0(Env &env, R5900Context *ctx)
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
                handlerNative(name, address, size, "em_steps0", true, &guest::onFiber<&step0<RealEnv, Fn>>, &step0<ShadowEnv, Fn>));
        }
    }

    // Family "em_steps0" (KAMITE_NATIVE_OFF=em_steps0: the recompiled functions with their hooks).
    void registerSteps0Natives()
    {
        add<S216078>("func_00216078", 0x216078u, 0x6E8u);
        add<S216760>("func_00216760", 0x216760u, 0x3F8u);
        add<S217560>("func_00217560", 0x217560u, 0x420u);
        add<S217980>("func_00217980", 0x217980u, 0x12C8u);
        add<S218C48>("func_00218C48", 0x218C48u, 0x15D0u);
        add<S211C08>("func_00211C08", 0x211C08u, 0x1000u);
    }
}
