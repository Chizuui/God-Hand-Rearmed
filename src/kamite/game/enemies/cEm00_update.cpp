// The enemies' common update and four of its callees, native (family "em_update"). The decomp has not matched any of them
// but cEm00_ckInView (src/cod/0026ef60.c); the others are written from the disassembly.
//   func_00208BE0: the update every enemy runs once a game update (cEm00's update through its vtable). ...
//   cEm00_ckInView (0x26EF60): 1 when the enemy is in mode 1 or 2, near the camera's eye, in front of the camera or moving;
//   else 0 (the update then sets bit 31 of unk258, so the enemy is not drawn).
//   func_00268788: the anger state (+0x16EC): the steam while it lasts, the red face tint (+0x16F0 eases 0.1 a frame toward
//   it), the blue tint of a vulnerable enemy, on the face meshes.
//   func_0026F478: the swing of the enemy kinds 0x250 / 0x251's parts: four pairs of parts, each pair's push from how far the
//   second part moved along the axis between them since the last update, handed to func_00270160.
//   func_00270338: the swing of the part 0x1D of the enemy kinds that have one (the bust), from the point the bone left behind
//   since the last update.
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) the plain functions; at k > 1 what the fps60 hooks did
// (recomp/kamite.toml, enemy_steps.cpp, frame_patches.cpp).

#include "kamite/enemy_view.h"
#include "kamite/game/enemies/enemy_handler.h"

#include <bit>

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::NativeFunction;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kObjectSize = 0x1970u;  // what a native may touch of the enemy (the decomp's cEm00 ends at 0x1870)
        constexpr uint32_t kCamera = 0x5CAFF0u;    // D_005CAFF0: the camera
        constexpr float kPi = 3.1415927f;
        constexpr float kHalfPi = 1.5707964f;

        // The decomp's callees (names and addresses).
        namespace C
        {
            constexpr uint32_t capVu0MagnitudeXZ = 0x1F7E80U;
            constexpr uint32_t capVu0MagnitudeSqXZ = 0x1F7EB0U;
            constexpr uint32_t capVu0Sin = 0x1F7EF0U;
            constexpr uint32_t capVu0Atan2 = 0x1F8180U;
            constexpr uint32_t MtxInverse = 0x147568U;
            constexpr uint32_t cModel_getMeshPtr = 0x14B730U;
            constexpr uint32_t func_00270160 = 0x270160U;
            constexpr uint32_t KillEffect = 0x306200U;
            constexpr uint32_t SetEffect = 0x306528U;
            constexpr uint32_t sceVu0ApplyMatrix = 0x30A2B0U;
            constexpr uint32_t Turn_dest = 0x2DA038U;
        } // namespace C

        struct Vec3
        {
            float x, y, z;
        };

        template <class Env>
        struct Update : Enemy<Env>
        {
            using E = Enemy<Env>;
            using E::call;
            Update(Env &e, R5900Context *c, uint32_t frame) : E(e, c, frame) {}

            template <class T>
            view::Field<Env, T> f(uint32_t offset) const { return this->template field<T>(offset); }
            template <class T>
            view::Field<Env, T> mem(uint32_t address) const { return this->E::template mem<T>(address); }
            template <class T>
            view::Field<Env, T> local(uint32_t offset) const { return this->E::template local<T>(offset); }

            template <class T>
            T get(uint32_t offset) const { return static_cast<T>(this->template field<T>(offset)); }
            template <class T>
            void put(uint32_t offset, T v) const { this->template field<T>(offset) = v; }
            template <class T>
            T rd(uint32_t address) const { return static_cast<T>(mem<T>(address)); }
            template <class T>
            void wr(uint32_t address, T v) const { mem<T>(address) = v; }
            // a call through a function pointer (jalr), a0 only
            uint32_t vcall(uint32_t target, uint32_t a0, uint32_t ra)
            {
                ee::setLow64(this->ctx, ee::a0, word(a0).v);
                this->env.callGuest(this->ctx, target, kamite::native::Ra{ra}, true, 1, 0);
                return ee::u32(this->ctx, ee::v0);
            }

            uint32_t spAt(uint32_t offset) const { return this->localAddress(offset); }
            float callF(uint32_t target, uint32_t ra, std::initializer_list<Arg> args, std::initializer_list<float> floats)
            {
                call(target, ra, args, floats);
                return this->f0();
            }

            // vsub.xyz: (a - b) in x, y, z, a's w (the VU0 subtraction, as the original)
            static Vec3 subXyz(__m128 a, __m128 b, float &w)
            {
                alignas(16) float t[4];
                _mm_store_ps(t, PS2_VBLEND(a, PS2_VSUB(a, b), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                w = t[3];
                return {t[0], t[1], t[2]};
            }
            static __m128 vec(const Vec3 &v, float w) { return _mm_set_ps(w, v.z, v.y, v.x); }
            Vec3 loadXyz(uint32_t address) const
            {
                return {mem<float>(address), mem<float>(address + 4u), mem<float>(address + 8u)};
            }
            // the three words of a vector, copied as they are
            void copy3(uint32_t to, uint32_t from) const
            {
                for (uint32_t i = 0; i < 12u; i += 4u)
                    mem<uint32_t>(to + i) = static_cast<uint32_t>(mem<uint32_t>(from + i));
            }
        };

        // ---- cEm00_ckInView (0x26EF60) ----
        template <class Env>
        struct InView : Update<Env>
        {
            using B = Update<Env>;
            using B::B;
            static constexpr uint32_t kFrame = 0x70u;
            static constexpr bool kReturnsValue = true;
            // the frame: the camera eye (0), the view direction (0x10, a copy nothing reads), the target - eye difference (0x20)
            // and the work vector it is built in (0x30)
            static constexpr uint32_t kEye = 0x00u, kDir = 0x10u, kDiff = 0x20u, kWork = 0x30u;
            static constexpr float kNearSq = 100.0f;                   // 10 units in the ground plane
            static constexpr float kMovedSq = std::bit_cast<float>(0x3A6BEDFAu); // 0.0009 (squared) since the last update

            uint32_t run()
            {
                this->setLocalVec(kEye, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(kDir, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t camera = this->template mem<uint32_t>(kCamera);
                if (this->spAt(kEye) != camera + 0x210u) // cVec_copy3(&eye, &camera->eye)
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        this->template local<uint32_t>(kEye + i) = static_cast<uint32_t>(this->template mem<uint32_t>(camera + 0x210u + i));
                this->setLocalVec(kWork, 0.0f, 0.0f, 0.0f, 1.0f);
                // work = target (+0x200) - eye
                const __m128 target = this->loadVec(camera + 0x200u);
                const __m128 eye = this->loadVec(this->spAt(kEye));
                this->storeVec(this->spAt(kWork), PS2_VBLEND(target, PS2_VSUB(target, eye), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                this->storeVec(this->spAt(kDiff), this->loadVec(this->spAt(kWork)));
                const float x = this->template local<float>(kDiff), z = this->template local<float>(kDiff + 8u);
                const float y = this->template local<float>(kDiff + 4u);
                this->template local<float>(kDir) = x;
                this->template local<float>(kDir + 4u) = y;
                this->template local<float>(kDir + 8u) = z;
                const float angle = this->callF(C::capVu0Atan2, 0x26EFF4u, {}, {x, z});
                const uint32_t mode = this->template f<uint8_t>(0x2F4u);
                if (mode == 2u || mode == 1u)
                    return 1u;
                const uint32_t pos = this->template f<uint32_t>(0xF0u);
                const float distSq = this->callF(C::capVu0MagnitudeSqXZ, 0x26F01Cu, {word(pos), word(this->spAt(kEye))}, {});
                if (flt(distSq, kNearSq))
                    return 1u;
                const uint32_t pos2 = this->template f<uint32_t>(0xF0u);
                float turn = this->callF(C::Turn_dest, 0x26F054u, {word(this->spAt(kEye)), word(pos2)}, {angle, kPi});
                if (flt(turn, 0.0f))
                    turn = -turn;
                if (flt(turn, kHalfPi)) // in front of the camera
                    return 1u;
                const uint32_t pos3 = this->template f<uint32_t>(0xF0u);
                const float movedSq = this->callF(C::capVu0MagnitudeSqXZ, 0x26F09Cu, {word(pos3), word(this->self + 0x490u)}, {}); // against posA
                float limit = kMovedSq;
                if (rate::k() > 1u) // [fr] km_rate_em_part_squared_f1: the limit is for a 30 FPS frame's move, squared
                    limit = limit * rate::perUpdate() * rate::perUpdate();
                return flt(limit, movedSq) ? 1u : 0u;
            }
        };

        // ---- func_00268788: the anger state's look ----
        template <class Env>
        struct AngerLook : Update<Env>
        {
            using B = Update<Env>;
            using B::B;
            static constexpr uint32_t kFrame = 0xB0u;
            static constexpr bool kReturnsValue = false;
            static constexpr uint32_t kRed = 0x3BF8ACu;     // the enemies' red (3 floats): the tint the face eases toward
            static constexpr uint32_t kFlagSteam = 0x800u;  // emFlags (+0x16D0) bit: the steam effect is on
            static constexpr uint32_t kFlagVulnerable = 0x40000u; // emFlags bit: the ball-busted enemy is open to hits (the blue face)
            static constexpr float kStep = std::bit_cast<float>(0x3DCCCCCDu); // 0.1 a frame

            // The effect parameter block the steam is started with (0x80 bytes at the frame's start): white, unit scale, the
            // enemy's size (+0x114)
            void effectParam() const
            {
                for (uint32_t i = 0; i < 16u; i += 4u)
                {
                    this->template local<float>(i) = 1.0f;         // color
                    this->template local<float>(0x30u + i) = 1.0f; // scale
                }
                this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(0x60u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<float>(0x40u) = this->template f<float>(0x114u);
                this->template local<int32_t>(0x44u) = 0;
                this->template local<int32_t>(0x48u) = 0;
                this->template local<int8_t>(0x4Cu) = int8_t{-1};
                this->template local<uint8_t>(0x4Du) = uint8_t{0};
                this->template local<uint8_t>(0x4Eu) = uint8_t{0};
                this->template local<uint8_t>(0x4Fu) = uint8_t{0xFF};
                this->template local<int32_t>(0x50u) = 0;
                this->template local<int16_t>(0x70u) = int16_t{0};
                this->template local<int16_t>(0x72u) = int16_t{0};
                this->template local<uint8_t>(0x74u) = uint8_t{0};
                this->template local<int32_t>(0x78u) = 0;
            }

            // A mesh's colour (+0x3A0 .. +0x3A8): the red, mixed in by how angry (+0x16F0: 0 = full red, 1 = none)
            void tint(uint32_t mesh) const
            {
                for (uint32_t c = 0; c < 3u; ++c)
                {
                    const float red = this->template mem<float>(kRed + 4u * c);
                    const float anger = this->template f<float>(0x16F0u);
                    const float share = fsub(1.0f, red);
                    this->template mem<float>(mesh + 0x3A0u + 4u * c) = fadd(red, fmul(anger, share));
                }
            }

            void run()
            {
                effectParam();
                const int32_t angry = this->template f<int32_t>(0x16ECu);
                if (angry > 0)
                {
                    const uint32_t flags = this->template f<uint32_t>(0x16D0u);
                    if ((flags & kFlagSteam) == 0u)
                    {
                        this->template f<uint32_t>(0x16D0u) = flags | kFlagSteam;
                        this->call(C::SetEffect, 0x268854u, {word(0x58u), word(7u), this->s(), word(this->spAt(0u)), word(5u), word(0xFFFFFFFFu)});
                        this->call(C::SetEffect, 0x268874u, {word(0x58u), word(0xFu), this->s(), word(this->spAt(0u)), word(0xFFFFFFFFu), word(0xFFFFFFFFu)});
                    }
                    float v = this->template f<float>(0x16F0u);
                    if (rate::k() == 1u) // [fr] km_fps60_charge_sub_f0: the step on the 30 FPS frame's first update only
                        v = fsub(v, kStep);
                    else
                        v = this->held() ? v : v - kStep;
                    this->template f<float>(0x16F0u) = v;
                    if (fle(v, 0.0f))
                        this->template f<float>(0x16F0u) = 0.0f;
                }
                else
                {
                    const uint32_t flags = this->template f<uint32_t>(0x16D0u);
                    if ((flags & kFlagSteam) != 0u)
                    {
                        this->template f<uint32_t>(0x16D0u) = flags & ~kFlagSteam;
                        this->call(C::KillEffect, 0x2688D0u, {this->s(), word(5u), word(2u)});
                    }
                    float v = this->template f<float>(0x16F0u);
                    if (rate::k() == 1u) // [fr] km_fps60_float_add_f0f1
                        v = fadd(v, kStep);
                    else
                        v = this->held() ? v : v + kStep;
                    this->template f<float>(0x16F0u) = v;
                    if (flt(1.0f, v))
                        this->template f<float>(0x16F0u) = 1.0f;
                }
                const int32_t no = this->template f<int32_t>(0x564u);
                if (no >= 0x220 && no < 0x224) // these kinds keep their look
                    return;
                // the face meshes (+0x178C ..): tinted red; a vulnerable enemy's face is blue instead
                for (uint32_t i = 0; i < 3u; ++i)
                {
                    const uint32_t mesh = this->template f<uint32_t>(0x178Cu + 4u * i);
                    if (mesh != 0u)
                    {
                        tint(mesh);
                        if ((this->template f<uint32_t>(0x16D0u) & kFlagVulnerable) != 0u)
                        {
                            this->template mem<float>(mesh + 0x3A8u) = 1.0f;
                            this->template mem<float>(mesh + 0x3A0u) = 0.6f;
                            this->template mem<float>(mesh + 0x3A4u) = 0.6f;
                        }
                    }
                    if (i + 1u < 3u)
                        backEdge(this->env);
                }
                const int32_t no2 = this->template f<int32_t>(0x564u);
                if (no2 == 0x250 || no2 == 0x251) // the two parts' six meshes (+0x1774 ..)
                    for (uint32_t i = 0; i < 6u; ++i)
                    {
                        const uint32_t mesh = this->template f<uint32_t>(0x1774u + 4u * i);
                        if (mesh != 0u)
                            tint(mesh);
                        if (i % 3u != 2u)
                            backEdge(this->env);
                    }
                const int32_t no3 = this->template f<int32_t>(0x564u);
                if (no3 == 0x20B || no3 == 0x250 || no3 == 0x251) // one more mesh (+0x1798)
                {
                    const uint32_t mesh = this->template f<uint32_t>(0x1798u);
                    if (mesh != 0u)
                        tint(mesh);
                }
                if (this->template f<int32_t>(0x564u) != 0x252)
                    return;
                // the kind 0x252's five meshes, looked up by name (the names are 8 bytes each, from 0x445200)
                static constexpr uint32_t kNames[5] = {0x445200u, 0x445208u, 0x445210u, 0x445218u, 0x445220u};
                static constexpr uint32_t kRa[5] = {0x268B80u, 0x268BF4u, 0x268C68u, 0x268CDCu, 0x268D50u};
                for (uint32_t i = 0; i < 5u; ++i)
                {
                    const uint32_t mesh = this->call(C::cModel_getMeshPtr, kRa[i], {this->s(), word(kNames[i])});
                    if (mesh != 0u)
                        tint(mesh);
                }
            }
        };

        // ---- func_0026F478: the swing of the parts of the kinds 0x250 / 0x251 ----
        // Four pairs of parts (children a, b; the kind keeps the pair's last positions at +slot / +slot + 0x10): the push on
        // each pair's parts (func_00270160) from how far b moved along the old a -> b axis, and from the pitch of the new one.
        template <class Env>
        struct PartSwing : Update<Env>
        {
            using B = Update<Env>;
            using B::B;
            static constexpr uint32_t kFrame = 0x130u;
            static constexpr bool kReturnsValue = false;
            static constexpr float kArm = std::bit_cast<float>(0x3CF5C28Fu);   // 0.03 a step of the swing
            static constexpr float kLength = std::bit_cast<float>(0x3DCCCCCDu); // 0.1: the part's own length scale

            // pair b: the part index a and b are read at (partNum > index), the last positions' offset, the func_00270160 calls
            // (first part index, count, the return addresses) and where the original keeps its locals (the first block's frame
            // is 0x10 higher than the others')
            struct Pair
            {
                uint32_t a, b, slot, shift, firstPart, count;
                uint32_t raPitch, raSin, raMagB, raMagA;
                uint32_t raSwing[3];
            };
            static constexpr Pair kPairs[4] = {
                {8u, 10u, 0x18A0u, 0x10u, 0u, 3u, 0x26F5D4u, 0x26F5E0u, 0x26F618u, 0x26F644u, {0x26F7CCu, 0x26F7E0u, 0x26F7F4u}},
                {14u, 16u, 0x18C0u, 0u, 3u, 3u, 0x26F8FCu, 0x26F908u, 0x26F940u, 0x26F96Cu, {0x26FAF4u, 0x26FB08u, 0x26FB1Cu}},
                {7u, 8u, 0x18E0u, 0u, 6u, 1u, 0x26FC24u, 0x26FC30u, 0x26FC68u, 0x26FC94u, {0x26FE1Cu, 0u, 0u}},
                {13u, 14u, 0x1900u, 0u, 7u, 1u, 0x26FF24u, 0x26FF30u, 0x26FF68u, 0x26FF94u, {0x27011Cu, 0u, 0u}},
            };

            // children[index] when partNum > index, else 0
            uint32_t part(uint32_t index) const
            {
                const uint32_t n = this->template f<uint8_t>(0x2B4u);
                if (!(index < n))
                    return 0u;
                const uint32_t children = this->template f<uint32_t>(0x278u);
                return this->template mem<uint32_t>(children + 4u * index);
            }

            void pair(const Pair &p)
            {
                float push = 0.0f, lean = 0.0f; // f22, f20: the two numbers func_00270160 gets
                const uint32_t partA = part(p.a);
                const uint32_t partB = part(p.b);
                if (partA != 0u && partB != 0u)
                {
                    const uint32_t kV = p.shift + 0x20u; // the vector the original hands the length callee
                    const uint32_t last = this->self + p.slot; // the last position of b; a's is 0x10 on
                    // the axis a -> b now (its pitch decides the push)
                    const Vec3 posB = this->loadXyz(partB + 0xB0u);
                    const Vec3 posA = this->loadXyz(partA + 0xB0u);
                    float w = 0.0f;
                    const Vec3 axis = B::subXyz(B::vec(posB, 1.0f), B::vec(posA, 1.0f), w);
                    float length = fadd(fmul(axis.x, axis.x), fmul(axis.z, axis.z));
                    length = ps2FpuSqrt(this->ctx->fcr31, length);
                    const float pitch = this->callF(C::capVu0Atan2, p.raPitch, {}, {axis.y, length});
                    const float sine = this->callF(C::capVu0Sin, p.raSin, {}, {-pitch});
                    // push: the sine of the pitch x 0.03 [fr] km_rate_em_mul_f22f0f1
                    const Vec3 nowB = this->loadXyz(partB + 0xB0u);
                    this->template local<float>(kV) = nowB.x;
                    this->template local<float>(kV + 4u) = nowB.y;
                    push = Enemy<Env>::mulShare(sine, kArm);
                    this->template local<float>(kV + 8u) = nowB.z;
                    this->template local<float>(kV + 12u) = 1.0f;
                    const float moveB = this->callF(C::capVu0MagnitudeXZ, p.raMagB, {word(this->spAt(kV)), word(last)}, {});
                    const Vec3 nowA = this->loadXyz(partA + 0xB0u);
                    this->template local<float>(kV) = nowA.x;
                    this->template local<float>(kV + 4u) = nowA.y;
                    this->template local<float>(kV + 8u) = nowA.z;
                    this->template local<float>(kV + 12u) = 1.0f;
                    this->callF(C::capVu0MagnitudeXZ, p.raMagA, {word(this->spAt(kV)), word(last + 0x10u)}, {}); // the result is not used
                    // the old axis: the last position of b - the last position of a
                    float w2 = 0.0f;
                    const Vec3 old = B::subXyz(this->loadVec(last), this->loadVec(last + 0x10u), w2);
                    // how far b has moved since, against that axis: 2 (old . move - 0.5), kept within -1 .. 1
                    const Vec3 nowB2 = this->loadXyz(partB + 0xB0u);
                    const Vec3 move = B::subXyz(B::vec(nowB2, 1.0f), this->loadVec(last), w2);
                    float along = fmul(old.x, move.x);
                    const float alongY = fmul(old.y, move.y), alongZ = fmul(old.z, move.z);
                    along = fadd(along, alongY);
                    along = fadd(along, alongZ);
                    along = fsub(along, 0.5f);
                    along = fadd(along, along);
                    if (flt(1.0f, along))
                        along = 1.0f;
                    if (flt(along, -1.0f))
                        along = -1.0f;
                    lean = fmul(-along, fmul(moveB, kLength));
                    // the last positions are now b's and a's
                    const Vec3 nowB3 = this->loadXyz(partB + 0xB0u);
                    this->template mem<float>(last) = nowB3.x;
                    this->template mem<float>(last + 4u) = nowB3.y;
                    this->template mem<float>(last + 8u) = nowB3.z;
                    const Vec3 nowA3 = this->loadXyz(partA + 0xB0u);
                    this->template mem<float>(last + 0x10u) = nowA3.x;
                    this->template mem<float>(last + 0x14u) = nowA3.y;
                    this->template mem<float>(last + 0x18u) = nowA3.z;
                }
                for (uint32_t i = 0; i < p.count; ++i)
                    this->call(C::func_00270160, p.raSwing[i], {this->s(), word(p.firstPart + i)}, {push, lean});
            }

            void run()
            {
                const int32_t no = this->template f<int32_t>(0x564u);
                if (no < 0x250 || no >= 0x252)
                    return;
                for (const Pair &p : kPairs)
                    pair(p);
                this->template f<uint32_t>(0x1940u) = 0u;
            }
        };

        // ---- func_00270338: the swing of the part 0x1D (the bust) ----
        // The push on the part is the angle, over a short arm, of the point the bone left behind since the last update (in the
        // bone's own space), x 0.5 x the speed rate; the part's pitch (+0x100) takes it and the speed (+0x1960) it adds to.
        template <class Env>
        struct BustSwing : Update<Env>
        {
            using B = Update<Env>;
            using B::B;
            static constexpr uint32_t kFrame = 0x100u;
            static constexpr bool kReturnsValue = false;
            static constexpr uint32_t kPartIndex = 0x1Du;
            static constexpr uint32_t kPush = 0x50u, kPoint = 0x60u, kInverse = 0x10u, kWork = 0x70u; // the frame
            static constexpr uint32_t kSwing = 0x1950u; // the push the enemy keeps (a cVec); +0x1960: the swing's speed
            static constexpr float kLimit = std::bit_cast<float>(0x3F060A92u); // 30 degrees: the part's pitch stays within +-
            static constexpr float kArm = std::bit_cast<float>(0x3CF5C28Fu);   // 0.03
            // jump table D_00445D10 (emNo 0x21A..0x25A): the kinds that swing; the rest (and any other) return at once
            static bool swings(int32_t no)
            {
                switch (no)
                {
                case 0x21A: case 0x21B: case 0x21C: case 0x21D: case 0x21E: case 0x225: case 0x22C: case 0x22D:
                case 0x22E: case 0x22F: case 0x248: case 0x249: case 0x24C: case 0x24D: case 0x24E: case 0x252:
                case 0x25A:
                    return true;
                default:
                    return false;
                }
            }

            void run()
            {
                if (!swings(this->template f<int32_t>(0x564u)))
                    return;
                const uint32_t n = this->template f<uint8_t>(0x2B4u); // partNum
                uint32_t part = 0u;
                if (kPartIndex < n)
                {
                    const uint32_t children = this->template f<uint32_t>(0x278u);
                    part = this->template mem<uint32_t>(children + 4u * kPartIndex);
                }
                if (part == 0u)
                    return;
                this->setLocalVec(kPush, 0.0f, 0.0f, 0.0f, 1.0f);
                // the enemy's move since the last update (position - posA): x and z go to the push
                const uint32_t pos = this->template f<uint32_t>(0xF0u);
                const __m128 a = this->loadVec(pos), moved = PS2_VSUB(a, this->loadVec(this->self + 0x490u));
                this->storeVec(this->spAt(kWork), PS2_VBLEND(a, moved, _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                this->storeVec(this->spAt(kPoint), this->loadVec(this->spAt(kWork)));
                const float x = this->template local<float>(kPoint), z = this->template local<float>(kPoint + 8u);
                this->template local<float>(kPush) = x;
                this->template local<float>(kPush + 8u) = z;
                this->template local<uint32_t>(kPush + 4u) = 0u;
                // the swing's push (+0x1950) takes it, then goes through the bone's inverse matrix (part + 0x80)
                const __m128 swing = this->loadVec(this->self + kSwing), added = PS2_VADD(swing, this->loadVec(this->spAt(kPush)));
                this->storeVec(this->self + kSwing, PS2_VBLEND(swing, added, _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
                const uint32_t matrix = part + 0x80u;
                this->call(C::MtxInverse, 0x270424u, {word(this->spAt(kInverse)), word(matrix)});
                this->storeVec(this->spAt(kWork), this->loadVec(this->self + kSwing));
                this->call(C::sceVu0ApplyMatrix, 0x27043Cu, {word(this->spAt(kWork)), word(this->spAt(kInverse)), word(this->spAt(kWork))});
                this->storeVec(this->spAt(kPoint), this->loadVec(this->spAt(kWork)));
                if (rate::k() > 1u) // [fr] km_rate_em_swing_point: the point the bone left behind, as the whole 30 FPS frame's move
                {
                    const float k = static_cast<float>(rate::k());
                    const auto px = this->template local<float>(kPoint), py = this->template local<float>(kPoint + 4u), pz = this->template local<float>(kPoint + 8u);
                    const float px0 = px, py0 = py, pz0 = pz;
                    px = px0 * k;
                    py = py0 * k;
                    pz = kArm + (pz0 - kArm) * k;
                }
                const float f0 = this->template local<float>(kPoint), f1 = this->template local<float>(kPoint + 8u);
                float f13 = fmul(f0, f0);
                const float f12 = this->template local<float>(kPoint + 4u);
                const float f2s = fmul(f1, f1);
                this->template local<float>(kPush) = f0;
                this->template local<float>(kPush + 4u) = f12;
                this->template local<float>(kPush + 8u) = f1;
                f13 = fadd(f13, f2s);
                f13 = ps2FpuSqrt(this->ctx->fcr31, f13);
                // the push's pitch (negated), within +-30 degrees, x 0.5 x the speed rate: added to the part's pitch (+0x100), and
                // the swing's speed (+0x1960) x the rate too; past the limit the pitch stays at it and the speed stops
                float lean = -this->callF(C::capVu0Atan2, 0x27047Cu, {}, {f12, f13});
                if (flt(kLimit, lean))
                    lean = kLimit;
                if (flt(lean, -kLimit))
                    lean = -kLimit;
                const float rate = this->template f<float>(0x5A8u); // speedRate
                lean = fmul(lean, 0.5f);
                const auto pitch = this->template mem<float>(part + 0x100u);
                const auto speed = this->template f<float>(0x1960u);
                float turned = pitch;
                turned = fadd(turned, fmul(lean, rate));
                pitch = turned;
                const float speedNow = speed, rate2 = this->template f<float>(0x5A8u);
                turned = fadd(turned, fmul(speedNow, rate2));
                pitch = turned;
                if (flt(kLimit, turned))
                {
                    pitch = kLimit;
                    speed = 0.0f;
                }
                const float pitchNow = pitch;
                if (flt(pitchNow, -kLimit))
                {
                    pitch = -kLimit;
                    speed = 0.0f;
                }
                // the speed fades (1 - 0.2 rate) and is pushed back by the pitch; the push goes to the bone's space
                const float rate3 = this->template f<float>(0x5A8u);
                const float fade = fsub(1.0f, fmul(rate3, bitsToFloat(0x3E4CCCCDu)));
                const float speedLeft = speed;
                float v = fmul(speedLeft, fade);
                speed = v;
                const float pitchLast = pitch;
                this->template local<float>(kPush + 8u) = kArm;
                this->template local<uint32_t>(kPush) = 0u;
                this->template local<uint32_t>(kPush + 4u) = 0u;
                v = fadd(v, fmul(fmul(-pitchLast, 0.5f), rate3));
                speed = v;
                this->call(C::sceVu0ApplyMatrix, 0x270590u, {word(this->spAt(kPush)), word(matrix), word(this->spAt(kPush))});
                // the push, in the enemy's space again, is the swing (a copy onto itself never happens: sp != +0x1950)
                this->template f<float>(kSwing) = this->template local<float>(kPush);
                this->template f<float>(kSwing + 4u) = this->template local<float>(kPush + 4u);
                this->template f<float>(kSwing + 8u) = this->template local<float>(kPush + 8u);
            }
        };

        // ---- func_00208BE0: the enemies' common update ----
        template <class Env>
        struct CommonUpdate : Update<Env>
        {
            using B = Update<Env>;
            using B::B;
            using B::call;
            using B::callF;
            template <class T>
            T get(uint32_t offset) const { return B::template get<T>(offset); }
            template <class T>
            void put(uint32_t offset, T v) const { B::template put<T>(offset, v); }
            template <class T>
            T rd(uint32_t address) const { return B::template rd<T>(address); }
            template <class T>
            void wr(uint32_t address, T v) const { B::template wr<T>(address, v); }
            static constexpr uint32_t kFrame = 0x130u;
            static constexpr bool kReturnsValue = false;
            static constexpr uint32_t kGetplayer = 0x2DB6B0u, kSeCall = 0x2CBA48u, kLevelPoints = 0x1FA280u, kSave = 0x569B70u;
            static constexpr uint32_t kVecA = 0x00u;    // the frame: a vector (the hand's point, the player's pole, the length's)
            static constexpr uint32_t kMatrix = 0x10u;  // the rotation of the 0x26A kind's offset (and the sight's difference)
            static constexpr uint32_t kBefore = 0x60u;  // the position before the push
            static constexpr uint32_t kMove = 0x70u;    // what the walls and the ground are asked, then the move
            static constexpr uint32_t kDelta = 0x80u;
            static constexpr uint32_t kWallOut = 0x90u, kFloorOut = 0x94u;
            static constexpr uint32_t kModeTable = 0x3BF1A0u; // the mode table (8 bytes a mode: delta, index, function)

            // the enemy view's front / behind (km_em_facing, km_em_facing_sp)
            float facing(float geneYaw) const
            {
                const auto read32 = [this](uint32_t address) { return static_cast<uint32_t>(this->template mem<uint32_t>(address)); };
                return kamite::enemy_view::facingYaw(kamite::enemy_view::view(), read32, this->self, geneYaw);
            }
            float facingSp(float geneYaw) const
            {
                const auto read32 = [this](uint32_t address) { return static_cast<uint32_t>(this->template mem<uint32_t>(address)); };
                const auto view = kamite::enemy_view::view();
                if (view.on && view.swap)
                    return kamite::enemy_view::facingYawFrom(view, read32, this->template local<float>(kVecA), this->template local<float>(kVecA + 8u));
                return geneYaw;
            }

            uint32_t player(uint32_t ra) { return call(kGetplayer, ra, {}); }
            static uint32_t sext16(int16_t v) { return static_cast<uint32_t>(static_cast<int32_t>(v)); }
            // a turn and its absolute value next to it
            void storeTurn(uint32_t offset, float turn) const
            {
                put<float>(offset, turn);
                put<float>(offset + 4u, flt(turn, 0.0f) ? -turn : turn);
            }
            float turnDest(uint32_t ra, uint32_t from, uint32_t to, float yaw) { return callF(C::Turn_dest, ra, {word(from), word(to)}, {yaw, kPi}); }
            void object(uint32_t target, uint32_t ra) { call(target, ra, {this->s()}); }

            // ---- the hit: the points it earns, the stun it gives, the sounds ----
            static int32_t stunBase(int32_t type) // the table at 0x42FFF0: 0 = the draws (the lists' base) of the types that stun
            {
                switch (type)
                {
                case 2: case 5: case 7: case 0x2B: return 1;
                case 3: return 2;
                case 0x2C: case 0x2D: return 0;
                case 0x34: case 0x35: return 3;
                default: return 4;
                }
            }
            // the kinds' lists (the tables at 0x4300C0 / 0x4302B0, the same grouping): 1 = the first list, 2 = the second, 0 = the rest
            static int32_t kindList(uint32_t emNo)
            {
                switch (emNo)
                {
                case 0x204: case 0x209: case 0x21F: case 0x220: case 0x221: case 0x222: case 0x223: case 0x244: case 0x24F: case 0x250: case 0x251:
                case 0x252: case 0x256: case 0x25B: case 0x260: case 0x264: case 0x265: case 0x26A: case 0x275: case 0x276: case 0x278: case 0x279:
                case 0x27E:
                    return 1;
                case 0x227: case 0x228: case 0x229: case 0x22A: case 0x22B: case 0x22C: case 0x22D: case 0x22E: case 0x22F: case 0x23A: case 0x241:
                case 0x24A: case 0x24B: case 0x25A:
                    return 2;
                default:
                    return 0;
                }
            }
            // the table at 0x4304A0: 1 = the quick (0.25) lists, 2 = the steady ones, 0 = the rest (0.5 or 0.25 by the flinch)
            static int32_t bigList(uint32_t emNo)
            {
                switch (emNo)
                {
                case 0x204: case 0x208: case 0x20B: case 0x20E: case 0x213: case 0x214: case 0x215: case 0x217: case 0x21C: case 0x21F: case 0x220:
                case 0x221: case 0x222: case 0x223: case 0x244: case 0x24F: case 0x25B: case 0x270: case 0x271: case 0x272: case 0x273: case 0x274:
                case 0x275: case 0x276: case 0x278: case 0x279:
                    return 1;
                case 0x250: case 0x251: case 0x252: case 0x256: case 0x260: case 0x264: case 0x265: case 0x26A: case 0x27E:
                    return 2;
                default:
                    return 0;
                }
            }

            void hitPoints()
            {
                put<uint8_t>(0x17B0u, 0xFu);
                if (get<int32_t>(0x16C4u) == 6)
                    put<float>(0x16C0u, 0.0f);
                const uint32_t rec = get<uint32_t>(0x698u);
                if (rec != 0u && rd<int16_t>(rec + 0x46u) == 0x2C)
                    return;
                if ((get<uint16_t>(0x3ACu) & 0x100u) != 0u)
                    call(kLevelPoints, 0x208D54u, {word(kSave), word(0xFu)});
                const int32_t type = rd<int16_t>(get<uint32_t>(0x698u) + 0x46u);
                uint32_t points = 0x10u, ra = 0x208DB8u;
                if (static_cast<uint32_t>(type - 1) < 0x2Bu)
                    switch (type)
                    {
                    case 7: case 0xE: case 0x2B:
                        points = 4u;
                        ra = 0x208D90u;
                        break;
                    case 2: case 5:
                        points = 0xCu;
                        ra = 0x208DA4u;
                        break;
                    case 1: case 0xC: case 0xD: case 0xF: case 0x10: case 0x1A:
                        points = 0x18u;
                        ra = 0x208DCCu;
                        break;
                    default:
                        break;
                    }
                call(kLevelPoints, ra, {word(kSave), word(points)});
            }

            void stun(uint32_t rec)
            {
                int32_t time = 0;
                const int32_t type = rd<int16_t>(rec + 0x46u);
                const uint32_t emNo = get<uint32_t>(0x564u);
                const uint32_t index = static_cast<uint32_t>(type - 2);
                const int32_t group = index < 0x34u ? stunBase(type) : 4;
                const bool inTable = emNo - 0x204u < 0x7Bu;
                if (group == 1)
                {
                    time = 0xA;
                    if (inTable)
                        time = kindList(emNo) == 1 ? 5 : kindList(emNo) == 2 ? 8 : 0xA;
                }
                else if (group == 2)
                {
                    const int32_t list = inTable ? bigList(emNo) : 0;
                    if (list == 2)
                        time = 0x23;
                    else
                    {
                        time = 0x1E;
                        float limit = 0.25f;
                        float r;
                        if (list == 1)
                            r = callF(0x31D000u, 0x208F00u, {}, {});
                        else if (get<uint8_t>(0x17C1u) == 0u)
                        {
                            r = callF(0x31D000u, 0x208EE8u, {}, {});
                            limit = 0.5f;
                        }
                        else
                            r = callF(0x31D000u, 0x208ED8u, {}, {});
                        if (flt(r, limit))
                            time = 0x3E7;
                    }
                }
                else if (group == 3)
                    time = 0x32;
                else if (group == 4)
                {
                    time = 0xF;
                    if (inTable)
                        time = kindList(emNo) == 1 ? 8 : kindList(emNo) == 2 ? 0xC : 0xF;
                    const uint32_t r = this->irand(0x208E8Cu);
                    time = static_cast<int32_t>(static_cast<uint32_t>(time) << (r & 1u));
                }
                if (fle(get<float>(0x17CCu), 0.0f) && time > 0)
                {
                    if ((get<uint16_t>(0x3ACu) & 0x100u) != 0u)
                        time += time * 2;
                    call(0x28ED28u, 0x208F74u, {this->s(), word(static_cast<uint32_t>(time))});
                }
            }

            void hitSounds()
            {
                const uint32_t rec = get<uint32_t>(0x698u);
                if (rec == 0u)
                    return;
                bool announce = true;
                const int32_t bank = rd<int32_t>(rec + 0x40u);
                const int32_t se = rd<int16_t>(rec + 0x44u);
                if (bank == 0)
                {
                    const int32_t slot = get<int32_t>(0x17C4u);
                    if (slot != -1)
                    {
                        const int32_t key = get<int16_t>(0x17C8u);
                        this->sound(0x208FC4u, static_cast<uint32_t>(slot), static_cast<uint32_t>(key));
                        if (se == 0xA || se == 0x64)
                            announce = false;
                    }
                }
                if (!announce)
                    return;
                if (bank != -1)
                    this->sound(0x209010u, static_cast<uint32_t>(bank), static_cast<uint32_t>(se));
                else
                    this->sound(0x20903Cu, 0u, 0xAu);
            }

            // ---- the flags, the countdowns, the timers ----
            void timers()
            {
                uint32_t flags2 = get<uint32_t>(0x16D4u) & 0xFFB1DBBBu;
                const uint32_t flags = get<uint32_t>(0x16D0u) & 0x77288B82u;
                put<uint32_t>(0x16D0u, flags);
                put<uint32_t>(0x16D4u, flags2);
                put<uint8_t>(0x617u, (flags2 & 0x200000u) != 0u ? 1u : 0u);
                const uint32_t emNo = get<uint32_t>(0x564u);
                if (emNo == 0x260u || emNo == 0x264u || emNo == 0x265u || emNo == 0x26Au)
                    put<uint32_t>(0x16D0u, flags | 0x200000u);
                // [fr] the exact countdowns (km_fps60_em_cd_s2_*): the 1 -> 0 step is seen on the next 30 FPS frame
                for (const uint32_t offset : {0x16DCu, 0x16E0u, 0x16ECu})
                    if (const uint32_t v = this->exactLoad(offset); v != 0u)
                        put<uint32_t>(offset, v - 1u);
                if (get<int16_t>(0x54Au) <= 0)
                    put<uint32_t>(0x16ECu, 0u);
                if (get<int16_t>(0x17CAu) != 0)
                    this->countDown(this->template f<uint16_t>(0x17CAu)); // [fr] km_fps60_countdown
                const auto tick = [this](uint32_t offset)
                {
                    const float v = get<float>(offset);
                    if (flt(0.0f, v))
                        put<float>(offset, fsub(v, get<float>(0x5A8u)));
                };
                const float stunned = get<float>(0x17CCu);
                if (flt(0.0f, stunned))
                {
                    const float v = fsub(stunned, get<float>(0x5A8u));
                    put<float>(0x17CCu, v);
                    if (fle(v, 0.0f))
                    {
                        put<uint32_t>(0x5B4u, 0u);
                        flags2 = get<uint32_t>(0x16D4u) & 0xEFFFFFFFu;
                        put<uint32_t>(0x16D4u, flags2);
                    }
                }
                for (const uint32_t offset : {0x1714u, 0x16E4u, 0x1720u, 0x1724u, 0x1728u})
                    tick(offset);
                if (const uint32_t v = this->exactLoad(0x17B0u, 1u); v != 0u) // [fr] km_fps60_em_cd_s2_17b0_1
                    put<uint8_t>(0x17B0u, static_cast<uint8_t>(v - 1u));
                for (const uint32_t offset : {0x172Cu, 0x1730u, 0x173Cu, 0x1740u, 0x1744u, 0x1734u, 0x1748u, 0x174Cu, 0x1750u, 0x1760u, 0x1764u,
                                              0x1768u, 0x176Cu, 0x1770u})
                    tick(offset);
                if ((get<uint16_t>(0x3ACu) & 8u) != 0u)
                    put<float>(0x1754u, 10.0f);
                else
                    tick(0x1754u);
                if (get<uint32_t>(0x564u) == 0x224u)
                    if (const uint32_t orient = get<uint32_t>(0x704u); orient != 0u)
                        call(0x26AF20u, 0x209434u, {this->s(), word(orient), word(8u)});
                const float slide = get<float>(0x16C0u);
                if (flt(0.0f, slide) && !feq(slide, bitsToFloat(0x497423FEu)))
                    put<float>(0x16C0u, fsub(slide, get<float>(0x5A8u)));
            }

            // ---- the texture scroll, the collision unit, Gene's point and the distance to it ----
            void scrollAndDistance()
            {
                if (get<int16_t>(0x54Au) <= 0)
                    call(0x14E4D0u, 0x209518u, {this->s()}, {0.0f});
                else if (get<uint32_t>(0x564u) == 0x26Au)
                {
                    const float angle = this->template mem<float>(0x3BF8A8u);
                    const float sine = callF(C::capVu0Sin, 0x2094A0u, {}, {angle});
                    const float rate = get<float>(0x5A8u);
                    float scroll = fmul(sine, 0.5f);
                    const float step = fmul(rate, 10.0f);
                    scroll = fadd(scroll, 1.0f);
                    const float turned = fadd(this->template mem<float>(0x3BF8A8u), fmul(step, bitsToFloat(0x3C8EFA35u)));
                    scroll = fadd(scroll, scroll);
                    scroll = fmul(scroll, rate);
                    this->template mem<float>(0x3BF8A8u) = turned;
                    this->template mem<float>(0x3BF8A8u) = callF(0x1F7D48u, 0x2094F4u, {}, {turned});
                    call(0x14E4D0u, 0x209504u, {this->s()}, {scroll});
                }
                else
                    call(0x14E4D0u, 0x209504u, {this->s()}, {get<float>(0x5A8u)});
                call(0x1351D8u, 0x209534u, {word(0x462FC0u), this->s(), word(1u)});
                const uint32_t objFlags = get<uint32_t>(0x250u) & 0xFFFEFFFFu;
                put<uint32_t>(0x250u, objFlags);
                if (get<uint32_t>(0x564u) == 0x26Au)
                {
                    put<uint16_t>(0x2AEu, 0x1770u);
                    put<uint32_t>(0x250u, objFlags | 0x10000u);
                }
                object(0x20F310u, 0x209570u);
                put<uint16_t>(0x434u, static_cast<uint16_t>(get<uint16_t>(0x434u) & 0xFFF7u));
                const uint32_t gene = player(0x209584u);
                call(0x12A578u, 0x20959Cu, {word(this->spAt(kVecA)), word(gene)}, {3.0f});
                this->copy3(this->self + 0x1690u, this->spAt(kVecA));
                this->setLocalVec(kVecA, 0.0f, 0.0f, 0.0f, 1.0f);
                playerDist(gene);
            }

            void playerDist(uint32_t gene)
            {
                const uint32_t emNo = get<uint32_t>(0x564u);
                const uint32_t wall = this->self + 0x1690u;
                if (emNo == 0x264u)
                {
                    put<float>(0x618u, callF(C::capVu0MagnitudeSqXZ, 0x2095E4u, {word(wall), word(get<uint32_t>(0xF0u))}, {}));
                    uint32_t third = 0u;
                    if (3u < get<uint8_t>(0x2B4u))
                        third = rd<uint32_t>(get<uint32_t>(0x278u) + 0xCu);
                    if (third != 0u)
                        put<float>(0x618u, callF(C::capVu0MagnitudeSqXZ, 0x209620u, {word(wall), word(rd<uint32_t>(third + 0xF0u))}, {}));
                }
                else if (emNo == 0x26Au)
                {
                    const float zero = 0.0f;
                    call(0x147988u, 0x20963Cu, {word(this->spAt(kMatrix))}, {get<float>(0x104u)});
                    call(0x147C40u, 0x209654u, {word(this->spAt(kMatrix)), word(get<uint32_t>(0xF0u))});
                    this->template local<float>(kVecA) = zero;
                    this->template local<float>(kVecA + 8u) = bitsToFloat(0x41600000u);
                    this->template local<float>(kVecA + 4u) = zero;
                    call(C::sceVu0ApplyMatrix, 0x209678u, {word(this->spAt(kVecA)), word(this->spAt(kMatrix)), word(this->spAt(kVecA))});
                    const uint32_t genePos = rd<uint32_t>(gene + 0xF0u);
                    this->template local<float>(kVecA + 4u) = rd<float>(genePos + 4u);
                    put<float>(0x618u, callF(C::capVu0MagnitudeSqXZ, 0x209690u, {word(wall), word(this->spAt(kVecA))}, {}));
                    const uint32_t g1 = player(0x209698u);
                    const uint32_t at = rd<uint32_t>(g1 + 0xF0u);
                    storeTurn(0x75Cu, turnDest(0x2096ACu, this->spAt(kVecA), at, get<float>(0x104u)));
                    const uint32_t g2 = player(0x2096CCu);
                    const uint32_t from = rd<uint32_t>(g2 + 0xF0u);
                    const uint32_t g3 = player(0x2096D4u);
                    float yaw = rd<float>(g3 + 0x104u);
                    yaw = facingSp(yaw); // km_em_facing_sp
                    storeTurn(0x764u, turnDest(0x2096E8u, from, this->spAt(kVecA), yaw));
                }
                else
                    put<float>(0x618u, callF(C::capVu0MagnitudeSqXZ, 0x209620u, {word(wall), word(get<uint32_t>(0xF0u))}, {}));
            }

            // ---- the mode's own function (the table at 0x3BF1A0: a plain entry, or one through a vtable at self + offset) ----
            void modeUpdate()
            {
                const uint32_t mode = get<uint8_t>(0x2F4u);
                const uint32_t entry = kModeTable + mode * 8u;
                const int32_t index = rd<int16_t>(entry + 2u);
                const uint32_t base = sext16(rd<int16_t>(entry));
                uint32_t target, delta = base;
                if (index >= 0)
                {
                    const uint32_t vtable = rd<uint32_t>(this->self + sext16(rd<int16_t>(entry + 4u)));
                    const uint64_t slot = rd<uint64_t>(vtable + static_cast<uint32_t>(index) * 8u - 8u);
                    target = static_cast<uint32_t>(slot >> 32);
                    delta = sext16(static_cast<int16_t>(slot & 0xFFFFu)) + base;
                }
                else
                    target = rd<uint32_t>(entry + 4u);
                this->vcall(target, this->self + delta, 0x2097E0u);
            }

            // the collision units of the weapon, the 0x16F8 countdown
            void weapon()
            {
                const uint32_t rec = get<uint32_t>(0x698u);
                if (rec != 0u)
                {
                    const bool open = feq(get<float>(0x1770u), 0.0f);
                    const uint32_t second = get<uint32_t>(0x69Cu);
                    const uint32_t mode = open ? 1u : 0u;
                    call(0x1FD610u, open ? 0x209830u : 0x209810u, {word(rec), word(second), word(mode)});
                    call(0x1FD610u, open ? 0x209840u : 0x209820u, {word(get<uint32_t>(0x698u)), word(get<uint32_t>(0x6A0u)), word(mode)});
                }
                if (const uint32_t v = this->exactLoad(0x16F8u); v != 0u) // [fr] km_fps60_em_cd_s2_16f8_v1
                {
                    put<uint32_t>(0x16F8u, v - 1u);
                    put<uint32_t>(0x16D0u, get<uint32_t>(0x16D0u) | 0x1000u);
                }
            }

            // ---- shown or not, the alpha ----
            void fade(uint32_t objFlags)
            {
                // [fr] the conditional constants 0x209964, 0x2099AC, 0x209A00: 0.1 a 30 FPS frame
                const float step = rate::perFrame(0x3DCCCCCDu, 0x3D4CCCCDu, rate::Per::Div);
                const uint32_t flags = get<uint32_t>(0x16D0u);
                if ((flags & 0x08000000u) != 0u)
                    return;
                if (get<uint8_t>(0x1868u) != 0u)
                {
                    if ((flags & 0x8000u) != 0u && flt(bitsToFloat(0x44610000u), get<float>(0x618u)))
                    {
                        float alpha = get<float>(0x24Cu);
                        if (flt(1.0f, alpha))
                        {
                            put<float>(0x24Cu, 1.0f);
                            alpha = get<float>(0x24Cu);
                        }
                        alpha = fsub(alpha, step);
                        const uint32_t before = get<uint32_t>(0x250u);
                        put<uint32_t>(0x250u, before | 0x10u);
                        put<float>(0x24Cu, alpha);
                        if (fle(alpha, bitsToFloat(0x3E19999Au)))
                        {
                            put<uint32_t>(0x24Cu, 0u);
                            put<uint32_t>(0x250u, (before | 0x12u) & 0xFFFFFFEFu);
                        }
                        return;
                    }
                    const float alpha = fadd(get<float>(0x24Cu), step);
                    put<float>(0x24Cu, alpha);
                    if (!fle(1.0f, alpha))
                        put<uint32_t>(0x250u, get<uint32_t>(0x250u) | 0x10u);
                    else
                    {
                        const uint32_t before = get<uint32_t>(0x250u);
                        put<float>(0x24Cu, 1.0f);
                        put<uint32_t>(0x250u, before & 0xFFFFFFEFu);
                    }
                    return;
                }
                const float alpha = fadd(get<float>(0x24Cu), step);
                put<float>(0x24Cu, alpha);
                if (!fle(1.0f, alpha))
                    put<uint32_t>(0x250u, objFlags | 0x10u);
                else
                {
                    put<float>(0x24Cu, 1.0f);
                    put<uint32_t>(0x250u, objFlags & 0xFFFFFFEFu);
                }
            }

            void display()
            {
                constexpr uint64_t kModePhase = 0x0000FFFF00000000ull, kBoth2 = 0x0000020200000000ull;
                bool hidden = (get<uint16_t>(0x3ACu) & 4u) != 0u || (get<uint32_t>(0x16D0u) & 0x20u) != 0u;
                if (!hidden)
                {
                    if (call(0x26EF60u, 0x209884u, {this->s()}) == 0u)
                        hidden = true;
                    else
                        hidden = (get<uint32_t>(0x16D0u) & 0x38000u) != 0u;
                }
                if (hidden)
                    put<uint32_t>(0x258u, get<uint32_t>(0x258u) | 0x80000000u);
                if ((get<uint64_t>(0x2F0u) & kModePhase) != kBoth2)
                    object(0x14FB48u, 0x2098DCu);
                const uint32_t objFlags = get<uint32_t>(0x250u) & 0xFFFFFFFDu;
                const bool both2 = (get<uint64_t>(0x2F0u) & kModePhase) == kBoth2;
                put<uint32_t>(0x250u, objFlags);
                if (!both2)
                    fade(objFlags);
                if (get<uint8_t>(0x623u) != 0u)
                    put<uint32_t>(0x250u, get<uint32_t>(0x250u) | 2u);
                const uint32_t arm = this->self + 0x448u;
                const auto calcParts = [&](uint32_t ra0)
                {
                    object(0x149EB8u, ra0);
                    call(0x152A20u, ra0 + 0xCu, {word(arm), this->s()});
                    object(0x14A038u, ra0 + 0x14u);
                    object(0x2714E8u, ra0 + 0x1Cu);
                };
                if ((get<uint32_t>(0x16D0u) & 0x8000u) != 0u && get<uint8_t>(0x1868u) != 0u)
                {
                    if (call(0x26EF60u, 0x209A80u, {this->s()}) != 0u && flt(0.0f, get<float>(0x24Cu)))
                    {
                        object(0x275668u, 0x209AACu);
                        calcParts(0x209AB4u);
                    }
                    object(0x268508u, 0x209AD8u);
                    object(0x2685D0u, 0x209AE0u);
                    object(0x268DC8u, 0x209AE8u);
                    object(0x269AC0u, 0x209AF0u);
                    object(0x269B50u, 0x209AF8u);
                    object(0x26A018u, 0x209B00u);
                    object(0x274D18u, 0x209B08u);
                }
                else
                {
                    object(0x26A3D8u, 0x209B18u);
                    object(0x26A558u, 0x209B20u);
                    object(0x273F98u, 0x209B28u);
                    object(0x26EB20u, 0x209B30u);
                    object(0x275668u, 0x209B38u);
                    if (call(0x26EF60u, 0x209B40u, {this->s()}) != 0u || get<uint8_t>(0x1868u) == 0u)
                        calcParts(0x209B5Cu);
                    object(0x268508u, 0x209B80u);
                    object(0x2685D0u, 0x209B88u);
                    object(0x268788u, 0x209B90u);
                    object(0x268DC8u, 0x209B98u);
                    object(0x269AC0u, 0x209BA0u);
                    object(0x269B50u, 0x209BA8u);
                    object(0x26A018u, 0x209BB0u);
                    object(0x26A200u, 0x209BB8u);
                    object(0x272DD8u, 0x209BC0u);
                    object(0x26F478u, 0x209BC8u);
                    object(0x270338u, 0x209BD0u);
                    object(0x274D18u, 0x209BD8u);
                }
                object(0x273748u, 0x209BE0u);
            }

            // ---- the push by the walls and the ground, the fall, the reaction of the kinds ----
            void body()
            {
                this->setLocalVec(kBefore, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t start = get<uint32_t>(0xF0u);
                if (start != this->spAt(kBefore))
                    this->copy3(this->spAt(kBefore), start);
                put<uint32_t>(0x474u, 0u);
                put<uint32_t>(0x480u, 0u);
                put<uint32_t>(0x488u, 0u);
                put<float>(0x484u, 1.0f);
                call(0x1348E8u, 0x209C34u, {word(0x462FC0u), this->s()}); // the body push: frame_patches' bodyPush tells it by this return address
                if (get<uint32_t>(0x564u) != 0x26Au)
                {
                    if ((get<uint32_t>(0x16D0u) & 0x20000u) == 0u)
                    {
                        this->setLocalVec(kMove, 0.0f, 0.0f, 0.0f, 1.0f);
                        const uint32_t reach = (get<uint16_t>(0x3ACu) & 4u) != 0u ? 0x124u : 0u;
                        const float radius = get<float>(0x16CCu);
                        if (call(0x132DA0u, 0x209C84u, {this->s(), word(this->spAt(kMove)), word(reach), word(this->spAt(kWallOut)), word(0u), word(0u)}, {radius}) != 0u)
                        {
                            const float x = this->template local<float>(kMove);
                            wr<float>(get<uint32_t>(0xF0u), x);
                            const uint32_t pos = get<uint32_t>(0xF0u);
                            wr<float>(pos + 8u, this->template local<float>(kMove + 8u));
                        }
                    }
                    if ((get<uint32_t>(0x16D0u) & 0x10000u) == 0u)
                        ground();
                }
                const uint32_t pos = get<uint32_t>(0xF0u);
                const __m128 now = this->loadVec(pos), before = this->loadVec(this->spAt(kBefore));
                const __m128 moved = PS2_VBLEND(now, PS2_VSUB(now, before), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)));
                this->storeVec(this->spAt(kDelta), moved);
                this->storeVec(this->spAt(kMove), moved);
                this->copy3(this->self + 0x550u, this->spAt(kMove));
                object(0x2751F0u, 0x209DE8u);
                const uint32_t pos2 = get<uint32_t>(0xF0u);
                if (this->self + 0x490u != pos2)
                    this->copy3(this->self + 0x490u, pos2);
                if (get<uint8_t>(0x2F4u) != 2u)
                {
                    const uint32_t mine = get<uint32_t>(0xF0u);
                    const uint32_t gene = player(0x209E28u);
                    const float floor = fsub(rd<float>(rd<uint32_t>(gene + 0xF0u) + 4u), 50.0f);
                    if (flt(rd<float>(mine + 4u), floor)) // fell far below Gene: out of the fight
                    {
                        put<uint8_t>(0x2F5u, 2u);
                        put<uint8_t>(0x2F7u, 1u);
                        put<uint16_t>(0x54Au, 0u);
                        put<uint8_t>(0x2F4u, 2u);
                        put<uint8_t>(0x2F6u, 0u);
                    }
                }
                if ((get<uint16_t>(0x3ACu) & 0x800u) != 0u)
                    call(0x292F70u, 0x209E84u, {word(0x5864F0u), word(get<uint32_t>(0xF0u))});
                if ((get<uint32_t>(0x16D0u) & 2u) != 0u)
                    call(0x2930B8u, 0x209E9Cu, {word(0x5864F0u)});
                const uint32_t reaction = call(0x26F1D8u, 0x209EA4u, {this->s()});
                bool react;
                if (reaction != 0u && get<int16_t>(0x54Au) > 0 && (get<uint16_t>(0x3ACu) & 0xCu) == 0u)
                    react = true;
                else if ((get<uint32_t>(0x16D0u) & 0x40000u) == 0u)
                {
                    put<uint8_t>(0x620u, 0u);
                    react = false;
                }
                else
                    react = true;
                if (react)
                    kindReaction(get<uint32_t>(0x564u));
                if (get<int32_t>(0x16C4u) == 0x10 && flt(0.0f, get<float>(0x16C0u)))
                    this->template mem<uint8_t>(0x586A30u) = 0xAu;
            }

            // the fall: gravity (+0x170C) on the vertical speed (+0x1710), the ground under the feet
            void ground()
            {
                this->setLocalVec(kMove, 0.0f, 0.0f, 0.0f, 1.0f);
                const float reach = 10.0f;
                float floor;
                if (call(0x1329C0u, 0x209CD8u, {this->s(), word(this->spAt(kMove)), word(this->self + 0x480u), word(this->spAt(kFloorOut))}, {reach}) != 0u)
                {
                    const uint32_t record = this->template local<uint32_t>(kFloorOut);
                    floor = this->template local<float>(kMove + 4u);
                    put<uint32_t>(0x474u, rd<uint16_t>(record));
                }
                else
                {
                    const uint32_t pos = get<uint32_t>(0xF0u);
                    put<float>(0x484u, 1.0f);
                    floor = fsub(rd<float>(pos + 4u), reach);
                    put<uint32_t>(0x480u, 0u);
                    put<uint32_t>(0x488u, 0u);
                }
                const float speed = fsub(get<float>(0x1710u), fmul(get<float>(0x170Cu), get<float>(0x5A8u)));
                put<float>(0x1710u, speed);
                if (flt(speed, -1.0f))
                    put<float>(0x1710u, -1.0f);
                put<uint32_t>(0x16D0u, get<uint32_t>(0x16D0u) & 0xFBFFFFFFu);
                const float fall = get<float>(0x1710u);
                const float rate = get<float>(0x5A8u);
                const uint32_t pos = get<uint32_t>(0xF0u);
                const float y = rd<float>(pos + 4u);
                wr<float>(pos + 4u, fadd(y, fmul(fall, rate)));
                const uint32_t pos2 = get<uint32_t>(0xF0u);
                if (flt(rd<float>(pos2 + 4u), floor))
                {
                    wr<float>(pos2 + 4u, floor);
                    put<uint32_t>(0x1710u, 0u);
                    put<uint32_t>(0x16D0u, get<uint32_t>(0x16D0u) | 0x4000000u);
                }
            }

            // what the kinds do when hit (the table at 0x430690 by kind - 0x200)
            void kindReaction(uint32_t emNo)
            {
                if (emNo - 0x200u >= 0x7Fu)
                    return;
                switch (emNo)
                {
                case 0x220: case 0x221: case 0x222:
                    if (get<int16_t>(0x54Au) < 6)
                        object(0x2DC740u, 0x209F20u);
                    else
                        object(0x2DCD50u, 0x209F44u);
                    return;
                case 0x223: case 0x241: case 0x250: case 0x251: case 0x256: case 0x260: case 0x264: case 0x265: case 0x26A: case 0x275: case 0x276:
                case 0x278: case 0x279: case 0x27E:
                    if ((get<uint32_t>(0x16D0u) & 0x800000u) == 0u)
                        object(0x2DCD50u, 0x209F44u);
                    return;
                case 0x212: case 0x219: case 0x230: case 0x231: case 0x232: case 0x233: case 0x234: case 0x235: case 0x236: case 0x237: case 0x238:
                case 0x239: case 0x23C: case 0x23D: case 0x23E: case 0x23F: case 0x253: case 0x254: case 0x255: case 0x257: case 0x258: case 0x259:
                case 0x25C: case 0x25D: case 0x25E: case 0x25F: case 0x261: case 0x262: case 0x263: case 0x266: case 0x267: case 0x268: case 0x269:
                case 0x26B: case 0x26C: case 0x26D: case 0x26E: case 0x26F: case 0x277: case 0x27A: case 0x27B: case 0x27C: case 0x27D:
                    return;
                default:
                    object(0x2DCD50u, 0x209F44u);
                    return;
                }
            }

            // the stagger's cry: every 20 or 40 updates while the enemy is down (+0x16D4 bit 29), its countdown (+0x186C)
            void cry()
            {
                if ((get<uint32_t>(0x16D4u) & 0x20000000u) == 0u || get<int16_t>(0x54Au) <= 0)
                    return;
                const int32_t seen = this->guardLoad(get<int8_t>(0x186Cu), 1, 0x186Cu); // [fr] km_fps60_cd_guard_s2_186c_b
                if (seen > 0)
                {
                    this->countDown(this->template f<uint8_t>(0x186Cu)); // [fr] km_fps60_countdown
                    return;
                }
                const uint32_t r = this->irand(0x209FC0u);
                if ((r & 1u) != 0u)
                {
                    this->sound(0x209FF0u, 1u, 0x1Eu);
                    put<uint8_t>(0x186Cu, 0x28u);
                }
                else
                {
                    this->sound(0x20A01Cu, 1u, 0x1Fu);
                    put<uint8_t>(0x186Cu, 0x14u);
                }
            }

            // Gene near and in the enemy's sight: the action button
            void sight()
            {
                if ((get<uint32_t>(0x16D0u) & 0x1000000u) == 0u)
                    return;
                const uint32_t g1 = player(0x20A040u);
                const uint32_t v1 = rd<uint32_t>(g1 + 0x214u);
                const uint32_t geneVec = this->vcall(rd<uint32_t>(v1 + 0x84u), g1 + sext16(rd<int16_t>(v1 + 0x80u)), 0x20A054u);
                const uint32_t v2 = get<uint32_t>(0x214u);
                const uint32_t selfVec = this->vcall(rd<uint32_t>(v2 + 0x6Cu), this->self + sext16(rd<int16_t>(v2 + 0x68u)), 0x20A06Cu);
                this->setLocalVec(kMatrix, 0.0f, 0.0f, 0.0f, 1.0f);
                const __m128 a = this->loadVec(geneVec), b = this->loadVec(selfVec);
                const __m128 diff = PS2_VBLEND(a, PS2_VSUB(a, b), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)));
                this->storeVec(this->spAt(kMatrix), diff);
                this->storeVec(this->spAt(kVecA), this->loadVec(this->spAt(kMatrix)));
                const float lengthSq = callF(0x1F7E28u, 0x20A094u, {word(this->spAt(kVecA))}, {});
                if (!flt(lengthSq, 64.0f))
                    return;
                const uint32_t g2 = player(0x20A0B8u);
                const uint32_t v3 = rd<uint32_t>(g2 + 0x214u);
                const uint32_t one = this->vcall(rd<uint32_t>(v3 + 0x84u), g2 + sext16(rd<int16_t>(v3 + 0x80u)), 0x20A0CCu);
                const uint32_t g3 = player(0x20A0D4u);
                const uint32_t v4 = rd<uint32_t>(g3 + 0x214u);
                const uint32_t two = this->vcall(rd<uint32_t>(v4 + 0x8Cu), g3 + sext16(rd<int16_t>(v4 + 0x88u)), 0x20A0E8u);
                const uint32_t v5 = get<uint32_t>(0x214u);
                const uint32_t three = this->vcall(rd<uint32_t>(v5 + 0x6Cu), this->self + sext16(rd<int16_t>(v5 + 0x68u)), 0x20A100u);
                const float y = rd<float>(two + 4u);
                if (call(0x2DA2D0u, 0x20A11Cu, {word(one), word(three)}, {y, bitsToFloat(0x3FA78D36u)}) != 0u)
                    call(0x1F7858u, 0x20A144u, {word(0x568288u), word(3u), word(0x1Bu), word(0x12u), word(0u), word(0u), word(0u)});
            }

            void run()
            {
                if ((rd<uint32_t>(0x747A78u) & 0x40000000u) != 0u)
                    return;
                if (call(0x1FE358u, 0x208C30u, {word(0x574380u)}) != 0u)
                    return;
                if (get<uint32_t>(0x564u) == 0x23Bu)
                    put<uint16_t>(0x54Au, get<uint16_t>(0x548u));
                // the turns to Gene and his to the enemy (the AI's in front / behind)
                const uint32_t pos = get<uint32_t>(0xF0u);
                const uint32_t gene = player(0x208C58u);
                const uint32_t genePos = rd<uint32_t>(gene + 0xF0u);
                storeTurn(0x75Cu, turnDest(0x208C7Cu, pos, genePos, get<float>(0x104u)));
                const uint32_t g1 = player(0x208C9Cu);
                const uint32_t g1Pos = rd<uint32_t>(g1 + 0xF0u);
                const uint32_t g2 = player(0x208CA4u);
                const float geneYaw = facing(rd<float>(g2 + 0x104u)); // km_em_facing
                storeTurn(0x764u, turnDest(0x208CB8u, g1Pos, get<uint32_t>(0xF0u), geneYaw));
                const uint32_t flags2 = get<uint32_t>(0x16D4u) & 0xFFFFBFFFu;
                put<int16_t>(0x17C8u, 0);
                put<int32_t>(0x17C4u, -1);
                put<uint32_t>(0x16D4u, flags2);
                if (call(0x20A178u, 0x208CFCu, {this->s()}) != 0u)
                {
                    hitPoints();
                    if (const uint32_t rec = get<uint32_t>(0x698u); rec != 0u)
                        stun(rec);
                    object(0x271810u, 0x208F7Cu);
                    hitSounds();
                }
                timers();
                scrollAndDistance();
                put<uint32_t>(0x258u, get<uint32_t>(0x258u) & 0x7FFFFFFFu);
                if ((get<uint16_t>(0x3ACu) & 0x424u) != 0u)
                    put<uint32_t>(0x258u, get<uint32_t>(0x258u) | 0x80000000u);
                const uint32_t objFlags = get<uint32_t>(0x250u) & 0xFFFBFFFFu;
                put<uint32_t>(0x250u, objFlags);
                if (get<uint32_t>(0x564u) == 0x264u)
                    put<uint32_t>(0x250u, objFlags | 0x40000u);
                modeUpdate();
                weapon();
                display();
                body();
                cry();
                sight();
            }
        };

        template <template <class> class Fn, class Env>
        bool native(Env &env, R5900Context *ctx)
        {
            Fn<Env> h(env, ctx, Fn<Env>::kFrame);
            if (!h.enter(kObjectSize, Fn<Env>::kFrame))
                return false;
            if constexpr (Fn<Env>::kReturnsValue)
                ee::setS32(ctx, ee::v0, h.run());
            else
                h.run();
            return h.leave();
        }
    }

    void registerUpdateNatives()
    {
        const auto add = [](const char *name, uint32_t address, uint32_t size, bool returns, bool (*real)(RealEnv &, R5900Context *),
                            bool (*shadow)(ShadowEnv &, R5900Context *))
        {
            NativeFunction fn = handlerNative(name, address, size, "em_update", true, real, shadow);
            fn.returns = returns ? NativeFunction::kReturnsV0 : 0u;
            kamite::native::registerFunction(fn);
        };
        add("cEm00_ckInView", 0x26EF60u, 0x180u, true, &guest::onFiber<&native<InView, RealEnv>>, &native<InView, ShadowEnv>);
        add("func_00268788", 0x268788u, 0x640u, false, &guest::onFiber<&native<AngerLook, RealEnv>>, &native<AngerLook, ShadowEnv>);
        add("func_0026F478", 0x26F478u, 0xCE8u, false, &guest::onFiber<&native<PartSwing, RealEnv>>, &native<PartSwing, ShadowEnv>);
        add("func_00270338", 0x270338u, 0x2A0u, false, &guest::onFiber<&native<BustSwing, RealEnv>>, &native<BustSwing, ShadowEnv>);
        add("func_00208BE0", 0x208BE0u, 0x1598u, false, &guest::onFiber<&native<CommonUpdate, RealEnv>>, &native<CommonUpdate, ShadowEnv>);
    }
}
