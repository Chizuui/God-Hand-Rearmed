// The effects' emitters (Native 60 FPS, the effects' move pass, batch 2: claude/native-60-map.md "Effects' move pass, batch
// 2"): func_003029C0, an emitter's update (the decomp's src/cod/003029c0.c), func_003041B8, the ring emitter's (from the
// disassembly), and the emission test both call, func_003035D0 (from the disassembly).
//
// An emitter follows what it hangs on, counts its time and, when its interval is up, emits particles. Creating one stays the
// recompiled code's (PullEsp, the emitter's slot 6 with the game's rolls, the class's set-up: guest calls, K's Q1), so both
// natives run on fibers. The plain emitter's matrices are computed here (esp_node.h), before any guest call: a value out of
// range declines with nothing changed. Their calls' cycles are charged one by one where the original's segment ends. The ring's
// (151 of the disc's 10,194 emitters) are guest calls, as in the original.
//
// Frame-rate lines are marked [fr]: at k = 1 they do nothing. At k > 1 every counter takes the game's slow-motion path, by the
// effect rate: the six fps60 patches of the recompiled functions (recomp/kamite.toml "Effects at 60 FPS"; compared equal at 60, Dec
// 6). Two rules the patches lack are fixed here (kRateFix: the shadow compares at 30): the emission test reads the time its 30 FPS
// frame ends on (frameTime; it cut the first update's 0.5 to 0, so every effect started an update late), and a ring turns a k-th
// of its speed an update. And the clock's two (EspAnim.cpp): slowed in the roulette as at 30, counting k-ths of a hundredth.

#include "kamite/game/effects/esp_node.h"
#include "kamite/game/guest_call.h"
#include "kamite/game/view/espEmitter.h"
#include "ps2_runtime_macros.h"

namespace kamite::game::effects
{
    namespace
    {
        using kamite::native::bitsFloat;
        using kamite::native::floatBits;
        using kamite::native::NativeFunction;
        using kamite::native::plainRam;
        using kamite::native::Ra;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;
        using kamite::native::Vec4;
        using kamite::native::motion::Mat4;

        constexpr uint32_t kUpdate = 0x3029C0u, kUpdateSize = 0x488u, kUpdateFrame = 0x130u;
        constexpr uint32_t kRing = 0x3041B8u, kRingSize = 0x678u, kRingFrame = 0x240u;
        constexpr uint32_t kEmitterBytes = 0x260u, kRecBytes = 0x2C8u, kOwnerBytes = 0x2F8u, kAnchorBytes = 0xC0u, kVtBytes = 0x58u;

        // The callees (the decomp's names).
        constexpr uint32_t kPullEsp = 0x2FAA88u;     // PullEsp(kind): a free particle slot, constructed
        constexpr uint32_t kKillEsp = 0x2FBE50u;     // UpdateObjByIndexedOp_2FBE50(esp)
        constexpr uint32_t kReleaseEsp = 0x2FCD60u;  // func_002FCD60(esp): off its emitter now
        constexpr uint32_t kDetach = 0x2B5CF0u;      // func_002B5CF0(node, parent)
        constexpr uint32_t kMarkFree = 0x3005D8u;    // func_003005D8(emitter): MoveEmitter destroys it
        constexpr uint32_t kWorldMatrix = 0x2B61B0u; // CallThenReturnPlusB0_002B6420_2B61B0(node): its world matrix, updated
        constexpr uint32_t kSetWorld = 0x2B6350u;    // func_002B6350(node, m)
        constexpr uint32_t kMtxCopy = 0x147528u, kMtxMultiply = 0x147548u, kMtxInitTransVec = 0x1476D0u, kMtxInitRotVec = 0x147728u;
        constexpr uint32_t kMtxInitScaleVec = 0x147A08u, kMtxGetScaleVec = 0x148160u, kAdjustTheta = 0x1F7D48u;

        constexpr uint32_t kEffectRate = 0x741DC0u, kGameRate = 0x747A14u, kFlags5E4 = 0x747A84u, kSlowmo = 0x20000u;

        // flags (+0x114)
        constexpr uint32_t kPlaced = 0x800000u, kClock = 0x1000000u, kAsleep = 0x4000000u, kEnded = 0x40000000u;
        // The record (EST) past the decomp's espEmitRec.
        constexpr uint32_t kRecPause = 0x2000u, kRecEndWithOwner = 0x48000u, kRecOwnerTurn = 0x400000u; // flags
        constexpr uint32_t kRecRandomSkip = 0x10000u;  // word 0: half of the updates emit nothing (its own seed)
        constexpr uint32_t kRecCount = 0xBCu, kRecInterval = 0xBDu, kRecRelease = 0xBEu, kRecRamp = 0x137u; // s8, u8, s8, s8
        constexpr uint32_t kRecRingEnd = 0x258u;       // float: the ring's speed factor at its end
        // The emitter past the decomp's espEmitter.
        constexpr uint32_t kSpin = 0x128u, kWait = 0x17Cu, kEnd = 0x188u, kRelease = 0x18Au, kSpeed = 0x1E0u, kSeed = 0x220u, kDue = 0x22Cu;
        constexpr uint32_t kRadius = 0x240u, kRadiusSpeed = 0x244u, kRadiusAdd = 0x248u, kRadiusDrag = 0x24Cu, kSpeedNow = 0x250u, kAxis = 0x254u;
        constexpr uint32_t kOwnerFlags = 0x250u, kOwnerMode = 0x2F4u; // cGameObj objFlags (< 0: gone), mode (2: dying)

        KM_NATIVE_INLINE float number(int32_t n) { return FPU_CVT_S_W(n); }
        KM_NATIVE_INLINE int32_t whole(float v) { return FPU_CVT_W_S(v); }
        KM_NATIVE_INLINE bool lessEqual(float a, float b) { return ee::fpuKey(floatBits(a)) <= ee::fpuKey(floatBits(b)); }
        KM_NATIVE_INLINE bool less(float a, float b) { return ee::fpuKey(floatBits(a)) < ee::fpuKey(floatBits(b)); }
        KM_NATIVE_INLINE bool equal(float a, float b) { return ee::fpuKey(floatBits(a)) == ee::fpuKey(floatBits(b)); }

        template <class Env>
        struct Emitter
        {
            Env &env;
            R5900Context *ctx;
            view::espEmitter<Env> em;
            uint32_t self, at;    // its guest address, its RAM offset
            uint32_t rec;         // its record's RAM offset
            uint32_t owner, anchor; // RAM offsets, 0 = none
            uint32_t sp, spRam;   // the original's frame
            NodeMath<Env> m;
            bool called = false;  // a guest call was made: no decline any more
            bool slowmo;          // the game's slow motion, [fr] or k > 1

            float f(uint32_t o) const { return m.f(at + o); }
            void setF(uint32_t o, float v) { m.setF(at + o, v); }
            template <class T>
            T get(uint32_t o) const { return em.template field<T>(o); }
            template <class T>
            T def(uint32_t o) const
            {
                T v;
                std::memcpy(&v, env.at(rec + o, sizeof(T)), sizeof(T));
                return v;
            }
            uint32_t recFlags() const { return def<uint32_t>(4u); }

            // The inline helpers' cycles, as the original charges them up to here.
            void charge()
            {
                for (; m.calls > 0; --m.calls)
                    env.checkpoint(8u);
                for (; m.loops > 0; --m.loops)
                    backEdge(env);
            }
            uint32_t guest(uint32_t target, Ra ra, std::initializer_list<uint32_t> args, int floats = 0, bool indirect = false)
            {
                charge();
                called = true;
                call(env, ctx, target, ra, args, floats, indirect);
                return ee::u32(ctx, ee::v0);
            }
            // A virtual method of `object` (its vtable's entry at `slot`: {s16 adjust, function}).
            uint32_t method(uint32_t object, uint32_t slot, Ra ra)
            {
                const auto [target, self_] = entry(object, slot);
                return guest(target, ra, {self_}, 0, true);
            }
            uint32_t method(uint32_t object, uint32_t slot, Ra ra, uint32_t arg)
            {
                const auto [target, self_] = entry(object, slot);
                return guest(target, ra, {self_, arg}, 0, true);
            }
            struct Entry
            {
                uint32_t target, self;
            };
            Entry entry(uint32_t object, uint32_t slot) const
            {
                const uint32_t vt = ee::read32(env, (object & PS2_RAM_MASK) + view::cNodeLayout::vt) & PS2_RAM_MASK;
                int16_t adjust;
                std::memcpy(&adjust, env.at(vt + 8u * slot, 2u), 2);
                return {ee::read32(env, vt + 8u * slot + 4u), object + static_cast<uint32_t>(static_cast<int32_t>(adjust))};
            }

            void end() // func_00302918
            {
                ++m.calls;
                em.flags() = em.flags() | kEnded;
            }
            // The frame counters: through the clock (func_002FA350: hundredths, rounded up, + the rate's share;
            // func_002FA3E0 the same counting down), or a whole frame.
            bool followsClock() const { return (recFlags() & kRecPause) == 0u && (em.flags() & kClock) != 0u; }
            bool clocked() const { return followsClock() || slowmo; }
            float unit() const { return rate::k() == 1u ? 100.0f : number(static_cast<int32_t>(100u * rate::k())); } // [fr]
            uint32_t ticks(uint32_t o) const
            {
                const float t = FPU_MUL_S(f(o), unit());
                const uint32_t n = static_cast<uint32_t>(whole(t));
                return n + (equal(FPU_SUB_S(t, number(static_cast<int32_t>(n))), bitsFloat(0u)) ? 0u : 1u);
            }
            uint32_t step() const // [fr] at k > 1 the 30 FPS frame's hundredths, in ticks of a k-th
            {
                if (rate::k() == 1u)
                    return static_cast<uint32_t>(whole(FPU_MUL_S(FPU_MUL_S(m.f(kEffectRate), m.f(kGameRate)), 100.0f)));
                const bool kept = followsClock() && (ee::read32(env, kFlags5E4) & kSlowmo) == 0u; // RAM: the plain rate (effectRateForFlag)
                const float now = FPU_MUL_S(kept ? rate::effectSlowRate() : m.f(kEffectRate), m.f(kGameRate));
                return static_cast<uint32_t>(whole(FPU_MUL_S(FPU_MUL_S(now, number(static_cast<int32_t>(rate::k()))), 100.0f)));
            }
            void clock(uint32_t o, bool down)
            {
                ++m.calls;
                const uint32_t n = ticks(o);
                setF(o, ps2FpuDivide(ctx->fcr31, number(static_cast<int32_t>(down ? n - step() : n + step())), unit()));
            }
            void stepTime(uint32_t o)
            {
                if (clocked())
                    clock(o, false);
                else
                    setF(o, FPU_ADD_S(f(o), 1.0f));
            }

            // [fr] A counter as the 30 FPS frame this update belongs to leaves it: the frame's whole-number tests pass on its
            // first update, as at 30. (On the frame's last update it reads a share too much; the whole part is the same at every
            // rate the game uses: 1, 0.1, 0.05 and 0.029 (2 hundredths) reach whole numbers on a frame's end.)
            float frameTime(uint32_t o) const
            {
                if (rate::k() == 1u)
                    return f(o);
                return ps2FpuDivide(ctx->fcr31, number(static_cast<int32_t>(ticks(o) + step() * (rate::k() - 1u))), unit());
            }

            // Where it is: its anchor's matrix (turned as its owner when the record says so) with its own rotation and offset
            // on top, or, on nothing, its own world matrix. false: decline.
            bool follow()
            {
                if (called || !m.childrenPlain(at))
                    return false;
                Mat4 world;
                bool localBuilt = false, worldBuilt = false;
                Mat4 local{};
                if (anchor != 0u)
                {
                    const bool ownerTurn = (recFlags() & kRecOwnerTurn) != 0u;
                    if (ownerTurn && owner == 0u)
                        return false; // (the original reads address 0x80)
                    world = m.MtxCopy((ownerTurn ? owner : anchor) + 0x80u);
                    if (ownerTurn)
                        world.r[3] = kamite::native::blend<7>(world.r[3], ee::read128(env, anchor + 0xB0u));
                    const Mat4 turn = m.MtxInitRotVec(at + view::espEmitterLayout::rot);
                    const Mat4 offset = m.MtxInitTransVec(at + view::espEmitterLayout::trans);
                    world = m.MtxMultiply(world, m.MtxMultiply(offset, turn));
                }
                else
                {
                    m.calls += 3; // func_002B61B0, cNode_updateWorldMatrix, func_002B6510
                    if (ee::read32(env, at + m.kWorldSet) != 0u)
                        world = m.readMat(at + view::cNodeLayout::matWorld);
                    else
                    {
                        ++m.calls; // func_002B5E50
                        if (em.base_().parent() != 0u)
                            return false;
                        local = m.localMatrix(at, localBuilt);
                        world = local;
                        m.calls += 2; // MtxCopy
                        worldBuilt = true;
                    }
                    m.calls += 2; // MtxCopy
                }
                const Vec3 angles = m.eulerAngles(world);
                if (!m.ok || !m.x.ok)
                    return false;
                if (localBuilt)
                {
                    m.writeMat(at + view::cNodeLayout::matLocal, local);
                    em.base_().flagC() = uint8_t{1};
                }
                if (worldBuilt)
                {
                    m.writeMat(at + view::cNodeLayout::matWorld, world);
                    ee::write32(env, at + m.kWorldSet, ee::read32(env, at + m.kWorldSet) | 1u);
                }
                m.setLocal(at, m.kRotation, angles);
                m.calls += 2; // ForwardVec3At30_147C60, func_00150710
                m.setLocal(at, m.kTranslation, {{kamite::native::lane<0>(world.r[3]), kamite::native::lane<1>(world.r[3]), kamite::native::lane<2>(world.r[3])}});
                return true;
            }
            bool selfMoving() const { return def<uint8_t>(0u) >= 0x80u; } // record byte 0 bit 7 (none on the disc)
            bool place()
            {
                if (selfMoving()) // its methods 9, 10, 7, 8
                {
                    method(self, 9u, Ra{0x302AF8u});
                    method(self, 10u, Ra{0x302B0Cu});
                    method(self, 7u, Ra{0x302B20u});
                    method(self, 8u, Ra{0x302B34u});
                }
                else if (!follow())
                    return false;
                em.flags() = em.flags() | kPlaced;
                return true;
            }

            // ---- func_003035D0: how many particles now (-1: decline) ----
            int32_t emission()
            {
                ++m.calls;
                const float time = number(whole(frameTime(view::espEmitterLayout::time)));
                if (lessEqual(time, number(em.delay())))
                    return 0;
                const int16_t last = get<int16_t>(kEnd);
                if (last > 0 && less(number(last), time))
                {
                    end();
                    return 0;
                }
                if ((def<uint32_t>(0u) & kRecRandomSkip) != 0u)
                {
                    ++m.calls; // func_0031D098
                    const uint32_t seed = get<uint32_t>(kSeed) * 0x19660Du + 0x3C6EF35Fu;
                    em.template field<uint32_t>(kSeed) = seed;
                    if ((seed & 7u) < 4u)
                        return 0;
                }
                // Not placed yet: one step went past the whole delay (fast motion). A self-moving one's calls would come from in here,
                // where the lockstep can't follow them: declined. No guest call was made before this (the ring is always placed).
                if ((em.flags() & kPlaced) == 0u && (selfMoving() || !place()))
                    return -1;
                const int8_t ramp = def<int8_t>(kRecRamp);
                const uint8_t interval = def<uint8_t>(kRecInterval);
                if (ramp == 0 && interval == 0u) // every frame
                {
                    if (clocked())
                    {
                        clock(kDue, false);
                        if (!lessEqual(1.0f, f(kDue)))
                            return 0;
                        setF(kDue, bitsFloat(0u));
                    }
                }
                else
                {
                    if (clocked())
                        clock(kWait, true);
                    else
                        setF(kWait, FPU_SUB_S(f(kWait), 1.0f));
                    if (!lessEqual(f(kWait), bitsFloat(0u)))
                        return 0;
                    float wait = number(interval);
                    if (ramp != 0) // the interval changes over its life
                    {
                        const float part = FPU_MUL_S(ps2FpuDivide(ctx->fcr31, frameTime(view::espEmitterLayout::time), number(last)), number(ramp));
                        wait = FPU_ADD_S(wait, number(whole(part)));
                        if (less(wait, bitsFloat(0u)))
                            wait = bitsFloat(0u);
                    }
                    setF(kWait, wait);
                }
                const int8_t count = def<int8_t>(kRecCount);
                return count < 1 ? 0 : count;
            }

            // Ended: it goes once its last particle has left it.
            void leave(Ra detach, Ra mark)
            {
                if (m.childCount(at) != 0u)
                    return;
                ++m.calls; // func_002B5E50
                guest(kDetach, detach, {self, em.base_().parent()});
                guest(kMarkFree, mark, {self});
            }

            void wake() // the flags' part both updates open with
            {
                uint32_t flags = em.flags() | kClock;
                if ((em.flags2() & 0x40u) != 0u || (recFlags() & kRecPause) != 0u)
                    flags &= ~kClock;
                em.flags() = flags;
            }
            bool ownerGone() const { return owner != 0u && static_cast<int32_t>(ee::read32(env, owner + kOwnerFlags)) < 0; }
            void endWithOwner()
            {
                em.template field<int16_t>(kRelease) = int16_t{0};
                end();
            }

            // ---- func_003029C0 ---- false: decline
            bool func_003029C0()
            {
                wake();
                if ((recFlags() & kRecEndWithOwner) != 0u && owner != 0u && env.at(owner + kOwnerMode, 1u)[0] == 2u)
                    end();
                if (ownerGone())
                    endWithOwner();
                if (lessEqual(number(em.delay()), em.time()) && !place())
                    return false;
                if ((em.flags() & kEnded) != 0u)
                {
                    if (!called && !m.childrenPlain(at))
                        return false;
                    leave(Ra{0x302CB0u}, Ra{0x302CB8u});
                    return true;
                }
                stepTime(view::espEmitterLayout::time);
                stepTime(view::espEmitterLayout::age);
                const uint16_t life = em.life();
                if (life != 0u && static_cast<int16_t>(whole(frameTime(view::espEmitterLayout::age))) >= life)
                {
                    end();
                    return true;
                }
                int32_t n = emission();
                if (n < 0)
                    return false;
                while (n > 0)
                {
                    const uint32_t esp = guest(kPullEsp, Ra{0x302DD4u}, {def<uint8_t>(0x133u)});
                    if (esp != 0u)
                    {
                        method(self, 6u, Ra{0x302DF4u}, esp);
                        if (method(esp, 3u, Ra{0x302E0Cu}, self + view::espEmitterLayout::emitPos) == 0u)
                            guest(kKillEsp, Ra{0x302E1Cu}, {esp});
                    }
                    if (--n > 0)
                        backEdge(env);
                }
                return true;
            }

            // ---- func_003041B8: particles round a ring ----
            uint32_t buffer(uint32_t o) const { return sp + o; }
            void stackF(uint32_t o, float v) { m.setF(spRam + o, v); }
            void stackPoint(uint32_t o) // (0, 0, 0, 1)
            {
                for (uint32_t i = 0; i < 3u; ++i)
                    stackF(o + 4u * i, bitsFloat(0u));
                stackF(o + 12u, 1.0f);
            }
            bool func_003041B8()
            {
                wake();
                em.flags() = em.flags() | kPlaced;
                if (ownerGone())
                    endWithOwner();
                stepTime(view::espEmitterLayout::age);
                const uint16_t life = em.life();
                if (life != 0u && lessEqual(number(life), frameTime(view::espEmitterLayout::age)))
                {
                    end();
                    return true;
                }
                if (lessEqual(number(em.delay()), em.time()))
                    ringMove();
                if ((em.flags() & kEnded) != 0u)
                {
                    leave(Ra{0x3044ACu}, Ra{0x3044B4u});
                    return true;
                }
                stepTime(view::espEmitterLayout::time);
                int32_t n = emission();
                guest(kMtxCopy, Ra{0x304534u}, {buffer(0u), guest(kWorldMatrix, Ra{0x304528u}, {self})});
                stackPoint(0x40u); // the angles round the ring
                const float step = ps2FpuDivide(ctx->fcr31, bitsFloat(0x40C90FDBu), number(n)); // 2 pi / n
                const float last = def<float>(kRecRingEnd);
                const int32_t length = get<int16_t>(kEnd) - em.delay();
                float speed = 1.0f;
                if (!equal(last, bitsFloat(0u)) && length != 0)
                {
                    const float t = ps2FpuDivide(ctx->fcr31, frameTime(view::espEmitterLayout::time), number(length));
                    speed = FPU_ADD_S(FPU_SUB_S(1.0f, t), FPU_MUL_S(last, t));
                }
                setF(kSpeedNow, speed);
                stackPoint(0x50u); // the radius, along z / x / y
                const uint32_t axis = get<uint8_t>(kAxis);
                static constexpr uint32_t kRadiusAt[3] = {0x58u, 0x50u, 0x54u}, kAngleAt[3] = {0x44u, 0x48u, 0x40u}, kAngleRa[3] = {0x3046ECu, 0x304710u, 0x304734u};
                if (axis < 3u)
                    stackF(kRadiusAt[axis], f(kRadius));
                while (n > 0)
                {
                    // where this particle is born: the emitter put there for its set-up
                    guest(kSetWorld, Ra{0x30465Cu}, {self, buffer(0u)});
                    guest(kMtxCopy, Ra{0x304670u}, {buffer(0x110u), guest(kWorldMatrix, Ra{0x304664u}, {self})});
                    guest(kMtxInitRotVec, Ra{0x304680u}, {buffer(0x60u), buffer(0x40u), 0u});
                    guest(kMtxInitTransVec, Ra{0x30468Cu}, {buffer(0xD0u), buffer(0x50u)});
                    guest(kMtxMultiply, Ra{0x30469Cu}, {buffer(0x60u), buffer(0x60u), buffer(0xD0u)});
                    guest(kMtxMultiply, Ra{0x3046ACu}, {buffer(0x110u), buffer(0x110u), buffer(0x60u)});
                    guest(kSetWorld, Ra{0x3046B8u}, {self, buffer(0x110u)});
                    guest(kMtxCopy, Ra{0x3046CCu}, {buffer(0x150u), guest(kWorldMatrix, Ra{0x3046C0u}, {self})});
                    if (axis < 3u)
                    {
                        const float angle = FPU_ADD_S(m.f(spRam + kAngleAt[axis]), step);
                        stackF(kAngleAt[axis], angle);
                        ee::setFBits(ctx, 12, floatBits(angle));
                        guest(kAdjustTheta, Ra{kAngleRa[axis]}, {}, 1);
                        stackF(kAngleAt[axis], bitsFloat(ee::fBits(ctx, 0)));
                    }
                    const uint32_t esp = guest(kPullEsp, Ra{0x304744u}, {def<uint8_t>(0x133u)});
                    if (esp != 0u)
                    {
                        const float full = f(kSpeed);
                        setF(kSpeed, FPU_MUL_S(full, f(kSpeedNow)));
                        method(self, 6u, Ra{0x304774u}, esp);
                        setF(kSpeed, full);
                        if (method(esp, 3u, Ra{0x304790u}, self + view::espEmitterLayout::emitPos) == 0u)
                            guest(kKillEsp, Ra{0x3047A0u}, {esp});
                        if (env.at((esp & PS2_RAM_MASK) + 0x103u, 1u)[0] == 0u || def<int8_t>(kRecRelease) == -1)
                            method(esp, 10u, Ra{0x3047D0u});
                        else
                            guest(kReleaseEsp, Ra{0x3047E0u}, {esp});
                    }
                    if (--n > 0)
                        backEdge(env);
                }
                guest(kSetWorld, Ra{0x3047F8u}, {self, buffer(0u)});
                return true;
            }
            // Its method 7 (cGameObj_dampAndWrapRotation): the speed x a damp + an addition, then the angles + the speed.
            // [fr] At k > 1 it runs on a k-th of the speed. Exact for all 151 rings on the disc: no damp, no addition. (None drifts
            // or grows, or leaves its anchor later than at once: the rest of ringMove has nothing to divide.)
            void turn()
            {
                const float k = number(static_cast<int32_t>(rate::k()));
                if (rate::k() > 1u)
                    for (uint32_t i = 0; i < 3u; ++i)
                        setF(kSpin + 4u * i, ps2FpuDivide(ctx->fcr31, f(kSpin + 4u * i), k));
                method(self, 7u, Ra{0x30439Cu});
                if (rate::k() > 1u)
                    for (uint32_t i = 0; i < 3u; ++i)
                        setF(kSpin + 4u * i, FPU_MUL_S(f(kSpin + 4u * i), k));
            }
            void ringMove()
            {
                const float grow = f(kRadiusSpeed);
                const float next = FPU_MUL_S(FPU_ADD_S(grow, f(kRadiusAdd)), f(kRadiusDrag));
                setF(kRadius, FPU_ADD_S(f(kRadius), grow));
                setF(kRadiusSpeed, next);
                method(self, 9u, Ra{0x304374u});
                method(self, 10u, Ra{0x304388u});
                turn();
                method(self, 8u, Ra{0x3043B0u});
                // (its methods may have let go of the anchor: read again)
                const uint32_t on = em.parent();
                if (on == 0u)
                    return;
                guest(kMtxCopy, Ra{0x3043D0u}, {buffer(0x40u), guest(kWorldMatrix, Ra{0x3043C4u}, {self})});
                guest(kMtxCopy, Ra{0x3043E0u}, {buffer(0u), on + 0x80u});
                ee::write128(env, spRam + 0x80u, ee::vf(ctx, 0));
                guest(kMtxGetScaleVec, Ra{0x3043F4u}, {buffer(0x80u), buffer(0u)});
                for (uint32_t i = 0; i < 3u; ++i) // the anchor's scale out
                    stackF(0x80u + 4u * i, ps2FpuDivide(ctx->fcr31, 1.0f, m.f(spRam + 0x80u + 4u * i)));
                guest(kMtxInitScaleVec, Ra{0x304448u}, {buffer(0x90u), buffer(0x80u)});
                guest(kMtxMultiply, Ra{0x304458u}, {buffer(0u), buffer(0u), buffer(0x90u)});
                guest(kMtxMultiply, Ra{0x304468u}, {buffer(0x40u), buffer(0u), buffer(0x40u)});
                guest(kSetWorld, Ra{0x304474u}, {self, buffer(0x40u)});
            }
        };

        template <bool Ring, class Env>
        bool emitterUpdate(Env &env, R5900Context *ctx)
        {
            const uint32_t self = ee::u32(ctx, ee::a0);
            uint32_t at;
            if ((self & 0xFu) != 0u || !recordAt(self, kEmitterBytes, at) || !ee::vf0Constant(ctx))
                return false;
            view::espEmitter<Env> em{env, at};
            if ((em.flags() & kAsleep) != 0u)
                return returnToCaller(ctx);
            uint32_t rec, owner = 0u, anchor = 0u, vt;
            if ((em.rec() & 3u) != 0u || !recordAt(em.rec(), kRecBytes, rec) || !recordAt(em.base_().vt(), kVtBytes, vt) ||
                (em.owner() != 0u && ((em.owner() & 0xFu) != 0u || !recordAt(em.owner(), kOwnerBytes, owner))) ||
                (em.parent() != 0u && ((em.parent() & 0xFu) != 0u || !recordAt(em.parent(), kAnchorBytes, anchor))))
                return false;
            GuestFrame<Env> frame{env, ctx, Ring ? kRingFrame : kUpdateFrame};
            if ((frame.entrySp & 0xFu) != 0u || !frame.fits(Ring ? kRingFrame : kUpdateFrame))
                return false;
            uint8_t saved[kEmitterBytes];
            std::memcpy(saved, env.at(at, kEmitterBytes), sizeof(saved));
            Emitter<Env> e{env, ctx, em, self, at, rec, owner, anchor, frame.sp, frame.spRam, NodeMath<Env>{env}};
            e.slowmo = (ee::read32(env, kFlags5E4) & kSlowmo) != 0u || rate::k() > 1u; // [fr] km_fps60_effect_world_slow
            if (Ring && !e.m.childrenPlain(at))
                return false;
            frame.enter();
            if (!(Ring ? e.func_003041B8() : e.func_003029C0())) // before its first guest call: nothing to keep
            {
                std::memcpy(env.at(at, kEmitterBytes), saved, sizeof(saved));
                ee::setS32(ctx, ee::sp, frame.entrySp);
                return false;
            }
            e.charge();
            return frame.leave();
        }
    }

    // Native 60 FPS family "esp_move" (EspAnim.cpp). Checked (Dec 6): K's replay of 047619c, 0 mismatches and 0
    // declined at 30 and 60 (func_003029C0 160,796 calls compared, the ring 1,219); then the two [fr] fixes (kRateFix).
    // (An emitter with live particles, about half of them, unwinds the recompiled original: cNode_clearActiveRecursive's call to
    // itself is a goto there. The lockstep counts those as interrupted; the sandbox compares them: esp_emitter_test.inc.)
    void registerEmitterNatives()
    {
        auto add = [](const char *name, uint32_t address, uint32_t size, bool (*real)(RealEnv &, R5900Context *), bool (*shadow)(ShadowEnv &, R5900Context *)) {
            NativeFunction fn{name, address, "esp_move", true, real, shadow, nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kGuestCalls | NativeFunction::kRateFix;
            fn.returns = 0u;
            fn.size = size;
            kamite::native::registerFunction(fn);
        };
        add("func_003029C0", kUpdate, kUpdateSize, &guest::onFiber<&emitterUpdate<false, RealEnv>>, &emitterUpdate<false, ShadowEnv>);
        add("func_003041B8", kRing, kRingSize, &guest::onFiber<&emitterUpdate<true, RealEnv>>, &emitterUpdate<true, ShadowEnv>);
    }
}
