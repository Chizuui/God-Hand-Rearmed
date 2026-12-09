// cEm00_hitReaction native (Native 60 FPS batch C: claude/native-60-map.md "Grilled: batch C"; the decomp's
// src/cod/00254450.c). An enemy's hit reaction, one step a game update: step 0 sets the rise speed (home.y) from stepArg
// and the enemy number and starts the knock-back motion; step 1 lifts the body and lets it fall until a ground check
// (ChkLine) lands it, sometimes choosing the dazed motion; steps 2-3 the get-up motion and the hand-over (dying: mode 2);
// steps 4-5 the dazed motion; steps 6-7 the recovery, a random wait that may end in a counter attack.
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they reproduce the
// 10 fps60 hooks the recompiled function had (recomp/kamite.toml): the timerA step of step 1 on the tick only
// (countdown_v0a0 0x2549D4), step 7's exact timerA / timerB loads (em_cd_s1_5f0 / 5f4: the frame-rate module's
// countdown notes, kamite/game/countdown_notes.h), the rise's height correction (air_step_f0_s1 0x254A58: fps60-notes
// family 12b) and the four step stores the step hold reads (step_ft: rate::hold::fallThroughStored). A shadowed run
// only reads the module's records; the real run notes and records.
//
// The emNo switches are the ELF's own jump tables (scripts/jtab_gen.py in the sandbox kit), one group per target. Every
// callee is recompiled guest code (kGuestCalls: a fiber); each call states its original return address (Ra).

#include "kamite/game/countdown_notes.h"
#include "kamite/game/game_native.h"
#include "kamite/game/guest_call.h"
#include "kamite/game/step_hold.h"
#include "kamite/game/view/cEm00.h"
#include "ps2_runtime_macros.h"

#include <type_traits>

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::NativeFunction;
        using kamite::native::Ra;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kAddress = 0x254450u, kSize = 0x13A8u, kFrameSize = 0xE0u;

        // The callees (the decomp's names).
        constexpr uint32_t kSetBigHitEff = 0x292E80u;  // cEmManage_setBigHitEff(D_005864F0)
        constexpr uint32_t kBigHit = 0x2717D0u;        // func_002717D0(self)
        constexpr uint32_t kRollsBlend = 0x2740D8u;    // func_002740D8(self): may pick unk17C3 at random
        constexpr uint32_t kIrand = 0x31CFE0u;         // irand()
        constexpr uint32_t kBlendFrames = 0x276468u;   // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kSeBase = 0x1595F0u;        // GetSeqSEBase(self)
        constexpr uint32_t kSeCall = 0x2CBA48u;        // cSnd_SeCall_2CBA48(&D_005FEE00, 1, se, self, 0, 0, 0, 0)
        constexpr uint32_t kMotionStart = 0x2A8578u;   // func_002A8578(self, recA, recB, n, f12 start, nb, 0)
        constexpr uint32_t kFaceAttacker = 0x26F120u;  // func_0026F120(self)
        constexpr uint32_t kSetTgtTurn = 0x2A7498u;    // cGameObj_SetTgtTurn(self, &posB, f12)
        constexpr uint32_t kChkLine = 0x131E10u;       // ChkLine(a, b, out, 0, kind, 0 ..., 1): 13 arguments
        constexpr uint32_t kHeld = 0x26F1D8u;          // func_0026F1D8(self)
        constexpr uint32_t kGameLevel = 0x1FA010u;     // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kMoveMotion = 0x157C18u;    // moveMotion(self)
        constexpr uint32_t kNullRotation = 0x14F9F0u;  // cObjBase_addNullSpeed_Rotation(self, f12)
        constexpr uint32_t kNullSpeed = 0x14F928u;     // cObjBase_addNullSpeed(self, f12)
        constexpr uint32_t kDieCheck = 0x25FE30u;      // func_0025FE30(self, 0x01000000, 0)
        constexpr uint32_t kGetUp = 0x274FE8u;         // func_00274FE8(self)
        constexpr uint32_t kSubMotion = 0x27DB50u;     // func_0027DB50(subA, 2)
        constexpr uint32_t kChildMotion = 0x27EA50u;   // ForwardAnimParamPairByIndex_27EA50(unk744, n)
        constexpr uint32_t kSubReset = 0x27DB08u;      // Obj0000_Set_Bytes_2F4_2F5_2F6_2F7_27DB08(subA)
        constexpr uint32_t kRecover = 0x2705D8u;       // func_002705D8(self)
        constexpr uint32_t kRelease6EC = 0x26B1E8u;    // ReleaseField6ECByTag564_26B1E8(self)
        constexpr uint32_t kRecoverHeld = 0x270C78u;   // func_00270C78(self)
        constexpr uint32_t kCounter = 0x274238u;       // func_00274238(self, 0): a counter attack
        constexpr uint32_t kCanCounter = 0x273C38u;    // func_00273C38(self)
        constexpr uint32_t kNextAction = 0x262AA8u;    // func_00262AA8(self)

        constexpr uint32_t kBigHitEffect = 0x5864F0u;  // D_005864F0
        constexpr uint32_t kSound = 0x5FEE00u;         // D_005FEE00
        constexpr uint32_t kCoreSave = 0x569B70u;      // D_00569B70
        constexpr uint32_t kEasyFlag = 0x5CB010u;      // D_005CB010 (unsigned char)
        constexpr uint32_t kPad = 0x747A2Cu;           // D_00747A2C: held buttons at +0x10, pad id at +0x24

        // cEm00's unnamed fields (decomp unkNNN, EM_AT), read raw.
        constexpr uint32_t kUnk1710 = 0x1710u, kUnk698 = 0x698u, kUnk6EC = 0x6ECu, kUnk744 = 0x744u;
        constexpr uint32_t kUnk17C3 = 0x17C3u, kUnk17BB = 0x17BBu, kUnk17B9 = 0x17B9u, kUnk17C1 = 0x17C1u;
        constexpr uint32_t kUnk1740 = 0x1740u, kHitCount = 0x1867u;
        constexpr uint32_t kHomeY = 0x5C4u, kPosB = 0x5D0u;

        // kHomeScale: jump table 0x440700, emNo 0x20a..0x279; out of range: group 0
        constexpr uint8_t kHomeScale[0x70] = {3, 3, 3, 3, 3, 1, 1, 1, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 3, 3, 0, 0, 0, 0, 0, 0, 0, 3, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 3, 3};
        // kMotion0: jump table 0x4408c0, emNo 0x205..0x279; out of range: group 0
        constexpr uint8_t kMotion0[0x75] = {10, 10, 10, 10, 10, 2, 2, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0, 0, 0, 2, 0, 9, 9, 9, 9, 9, 10, 7, 7, 7, 8, 10, 9, 1, 0, 0, 0, 0, 0, 9, 9, 9, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 2, 2, 2, 9, 9, 0, 0, 9, 9, 9, 2, 3, 3, 9, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 2, 2};
        // kLand: jump table 0x440ac0, emNo 0x200..0x27e; out of range: group 0
        constexpr uint8_t kLand[0x7f] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        // kMotion2: jump table 0x440ce0, emNo 0x205..0x279; out of range: group 0
        constexpr uint8_t kMotion2[0x75] = {9, 9, 9, 9, 9, 2, 2, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0, 0, 0, 2, 0, 8, 8, 8, 8, 8, 9, 6, 6, 6, 7, 9, 8, 1, 0, 0, 0, 0, 0, 8, 8, 8, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 2, 2, 2, 8, 8, 0, 0, 8, 8, 8, 2, 2, 2, 8, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 2, 2};
        // kMotion4: jump table 0x440ec0, emNo 0x205..0x279; out of range: group 0
        constexpr uint8_t kMotion4[0x75] = {8, 8, 8, 8, 9, 2, 2, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0, 0, 0, 2, 0, 7, 7, 7, 7, 7, 9, 0, 0, 0, 10, 8, 7, 1, 0, 0, 0, 0, 0, 7, 7, 7, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 2, 2, 2, 7, 7, 0, 0, 7, 7, 7, 2, 3, 3, 7, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 4, 0, 0, 0, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 2, 2};
        // kRelease6: jump table 0x4410a0, emNo 0x227..0x25a; out of range: group 0
        constexpr uint8_t kRelease6[0x34] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
        // kMotion6: jump table 0x441170, emNo 0x200..0x27e; out of range: group 0
        constexpr uint8_t kMotion6[0x7f] = {1, 1, 0, 0, 1, 8, 8, 8, 8, 9, 3, 3, 3, 3, 3, 0, 0, 0, 0, 1, 2, 2, 0, 1, 3, 0, 2, 2, 2, 2, 2, 9, 10, 10, 10, 11, 8, 2, 0, 1, 1, 0, 0, 1, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 8, 1, 1, 1, 3, 3, 3, 2, 2, 1, 0, 2, 2, 2, 3, 4, 4, 2, 0, 0, 0, 1, 0, 0, 0, 2, 1, 0, 0, 0, 0, 5, 0, 0, 0, 6, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 12, 0, 3, 3, 0, 0, 0, 0, 1};


        KM_NATIVE_INLINE float f32(uint32_t bits)
        {
            float f;
            std::memcpy(&f, &bits, 4);
            return f;
        }
        KM_NATIVE_INLINE uint32_t bitsOf(float f)
        {
            uint32_t b;
            std::memcpy(&b, &f, 4);
            return b;
        }
        KM_NATIVE_INLINE float fmul(float a, float b) { return FPU_MUL_S(a, b); }
        KM_NATIVE_INLINE float fadd(float a, float b) { return FPU_ADD_S(a, b); }
        KM_NATIVE_INLINE float fsub(float a, float b) { return FPU_SUB_S(a, b); }
        KM_NATIVE_INLINE bool cLe(float a, float b) { return ee::fpuKey(bitsOf(a)) <= ee::fpuKey(bitsOf(b)); } // c.le.s
        KM_NATIVE_INLINE bool cLt(float a, float b) { return ee::fpuKey(bitsOf(a)) < ee::fpuKey(bitsOf(b)); }  // c.lt.s

        template <class Env>
        KM_NATIVE_INLINE uint32_t read8u(Env &env, uint32_t offset)
        {
            return *static_cast<const uint8_t *>(static_cast<const void *>(env.at(offset, 1u)));
        }
        template <class Env>
        KM_NATIVE_INLINE uint32_t read16u(Env &env, uint32_t offset)
        {
            uint16_t v;
            std::memcpy(&v, env.at(offset, 2u), 2);
            return v;
        }
        template <class Env>
        KM_NATIVE_INLINE float readF(Env &env, uint32_t offset) { return f32(ee::read32(env, offset)); }
        template <class Env>
        KM_NATIVE_INLINE void writeF(Env &env, uint32_t offset, float v) { ee::write32(env, offset, bitsOf(v)); }
        // A guest address's RAM offset (objects, tables and pads live in plain RAM; outside it: never, read as 0).
        KM_NATIVE_INLINE uint32_t ram(uint32_t address, uint32_t size)
        {
            uint32_t at = 0;
            kamite::native::plainRam(address, size, at);
            return at;
        }

        // A guest call's argument registers in full: self as s1 holds it (the caller's a0, all 64 bits), words
        // sign-extended as the original's addiu / addu / lw leave them.
        struct Reg
        {
            uint64_t v;
        };
        KM_NATIVE_INLINE Reg w(uint32_t x) { return Reg{static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(x)))}; }

        template <class Env>
        struct Reaction
        {
            static constexpr bool kReal = std::is_same_v<Env, RealEnv>;
            Env &env;
            R5900Context *ctx;
            const view::cEm00<Env> &em;
            uint64_t selfReg;
            uint32_t self, at, sp, spRam;
            uint32_t recA = 0, recB = 0, nb = 0;

            Reg s() const { return Reg{selfReg}; }
            void call(uint32_t target, uint32_t ra, std::initializer_list<Reg> regs, int floats = 0)
            {
                int r = ee::a0;
                for (const Reg x : regs)
                    ee::setLow64(ctx, r++, x.v);
                env.callGuest(ctx, target, Ra{ra}, false, static_cast<int>(regs.size()), floats);
            }
            uint64_t v0() const { return ee::u64(ctx, ee::v0); }
            uint32_t v0w() const { return static_cast<uint32_t>(ee::u64(ctx, ee::v0)); }
            uint32_t irand(uint32_t ra)
            {
                env.callGuest(ctx, kIrand, Ra{ra}, false, 0, 0);
                return v0w();
            }
            // addNullSpeed_Rotation(self, 1.0); addNullSpeed(self, 1.0, or timer read after the first call)
            void nullSpeeds(uint32_t raRot, uint32_t raNull, bool timer = false)
            {
                ctx->f[12] = 1.0f;
                call(kNullRotation, raRot, {s()}, 1);
                ctx->f[12] = timer ? static_cast<float>(em.timer()) : 1.0f;
                call(kNullSpeed, raNull, {s()}, 1);
            }
            // EM_RES_REC(pack, a) / (pack, b): the motion pair of an action (offsets into the resource blob, + pack).
            void pair(uint32_t a, uint32_t b)
            {
                const uint32_t pack = em.pack();
                recA = ee::read32(env, ram(pack + a, 4u)) + pack;
                recB = ee::read32(env, ram(pack + b, 4u)) + pack;
            }
            uint32_t posYAt() { return ram(static_cast<uint32_t>(em.pos()) + 4u, 4u); }
            float posY() { return readF(env, posYAt()); }
            void setPosY(float y) { writeF(env, posYAt(), y); }
            float homeY() { return readF(env, at + kHomeY); }
            void setHomeY(float y) { writeF(env, at + kHomeY, y); }
            // [fr] at k > 1: an update after the 30 FPS frame's first (the hooks' skipFrame)
            bool held() const { return rate::k() > 1u && !tick(env); }
            // [fr] step + 1 (`lbu; addiu; sb` with a fall-through store the step hold reads: step_ft)
            void nextStep()
            {
                const uint8_t step = static_cast<uint8_t>(em.step() + 1u);
                if constexpr (kReal)
                    if (rate::k() > 1u)
                        rate::hold::fallThroughStored(env.ram, self, step);
                em.step() = step;
            }
            // `if (func_002740D8(self)) unk17C3 = irand() & 1;` then nb = the blend frames (& 0xFFFF)
            void pickBlend(uint32_t raRolls, uint32_t raIrand, uint32_t raBlend)
            {
                call(kRollsBlend, raRolls, {s()});
                if (v0() != 0u)
                    view::raw<uint8_t>(em, kUnk17C3) = static_cast<uint8_t>(irand(raIrand) & 1u);
                call(kBlendFrames, raBlend, {s()});
                nb = v0w() & 0xFFFFu;
            }
            void startMotion(uint32_t n, float start, uint32_t ra)
            {
                ctx->f[12] = start;
                call(kMotionStart, ra, {s(), w(recA), w(recB), w(n), w(nb), w(0u)}, 1);
            }
            void seCall(uint32_t se, uint32_t ra)
            {
                call(kSeCall, ra, {w(kSound), w(1u), w(se), s(), w(0u), w(0u), w(0u), w(0u)});
            }
            uint32_t seBase(uint32_t ra)
            {
                call(kSeBase, ra, {s()});
                return v0w();
            }
            // timerA = 0; the watched enemy (unk698 +0x34): timerA = 10, posB = its pos (cVec_copy3, unless the same)
            void watchAttacker()
            {
                em.timerA() = 0;
                const uint32_t link = view::raw<uint32_t>(em, kUnk698);
                if (link == 0u)
                    return;
                const uint32_t watched = ee::read32(env, ram(link + 0x34u, 4u));
                if (watched == 0u)
                    return;
                em.timerA() = 10;
                const uint32_t pos = ee::read32(env, ram(watched + 0xF0u, 4u));
                if (self + kPosB == pos)
                    return;
                const uint32_t from = ram(pos, 12u);
                for (uint32_t k = 0; k < 12u; k += 4u)
                    ee::write32(env, at + kPosB + k, ee::read32(env, from + k));
            }
            // timerA's turn toward posB (`if (c) { timerA = c - 1; SetTgtTurn(self, &posB, speedRate x pi/8); }`)
            void turn(uint32_t c, uint32_t next, uint32_t ra)
            {
                if (c == 0u)
                    return;
                em.timerA() = static_cast<int32_t>(next);
                ctx->f[12] = fmul(em.speedRate(), f32(0x3EC90FDBu));
                call(kSetTgtTurn, ra, {s(), w(self + kPosB)}, 1);
            }
            // [fr] an exact countdown's load at k > 1 (em_cd_s1_5f0 / _5f4): the module's notes
            uint32_t exact(uint32_t offset)
            {
                const uint32_t v = ee::read32(env, at + offset);
                if (rate::k() == 1u)
                    return v;
                return rate::countdown::load(v, (self + offset) & PS2_RAM_MASK, frameCounter(env), held(), kReal);
            }
            // ChkLine(&vecA, &vecB, out, 0, kind, 0, 0, 0, 0 0 0 0 1): the five on the stack (8-byte slots), a2 = out
            void chkLine(uint32_t out, uint32_t kind, uint32_t ra)
            {
                ee::write32(env, spRam + 0x00u, 0u);
                ee::write32(env, spRam + 0x08u, 0u);
                ee::write32(env, spRam + 0x10u, 0u);
                ee::write32(env, spRam + 0x18u, 0u);
                ee::write32(env, spRam + 0x20u, 1u);
                call(kChkLine, ra, {w(sp + 0x30u), w(sp + 0x40u), w(sp + out), w(0u), w(kind), w(0u), w(0u), w(0u)});
            }
            // mode 2 (dying): phase 2 (emFlags2 0x100000 or func_0025FE30), 3 (flags1644 0x800000) or 1
            void die(uint32_t raCheck)
            {
                uint32_t phase;
                if (static_cast<uint32_t>(em.emFlags2()) & 0x100000u)
                    phase = 2u;
                else if (static_cast<uint32_t>(em.flags1644()) & 0x800000u)
                    phase = 3u;
                else
                {
                    call(kDieCheck, raCheck, {s(), w(0x01000000u), w(0u)});
                    phase = v0() != 0u ? 2u : 1u;
                }
                em.stepArg() = uint8_t{0};
                em.phase() = static_cast<uint8_t>(phase);
                em.mode() = uint8_t{2};
                em.step() = uint8_t{0};
            }

            void step0();
            void step1();
            void step2();
            void step3();
            void step4();
            void step5();
            void step6();
            void step7();
            void addNull() { nullSpeeds(0x2557C4u, 0x2557D0u); }
        };

        // ---- step 0: the rise speed, the knock-back motion ----
        template <class Env>
        void Reaction<Env>::step0()
        {
            view::raw<int32_t>(em, kUnk1710) = 0;
            const uint32_t arg = em.stepArg();
            switch (arg) // jump table 0x4406E0 (>= 7: case 0)
            {
            case 1:
                setHomeY(f32(0x3D1FBE77u)); // 0.039
                if (read8u(env, kEasyFlag) != 0u)
                    setHomeY(f32(0x3CD4FDF4u)); // 0.026
                break;
            case 2: setHomeY(f32(0x3E6F9DB2u)); break; // 0.234
            case 3: setHomeY(view::raw<uint8_t>(em, kUnk17C1) != 0u ? f32(0x3E051EB8u) : f32(0x3E3A5E36u)); break;
            case 4: setHomeY(f32(0x3DBA5E36u)); break; // 0.091
            case 5: setHomeY(f32(0x3C9FBE77u)); break; // 0.0195
            case 6: setHomeY(f32(0x3D851EB8u)); break; // 0.065
            default: setHomeY(f32(0x3E051EB8u)); break; // 0.13
            }
            {
                const uint32_t sa = em.stepArg();
                if (sa < 5u && sa >= 3u)
                {
                    call(kSetBigHitEff, 0x254614u, {w(kBigHitEffect)});
                    call(kBigHit, 0x25461Cu, {s()});
                }
            }
            if (em.stepArg() != 4u)
            {
                const auto hits = view::raw<uint8_t>(em, kHitCount);
                const uint8_t n = static_cast<uint8_t>(hits + 1u);
                hits = n;
                if (n >= 5u)
                    hits = uint8_t{4};
            }
            if (static_cast<uint32_t>(em.stepArg()) - 5u >= 2u) // stepArg < 5 || stepArg > 6
            {
                const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x20Au;
                const uint32_t group = no < 0x70u ? kHomeScale[no] : 0u;
                if (group == 1u) // x 1.1
                    setHomeY(fmul(homeY(), f32(0x3F8CCCCDu)));
                else if (group >= 2u)
                {
                    if (group == 2u) // the left / right stick held (0x8000 / 0x4000) on pad id 0x45
                    {
                        const uint32_t buttons = ee::read32(env, kPad + 0x10u);
                        if ((buttons & 0x8000u) || (buttons & 0x4000u))
                            if (read16u(env, kPad + 0x24u) == 0x45u)
                            {
                                const uint32_t sb = em.stepArg();
                                if (sb < 4u && sb >= 2u)
                                    setHomeY(f32(0x3E051EB8u)); // 0.13
                                setHomeY(fmul(homeY(), f32(0x3F333333u)));
                            }
                    }
                    if (read8u(env, kEasyFlag) == 0u) // x 0.7
                        setHomeY(fmul(homeY(), f32(0x3F333333u)));
                }
            }
            pickBlend(0x25474Cu, 0x25475Cu, 0x25477Cu);
            em.timerB() = 0;
            const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x205u;
            switch (no < 0x75u ? kMotion0[no] : 0u) // jump table 0x4408C0
            {
            case 0: irand(0x2547B8u); pair(0x5B8u, 0x5BCu); break; // both outcomes the same pair
            case 1:
                if (const uint32_t sa = em.stepArg(); sa == 0u || sa == 2u || sa == 3u) // jump table 0x440AA0
                {
                    em.timerB() = 1;
                    pair(0xEACu, 0xEB0u);
                }
                else
                    pair(0xEB4u, 0xEB8u);
                break;
            case 2: pair(0xA68u, 0xA6Cu); break;
            case 3:
                pair(0xA68u, 0xA6Cu);
                seCall(static_cast<uint32_t>(static_cast<int16_t>(seBase(0x254860u) + 0x23u)), 0x25488Cu);
                break;
            case 4: pair(0x3184u, 0x3188u); break;
            case 5: pair(0x3300u, 0x3304u); break;
            case 6: pair(0x3818u, 0x381Cu); break;
            case 7: pair(0x5B8u, 0x5BCu); break;
            case 8: pair(0x2EA4u, 0x2EA8u); break;
            case 9: pair(0x12D8u, 0x12DCu); break;
            default: pair(0x1710u, 0x1714u); break;
            }
            startMotion(3u, 0.0f, 0x254930u);
            seCall(static_cast<uint32_t>(static_cast<int16_t>(seBase(0x254938u))), 0x254960u);
            watchAttacker();
            call(kFaceAttacker, 0x2549ACu, {s()});
            nextStep(); // [fr] step_ft 0x2549B4
        }

        // ---- step 1: rise and fall, the landing ----
        template <class Env>
        void Reaction<Env>::step1()
        {
            em.emFlags() = static_cast<int32_t>(static_cast<uint32_t>(em.emFlags()) | 0x10000u);
            {
                const uint32_t c = static_cast<uint32_t>(em.timerA());
                turn(c, held() ? c : c - 1u, 0x2549F8u); // [fr] countdown_v0a0: steps on the tick
            }
            const float rate = em.speedRate();
            setPosY(fadd(posY(), fmul(homeY(), rate)));
            const float v = homeY();
            const float rate2 = em.speedRate();
            const float after = fsub(v, fmul(rate2, cLe(v, 0.0f) ? f32(0x3BFF9725u) : f32(0x3C54FDF4u)));
            setHomeY(after);
            if (rate::k() > 1u) // [fr] air_step_f0_s1: y += (vy before - vy after) x rate (k - 1) / 2 (the 30 FPS arc)
            {
                const uint32_t pos = em.pos();
                if (pos != 0u)
                {
                    const uint32_t yAt = ram(pos + 4u, 4u);
                    float y = readF(env, yAt);
                    y += (v - after) * rate2 * (rate::updates() - 1.0f) * 0.5f; // x (k - 1) / 2
                    writeF(env, yAt, y);
                }
            }
            if (cLe(homeY(), 0.0f))
            {
                writeF(env, spRam + 0x34u, fadd(readF(env, spRam + 0x34u), 0.5f)); // vecA.y += 0.5
                writeF(env, spRam + 0x44u, fsub(posY(), 10.0f));                  // vecB.y = pos.y - 10
                chkLine(0x50u, 2u, 0x254ADCu);
                if (v0() == 1u)
                {
                    const float ground = readF(env, spRam + 0x54u); // vecC.y
                    if (cLe(posY(), fadd(ground, f32(0x3C23D70Au))))
                    {
                        setPosY(ground);
                        em.step() = uint8_t{2};
                        const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x200u;
                        if ((no < 0x7Fu ? kLand[no] : 0u) == 0u && em.hp() > 0) // jump table 0x440AC0
                        {
                            call(kHeld, 0x254B5Cu, {s()});
                            if (v0() == 0u)
                            {
                                call(kGameLevel, 0x254B70u, {w(kCoreSave)});
                                uint32_t roll = 1u;
                                switch (v0w()) // jump table 0x440CC0 (level - 1 < 5)
                                {
                                case 2: roll = irand(0x254BA0u) & 7u; break;
                                case 3: roll = irand(0x254BB0u) & 3u; break;
                                case 4: roll = irand(0x254BC0u) & 3u; break;
                                case 5: roll = irand(0x254BD0u) & 1u; break;
                                default: break;
                                }
                                if (roll == 0u)
                                    em.step() = uint8_t{4};
                            }
                        }
                    }
                }
            }
            else
            {
                ee::write128(env, spRam + 0x60u, ee::vf(ctx, 0)); // vecD = vf0 (sqc2 $vf0: the register, 0 0 0 1)
                writeF(env, spRam + 0x44u, fadd(posY(), 10.0f));                                    // vecB.y = pos.y + 10
                chkLine(0x60u, 7u, 0x254C40u);
                if (v0() == 1u)
                {
                    const float t = fsub(readF(env, spRam + 0x64u), 1.5f); // vecD.y - 1.5
                    if (cLt(t, posY()))
                    {
                        setPosY(t);
                        setHomeY(0.0f);
                    }
                }
            }
            if (em.timerB() == 0)
                em.motionFlags() = static_cast<uint16_t>(em.motionFlags() | 8u);
            call(kMoveMotion, 0x254CA0u, {s()});
            nullSpeeds(0x255104u, 0x255110u);
        }

        // ---- step 2: the get-up motion ----
        template <class Env>
        void Reaction<Env>::step2()
        {
            pickBlend(0x254CB0u, 0x254CC0u, 0x254CE0u);
            em.timer() = 1.0f;
            const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x205u;
            switch (no < 0x75u ? kMotion2[no] : 0u) // jump table 0x440CE0
            {
            case 0: irand(0x254D24u); pair(0x5C0u, 0x5C4u); break;
            case 1: pair(0xEBCu, 0xEC0u); break;
            case 2: em.timer() = 1.5f; pair(0xA70u, 0xA74u); break;
            case 3: em.timer() = 1.5f; pair(0x3174u, 0x3178u); break;
            case 4:
                pair(0x3348u, 0x334Cu);
                if (const int32_t sub = em.subA(); sub != 0)
                    call(kSubMotion, 0x254DB8u, {w(static_cast<uint32_t>(sub)), w(2u)});
                break;
            case 5:
                pair(0x3860u, 0x3864u);
                if (const uint32_t child = view::raw<uint32_t>(em, kUnk744); child != 0u)
                    call(kChildMotion, 0x254DE8u, {w(child), w(0x2Cu)});
                break;
            case 6: pair(0x5C0u, 0x5C4u); break;
            case 7: pair(0x2EACu, 0x2EB0u); break;
            case 8: pair(0x12E0u, 0x12E4u); break;
            default: pair(0x1718u, 0x171Cu); break;
            }
            startMotion(3u, 0.0f, 0x254E54u);
            nextStep(); // [fr] step_ft 0x254E5C
        }

        // ---- step 3: the hand-over (or dying) ----
        template <class Env>
        void Reaction<Env>::step3()
        {
            call(kMoveMotion, 0x254E68u, {s()});
            if (v0() != 0u)
            {
                if (em.hp() > 0)
                    call(kGetUp, 0x254ED0u, {s()});
                else
                    die(0x254EB8u);
                return;
            }
            nullSpeeds(0x254EE8u, 0x254EF4u, true);
            if ((em.seqFlags() & 0x10u) && em.hp() <= 0)
                die(0x254F50u);
        }

        // ---- step 4: the dazed motion ----
        template <class Env>
        void Reaction<Env>::step4()
        {
            pickBlend(0x254F8Cu, 0x254F9Cu, 0x254FBCu);
            float start = 0.0f;
            const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x205u;
            switch (no < 0x75u ? kMotion4[no] : 0u) // jump table 0x440EC0
            {
            case 0: pair(0x5C8u, 0x5CCu); break;
            case 1: case 2: pair(0xA78u, 0xA7Cu); break;
            case 3: case 4: pair(0xA78u, 0xA80u); break;
            case 5: pair(0x3300u, 0x3304u); break;
            case 6: pair(0x3818u, 0x381Cu); break;
            case 7: pair(0x12E8u, 0x12ECu); break;
            case 8: case 9: pair(0x1720u, 0x1724u); break;
            default: start = 7.0f; pair(0x2D6Cu, 0x2D70u); break;
            }
            startMotion(3u, start, 0x2550C0u);
            em.hitFlash() = 10.0f;
            nextStep(); // [fr] step_ft 0x2550D4
        }

        // ---- step 5: dazed ----
        template <class Env>
        void Reaction<Env>::step5()
        {
            call(kMoveMotion, 0x2550E0u, {s()});
            if (v0() != 0u)
                call(kRecover, 0x2550F0u, {s()});
            nullSpeeds(0x255104u, 0x255110u);
        }

        // ---- step 6: the recovery's set-up ----
        template <class Env>
        void Reaction<Env>::step6()
        {
            if (view::raw<uint32_t>(em, kUnk6EC) != 0u)
            {
                const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x227u;
                if ((no < 0x34u ? kRelease6[no] : 0u) == 0u && (irand(0x255158u) & 3u) == 0u) // jump table 0x4410A0
                    call(kRelease6EC, 0x25516Cu, {s()});
            }
            call(kBlendFrames, 0x255174u, {s()});
            nb = v0w() & 0xFFFFu;
            const uint32_t no = static_cast<uint32_t>(em.emNo()) - 0x200u;
            switch (no < 0x7Fu ? kMotion6[no] : 0u) // jump table 0x441170
            {
            case 0:
                if ((irand(0x2551E4u) & 1u) == 0u)
                    pair(0x784u, 0x788u);
                else
                    pair(0x78Cu, 0x790u);
                break;
            case 1:
                if ((irand(0x2551ACu) & 1u) == 0u)
                    pair(0x2E0u, 0x2E4u);
                else
                    pair(0x2E8u, 0x2ECu);
                break;
            case 2:
                if (irand(0x25521Cu) & 1u)
                    pair(0x1248u, 0x124Cu);
                else
                    pair(0x1250u, 0x1254u);
                break;
            case 3:
                if (irand(0x255248u) & 1u)
                    pair(0x9D0u, 0x9D4u);
                else
                    pair(0x9D8u, 0x9DCu);
                break;
            case 4:
                if (irand(0x255274u) & 1u)
                    pair(0x9D0u, 0x9D4u);
                else
                    pair(0x9D8u, 0x9DCu);
                seCall(static_cast<uint32_t>(static_cast<int16_t>(seBase(0x2552A8u) + 0x23u)), 0x2552D4u);
                break;
            case 5: pair(0x3184u, 0x3188u); break;
            case 6:
                pair(0x3318u, 0x331Cu);
                if (const int32_t sub = em.subA(); sub != 0)
                    call(kSubReset, 0x255310u, {w(static_cast<uint32_t>(sub))});
                break;
            case 7:
                pair(0x3818u, 0x381Cu);
                if (const uint32_t child = view::raw<uint32_t>(em, kUnk744); child != 0u)
                    call(kChildMotion, 0x255340u, {w(child), w(0x23u)});
                break;
            case 8: case 9: pair(0x1690u, 0x1694u); break;
            case 10: pair(0x1D08u, 0x1D0Cu); break;
            case 11: pair(0x2E4Cu, 0x2E50u); break;
            default: pair(0x2364u, 0x2368u); break;
            }
            if (view::raw<uint32_t>(em, kUnk6EC) != 0u)
                pair(0x784u, 0x788u);
            startMotion(2u, 0.0f, 0x2553E4u);
            seCall(static_cast<uint32_t>(static_cast<int16_t>(seBase(0x2553ECu))), 0x255414u);
            call(kFaceAttacker, 0x25541Cu, {s()});
            call(kGameLevel, 0x255428u, {w(kCoreSave)});
            uint32_t tb;
            switch (v0w()) // jump table 0x441370 (level - 1 < 5; else level 1's)
            {
            case 2: tb = irand(0x25547Cu) % 45u + 0x2Du; break;
            case 3: tb = irand(0x2554A0u) % 45u + 0x1Eu; break;
            case 4: case 5: tb = irand(0x2554C4u) % 45u + 0xFu; break;
            default: tb = irand(0x255458u) % 45u + 0x3Cu; break;
            }
            em.timerB() = static_cast<int32_t>(tb);
            if (em.stepArg() != 0u)
                em.timerB() = 0x3E7;
            em.stepArg() = uint8_t{0};
            if (irand(0x2554F8u) % 3u == 0u)
            {
                call(kHeld, 0x25551Cu, {s()});
                if (v0() == 0u && read8u(env, kEasyFlag) == 0u)
                {
                    em.timerB() = 0x14;
                    em.stepArg() = uint8_t{1};
                }
            }
            watchAttacker();
            nextStep(); // [fr] step_ft 0x255590
        }

        // ---- step 7: the recovery ----
        template <class Env>
        void Reaction<Env>::step7()
        {
            {
                const uint32_t c = exact(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                turn(c, c - 1u, 0x2555C4u);
            }
            call(kMoveMotion, 0x2555CCu, {s()});
            if (v0() != 0u)
            {
                call(kHeld, 0x2555DCu, {s()});
                if (v0() != 0u)
                    call(kRecoverHeld, 0x2555ECu, {s()});
                else
                    call(kRecover, 0x2555FCu, {s()});
            }
            if (const uint32_t c = exact(view::cEm00Layout::timerB); c != 0u) // [fr] em_cd_s1_5f4
            {
                em.timerB() = static_cast<int32_t>(c - 1u);
                addNull();
                return;
            }
            const auto canCounter = [&] {
                return view::raw<uint8_t>(em, kUnk17BB) != 0u && cLe(view::raw<float>(em, kUnk1740), 0.0f);
            };
            if (canCounter() && em.stepArg() != 0u)
            {
                if (em.emNo() == 0x20E && (irand(0x255658u) & 1u))
                {
                    em.stepArg() = uint8_t{0};
                    em.phase() = uint8_t{0x28};
                    em.mode() = uint8_t{0};
                    em.step() = uint8_t{0};
                    return;
                }
                if (irand(0x255678u) % 12u == 0u && cLt(em.playerDist(), 9.0f) && read8u(env, kEasyFlag) == 0u)
                {
                    call(kCounter, 0x255750u, {s(), w(0u)});
                    return;
                }
            }
            call(kHeld, 0x2556C8u, {s()});
            if (v0() != 0u)
            {
                addNull();
                return;
            }
            if (irand(0x2556D8u) % 12u == 0u && cLt(em.playerDist(), 9.0f) && read8u(env, kEasyFlag) == 0u &&
                canCounter())
            {
                call(kCounter, 0x255750u, {s(), w(0u)});
                return;
            }
            if (view::raw<uint8_t>(em, kUnk17B9) != 0u && (irand(0x25576Cu) & 3u) == 0u)
            {
                call(kCanCounter, 0x255780u, {s()});
                if (v0() != 0u)
                {
                    em.stepArg() = uint8_t{1};
                    em.phase() = uint8_t{0xA};
                    em.mode() = uint8_t{0};
                    em.step() = uint8_t{0};
                    return;
                }
            }
            call(kNextAction, 0x2557A8u, {s()});
            if (v0() == 0u)
                addNull();
        }

        template <class Env>
        bool hitReaction(Env &env, R5900Context *ctx)
        {
            const uint64_t selfReg = ee::u64(ctx, ee::a0);
            const uint32_t self = static_cast<uint32_t>(selfReg);
            uint32_t at;
            if (!recordAt(self, view::cEm00Layout::size, at))
                return false;
            const view::cEm00<Env> em{env, at};
            uint32_t posAt;
            if (!kamite::native::plainRam(static_cast<uint32_t>(em.pos()) & ~0xFu, 16u, posAt))
                return false;
            GuestFrame<Env> frame{env, ctx, kFrameSize};
            if (!frame.fits(0x70u))
                return false;
            frame.enter();
            Reaction<Env> r{env, ctx, em, selfReg, self, at, frame.sp, frame.spRam};

            // vecA = vecB = *pos (lqc2 vf4: the quadword), vecC = vf0 (the register)
            const kamite::native::Vec4 pos = ee::read128(env, posAt);
            ee::setVf(ctx, 4, pos);
            ee::write128(env, frame.spRam + 0x30u, pos);
            ee::write128(env, frame.spRam + 0x40u, pos);
            ee::write128(env, frame.spRam + 0x50u, ee::vf(ctx, 0));
            {
                const int32_t no = em.emNo();
                if ((no == 0x260 || no == 0x264 || no == 0x265 || no == 0x26A) && em.step() == 0u)
                    em.step() = uint8_t{6}; // the enemies that always recover
            }
            switch (em.step()) // jump table 0x4406C0; >= 8: nothing
            {
            case 0:
                r.step0();
                [[fallthrough]];
            case 1:
                r.step1();
                break;
            case 2:
                r.step2();
                [[fallthrough]];
            case 3:
                r.step3();
                break;
            case 4:
                r.step4();
                [[fallthrough]];
            case 5:
                r.step5();
                break;
            case 6:
                r.step6();
                [[fallthrough]];
            case 7:
                r.step7();
                break;
            default:
                break;
            }
            return frame.leave();
        }
    }

    // Native 60 FPS family "em_core" (KAMITE_NATIVE_EM_CORE; KAMITE_NATIVE_OFF=em_core: the recompiled function with
    // its hooks). Checked (Dec 6): shadowed with 0 mismatches at 30 in K's replay of 3849d98 (89 calls; no 60
    // replay reached it) and at 60 in K's session in play (603 calls).
    void registerHitReactionNatives()
    {
        NativeFunction fn{"cEm00_hitReaction", kAddress, "em_core", true, &guest::onFiber<&hitReaction<RealEnv>>,
                          &hitReaction<ShadowEnv>, nullptr};
        fn.flags = NativeFunction::kRenderPath | NativeFunction::kGuestCalls;
        fn.returns = 0u;
        fn.size = kSize;
        kamite::native::registerFunction(fn);
    }
}
