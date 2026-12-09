// The effects' particle step, func_002FBED0 (Native 60 FPS, the effects' move pass, batch 1: claude/native-60-map.md
// "Effects' move pass, batch 1"). Every particle class's step calls it once a game update (25 jal, the base vtable's
// slot 2), so one native holds it whole (K's Q1, Dec 6): the functions below keep the decomp's names and boundaries
// (include/godhand/espSys.h EspAnim, cFxBurst.h, cNode.h); the four the decomp hasn't matched (func_002FC1A0,
// func_002FD078, func_002FD530, func_002FD610) and func_002FA350 come from the disassembly. The vtable slots 9-15 hold the
// same functions in all 30 classes: checked per call, anything else declines.
//
// One update of a particle: its frame counters, its end (an end frame, or a colour faded below 0.005: the kill marks its
// pool slot for MoveEsp), its colour, texture cell, scale, spin and position, then its acceleration, drag and the
// release from the emitter it was born on.
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the game's logic). At k > 1 every step takes the game's
// own slow-motion path, which steps by the effect rate (D_00741DC0, 1 / k of a 30 FPS frame), and the plain colour fade the
// k-th root of its factor: the 13 fps60 patches the recompiled functions have (recomp/kamite.toml "Effects at 60 FPS"; compared
// equal at 60, Dec 6). Two rules the patches lack are fixed here (kRateFix: the shadow compares at 30): the drag once a 30 FPS
// frame (it ran every update), and the fade of a particle that follows the clock, whose step is taken anew every update. And
// two of the clock's own: a particle that follows it is slowed in the roulette as at 30 (rate::effectSlowRate), and it counts in
// k-ths of a hundredth, so k updates add up to the 30 FPS frame's whole hundredths (half of 0.05 stepped 0.02).
//
// Outside the particle it writes only its emitter's matrices, the sibling links and the kill mark, all after the last thing
// that can decline; a decline puts the particle's bytes back. Declined (none seen in the cases' 75,616 live particles): a
// particle outside the pool or with children, colour mode 2 and up (a debug print), another vtable, a length of 0, a result
// near FLT_MAX.

#include "kamite/game/game_native.h"
#include "kamite/game/view/EspAnim.h"
#include "kamite/game/view/cNode.h"
#include "kamite/native/motion_core.h"
#include "ps2_runtime_macros.h"

#include <bit>
#include <cmath>

namespace kamite::game::effects
{
    namespace
    {
        namespace motion = kamite::native::motion;
        namespace libvu0 = kamite::native::libvu0;
        using kamite::native::bitsFloat;
        using kamite::native::floatBits;
        using kamite::native::lane;
        using kamite::native::NativeFunction;
        using kamite::native::plainRam;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;
        using kamite::native::Vec4;
        using motion::fpuEqual;
        using motion::fpuLess;
        using motion::fpuLessEqual;
        using motion::Mat4;

        constexpr uint32_t kAddress = 0x2FBED0u;

        // The pool (effects-map.md): 0x400 slots of 0x400 bytes, PushEsp's destroy marks (a bit a slot, the top one first).
        constexpr uint32_t kPool = 0x61B7C0u, kSlotSize = 0x400u, kSlots = 0x400u, kKillMarks = 0x71B840u;
        constexpr uint32_t kEspBytes = 0x2B0u;  // the part of a slot this step reads or writes
        constexpr uint32_t kDataBytes = 0x2C8u; // ... and of its definition (EspData, the disc's EST record)
        constexpr uint32_t kNodeBytes = 0xF0u;  // a cNode's matrices and links

        // Globals.
        constexpr uint32_t kEffectRate = 0x741DC0u; // the effect system's rate (MoveEffect, cEmManage_SetSpeedRate)
        constexpr uint32_t kHideSwitch = 0x741DB8u; // D_00741DB8
        constexpr uint32_t kGameRate = 0x747A14u;   // GameWork +0x574
        constexpr uint32_t kFlags5E4 = 0x747A84u;   // GameWork.flags5E4
        constexpr uint32_t kSlowmo = 0x20000u;      // SYSFLAG_SLOWMO
        constexpr uint32_t kThetaTable = 0x3BF110u, kSinTable = 0x3BF140u, kAtanTable = 0x42C350u;
        constexpr uint32_t kRotTable = 0x3C3C90u, kRotOrders = 0x41EA00u, kRotOrder0 = 0x147788u;
        constexpr uint32_t kEulerOrders = 0x41EA20u, kEulerOrder0 = 0x147CF8u, kLibVersion = 0x45F024u;

        // EspData (the definition) past the decomp's `flags`.
        constexpr uint32_t kDataPause = 0x2000u;      // flags: ESP_DATA_PAUSE (the particle's clock flag is ignored)
        constexpr uint32_t kDataHideOn = 0x400u, kDataHideOff = 0x800u; // flags: hidden while D_00741DB8 is set / clear
        constexpr uint32_t kDataWave = 0x200000u, kDataWaveKeep = 0x100000u; // flags: the wave; its offset is not undone
        constexpr uint32_t kDataUniform = 0x1u;       // byte, bit 7: the height follows the width
        constexpr uint32_t kWaveSize = 0x2A4u;        // float[3]
        constexpr uint32_t kWaveTurn = 0x2B0u;        // s8[3]: the angles' steps
        constexpr uint32_t kWaveTurnGrow = 0x2B4u, kWaveGrow = 0x2B5u, kWaveAdd = 0x2B6u; // s8, s8, s16 (thousandths)
        constexpr uint32_t kFadeStart = 0x2C0u, kFadeHold = 0x2C4u; // frames

        // The particle past the decomp's EspAnim / cFxBurst names. EspAnim's `pos` (+0x124) is its velocity and `vel`
        // (+0x134) its acceleration: func_002FD610 adds the first to the node's translation, func_002FBFB0 the second to it.
        constexpr uint32_t kScale = 0x20u, kRotation = 0x30u, kTranslation = 0x40u, kWorldSet = 0x90u; // cNode's
        constexpr uint32_t kRelease = 0x103u;         // s8: the frame it leaves its emitter at (< 0: never)
        constexpr uint32_t kOwner = 0x114u;           // the game object; its +0x250 < 0: gone
        constexpr uint32_t kFlags = 0x11Cu;
        constexpr uint32_t kClock = 0x100u;           // flags: lockFlags bit 0: it always follows the effect rate
        constexpr uint32_t kRestart = 0x400u, kLoop = 0x800u, kInWorld = 0x8000u, kReleaseSkip = 0x100000u;
        constexpr uint32_t kScaleCurve = 0x400000u, kHidden = 0x800000u, kCellLoop = 0x2000000u, kCellRun = 0x4000000u;
        constexpr uint32_t kFrozen = 0x40000000u;
        constexpr uint32_t kVelocity = 0x124u, kDrag = 0x130u, kAcceleration = 0x134u;
        constexpr uint32_t kScaleMode = 0x140u;       // u8: 0 steps to a limit, 1 a curve, 2 a speed with its own drag
        constexpr uint32_t kReleaseAcceleration = 0x141u; // u8 1: the acceleration turns with the emitter too
        constexpr uint32_t kScaleA = 0x144u;          // float[8], by mode
        constexpr uint32_t kSwing = 0x15Cu, kSwingTurn = 0x160u, kSwingAngle = 0x164u; // s16[2] each (mode 2)
        constexpr uint32_t kSpin = 0x178u;            // float[3]
        constexpr uint32_t kColourPhase = 0x185u, kTinted = 0x186u, kColourMode = 0x187u; // u8
        constexpr uint32_t kColour = 0x188u;          // float[4]
        constexpr uint32_t kAlphaKeys = 0x198u;       // {time, alpha}[4] (mode 0)
        constexpr uint32_t kAlphaFull = 0x1A4u;       // mode 1: the alpha faded in to
        constexpr uint32_t kFade = 0x1A8u;            // float[4]: mode 1's factor a frame
        constexpr uint32_t kColourKeys = 0x1B8u;      // {time, rgb}[4] (mode 0)
        constexpr uint32_t kFadeStep = 0x1C8u;        // float[4]: mode 1's step in slow motion
        constexpr uint32_t kColourFixed = 0x1F8u, kColourFixedOn = 0x208u, kTint = 0x20Cu; // float[4], float, u8[4]
        constexpr uint32_t kTime = 0x234u, kLength = 0x238u; // StepObj: the frame as a float, its limit (s16)
        constexpr uint32_t kCellFrames = 0x23Fu, kCellTime = 0x240u, kCell = 0x244u, kCells = 0x2A0u; // EspAnim2
        constexpr uint32_t kWaveAngle = 0x260u, kWaveAmount = 0x26Cu, kWaveTurnScale = 0x270u;
        constexpr uint32_t kWaveStep = 0x280u, kWaveOffset = 0x290u; // the step to the next frame's offset; the part of it taken

        constexpr float kThousandth = 0.001f; // 0x3A83126F
        static_assert(std::bit_cast<uint32_t>(kThousandth) == 0x3A83126Fu);

        // capVu0Sin 0x1F7EF0 (f12 = a): motion_core.h cosBody's polynomial s (the cosine), then +-sqrt(|1 - s^2|), minus for
        // a < 0. An exponent-0 operand roots to 0 (ps2VuSqrt).
        inline float sinBody(motion::Exact &x, float a, const float c[4])
        {
            const float s = motion::cosBody(x, a, c), zero = bitsFloat(0u);
            const float rest = x.sub(motion::one(), x.mul(s, s));
            const float q = (floatBits(rest) & 0x7F800000u) == 0u ? zero : x.sqrt(rest);
            const float root = x.add(zero, q);
            return fpuLess(a, zero) ? x.sub(zero, root) : x.add(zero, root);
        }

        struct Vec3
        {
            float v[3];
        };

        template <class Env>
        struct Esp
        {
            Env &env;
            view::EspAnim<Env> esp;
            view::cNode<Env> node;
            uint32_t self;      // the slot's RAM offset
            uint32_t data;      // the definition's
            uint32_t dataFlags;
            uint32_t slot;
            bool followsClock;  // its own flag: it steps by the effect rate
            bool clocked;       // ... or the game is in slow motion [fr] or k > 1
            motion::Exact x{};
            bool ok = true;     // false: decline (with x.ok)
            int calls = 1, loops = 0; // the original's guest calls (8 cycles each) and back-edges (32)

            // Writes outside the particle, kept until nothing can decline.
            struct Word
            {
                uint32_t at, value;
            };
            Word words[4] = {};
            int wordCount = 0;
            bool killed = false;
            bool emitterLocalBuilt = false, emitterWorldBuilt = false;
            uint32_t emitter = 0;
            Mat4 emitterLocal{}, emitterWorld{};

            // ---- fields ----
            float f(uint32_t o) const { return bitsFloat(ee::read32(env, self + o)); }
            void setF(uint32_t o, float v) { ee::write32(env, self + o, floatBits(v)); }
            uint32_t word(uint32_t o) const { return ee::read32(env, self + o); }
            void setWord(uint32_t o, uint32_t v) { ee::write32(env, self + o, v); }
            template <class T>
            T get(uint32_t o) const { return esp.template field<T>(o); }
            template <class T>
            void set(uint32_t o, T v) { esp.template field<T>(o) = v; }
            template <class T>
            T def(uint32_t o) const
            {
                T v;
                std::memcpy(&v, env.at(data + o, sizeof(T)), sizeof(T));
                return v;
            }
            float global(uint32_t address) const { return bitsFloat(ee::read32(env, address)); }
            Vec3 vec(uint32_t o) const { return {{f(o), f(o + 4u), f(o + 8u)}}; }
            void setVec(uint32_t o, const Vec3 &v)
            {
                for (uint32_t i = 0; i < 3u; ++i)
                    setF(o + 4u * i, v.v[i]);
            }
            // cvt.s.w of an integer, cvt.w.s (truncated)
            static float number(int32_t n) { return FPU_CVT_S_W(n); }
            static int32_t whole(float v) { return FPU_CVT_W_S(v); }
            // the effect rate x the game's (one 30 FPS frame's share of this update)
            bool worldSlow() const { return (ee::read32(env, kFlags5E4) & kSlowmo) != 0u; }
            float rateNow() // [fr] at k > 1 RAM holds the plain rate unless the world is slow (effectRateForFlag)
            {
                const bool kept = rate::k() > 1u && followsClock && !worldSlow();
                return x.mul(kept ? rate::effectSlowRate() : global(kEffectRate), global(kGameRate));
            }

            // ---- func_002FA350: a frame counter through the clock: in hundredths, rounded up, + the rate's ----
            void stepClock(uint32_t o)
            {
                const int32_t k = static_cast<int32_t>(rate::k());
                const float hundred = 100.0f, unit = k == 1 ? hundred : number(100 * k); // [fr]
                const float t = x.mul(f(o), unit);
                int32_t n = whole(t);
                if (!fpuEqual(x.sub(t, number(n)), bitsFloat(0u)))
                    n = static_cast<int32_t>(static_cast<uint32_t>(n) + 1u);
                const float now = rateNow();
                const int32_t step = whole(x.mul(k == 1 ? now : x.mul(now, number(k)), hundred)); // [fr] the frame's hundredths
                setF(o, x.div(number(static_cast<int32_t>(static_cast<uint32_t>(n) + static_cast<uint32_t>(step))), unit));
            }
            void stepTime(uint32_t o)
            {
                if (clocked)
                {
                    ++calls;
                    stepClock(o);
                }
                else
                    setF(o, x.add(f(o), 1.0f));
            }

            // ---- cNode ----
            // cNode_setLocalScale / func_002B6230 / cNode_setLocalTranslation: func_002B6400 (the local matrix is to be built
            // again; cNode_clearActiveRecursive: the world one too, no children here), then the three words.
            void setLocal(uint32_t o, const Vec3 &v)
            {
                calls += 4; // itself, func_002B6400, cNode_clearActiveRecursive, func_002B6510
                node.flagC() = uint8_t{0};
                const uint32_t set = word(kWorldSet);
                if (set != 0u)
                {
                    ++calls; // func_002B5E58: the children counted
                    setWord(kWorldSet, set & 0xFFFFFFFEu);
                }
                setVec(o, v);
            }
            void later(uint32_t at, uint32_t value) { words[wordCount++] = Word{at, value}; }
            // func_002B5EC0: out of the parent's child list
            void unlink()
            {
                const uint32_t parent = node.parent();
                if (parent == 0u)
                    return;
                const uint32_t next = node.next(), prev = node.prev();
                uint32_t at = 0u;
                if (next != 0u)
                {
                    ok &= plainRam(next + view::cNodeLayout::prev, 4u, at);
                    later(at, prev);
                }
                ok &= prev != 0u ? plainRam(prev + view::cNodeLayout::next, 4u, at) : plainRam(parent + view::cNodeLayout::child, 4u, at);
                later(at, next);
                node.parent() = 0u;
                node.next() = 0u;
                node.prev() = 0u;
            }
            // UpdateObjByIndexedOp_2FBE50: func_002B5CF0 (no children: unlink), then PushEsp's mark: MoveEsp destroys it
            void kill()
            {
                calls += 5; // itself, func_002B5E50, func_002B5CF0, func_002B5EC0, PushEsp
                unlink();
                killed = true;
            }

            static Mat4 readMat(Env &env, uint32_t at)
            {
                Mat4 m;
                for (uint32_t i = 0; i < 4u; ++i)
                    m.r[i] = ee::read128(env, at + 16u * i);
                return m;
            }
            static void writeMat(Env &env, uint32_t at, const Mat4 &m)
            {
                for (uint32_t i = 0; i < 4u; ++i)
                    ee::write128(env, at + 16u * i, m.r[i]);
            }
            Mat4 multiply(const Mat4 &a, const Mat4 &b) // MtxMultiply(out, a, b)
            {
                calls += 2; // itself, sceVu0MulMatrix
                loops += 3;
                ok &= motion::productInputs(a, b);
                return motion::product(a, b);
            }
            // func_002B6328 -> func_002B64C0 -> MtxInitCoord: a node's local matrix, built when flagC is clear
            Mat4 localMatrix(uint32_t at, bool &built)
            {
                calls += 2;
                built = env.at(at + view::cNodeLayout::flagC, 1u)[0] == 0u;
                if (!built)
                    return readMat(env, at + view::cNodeLayout::matLocal);
                // rotation order 0 (X, Y, Z) is the only one a particle or an emitter has
                const uint32_t order = env.at(at + view::cNodeLayout::flagB, 1u)[0];
                const Vec4 coefficients = ee::read128(env, kRotTable);
                ok &= order == 0u && ee::read32(env, kRotOrders) == kRotOrder0 && libvu0::finiteInputs(coefficients);
                auto w = [&](uint32_t o) { return ee::read32(env, at + o); };
                const float angles[3] = {bitsFloat(w(kRotation)), bitsFloat(w(kRotation + 4u)), bitsFloat(w(kRotation + 8u))};
                Mat4 rotation = motion::unit();
                ok &= motion::rotationByOrder(rotation, 0u, angles, motion::vf0Constant(), coefficients);
                calls += 1 + 1 + 2 + 6; // MtxInitCoord, MtxInitTransVec, MtxMulRotVec's two, three RotMatrix + ecossin
                loops += 9;
                Mat4 m = multiply(motion::translation(w(kTranslation), w(kTranslation + 4u), w(kTranslation + 8u)), rotation);
                calls += 2; // MtxMulScaleVec's two
                return multiply(m, motion::scaling(w(kScale), w(kScale + 4u), w(kScale + 8u)));
            }
            // cNode_updateWorldMatrix(the emitter) through func_002B61B0: its world matrix. An emitter's own parent: declined.
            Mat4 emitterMatrix()
            {
                calls += 3; // func_002B61B0, cNode_updateWorldMatrix, func_002B6510
                if (emitterWorldBuilt)
                    return emitterWorld;
                if (ee::read32(env, emitter + kWorldSet) != 0u)
                    return readMat(env, emitter + view::cNodeLayout::matWorld);
                ++calls; // func_002B5E50
                ok &= ee::read32(env, emitter + view::cNodeLayout::parent) == 0u;
                emitterLocal = localMatrix(emitter, emitterLocalBuilt);
                calls += 2; // MtxCopy, sceVu0CopyMatrix
                emitterWorldBuilt = true;
                return emitterWorld = emitterLocal;
            }
            // cNode_updateWorldMatrix(self) while it still hangs on its emitter
            Mat4 worldMatrix()
            {
                calls += 2; // itself, func_002B6510
                const uint32_t at = self + view::cNodeLayout::matWorld;
                if (word(kWorldSet) != 0u)
                    return readMat(env, at);
                ++calls; // func_002B5E50
                const Mat4 parent = emitterMatrix();
                bool built = false;
                const Mat4 local = localMatrix(self, built);
                if (built)
                {
                    writeMat(env, self + view::cNodeLayout::matLocal, local);
                    node.flagC() = uint8_t{1};
                }
                const Mat4 world = multiply(parent, local);
                writeMat(env, at, world);
                setWord(kWorldSet, word(kWorldSet) | 1u);
                return world;
            }
            // the rows' lengths (MtxGetScaleVec; a row of zeros has length 0)
            Vec3 rowLengths(const float m[12])
            {
                calls += 2; // itself, func_00150710
                Vec3 s;
                for (int r = 0; r < 3; ++r)
                {
                    const float sum = x.add(x.add(x.mul(m[4 * r], m[4 * r]), x.mul(m[4 * r + 1], m[4 * r + 1])), x.mul(m[4 * r + 2], m[4 * r + 2]));
                    s.v[r] = (floatBits(sum) & 0x7F800000u) == 0u ? bitsFloat(0u) : x.sqrt(sum);
                }
                return s;
            }
            // func_002B60D0: the world rotation as Euler angles (order 0); 0 when a local scale is 0
            Vec3 worldRotation()
            {
                ++calls;
                const Mat4 world = worldMatrix();
                for (uint32_t i = 0; i < 3u; ++i)
                    if (fpuEqual(f(kScale + 4u * i), bitsFloat(0u)))
                        return {{bitsFloat(0u), bitsFloat(0u), bitsFloat(0u)}};
                ++calls; // func_00147C88
                float m[12], c[9];
                std::memcpy(m, &world, sizeof(m));
                std::memcpy(c, env.at(kAtanTable, sizeof(c)), sizeof(c));
                ok &= ee::read32(env, kEulerOrders) == kEulerOrder0;
                const Vec3 s = rowLengths(m);
                Vec3 out{};
                ok = ok && x.ok && motion::matToEuler(x, m, s.v, 0u, c, static_cast<int32_t>(ee::read32(env, kLibVersion)), out.v, calls, loops);
                ++calls; // func_00150710
                return out;
            }

            // ---- EspAnim_step 0x2FCAC8: a second counter that ends it ----
            bool EspAnim_step()
            {
                const uint32_t frames = esp.frameNum();
                if (frames == 0u)
                    return false;
                stepTime(view::EspAnimLayout::frame);
                const uint8_t now = static_cast<uint8_t>(whole(esp.frame()));
                esp.frameNo() = now;
                if (now < frames)
                    return false;
                kill();
                return true;
            }

            // ---- StepObj_advanceFrame 0x2FC9A8 (slot 9): the frame; at its limit it loops, stays or ends ----
            bool StepObj_advanceFrame()
            {
                const int16_t limit = get<int16_t>(kLength);
                if (limit > 0 && esp.key() >= limit)
                {
                    const uint32_t flags = word(kFlags);
                    if ((flags & kLoop) == 0u)
                    {
                        kill();
                        return true;
                    }
                    esp.key() = (flags & kRestart) != 0u ? int16_t{0} : limit;
                }
                stepTime(kTime);
                esp.key() = static_cast<int16_t>(whole(f(kTime)));
                return false;
            }

            // ---- func_002FC1A0: the colour. Returns true when it ended the particle ----
            // A curve's keys: the first key the frame hasn't passed, then linear between it and the one before.
            bool func_002FC1A0()
            {
                if (get<uint8_t>(kColourMode) == 0u)
                {
                    colourCurve();
                    return false;
                }
                return colourFade();
            }
            void colourCurve()
            {
                const int32_t length = get<int16_t>(kLength);
                if (length < 0)
                    return;
                const float one = motion::one(), small = bitsFloat(0x38D1B717u); // 0.0001
                const float time = f(kTime);
                float rgba[4];
                if (fpuEqual(f(kColourKeys), one)) // one key: its colour
                {
                    for (uint32_t i = 0; i < 3u; ++i)
                        rgba[i] = f(kColourKeys + 4u + 4u * i);
                    rgba[3] = one;
                }
                else
                {
                    const int32_t frame = whole(time);
                    rgba[0] = rgba[1] = rgba[2] = rgba[3] = one;
                    for (uint32_t i = 0; i < 3u; ++i)
                    {
                        if (i != 0u)
                            ++loops;
                        if (fpuLess(bitsFloat(0u), f(kColourFixedOn)))
                        {
                            ++loops;
                            for (uint32_t k = 0; k < 4u; ++k)
                                rgba[k] = f(kColourFixed + 4u * k);
                            break;
                        }
                        int32_t at = frame;
                        if (const int32_t phase = get<uint8_t>(kColourPhase); phase != 0)
                        {
                            if (length == 0) // break 7
                            {
                                ok = false;
                                return;
                            }
                            at = static_cast<int32_t>(static_cast<uint32_t>(frame) + static_cast<uint32_t>(phase)) % length;
                        }
                        const uint32_t from = kColourKeys + 16u * i, to = from + 16u;
                        const float end = f(to);
                        if (!fpuLessEqual(number(at), number(whole(x.add(x.mul(end, number(length)), small)))))
                            continue;
                        ++loops;
                        const float start = f(from);
                        const float t = x.div(x.sub(x.div(time, number(length)), start), x.sub(end, start));
                        const float rest = x.sub(one, t), w = motion::registerConstant(1.0f);
                        for (uint32_t k = 0; k < 3u; ++k)
                            rgba[k] = x.add(x.mul(f(from + 4u + 4u * k), rest), x.mul(f(to + 4u + 4u * k), t));
                        rgba[3] = x.add(x.mul(w, rest), x.mul(w, t));
                        break;
                    }
                }
                for (uint32_t k = 0; k < 4u; ++k)
                    setF(kColour + 4u * k, rgba[k]);

                float alpha = one;
                if (fpuEqual(f(kAlphaKeys), one))
                    alpha = f(kAlphaKeys + 4u);
                else
                {
                    const int32_t frame = whole(time);
                    for (uint32_t i = 0; i < 3u; ++i)
                    {
                        if (i != 0u)
                            ++loops;
                        const uint32_t from = kAlphaKeys + 8u * i, to = from + 8u;
                        if (whole(x.add(x.mul(f(to), number(length)), small)) < frame)
                            continue;
                        ++loops;
                        alpha = between(from, to, length, time);
                        break;
                    }
                }
                setF(kColour + 12u, alpha);
                if ((get<uint8_t>(kTinted) & 1u) == 0u)
                    return;
                const float byte = bitsFloat(0x3B808081u); // 1 / 255
                for (uint32_t k = 0; k < 4u; ++k)
                    setF(kColour + 4u * k, x.mul(f(kColour + 4u * k), x.mul(number(get<uint8_t>(kTint + k)), byte)));
            }
            // {time, value} keys `from` and `to` at `time` of `length`
            float between(uint32_t from, uint32_t to, int32_t length, float time)
            {
                const float start = f(from);
                const float t = x.div(x.sub(x.div(time, number(length)), start), x.sub(f(to), start));
                return x.add(x.mul(f(from + 4u), x.sub(motion::one(), t)), x.mul(f(to + 4u), t));
            }
            // [fr] the k-th root of a 30 FPS frame's factor (frame_patches.cpp fadeRoot: km_fps60_effect_fade_rgb / _a)
            static float fadeFactor(float factor)
            {
                return rate::k() > 1u ? rate::root(factor) : factor;
            }
            // The clock's fade: the colour goes `step` x the rate, the step being what one frame's factor takes off the colour.
            // [fr] At k > 1 that share would be taken from a colour already faded, and the frame would fade less: each update
            // goes the k-th part of the frame's way as a factor instead.
            float fadeByStep(float colour, float step, float now)
            {
                const float zero = bitsFloat(0u);
                if (rate::k() > 1u && fpuLess(zero, colour))
                {
                    if (fpuEqual(step, zero))
                        return colour;
                    const float frame = x.sub(colour, x.mul(step, x.mul(now, number(static_cast<int32_t>(rate::k())))));
                    if (fpuLess(zero, frame))
                        return rate::k() == 2u ? std::sqrt(x.mul(colour, frame)) : rate::between(colour, frame);
                }
                return x.sub(colour, x.mul(step, now));
            }
            bool colourFade()
            {
                const uint32_t start = def<uint32_t>(kFadeStart);
                const auto wide = [](int32_t v) { return static_cast<uint64_t>(static_cast<int64_t>(v)); }; // sltu on registers
                const uint64_t key = wide(esp.key());
                if (!(wide(static_cast<int32_t>(start)) < key)) // fading in
                {
                    if (start == 0u)
                        return false;
                    float frames;
                    if (static_cast<int32_t>(start) >= 0)
                        frames = number(static_cast<int32_t>(start));
                    else
                    {
                        const float half = number(static_cast<int32_t>((start & 1u) | (start >> 1)));
                        frames = x.add(half, half);
                    }
                    float t = x.div(f(kTime), frames);
                    if (fpuLess(motion::one(), t))
                        t = motion::registerConstant(1.0f);
                    setF(kColour + 12u, x.mul(f(kAlphaFull), t));
                    return false;
                }
                if (key < wide(static_cast<int32_t>(start + def<uint32_t>(kFadeHold))))
                    return false;
                // The game's own slow motion only: at k > 1 the plain fade runs (its slow-motion formula is another one).
                if (followsClock || worldSlow())
                {
                    const float now = rateNow();
                    for (uint32_t i = 0; i < 4u; ++i)
                        setF(kColour + 4u * i, fadeByStep(f(kColour + 4u * i), f(kFadeStep + 4u * i), now));
                }
                else
                    for (uint32_t i = 0; i < 4u; ++i)
                        setF(kColour + 4u * i, x.mul(f(kColour + 4u * i), fadeFactor(f(kFade + 4u * i))));
                for (uint32_t i = 0; i < 4u; ++i)
                    if (fpuLess(motion::one(), f(kColour + 4u * i)))
                        setF(kColour + 4u * i, motion::one());
                if (fpuLess(f(kColour + 12u), bitsFloat(0x3BA3D70Au))) // 0.005
                {
                    kill();
                    return true;
                }
                if ((dataFlags & kDataPause) == 0u)
                    for (uint32_t i = 0; i < 4u; ++i)
                    {
                        const float now = f(kColour + 4u * i);
                        setF(kFadeStep + 4u * i, x.sub(now, x.mul(now, f(kFade + 4u * i))));
                    }
                return false;
            }

            // ---- EspAnim2_stepLoop 0x2FCF88 (slot 11): the texture's cell ----
            void EspAnim2_stepLoop()
            {
                const uint32_t flags = word(kFlags);
                if ((flags & kCellRun) == 0u)
                    return;
                stepTime(kCellTime);
                if (static_cast<int8_t>(whole(f(kCellTime))) < get<int8_t>(kCellFrames))
                    return;
                setWord(kCellTime, 0u);
                const uint8_t cell = get<uint8_t>(kCell), next = static_cast<uint8_t>(cell + 1u);
                if (static_cast<int8_t>(next) < get<int8_t>(kCells))
                    set<uint8_t>(kCell, next);
                else
                    set<uint8_t>(kCell, (flags & kCellLoop) != 0u ? uint8_t{0} : cell);
            }

            // ---- func_002FD078 (slot 12): the scale ----
            void func_002FD078()
            {
                ++calls; // CopyVec16From20_B62E0
                Vec3 s = vec(kScale);
                const uint32_t mode = get<uint8_t>(kScaleMode);
                const bool uniform = def<uint8_t>(kDataUniform) >= 0x80u;
                auto a = [&](uint32_t i) { return kScaleA + 4u * i; };
                bool known = true;
                if (mode == 1u || (word(kFlags) & kScaleCurve) != 0u) // width, height, then keys
                {
                    const int32_t length = get<int16_t>(kLength);
                    const float time = f(kTime);
                    const int32_t frame = whole(time);
                    float size = motion::registerConstant(1.0f);
                    for (uint32_t i = 0; i < 3u; ++i)
                    {
                        if (i != 0u)
                            ++loops;
                        const uint32_t from = a(2u) + 8u * i, to = from + 8u;
                        if (whole(x.mul(f(to), number(length))) < frame)
                            continue;
                        size = between(from, to, length, time);
                        ++loops;
                        break;
                    }
                    s.v[0] = x.mul(f(a(0u)), size);
                    s.v[1] = x.mul(f(a(1u)), size);
                }
                else if (mode == 0u) // {speed, limit} x 2
                {
                    const float now = clocked ? rateNow() : 0.0f;
                    for (uint32_t i = 0; i < 2u; ++i)
                    {
                        const float speed = f(a(2u * i));
                        s.v[i] = x.add(s.v[i], clocked ? x.mul(speed, now) : speed);
                    }
                    for (uint32_t i = 0; i < 2u; ++i)
                    {
                        const float speed = f(a(2u * i)), limit = f(a(2u * i + 1u)), zero = bitsFloat(0u);
                        if (fpuEqual(limit, zero))
                            continue;
                        if (fpuLess(zero, speed) ? fpuLess(limit, s.v[i]) : fpuLess(speed, zero) && fpuLess(s.v[i], limit))
                            s.v[i] = limit;
                    }
                }
                else if (mode == 2u) // size, speed and the speed's drag, x 2; a swing on top
                {
                    if (clocked && esp.key() == esp.keyPrev())
                        return;
                    s.v[1] = f(a(1u)); // the height shown is the one before this step
                    s.v[0] = grow(0u);
                    if (swings(0u))
                        s.v[0] = x.add(s.v[0], swing(0u));
                    if (!uniform)
                    {
                        grow(1u);
                        if (swings(1u))
                            s.v[1] = x.add(s.v[1], swing(1u));
                    }
                }
                else
                    known = false; // the scale as it is
                if (known && uniform)
                    s.v[1] = s.v[0];
                setLocal(kScale, s);
            }
            float grow(uint32_t i) // size += speed; speed *= drag
            {
                const uint32_t size = kScaleA + 4u * i, speed = size + 8u, drag = size + 16u;
                const float now = x.add(f(size), f(speed));
                setF(speed, x.mul(f(speed), f(drag)));
                setF(size, now);
                return now;
            }
            bool swings(uint32_t i) const { return get<int16_t>(kSwingTurn + 2u * i) != 0; }
            float swing(uint32_t i) // an angle in 1/0x800 turns
            {
                int16_t angle = static_cast<int16_t>(get<uint16_t>(kSwingAngle + 2u * i) + get<uint16_t>(kSwingTurn + 2u * i));
                if (angle > 0x400)
                    angle = static_cast<int16_t>(angle - 0x800);
                if (angle < -0x400)
                    angle = static_cast<int16_t>(angle + 0x800);
                set<int16_t>(kSwingAngle + 2u * i, angle);
                const float s = sine(x.mul(number(angle), bitsFloat(0x3B490FDBu)));                              // pi / 0x400
                return x.mul(x.mul(number(get<int16_t>(kSwing + 2u * i)), bitsFloat(0x3C23D70Au)), s); // hundredths
            }
            float sine(float a)
            {
                ++calls;
                float c[4];
                std::memcpy(c, env.at(kSinTable, sizeof(c)), sizeof(c));
                return sinBody(x, a, c);
            }
            float cosine(float a)
            {
                ++calls;
                float c[4];
                std::memcpy(c, env.at(kSinTable, sizeof(c)), sizeof(c));
                return motion::cosBody(x, a, c);
            }
            // Adjust_theta 0x1F7D48: an angle brought back by whole turns
            float wrap(float a)
            {
                ++calls;
                const int64_t n = static_cast<int64_t>(whole(x.mul(a, bitsFloat(0x3EA2F983u)))) +
                                  (static_cast<int32_t>(floatBits(a)) > 0 ? 1 : 0);
                ok &= n <= INT32_MAX; // the add's overflow exception
                return x.sub(a, x.mul(number(static_cast<int32_t>(n) & ~1), bitsFloat(0x40490FDBu)));
            }

            // ---- func_002FD530 (slot 13): the spin ----
            void func_002FD530()
            {
                calls += 3; // func_002B62F8, capVu0AddVectorXYZ, Adjust_theta_vec
                Vec3 angles = vec(kRotation), step = vec(kSpin);
                byRate(step);
                addTo(angles, step);
                motion::ThetaTable table;
                std::memcpy(&table.c, env.at(kThetaTable, 48u), 16);
                std::memcpy(table.one, env.at(kThetaTable + 16u, 32u), 32);
                const Vec4 v = kamite::native::bitsOf(floatBits(angles.v[0]), floatBits(angles.v[1]), floatBits(angles.v[2]), 0u);
                ok &= motion::thetaInputs(v, table);
                const Vec4 wrapped = motion::adjustTheta(v, table);
                setLocal(kRotation, {{lane<0>(wrapped), lane<1>(wrapped), lane<2>(wrapped)}});
            }
            void byRate(Vec3 &v) // sceVu0ScaleVector by the update's share, when the clock drives it
            {
                if (!clocked)
                    return;
                ++calls;
                scaleBy(v, rateNow());
            }
            void scaleBy(Vec3 &v, float by)
            {
                for (float &c : v.v)
                    c = x.mul(c, by);
            }
            void addTo(Vec3 &v, const Vec3 &d)
            {
                for (int i = 0; i < 3; ++i)
                    v.v[i] = x.add(v.v[i], d.v[i]);
            }

            // ---- func_002FD610 (slot 14): the position, with the wave on top ----
            struct Wave
            {
                Vec3 angle;
                float amount, turn;
            };
            Vec3 waveOffset(const Wave &w)
            {
                Vec3 o;
                for (uint32_t i = 0; i < 3u; ++i)
                {
                    const float s = i == 0u ? sine(w.angle.v[0]) : cosine(w.angle.v[i]);
                    o.v[i] = x.mul(x.mul(def<float>(kWaveSize + 4u * i), s), w.amount);
                }
                return o;
            }
            void waveStep(Wave &w)
            {
                auto grow = [&](uint32_t o) { return x.add(x.mul(number(def<int8_t>(o)), kThousandth), 1.0f); };
                w.amount = x.mul(x.add(w.amount, x.mul(number(def<int16_t>(kWaveAdd)), kThousandth)), grow(kWaveGrow));
                w.turn = x.mul(w.turn, grow(kWaveTurnGrow));
                for (uint32_t i = 0; i < 3u; ++i)
                    w.angle.v[i] = wrap(x.add(w.angle.v[i], x.mul(number(def<int8_t>(kWaveTurn + i)), w.turn)));
            }
            void func_002FD610()
            {
                ++calls; // func_002B6310
                Vec3 step = vec(kVelocity), pos = vec(kTranslation);
                byRate(step);
                addTo(pos, step);
                if ((dataFlags & kDataWave) == 0u)
                    return setLocal(kTranslation, pos);
                if (clocked && esp.key() == esp.keyPrev()) // between two frames: a share of the way to the next offset
                {
                    Vec3 part = vec(kWaveStep), taken = vec(kWaveOffset);
                    scaleBy(part, rateNow());
                    addTo(pos, part);
                    addTo(taken, part);
                    setVec(kWaveOffset, taken);
                    return setLocal(kTranslation, pos);
                }
                Wave w{vec(kWaveAngle), f(kWaveAmount), f(kWaveTurnScale)};
                if ((dataFlags & kDataWaveKeep) == 0u) // the last offset (and what was taken toward this one) out
                {
                    const Vec3 taken = vec(kWaveOffset), last = waveOffset(w);
                    for (int i = 0; i < 3; ++i)
                        pos.v[i] = x.sub(x.sub(pos.v[i], taken.v[i]), last.v[i]);
                }
                for (uint32_t i = 0; i < 3u; ++i)
                    setWord(kWaveOffset + 4u * i, 0u);
                waveStep(w);
                setVec(kWaveAngle, w.angle);
                setF(kWaveAmount, w.amount);
                setF(kWaveTurnScale, w.turn);
                const Vec3 now = waveOffset(w);
                addTo(pos, now);
                if ((dataFlags & kDataPause) == 0u)
                {
                    waveStep(w);
                    Vec3 next = waveOffset(w);
                    for (int i = 0; i < 3; ++i)
                        next.v[i] = x.sub(next.v[i], now.v[i]);
                    setVec(kWaveStep, next);
                }
                setLocal(kTranslation, pos);
            }

            // ---- ScaleObj_applyScale 0x2FDD10 (slot 15): the drag. No slow-motion test: every update, unless it follows the clock ----
            // [fr] "every update" at k > 1: with the acceleration, as the particle's frame number changes; in slow motion,
            // where the game's own drag runs on at full speed, on the 30 FPS frame's last update.
            bool dragNow()
            {
                if (!followsClock && rate::k() == 1u)
                    return true;
                if (!followsClock && worldSlow())
                    return rate::subStepAt(frameCounter(env)) == rate::k() - 1u;
                return esp.key() != esp.keyPrev();
            }
            void ScaleObj_applyScale()
            {
                if (!dragNow())
                    return;
                Vec3 v = vec(kVelocity);
                scaleBy(v, f(kDrag));
                setVec(kVelocity, v);
            }

            // ---- cFxBurst_releaseFromParent 0x2FCB88 (slot 10) ----
            // At its frame the particle leaves its emitter: velocity (and acceleration) turned into the world, the world
            // scale, rotation and translation become its local ones.
            void cFxBurst_releaseFromParent()
            {
                ++calls; // func_002B5E50
                const uint32_t parent = node.parent();
                const int32_t at = get<int8_t>(kRelease);
                if (parent == 0u || at < 0 || at - esp.key() > 0)
                    return;
                set<int8_t>(kRelease, 0);
                ++calls; // func_002B62F8
                Vec3 rotation = vec(kRotation);
                if ((parent & 0xFu) != 0u || !plainRam(parent, kNodeBytes, emitter) || ee::overlaps(emitter, kNodeBytes, self, kEspBytes))
                {
                    ok = false;
                    return;
                }
                const uint32_t flags = word(kFlags);
                if ((flags & kReleaseSkip) == 0u)
                {
                    if ((flags & kInWorld) != 0u)
                        return;
                    setWord(kFlags, flags | kInWorld);
                    ++calls; // func_002B5E50
                    Mat4 m = emitterMatrix();
                    calls += 4; // MtxCopy, sceVu0CopyMatrix, CopyVec3ToField30_147C40, sceVu0ApplyMatrix
                    m.r[3] = kamite::native::blend<7>(m.r[3], motion::vf0Constant());
                    turn(m, kVelocity);
                    if (get<uint8_t>(kReleaseAcceleration) == 1u)
                    {
                        ++calls;
                        turn(m, kAcceleration);
                    }
                }
                ++calls; // func_002B5E50
                if ((flags & kFrozen) == 0u)
                    rotation = worldRotation();
                // func_002B5D58(self, 0)
                calls += 2; // itself, func_002B6080
                const Mat4 world = worldMatrix();
                float m[12];
                std::memcpy(m, &world, sizeof(m));
                const Vec3 scale = rowLengths(m);
                const Vec3 angles = worldRotation();
                ++calls; // StoreVecFromFieldB0_2B6160
                const Mat4 again = worldMatrix();
                calls += 2; // ForwardVec3At30_147C60, func_00150710
                const Vec4 t = again.r[3];
                ++calls; // func_002B5EC0
                unlink();
                setLocal(kScale, scale);
                setLocal(kRotation, angles);
                setLocal(kTranslation, {{lane<0>(t), lane<1>(t), lane<2>(t)}});
                setLocal(kRotation, rotation);
            }
            void turn(const Mat4 &m, uint32_t o) // sceVu0ApplyMatrix(v, m, v), v.w = 1
            {
                const Vec4 v = kamite::native::bitsOf(word(o), word(o + 4u), word(o + 8u), 0x3F800000u);
                ok &= libvu0::finiteInputs(v) && libvu0::finiteInputs(m.r[0]) && libvu0::finiteInputs(m.r[1]) &&
                      libvu0::finiteInputs(m.r[2]) && libvu0::finiteInputs(m.r[3]);
                const Vec4 r = libvu0::mulRow(m.r[0], m.r[1], m.r[2], m.r[3], v).r;
                setVec(o, {{lane<0>(r), lane<1>(r), lane<2>(r)}});
            }

            // ---- func_002FBFB0: one update ----
            void func_002FBFB0()
            {
                ++calls;
                stepTime(view::EspAnimLayout::frameT);
                const uint16_t frame = static_cast<uint16_t>(whole(esp.frameT()));
                esp.frameIdx() = frame;
                const uint16_t end = esp.frameEnd();
                if (end != 0u && frame >= end)
                    return kill();
                ++calls;
                if (EspAnim_step())
                    return;
                ++calls; // slot 9
                if (StepObj_advanceFrame())
                    return;
                ++calls;
                if (func_002FC1A0())
                    return;
                calls += 4; // slots 11-14
                EspAnim2_stepLoop();
                func_002FD078();
                func_002FD530();
                func_002FD610();
                if (!clocked || esp.keyPrev() != esp.key())
                {
                    Vec3 v = vec(kVelocity);
                    addTo(v, vec(kAcceleration));
                    setVec(kVelocity, v);
                }
                calls += 2; // slots 15, 10
                ScaleObj_applyScale();
                cFxBurst_releaseFromParent();
                esp.keyPrev() = static_cast<int16_t>(esp.key());
            }

            // ---- func_002FBED0 ----
            void func_002FBED0(uint32_t owner) // owner: its game object's RAM offset (0: none, or no emitter)
            {
                if (owner != 0u && static_cast<int32_t>(ee::read32(env, owner + 0x250u)) < 0)
                    kill(); // and the update still runs
                func_002FBFB0();
                const bool on = ee::read32(env, kHideSwitch) != 0u;
                if ((dataFlags & kDataHideOff) != 0u)
                    setWord(kFlags, on ? word(kFlags) & ~kHidden : word(kFlags) | kHidden);
                if ((dataFlags & kDataHideOn) != 0u)
                    setWord(kFlags, on ? word(kFlags) | kHidden : word(kFlags) & ~kHidden);
            }

            void commit()
            {
                for (int i = 0; i < wordCount; ++i)
                    ee::write32(env, words[i].at, words[i].value);
                if (killed)
                {
                    const uint32_t at = kKillMarks + 4u * (slot >> 5);
                    ee::write32(env, at, ee::read32(env, at) | (0x80000000u >> (slot & 31u)));
                }
                if (emitterLocalBuilt)
                {
                    writeMat(env, emitter + view::cNodeLayout::matLocal, emitterLocal);
                    env.at(emitter + view::cNodeLayout::flagC, 1u)[0] = 1u;
                }
                if (emitterWorldBuilt)
                {
                    writeMat(env, emitter + view::cNodeLayout::matWorld, emitterWorld);
                    ee::write32(env, emitter + kWorldSet, ee::read32(env, emitter + kWorldSet) | 1u);
                }
            }
        };

        // The vtable's slots 9-15 ({this adjust, function} each) are the shared functions.
        template <class Env>
        bool knownClass(Env &env, uint32_t vtable)
        {
            static constexpr uint32_t kMethods[14] = {0u, 0x2FC9A8u, 0u, 0x2FCB88u, 0u, 0x2FCF88u, 0u, 0x2FD078u,
                                                      0u, 0x2FD530u, 0u, 0x2FD610u, 0u, 0x2FDD10u};
            uint32_t at;
            return plainRam(vtable + 0x48u, sizeof(kMethods), at) &&
                   std::memcmp(env.at(at, sizeof(kMethods)), kMethods, sizeof(kMethods)) == 0;
        }

        template <class Env>
        bool espStep(Env &env, R5900Context *ctx)
        {
            const uint32_t self = ee::u32(ctx, ee::a0);
            if (!env.atEnd || self - kPool >= kSlots * kSlotSize || (self - kPool) % kSlotSize != 0u || !ee::vf0Constant(ctx))
                return false;
            const uint8_t *bytes = env.at(self, kEspBytes);
            uint8_t saved[kEspBytes];
            std::memcpy(saved, bytes, sizeof(saved));
            view::EspAnim<Env> esp(env, self);
            view::cNode<Env> node(env, self);
            uint32_t data, owner = 0u;
            if (node.child() != 0u || esp.template field<uint8_t>(kColourMode) > 1u || !knownClass(env, esp.vtable()) ||
                (esp.data() & 3u) != 0u || !plainRam(esp.data(), kDataBytes, data) || ee::overlaps(data, kDataBytes, self, kSlotSize))
                return false;
            if (const uint32_t object = esp.template field<uint32_t>(kOwner); object != 0u && node.parent() != 0u)
                if ((object & 3u) != 0u || !plainRam(object, 0x254u, owner))
                    return false;
            const uint32_t dataFlags = ee::read32(env, data + 4u);
            const bool followsClock = (dataFlags & kDataPause) == 0u && (esp.lockFlags() & 1u) != 0u;
            const bool slowmo = (ee::read32(env, kFlags5E4) & kSlowmo) != 0u || rate::k() > 1u; // [fr] km_fps60_effect_world_slow
            Esp<Env> e{env, esp, node, self, data, dataFlags, (self - kPool) / kSlotSize, followsClock, followsClock || slowmo};
            e.func_002FBED0(owner);
            if (!e.ok || !e.x.ok)
            {
                std::memcpy(env.at(self, kEspBytes), saved, sizeof(saved));
                return false;
            }
            e.commit();
            for (int i = 0; i < e.calls; ++i)
                guestCall(env);
            for (int i = 0; i < e.loops; ++i)
                backEdge(env);
            return returnToCaller(ctx);
        }
    }

    // Native 60 FPS family "esp_move" (KAMITE_NATIVE_ESP_MOVE; KAMITE_NATIVE_OFF=esp_move: the recompiled functions with their
    // patches). Checked (Dec 6): K's replay of c4622a2, 3,320,768 calls
    // compared at 30 and 60 (30 cases each), 0 mismatches, 0 declined; then the two [fr] fixes (kRateFix).
    void registerMoveNatives()
    {
        NativeFunction fn{"func_002FBED0", kAddress, "esp_move", true, &espStep<RealEnv>, &espStep<ShadowEnv>, nullptr};
        fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd | NativeFunction::kRateFix;
        fn.returns = 0u;
        kamite::native::registerFunction(fn);
    }
}
