// Gene held and pummelled, and the cockpit's screens, native (Native 60 FPS, family "cockpit"; func_0011FD10: "gene_mash").
// From the decomp:
//
//     func_0011FD10 (0011fd10.c)                        mode 1 phase 24: Azel holds Gene and pummels him
//     func_0013C950 (0013c950.c)                        the boss bar
//     IconScreen_stepGrow (0013d698.c), func_0013E260 (0013e260.c), func_0013EE58 (0013ee58.c)
//     func_00145460, func_00145FC8, func_00146190       the row lists' opening, pop-in and close
//     func_00146A18 (00146a18.c)                        the banner (cCockScroll)
//     func_001471F0, func_00163598, func_00163840, func_001680D8
//     cCollisionSolidManage_SetActive (001351d8.c), cObjBase_MoveByNullSpeed (0014fa60.c): the step hold's two hooks
//
// func_0013BD40 (the wiggle) stays recompiled: its hooks keep host state in frame_patches.cpp.
//
// The screens are cIDBase objects: their fields are read by offset, the entries (cIDBaseEnt) they point at the same way.
// Frame-rate lines are marked [fr] (kamite/game/handler.h has each rule and the hook it stands for): the counters step once
// a 30 FPS frame, a step added every frame is the 30 FPS value's share. At 30 they are the decomp's lines.

#include "kamite/game/handler.h"
#include "kamite/mash_assist.h"

namespace kamite::game::events
{
    namespace
    {
        using kamite::native::NativeFunction;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // ---- Gene pummelled ----
        // The callees (the decomp's names).
        constexpr uint32_t kSetActive = 0x1351D8u;      // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kSetPlCatched = 0x2930F0u;   // cEmManage_SetPlCatched(&D_005864F0)
        constexpr uint32_t kClearMotionCam = 0x124F60u; // pl00_clearMotionCam(self, 0, 0)
        constexpr uint32_t kDropHeld = 0x12AC28u;       // CallWithAndClearField698_12AC28(self)
        constexpr uint32_t kCatchReset = 0x12B928u;     // func_0012B928(self)
        constexpr uint32_t kPlaceAt = 0x1299F0u;        // func_001299F0(self, holder, offset[4], 0, f12 angle)
        constexpr uint32_t kIrand = 0x31CFE0u;          // irand()
        constexpr uint32_t kPlayMotion = 0x2A8578u;     // func_002A8578(self, start, end, blend, f12 0.0, 0, 0)
        constexpr uint32_t kMashPrompt = 0x2DB7A8u;     // func_002DB7A8()
        constexpr uint32_t kMoveMotion = 0x157C18u;     // moveMotion(self): nonzero at the motion's end
        constexpr uint32_t kNullRotation = 0x14F9F0u;   // cObjBase_addNullSpeed_Rotation(self, f12)
        constexpr uint32_t kNullSpeed = 0x14F928u;      // cObjBase_addNullSpeed(self, f12)
        constexpr uint32_t kHurtAll = 0x12C348u;        // func_0012C348(self, n)
        constexpr uint32_t kHurtSet = 0x12C0F8u;        // func_0012C0F8(self, damage)
        constexpr uint32_t kSetEffectPos = 0x306838u;   // SetEffectPos(a, b, 0, pos, f12, -1)
        constexpr uint32_t kSeCall = 0x2CBA48u;         // cSnd_SeCall_2CBA48(&D_005FEE00, 0, id, self, 0, 0, 0, 0)
        constexpr uint32_t kGetPlMotion = 0x23A300u;    // cEm00_GetPlMotion(holder, motion, f12, f13)
        constexpr uint32_t kSetFieldsA = 0x10A408u;     // Obj0000_Set_Fields_1668_1660_1670_1678_1680_10A408(self, n, a, b, 0, 0xA)
        constexpr uint32_t kSetFieldsB = 0x10A420u;     // Obj0000_Set_Fields_166C_1664_1674_167C_Short_1682_10A420(self, n, a, b, 0, 0xA)
        constexpr uint32_t kInvokeAt214 = 0x124E68u;    // InvokeVirtualAtField214AndForward_124E68(self, f12)
        constexpr uint32_t kSetMotionStep = 0x158288u;  // SetMotionStep(self, f12)
        constexpr uint32_t kFaceMotion = 0x124EC0u;     // func_00124EC0(self)
        constexpr uint32_t kRand1 = 0x31D020u;          // fRand1_1(): -1 .. 1
        constexpr uint32_t kApplyMatrix = 0x30A2B0u;    // sceVu0ApplyMatrix(out, mtx, in)
        constexpr uint32_t kTail = 0x10A438u;           // func_0010A438(self)

        constexpr uint32_t kCollision = 0x462FC0u, kEmManage = 0x5864F0u, kSound = 0x5FEE00u;
        constexpr uint32_t kPadBtn = GameWork::address(GameWork::kPadBtn); // the buttons pressed this frame

        // Gene's fields (pl00; the decomp's unkNNN).
        constexpr uint32_t kTarget = 0x640u, kTargetFlag = 0x648u; // the holder, a byte kept at 30
        constexpr uint32_t kCaught = 0x694u;                       // Azel, who holds him
        constexpr uint32_t kHurtLeft = 0x56Au;                     // short: frames to the next blow's damage
        constexpr uint32_t kHitFlag = 0x56Cu;                      // short
        constexpr uint32_t kFollowLeft = 0x56Eu;                   // short: frames he moves with the holder
        constexpr uint32_t kMove = 0x550u;                         // cVec: an object's move this frame
        constexpr uint32_t kSince = 0x15B0u, kLevel = 0x15B4u, kDropWait = 0x15B8u;

        template <class Env>
        struct Pummelled : Handler<Env> // PLANTS FROM HERE
        {
            using H = Handler<Env>;
            using H::obj, H::s, H::self, H::env, H::call, H::f0;
            uint32_t holder = 0; // s1

            explicit Pummelled(Env &e, R5900Context *c) : H(e, c, 0x50u) {}

            view::Field<Env, int16_t> i16(uint32_t o) const { return this->template field<int16_t>(o); }
            view::Field<Env, int32_t> i32(uint32_t o) const { return this->template field<int32_t>(o); }
            uint32_t rd32(uint32_t address) const { return this->template mem<uint32_t>(address); }

            // func_001299F0(self, holder, {-0.1, 0, z, 1}, 0, f12 = 0)
            void place(uint32_t ra, float z)
            {
                this->setLocalVec(0u, -0.100000001f, 0.0f, z, 1.0f);
                call(kPlaceAt, ra, {s(), word(holder), word(this->localAddress(0u)), word(0u)}, {0.0f});
            }
            // func_002A8578(self, pack record `a`, pack record `b`, blend)
            void play(uint32_t a, uint32_t b, uint32_t blend, uint32_t ra)
            {
                const uint32_t pack = this->template field<uint32_t>(0x304u);
                const uint32_t start = rd32(pack + a) + pack;
                const uint32_t end = rd32(pack + b) + pack;
                call(kPlayMotion, ra, {s(), word(start), word(end), word(blend), word(0u), word(0u)}, {0.0f});
            }
            // One of three reactions, by irand() % 3
            void react(uint32_t raRand, uint32_t raPlay)
            {
                static constexpr uint32_t kRecord[3][2] = {{0x140u, 0x144u}, {0x4DCu, 0x4E0u}, {0x4E4u, 0x4E8u}};
                const uint32_t pick = call(kIrand, raRand, {}) % 3u;
                play(kRecord[pick][0], kRecord[pick][1], 0u, raPlay);
            }
            void nullSpeeds(uint32_t raRotation, uint32_t raSpeed)
            {
                call(kNullRotation, raRotation, {s()}, {1.0f});
                call(kNullSpeed, raSpeed, {s()}, {1.0f});
            }
            // The holder's move, added to Gene's place while the follow counter runs
            void follow()
            {
                if (i16(kFollowLeft) != 0 && holder != 0u)
                {
                    this->countDown(i16(kFollowLeft)); // [fr]
                    this->addXyz(obj().pos(), holder + kMove);
                }
            }

            void begin() // step 0: Azel takes hold
            {
                call(kClearMotionCam, 0x11FDA4u, {s(), word(0u), word(0u)});
                call(kDropHeld, 0x11FDACu, {s()});
                call(kCatchReset, 0x11FDB4u, {s()});
                place(0x11FDF0u, 1.0f);
                react(0x11FDF8u, 0x11FE6Cu);
                i16(kHurtLeft) = int16_t{5};
                i16(kFollowLeft) = int16_t{0xF};
                this->nextStepInto(); // [fr]
                i16(kHitFlag) = int16_t{0};
            }
            void pummel() // step 1
            {
                follow();
                obj().hitFlash() = 5.0f;
                call(kMashPrompt, 0x11FED4u, {});
                call(kMoveMotion, 0x11FEDCu, {s()});
                call(kNullRotation, 0x11FEE8u, {s()}, {1.0f});
                if (this->held()) // [fr] the feedback below comes once a 30 FPS frame: no holder on the other updates
                    holder = 0u;
                call(kNullSpeed, 0x11FEF4u, {s()}, {1.0f});
                if (holder != 0u)
                {
                    if ((this->template mem<uint16_t>(holder + 0x3ACu) & 3u) != 0u) // the holder's blow span
                    {
                        react(0x11FF14u, 0x11FF90u);
                        call(kMoveMotion, 0x11FF98u, {s()});
                        nullSpeeds(0x11FFA4u, 0x11FFB0u);
                    }
                    call(kHurtAll, 0x11FFBCu, {s(), word(0u)});
                    const uint32_t part = this->part(4u);
                    if (part != 0u)
                    {
                        const uint32_t where = rd32(part + 0xF0u);
                        call(kSetEffectPos, 0x120004u, {word(0x58u), word(0x10u), word(0u), word(where), word(0xFFFFFFFFu)}, {1.0f});
                    }
                    call(kSeCall, 0x12002Cu, {word(kSound), word(0u), word(0xAu), s(), word(0u), word(0u), word(0u), word(0u)});
                }
                if ((obj().seqFlags() & 1u) != 0u && this->toggleLoad(kLevel, 4u) != 0u) // [fr]
                {
                    i32(kLevel) = 0;
                    call(kHurtAll, 0x120054u, {s(), word(2u)});
                }
                else
                    i32(kLevel) = 1;
                this->countDown(i16(kHurtLeft)); // [fr]
                if (i16(kHurtLeft) > 0)
                    return;
                i16(kHurtLeft) = int16_t{0xA};
                if (holder == 0u)
                    return;
                const float hit = this->template mem<float>(holder + 0x76Cu);
                const int32_t damage = FPU_CVT_W_S(fmul(hit, 12.0f));
                call(kHurtSet, 0x1200A4u, {s(), word(static_cast<uint32_t>(damage))});
            }
            void struggle() // step 2: the mash begins
            {
                place(0x1200ECu, 1.0f);
                const bool arg = obj().stepArg() != 0u;
                call(kGetPlMotion, arg ? 0x120108u : 0x120120u, {word(holder), word(arg ? 0x26u : 0x27u)}, {0.0f, 0.0f});
                i32(kSince) = 0;
                i32(kDropWait) = 0;
                i32(kLevel) = 4;
                call(kSetFieldsA, 0x12014Cu, {s(), word(0xAu), word(0u), word(0x2Cu), word(0u), word(0xAu)});
                call(kSetFieldsB, 0x120168u, {s(), word(0x64u), word(0u), word(0x1Du), word(0u), word(0xAu)});
                this->nextStepInto(); // [fr]
            }
            void mash() // step 3: the level follows the presses
            {
                static constexpr float kRate[8] = {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.25f, 2.5f, 3.0f};
                obj().hitFlash() = 5.0f;
                call(kMashPrompt, 0x120184u, {});
                if (this->template field<uint32_t>(kTarget) != 0u)
                    this->template field<uint8_t>(kTargetFlag) = uint8_t{0x1E};
                call(kInvokeAt214, 0x1201A8u, {s()}, {bitsToFloat(0x3EC90FDBu)});
                const auto dropWait = i32(kDropWait);
                if (dropWait != 0)
                    this->countDown(dropWait); // [fr]
                this->countUp(i32(kSince));    // [fr]
                if constexpr (H::kReal)
                    mash_assist::beforeMoveRead(env.ram); // Mash Assistic: Circle held counts as presses
                if ((this->template mem<uint32_t>(kPadBtn) & 0xF0u) != 0u)
                {
                    const uint32_t l = static_cast<uint32_t>(i32(kLevel));
                    const int32_t limit = l < 8u ? 9 - static_cast<int32_t>(l) : 9;
                    if (i32(kSince) < limit)
                        i32(kLevel) += 1;
                    if (limit < i32(kSince))
                        i32(kLevel) -= 1;
                    if (i32(kLevel) < 0)
                        i32(kLevel) = 0;
                    if (i32(kLevel) >= 8)
                        i32(kLevel) = 7;
                    i32(kSince) = 0;
                    i32(kDropWait) = 0xA;
                }
                else if (i32(kDropWait) <= 0)
                {
                    i32(kDropWait) = 5;
                    i32(kLevel) -= 1;
                    if (i32(kLevel) < 0)
                        i32(kLevel) = 0;
                }
                const uint32_t l = static_cast<uint32_t>(i32(kLevel));
                obj().speedRate() = kRate[l < 8u ? l : 0u];
                const float rate = obj().speedRate();
                call(kSetMotionStep, 0x120384u, {s()}, {rate});
                call(kFaceMotion, 0x12038Cu, {s()});
                call(kMoveMotion, 0x120394u, {s()});
                nullSpeeds(0x1203A0u, 0x1203ACu);
                if (((obj().seqFlags() & 3u) == 0u) || this->held()) // [fr] the spark and its sound once a 30 FPS frame
                    return;
                call(kSeCall, 0x1203E0u, {word(kSound), word(0u), word(0x123u), s(), word(0u), word(0u), word(0u), word(0u)});
                this->setLocalVec(0u, 0.0f, 0.0f, 0.0f, 1.0f);
                const float jitter = bitsToFloat(0x3E4CCCCDu);
                call(kRand1, 0x1203F8u, {});
                this->template local<float>(0u) = fmul(f0(), jitter);
                call(kRand1, 0x120404u, {});
                this->template local<float>(4u) = fadd(fmul(f0(), jitter), bitsToFloat(0x3FA66666u));
                call(kRand1, 0x120424u, {});
                this->template local<float>(8u) = fadd(fmul(f0(), jitter), bitsToFloat(0x3F19999Au));
                const uint32_t buf = this->localAddress(0u);
                call(kApplyMatrix, 0x12044Cu, {word(buf), word(self + 0x80u), word(buf)});
                call(kSetEffectPos, 0x120468u, {word(0u), word(0x40u), word(0u), word(buf), word(0xFFFFFFFFu)}, {1.0f});
            }
            void release() // step 4: the last blow
            {
                place(0x1204B4u, 1.5f);
                const bool arg = obj().stepArg() != 0u;
                play(arg ? 0x6ACu : 0x810u, arg ? 0x6B0u : 0x814u, 3u, 0x1204F4u);
                i16(kFollowLeft) = int16_t{0xF};
                obj().hitFlash() = 2.0f;
                this->nextStepInto(); // [fr]
            }
            void fall() // step 5: he drops, then the state ends
            {
                follow();
                if (i16(kHitFlag) != 0)
                    obj().hitFlash() = 5.0f;
                call(kFaceMotion, 0x120568u, {s()});
                if (call(kMoveMotion, 0x120570u, {s()}) != 0u)
                {
                    call(kClearMotionCam, 0x120584u, {s(), word(0u), word(0u)});
                    this->template field<uint8_t>(0x2F4u) = uint8_t{0}; // mode, phase, step, stepArg
                    this->template field<uint8_t>(0x2F5u) = uint8_t{0};
                    this->template field<uint8_t>(0x2F6u) = uint8_t{0};
                    this->template field<uint8_t>(0x2F7u) = uint8_t{0};
                }
                nullSpeeds(0x1205A8u, 0x1205B4u);
            }

            void run()
            {
                this->template field<uint8_t>(kTargetFlag) = uint8_t{0x1E};
                obj().objFlags() = obj().objFlags() | 0x10000;
                holder = this->template field<uint32_t>(kCaught);
                this->template field<uint32_t>(kTarget) = holder;
                call(kSetActive, 0x11FD60u, {word(kCollision), s(), word(0u)});
                call(kSetPlCatched, 0x11FD6Cu, {word(kEmManage)});
                switch (obj().step())
                {
                case 0:
                    begin();
                    [[fallthrough]];
                case 1:
                    pummel();
                    break;
                case 2:
                    struggle();
                    [[fallthrough]];
                case 3:
                    mash();
                    break;
                case 4:
                    release();
                    [[fallthrough]];
                case 5:
                    fall();
                    break;
                default:
                    break;
                }
                call(kTail, 0x1205BCu, {s()});
            }
        };


        // ---- the cockpit's screens (cIDBase objects) ----
        constexpr uint32_t kMove2 = 0x2AAA40u;       // cIDBase_move(screen)
        constexpr uint32_t kGetWork = 0x2AA410u;     // cIDBase_getIDWork(screen, n): entry n
        constexpr uint32_t kTrans = 0x2AAC28u;       // cIDBase_trans(record)
        constexpr uint32_t kShowAnim = 0x2AC9B8u;    // func_002AC9B8(screen, entry, 0)
        constexpr uint32_t kRestartAnim = 0x2ABBE8u; // cIDBase_restartAnim(screen)
        constexpr uint32_t kBannerReset = 0x1468B0u; // cCockScroll_reset(banner)
        constexpr uint32_t kRoute = 0x1646C0u;       // func_001646C0(out, curve, f12 t): a point on the route
        constexpr uint32_t kGameFlags = 0x747A24u;   // gameWork.flags
        constexpr uint32_t kFreeze = 0x747A84u;      // D_00747A84 (bit 29: the game is frozen)
        constexpr uint32_t kBars = 0x41E880u;        // D_0041E880[]: the scales of a row list's plates
        constexpr uint32_t kNoDraw = 0x08000000u;    // IDENT_FLAG_NO_DRAW

        // A cIDBaseEnt's offsets.
        constexpr uint32_t kEntFlags = 0x2Cu, kEntPosX = 0x38u, kEntPosY = 0x3Cu, kEntSclX = 0x40u, kEntSclY = 0x44u, kEntRot = 0x48u;
        constexpr uint32_t kEntSrc = 0x1Cu; // its source record

        // A per-frame step at this k (the toml's conditional patches changed the instruction words at 60; rate::perFrame).
        using rate::Per;
        using rate::perFrame;

        template <class Env>
        struct Screen : Handler<Env>
        {
            using H = Handler<Env>;
            using H::s, H::self, H::call, H::f0, H::env;

            Screen(Env &e, R5900Context *c, uint32_t frame) : H(e, c, frame) {}

            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return this->template field<T>(offset); } // of the screen
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return this->template mem<T>(address); } // anywhere
            uint32_t ptr(uint32_t offset) const { return this->template field<uint32_t>(offset); }   // an entry of the screen
            void setFlag(uint32_t entry, uint32_t mask) const
            {
                const uint32_t v = M<uint32_t>(entry + kEntFlags);
                M<uint32_t>(entry + kEntFlags) = v | mask;
            }
            void clearFlag(uint32_t entry, uint32_t mask) const
            {
                const uint32_t v = M<uint32_t>(entry + kEntFlags);
                M<uint32_t>(entry + kEntFlags) = v & ~mask;
            }
            void addFloat(uint32_t address, float d) const // x += d
            {
                const float v = M<float>(address);
                M<float>(address) = fadd(v, d);
            }
            void subFloat(uint32_t address, float d) const // x -= d
            {
                const float v = M<float>(address);
                M<float>(address) = fsub(v, d);
            }
            void moveScreen(uint32_t ra) { call(kMove2, ra, {s()}); }
            void next16(uint32_t offset) const { F<uint16_t>(offset) += 1; }
        };

        // ---- the boss bar (cCockBossBar) ----
        // What the bar shows for each enemy: its plates' texture window and its level (+0xB8), 0 = left as it is.
        struct BarLook
        {
            uint32_t enemy;
            int32_t level;
            float x0, x1;       // the two plates' left and right
            float top0, bottom0; // the front plate's rows
            float top1, bottom1; // the back plate's rows
        };
        constexpr BarLook kBarLooks[] = {
            {0x250u, 1, 0.155f, 0.1715f, 0.5f, 0.5625f, 0.625f, 0.6875f},    {0x251u, 1, 0.155f, 0.1715f, 0.5f, 0.5625f, 0.625f, 0.6875f},
            {0x260u, 9, 0.155f, 0.1715f, 0.758f, 0.8125f, 0.875f, 0.9375f},  {0x252u, 4, 0.28f, 0.3005f, 0.5f, 0.5625f, 0.625f, 0.6875f},
            {0x264u, 10, 0.155f, 0.1715f, 0.758f, 0.8125f, 0.875f, 0.9375f}, {0x265u, 6, 0.155f, 0.1715f, 0.758f, 0.8125f, 0.875f, 0.9375f},
            {0x256u, 0, 0.405f, 0.4305f, 0.5f, 0.5625f, 0.625f, 0.6875f},    {0x27Eu, 11, 0.28f, 0.3005f, 0.758f, 0.8125f, 0.875f, 0.9375f},
        };

        template <class Env>
        struct BossBar : Screen<Env>
        {
            using S = Screen<Env>;
            using S::ptr, S::self, S::call, S::s;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return S::template M<T>(address); }

            // The bar's plates take their look from the enemy once.
            void lookOf(uint32_t enemy)
            {
                const uint32_t kind = M<uint32_t>(enemy + 0x564u);
                for (const BarLook &l : kBarLooks)
                {
                    if (l.enemy != kind)
                        continue;
                    if (l.enemy == 0x256u)
                    {
                        if (F<int32_t>(0xB8u) != 8)
                            F<int32_t>(0xB8u) = 5;
                    }
                    else
                        F<int32_t>(0xB8u) = l.level;
                    const uint32_t a = ptr(0xBCu), b = ptr(0xC0u);
                    M<float>(a + 0x70u) = l.x0;
                    M<float>(a + 0x74u) = l.top0;
                    M<float>(a + 0x78u) = l.x1;
                    M<float>(a + 0x7Cu) = l.bottom0;
                    M<float>(b + 0x70u) = l.x0;
                    M<float>(b + 0x74u) = l.top1;
                    M<float>(b + 0x78u) = l.x1;
                    M<float>(b + 0x7Cu) = l.bottom1;
                    return;
                }
            }
            void run()
            {
                if (F<int32_t>(0x94u) == 0)
                    return;
                const uint32_t enemy = ptr(0x9Cu);
                if (enemy == 0u)
                    return;
                if (((M<uint32_t>(kGameFlags) >> 3) & 1u) != 0u)
                    return;
                if (M<int32_t>(kGameFlags + 8u) < 0)
                    return;
                const int16_t health = M<int16_t>(enemy + 0x548u);
                if (health == 0)
                    return;
                if ((M<uint32_t>(kFreeze) & 0x20000000u) != 0u)
                {
                    const uint32_t flags = F<uint32_t>(0xA0u);
                    F<uint32_t>(0xA0u) = flags & 0xBFFFFFFFu;
                    return;
                }
                if ((F<uint32_t>(0xA0u) & 0x40000000u) == 0u)
                {
                    const float hp = FPU_CVT_S_W(static_cast<int32_t>(M<int16_t>(enemy + 0x54Au)));
                    const float ratio = FPU_DIV_S(hp, FPU_CVT_S_W(static_cast<int32_t>(health)));
                    F<float>(0xB0u) = ratio;
                    F<float>(0xACu) = ratio;
                    lookOf(enemy);
                    const uint32_t flags = F<uint32_t>(0xA0u);
                    F<uint32_t>(0xA0u) = flags | 0x40000000u;
                    F<uint16_t>(0xB4u) = uint16_t{0};
                }
                const uint32_t who = ptr(0x9Cu);
                const float shown = F<float>(0xACu);
                const int16_t most = M<int16_t>(who + 0x548u), now = M<int16_t>(who + 0x54Au);
                const float hp = FPU_CVT_S_W(static_cast<int32_t>(now));
                const float r = FPU_DIV_S(hp, FPU_CVT_S_W(static_cast<int32_t>(most)));
                if (!feq(shown, r))
                    F<uint16_t>(0xB4u) = uint16_t{0x28};
                M<float>(ptr(0xBCu) + 0x40u) = r;
                const uint16_t wait = F<uint16_t>(0xB4u);
                const uint16_t waitLeft = this->held() ? wait : static_cast<uint16_t>(wait - 1u); // [fr]
                if (wait == 0u)
                {
                    const uint32_t back = ptr(0xC0u);
                    const float lag = F<float>(0xA8u);
                    M<float>(back + 0x40u) = lag;
                    const float lag2 = F<float>(0xA8u);
                    const float pull = perFrame(0x3D8F5C29u, 0x3D11F5EDu, Per::Pull); // [fr] the lag eases 0.07 of the gap a frame
                    F<float>(0xA8u) = fsub(lag2, fmul(fsub(lag2, r), pull));
                }
                else
                    F<uint16_t>(0xB4u) = waitLeft;
                F<float>(0xACu) = r;
                // The two sliding pieces run in by 10 a frame to the end of their source.
                const float slide = perFrame(0x41200000u, 0x40A00000u, Per::Div); // [fr]
                const uint32_t y = ptr(0xC8u);
                this->addFloat(y + kEntPosY, slide);
                const uint32_t y2 = ptr(0xC8u);
                const uint32_t ySrc = M<uint32_t>(y2 + kEntSrc);
                const float yEnd = M<float>(ySrc + 0xCu), yNow = M<float>(y2 + kEntPosY);
                if (fle(yEnd, yNow))
                    M<float>(y2 + kEntPosY) = yEnd;
                const uint32_t x = ptr(0xCCu);
                this->addFloat(x + kEntPosX, slide);
                const uint32_t x2 = ptr(0xCCu);
                const uint32_t xSrc = M<uint32_t>(x2 + kEntSrc);
                const float xEnd = M<float>(xSrc + 0x8u), xNow = M<float>(x2 + kEntPosX);
                if (fle(xEnd, xNow))
                    M<float>(x2 + kEntPosX) = xEnd;
                if ((F<uint32_t>(0xA0u) & 0x20000000u) == 0u)
                {
                    M<float>(ptr(0xC8u) + kEntPosY) = -100.0f;
                    M<float>(ptr(0xCCu) + kEntPosX) = -100.0f;
                }
                const uint32_t kind = M<uint32_t>(ptr(0x9Cu) + 0x564u) - 0x250u;
                if (kind < 0x16u)
                    byEnemy(kind + 0x250u, r);
                const uint32_t bar = ptr(0xC4u);
                M<uint8_t>(bar + 0x8Bu) = static_cast<uint8_t>(F<uint8_t>(0xB8u) - 1u);
                call(kMove2, 0x13CF10u, {s()});
            }
            // What the enemy's own bar does besides: the level it shows, a fade of the back plate.
            void byEnemy(uint32_t kind, float r)
            {
                if (kind == 0x251u)
                {
                    const uint16_t h = F<uint16_t>(0xB4u);
                    F<int32_t>(0xB8u) = 1;
                    if (h % 3u != 0u)
                        F<int32_t>(0xB8u) = 3;
                    else if (flt(r, 0.5f))
                        F<int32_t>(0xB8u) = 3;
                }
                else if (kind == 0x260u || kind == 0x264u || kind == 0x265u)
                {
                    if (F<uint16_t>(0xB4u) == 0x27u)
                        F<float>(0xB0u) = F<float>(0xA8u);
                    const float lag = F<float>(0xA8u), low = F<float>(0xACu), high = F<float>(0xB0u);
                    const float x = fsub(lag, low), y = fsub(high, low);
                    const uint32_t back = ptr(0xC0u);
                    M<uint8_t>(back + 0x4Fu) = static_cast<uint8_t>(FPU_CVT_W_S(fmul(FPU_DIV_S(x, y), 128.0f)));
                }
            }
        };

        template <class Env>
        bool bossBar(Env &env, R5900Context *ctx)
        {
            BossBar<Env> h(env, ctx, 0x10u);
            if (!h.enter(0xD0u, 0x10u))
                return false;
            h.run();
            return h.leave();
        }

        // ---- IconScreen_stepGrow (0013d698.c): the icon grows and spins in, then the three plates show ----
        template <class Env>
        struct IconGrow : Screen<Env>
        {
            using S = Screen<Env>;
            using S::ptr, S::self, S::call, S::s;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return S::template M<T>(address); }

            void run()
            {
                const float grow = perFrame(0x3CF5C28Fu, 0x3C75C28Fu, Per::Div); // [fr] 0.03 a 30 FPS frame
                const float spin = perFrame(0x3CA9930Cu, 0x3C29930Cu, Per::Div); // [fr] 0.0207
                const uint32_t main = ptr(0xA4u); // ent[4]
                this->addFloat(main + kEntSclX, grow);
                const uint32_t main2 = ptr(0xA4u);
                this->addFloat(main2 + 0x78u, spin);
                const uint32_t main3 = ptr(0xA4u);
                if (!fle(1.0f, M<float>(main3 + kEntSclX)))
                    return;
                const uint32_t src = M<uint32_t>(main3 + kEntSrc);
                const float sx = M<float>(src + 0x28u);
                M<float>(main3 + kEntSclX) = sx;
                const uint32_t main4 = ptr(0xA4u);
                const uint32_t src2 = M<uint32_t>(main4 + kEntSrc);
                const float rot = M<float>(src2 + 0x48u);
                M<float>(main4 + 0x78u) = rot;
                F<uint8_t>(0x1Cu) = uint8_t{1}; // playing
                const uint32_t order[3] = {0xB0u, 0x98u, 0x9Cu}; // ent[7], ent[2], ent[3]
                const uint32_t ras[3] = {0x13D748u, 0x13D768u, 0x13D788u};
                for (uint32_t i = 0; i < 3u; ++i)
                {
                    const uint32_t e = ptr(order[i]);
                    this->clearFlag(e, kNoDraw);
                    const uint32_t e2 = ptr(order[i]);
                    call(kShowAnim, ras[i], {s(), word(e2), word(0u)});
                }
                this->next16(0x92u); // step
                this->moveScreen(0x13D79Cu);
            }
        };

        template <class Env>
        bool iconGrow(Env &env, R5900Context *ctx)
        {
            IconGrow<Env> h(env, ctx, 0x30u);
            if (!h.enter(0xB4u, 0x30u))
                return false;
            h.run();
            return h.leave();
        }

        // ---- func_0013E260 (0013e260.c): draw the eight marker slots; a slot of the life id and up is freed after ----
        template <class Env>
        struct Markers : Screen<Env>
        {
            using S = Screen<Env>;
            using S::self, S::call;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }

            void run()
            {
                const int32_t life = rate::frames(0x24); // [fr] MARKER_LIFE: 0x24 frames, (0x24 - 1) k + 1 updates (0x47 at 60)
                for (uint32_t i = 0; i < 8u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    if (F<int8_t>(0x33Cu + i) == int8_t{-1})
                        continue;
                    call(kTrans, 0x13E2B0u, {word(self + 0x90u + i * 0x50u)});
                    if (!(F<int8_t>(0x33Cu + i) < life))
                        F<int8_t>(0x33Cu + i) = int8_t{-1};
                }
            }
        };

        template <class Env>
        bool markers(Env &env, R5900Context *ctx)
        {
            Markers<Env> h(env, ctx, 0x70u);
            if (!h.enter(0x344u, 0x70u))
                return false;
            h.run();
            return h.leave();
        }

        // ---- func_0013EE58 (0013ee58.c): two scrolling texture windows, a fade and a slide, a message ----
        template <class Env>
        struct UvScroll : Screen<Env>
        {
            using S = Screen<Env>;
            using S::ptr, S::self, S::call, S::s;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return S::template M<T>(address); }

            void run()
            {
                uint32_t w[4];
                static constexpr uint32_t kRa[4] = {0x13EE74u, 0x13EE84u, 0x13EE94u, 0x13EEA4u};
                for (uint32_t n = 0; n < 4u; ++n)
                    w[n] = call(kGetWork, kRa[n], {s(), word(n)});
                const float step = perFrame(0x3CF5C28Fu, 0x3C75C28Fu, Per::Div); // [fr] 0.03 a 30 FPS frame
                for (uint32_t i = 0; i < 2u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    const uint32_t x = 0x90u + 16u * i, y = x + 4u; // the channel's x, y; then z, w
                    this->addFloat(self + y, step);
                    this->addFloat(self + x, step);
                    if (fle(2.0f, F<float>(y)))
                    {
                        F<uint32_t>(y) = 0u;
                        F<uint32_t>(0xB8u) = 0u; // fade
                        F<uint32_t>(0xB0u) = 0u; // slide
                    }
                    if (fle(3.0f, F<float>(x)))
                        F<float>(x) = 1.0f;
                    const float cx = F<float>(x);
                    M<float>(w[i] + 0x70u) = cx;
                    const float cy = F<float>(y);
                    M<float>(w[i] + 0x78u) = cy;
                    const float cz = F<float>(x + 8u);
                    M<float>(w[i] + 0x74u) = cz;
                    const float cw = F<float>(x + 12u);
                    M<float>(w[i] + 0x7Cu) = cw;
                }
                const float f = F<float>(0x94u);
                if (flt(f, 1.0f))
                    F<float>(0xB8u) = fmul(f, 256.0f);
                else if (flt(1.0f, f))
                    F<float>(0xB0u) = fmul(fsub(f, 1.0f), 256.0f);
                const float slide = F<float>(0xB0u), base = F<float>(0xB4u);
                M<float>(w[2] + kEntPosX) = fadd(base, slide);
                const float fade = F<float>(0xB8u);
                M<float>(w[2] + 0x68u) = fade;
                if (F<int16_t>(0xBEu) != int16_t{-1})
                {
                    this->clearFlag(w[3], kNoDraw);
                    const uint16_t msg = F<uint16_t>(0xBEu);
                    M<uint16_t>(w[3] + 0x90u) = msg;
                }
                else
                {
                    this->setFlag(w[3], kNoDraw);
                    M<uint16_t>(w[3] + 0x90u) = uint16_t{0xFFFFu};
                }
                this->moveScreen(0x13F058u);
            }
        };

        template <class Env>
        bool uvScroll(Env &env, R5900Context *ctx)
        {
            UvScroll<Env> h(env, ctx, 0x40u);
            if (!h.enter(0xC0u, 0x40u))
                return false;
            h.run();
            return h.leave();
        }

        // ---- the row lists (cIDBaseScreen): five rows of two entries, four label entries ----
        constexpr uint32_t kRowStep = 0x420u, kRowCur = 0x422u, kRowScale = 0x338u, kRowPhase = 0x41Eu;
        constexpr uint32_t kRowList = 0x3B2u, kRowTex = 0x2A8u, kRowAttr = 0x3FAu, kRowCol0 = 0x364u, kRowCol1 = 0x368u;
        constexpr uint32_t kRowLook = 0x41E840u; // D_0041E840[0]: four floats the plates' texture window takes
        constexpr uint32_t kRowsEnd = 0x424u;

        template <class Env>
        struct Rows : Screen<Env>
        {
            using S = Screen<Env>;
            using S::ptr, S::self, S::call, S::s;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return S::template M<T>(address); }

            // tbl[row][part]: the entry pointers sit 20 bytes a row from +0x94
            static constexpr uint32_t tbl(uint32_t row, uint32_t part) { return 0x94u + 20u * row + 4u * part; }
            float bar(uint32_t row) const { return M<float>(kBars + 4u * row); } // D_0041E880[row]
            void stepUp(uint32_t from) const { F<uint16_t>(kRowStep) = static_cast<uint16_t>(from + 1u); }
        };

        // func_00145460: opening. step 0 grows the labels, 1 fills the rows, 2 grows the plates, 3 ends it.
        template <class Env>
        struct RowsOpen : Rows<Env>
        {
            using R = Rows<Env>;
            using R::ptr, R::self, R::call, R::s, R::tbl, R::bar;
            using R::R;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return R::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return R::template M<T>(address); }

            void run()
            {
                const int16_t step = F<int16_t>(kRowStep);
                const uint16_t stepRaw = F<uint16_t>(kRowStep);
                const uint16_t cur = F<uint16_t>(kRowCur);
                if (step == 1)
                    fill(stepRaw, cur);
                else if (step == 0)
                    grow();
                else if (step == 2)
                    plates();
                else if (step == 3)
                    finish();
            }
            void grow()
            {
                const float third = perFrame(0x40400000u, 0x40C00000u, Per::Mul); // [fr] a third (a sixth) of the size a frame
                const float eps = bitsToFloat(0x3A83126Fu);
                for (uint32_t i = 0; i < 4u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    const float want = bar(i);
                    const float d = FPU_DIV_S(want, third);
                    const float lim = fsub(want, eps);
                    const uint32_t e1 = ptr(tbl(i, 0));
                    const float x = M<float>(e1 + kEntSclX);
                    M<float>(e1 + kEntSclX) = fadd(x, d);
                    const uint32_t e2 = ptr(tbl(i, 0));
                    const float y = M<float>(e2 + kEntSclY);
                    M<float>(e2 + kEntSclY) = fadd(y, d);
                    const uint32_t e3 = ptr(tbl(i, 0));
                    if (!flt(lim, M<float>(e3 + kEntSclX)))
                        continue;
                    M<float>(e3 + kEntSclX) = want;
                    const uint32_t e4 = ptr(tbl(i, 0));
                    M<float>(e4 + kEntSclY) = want;
                    if (F<int16_t>(kRowStep) == int16_t{0})
                        this->stepUp(F<uint16_t>(kRowStep));
                }
            }
            void fill(uint16_t stepRaw, uint16_t cur)
            {
                this->stepUp(stepRaw);
                F<float>(kRowScale) = 1.0f;
                const float look0 = M<float>(kRowLook);
                uint32_t n = cur;
                for (uint32_t i = 0; i < 5u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    const uint32_t e1 = ptr(tbl(i, 1));
                    this->clearFlag(e1, kNoDraw);
                    const uint32_t tex = F<uint32_t>(kRowTex + 4u * n);
                    const uint32_t e2 = ptr(tbl(i, 1));
                    M<uint32_t>(e2 + 0x24u) = tex;
                    const uint8_t attr = F<uint8_t>(kRowAttr + n);
                    const uint32_t e3 = ptr(tbl(i, 1));
                    const uint32_t col = M<uint32_t>(e3 + 0x4Cu);
                    M<uint32_t>(e3 + 0x4Cu) = (col & 0xFF000000u) | ((attr & 1u) != 0u ? 0x303030u : 0x808080u); // dim / normal
                    const float look1 = M<float>(kRowLook + 4u), look2 = M<float>(kRowLook + 8u), look3 = M<float>(kRowLook + 12u);
                    const float want = bar(i);
                    const uint32_t e4 = ptr(tbl(i, 1));
                    M<float>(e4 + 0x70u) = look0;
                    const uint32_t e5 = ptr(tbl(i, 1));
                    M<float>(e5 + 0x74u) = look1;
                    const uint32_t e6 = ptr(tbl(i, 1));
                    M<float>(e6 + 0x78u) = look2;
                    const uint32_t e7 = ptr(tbl(i, 1));
                    M<float>(e7 + 0x7Cu) = look3;
                    const uint32_t l0 = ptr(tbl(i, 0));
                    M<float>(l0 + kEntSclX) = want;
                    const uint32_t l1 = ptr(tbl(i, 0));
                    M<float>(l1 + kEntSclY) = want;
                    const uint32_t next = (n + 1u) & 0xFFFFu;
                    n = static_cast<int32_t>(next) < static_cast<int32_t>(F<int16_t>(kRowList)) ? next : 0u;
                }
                for (uint32_t i = 0; i < 5u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    call(kMove2, 0x1456CCu, {word(self + 0x100u + 0x50u * i)});
                }
            }
            void plates()
            {
                const float rate = perFrame(0x3E99999Au, 0x3F0C378Cu, Per::Root); // [fr] the rest of the size a frame (0.3, 0.3 ^ 0.5)
                const float scale = F<float>(kRowScale);
                F<float>(kRowScale) = fmul(scale, rate);
                for (uint32_t i = 0; i < 5u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    const float s1 = F<float>(kRowScale);
                    const uint32_t e1 = ptr(tbl(i, 1));
                    M<float>(e1 + kEntSclY) = fsub(1.0f, s1);
                    const float s2 = F<float>(kRowScale);
                    const uint32_t e2 = ptr(tbl(i, 1));
                    M<float>(e2 + kEntSclX) = fsub(1.0f, s2);
                }
                if (flt(F<float>(kRowScale), bitsToFloat(0x3C23D70Au)))
                    this->stepUp(F<uint16_t>(kRowStep));
            }
            void finish()
            {
                for (uint32_t i = 0; i < 5u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    const float want = bar(i);
                    const uint32_t e1 = ptr(tbl(i, 1));
                    M<float>(e1 + kEntSclY) = 1.0f;
                    const uint32_t e2 = ptr(tbl(i, 1));
                    M<float>(e2 + kEntSclX) = 1.0f;
                    const uint32_t l0 = ptr(tbl(i, 0));
                    M<float>(l0 + kEntSclX) = want;
                    const uint32_t l1 = ptr(tbl(i, 0));
                    M<float>(l1 + kEntSclY) = want;
                }
                F<uint16_t>(kRowPhase) = static_cast<uint16_t>(F<uint16_t>(kRowPhase) + 1u);
            }
        };

        template <class Env>
        bool rowsOpen(Env &env, R5900Context *ctx)
        {
            RowsOpen<Env> h(env, ctx, 0x50u);
            if (!h.enter(kRowsEnd, 0x50u))
                return false;
            h.run();
            return h.leave();
        }

        // The two ends below are leaves (no calls, sp isn't moved).
        template <class Env>
        struct RowsLeaf : Rows<Env>
        {
            using R = Rows<Env>;
            using R::ptr, R::self, R::tbl, R::bar;
            using R::R;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return R::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return R::template M<T>(address); }
        };

        // func_00145FC8: the pop-in. The scale shrinks every update; step 1 fades colour 0 in on the parts, 2 colour 1 on one
        // part, 3 stops.
        template <class Env>
        struct RowsPop : RowsLeaf<Env>
        {
            using L = RowsLeaf<Env>;
            using L::ptr, L::self, L::tbl, L::bar;
            using L::L;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return L::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return L::template M<T>(address); }

            void run()
            {
                const float keep = perFrame(0x3F333333u, 0x3F562F5Au, Per::Root); // [fr] 0.7 (0.7 ^ 0.5) a frame
                const float scale = F<float>(kRowScale);
                const int16_t step = F<int16_t>(kRowStep);
                const uint16_t stepRaw = F<uint16_t>(kRowStep);
                F<float>(kRowScale) = fmul(scale, keep);
                if (step == 0)
                {
                    this->stepUp(stepRaw);
                    fadeIn();
                }
                else if (step == 1)
                    fadeIn();
                else if (step == 2)
                    fadeSecond(stepRaw);
                else if (step == 3)
                {
                    const uint32_t flags = F<uint32_t>(0x90u);
                    F<uint32_t>(0x90u) = (flags & 0xBFFFFFFFu) & 0xDFFFFFFFu;
                    F<uint16_t>(kRowStep) = uint16_t{0};
                    F<uint16_t>(kRowPhase) = uint16_t{0};
                }
            }
            // [fr] The alpha byte's step a 30 FPS frame (-0x20 or -0x10 in the colour's top byte, to 0 exactly): each update's
            // part of it (k = 2: half; k = 3: 11 / 11 / 10, 6 / 5 / 5).
            uint32_t alphaStep(int32_t frame) const
            {
                const int32_t part = rate::k() == 1u ? frame : rate::splitPart(frame, subStep(this->env));
                return static_cast<uint32_t>(-part) << 24;
            }
            void fadeIn()
            {
                const uint32_t add = alphaStep(0x20); // [fr] the colour's step
                const uint32_t col = F<uint32_t>(kRowCol0) + add;
                F<uint32_t>(kRowCol0) = col;
                if (col == 0x808080u)
                {
                    const uint16_t step = F<uint16_t>(kRowStep);
                    F<float>(kRowScale) = 1.0f;
                    this->stepUp(step);
                }
                for (uint32_t i = 0; i < 5u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    const float s1 = F<float>(kRowScale);
                    const float want = bar(i);
                    const uint32_t e1 = ptr(tbl(i, 2));
                    M<float>(e1 + kEntSclX) = fmul(want, fadd(fsub(1.0f, s1), 1.0f));
                    const float s2 = F<float>(kRowScale);
                    const uint32_t e2 = ptr(tbl(i, 2));
                    M<float>(e2 + kEntSclY) = fmul(want, s2);
                    if (i != 1u)
                    {
                        const uint32_t e3 = ptr(tbl(i, 0));
                        const uint32_t c = F<uint32_t>(kRowCol0);
                        M<uint32_t>(e3 + 0x4Cu) = c;
                    }
                }
                const uint32_t c = F<uint32_t>(kRowCol0);
                const uint32_t e4 = ptr(0xB0u);
                M<uint32_t>(e4 + 0x4Cu) = c;
            }
            void fadeSecond(uint16_t stepRaw)
            {
                const uint32_t add = alphaStep(0x10); // [fr]
                const uint32_t col = F<uint32_t>(kRowCol1) + add;
                F<uint32_t>(kRowCol1) = col;
                if (col == 0x808080u)
                    this->stepUp(stepRaw);
                const uint32_t e1 = ptr(0xB4u);
                const uint32_t c = F<uint32_t>(kRowCol1);
                M<uint32_t>(e1 + 0x4Cu) = c;
                const float want = bar(1u);
                const float s1 = F<float>(kRowScale);
                const uint32_t e2 = ptr(0xB4u);
                M<float>(e2 + kEntSclX) = fmul(want, fadd(fsub(1.0f, s1), 1.0f));
                const float s2 = F<float>(kRowScale);
                const uint32_t e3 = ptr(0xB4u);
                M<float>(e3 + kEntSclY) = fmul(want, s2);
            }
        };

        // func_00146190: the close. Step 0 sets the scale to 1, 1 shrinks the plates, 2 shrinks the labels and ends it.
        template <class Env>
        struct RowsClose : RowsLeaf<Env>
        {
            using L = RowsLeaf<Env>;
            using L::ptr, L::self, L::tbl, L::bar;
            using L::L;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return L::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return L::template M<T>(address); }

            void run()
            {
                const int16_t step = F<int16_t>(kRowStep);
                const uint16_t stepRaw = F<uint16_t>(kRowStep);
                if (step == 0)
                {
                    this->stepUp(stepRaw);
                    F<float>(kRowScale) = 1.0f;
                }
                else if (step == 1)
                    plates();
                else if (step == 2)
                    labels();
            }
            void plates()
            {
                const float rate = perFrame(0x3E99999Au, 0x3F0C378Cu, Per::Root); // [fr] 0.3 (0.3 ^ 0.5) a frame
                const float scale = F<float>(kRowScale);
                F<float>(kRowScale) = fmul(scale, rate);
                for (uint32_t i = 0; i < 5u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    const float s1 = F<float>(kRowScale);
                    const uint32_t e1 = ptr(tbl(i, 1));
                    M<float>(e1 + kEntSclY) = s1;
                    const uint32_t e2 = ptr(tbl(i, 1));
                    const float s2 = F<float>(kRowScale);
                    M<float>(e2 + kEntSclX) = s2;
                }
                if (flt(F<float>(kRowScale), bitsToFloat(0x3C23D70Au)))
                    this->stepUp(F<uint16_t>(kRowStep));
            }
            void labels()
            {
                const float third = perFrame(0x40400000u, 0x40C00000u, Per::Mul); // [fr] a third (a sixth) of the size a frame
                const float eps = bitsToFloat(0x3A83126Fu);
                for (uint32_t i = 0; i < 4u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    const float d = FPU_DIV_S(bar(i), third);
                    const uint32_t e1 = ptr(tbl(i, 0));
                    const float x = M<float>(e1 + kEntSclX);
                    M<float>(e1 + kEntSclX) = fsub(x, d);
                    const uint32_t e2 = ptr(tbl(i, 0));
                    const float y = M<float>(e2 + kEntSclY);
                    M<float>(e2 + kEntSclY) = fsub(y, d);
                    const uint32_t e3 = ptr(tbl(i, 0));
                    if (flt(M<float>(e3 + kEntSclX), eps))
                    {
                        const uint32_t flags = F<uint32_t>(0x90u);
                        F<uint16_t>(kRowStep) = uint16_t{0};
                        F<uint16_t>(kRowPhase) = uint16_t{0};
                        F<uint32_t>(0x90u) = (flags & 0xBFFFFFFFu) & 0xDFFFFFFFu;
                    }
                }
            }
        };

        template <class Env, class Leaf>
        bool rowsLeaf(Env &env, R5900Context *ctx)
        {
            Leaf h(env, ctx, 0u);
            if (!recordAt(h.self, kRowsEnd, h.at))
                return false;
            h.run();
            return returnToCaller(ctx);
        }

        // ---- func_00146A18 (00146a18.c): the banner (cCockScroll): a plate drops in, a label grows, the message shows for 90
        // updates, the label shrinks, the plate leaves, the queues move up one ----
        constexpr uint32_t kBannerState = 0x79u;                    // 0 wait, 1 drop, 2 grow, 3 show, 4 shrink, 5 leave, 6 pop
        constexpr uint32_t kBannerWork = 0x90u;                     // work[4]: entries of the screen
        constexpr uint32_t kBannerMsgs = 0xF0u, kBannerKinds = 0xF8u; // u16 queues
        constexpr uint32_t kBannerCount = 0x100u, kBannerTimer = 0x102u, kBannerFlags = 0x104u;
        constexpr uint32_t kBannerPart2 = 0xA0u;                    // the second screen (kind 1 messages)
        constexpr uint32_t kMessageState = 0x3C23A4u;               // D_003C23A4: a pointer; +0xBEE holds the message shown

        template <class Env>
        struct Banner : Screen<Env>
        {
            using S = Screen<Env>;
            using S::ptr, S::self, S::call, S::s;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return S::template M<T>(address); }

            uint32_t work(uint32_t i) const { return ptr(kBannerWork + 4u * i); }
            void nextState() const { F<uint8_t>(kBannerState) = static_cast<uint8_t>(F<uint8_t>(kBannerState) + 1u); }
            void fetch(uint32_t screen, uint32_t ra)
            {
                for (uint32_t i = 0; i < 4u; ++i)
                {
                    if (i != 0u)
                        backEdge(this->env);
                    const uint32_t entry = call(kGetWork, ra, {word(screen), word(i)});
                    F<uint32_t>(kBannerWork + 4u * i) = entry;
                }
            }

            void run()
            {
                const int8_t state = F<int8_t>(kBannerState);
                if (state != 0 && state != 6)
                {
                    if (F<uint16_t>(kBannerKinds) == 0u)
                        fetch(self, 0x146A68u);
                    else
                        fetch(self + kBannerPart2, 0x146AA8u);
                }
                const uint8_t bits = F<uint8_t>(kBannerFlags);
                const float low = (bits & 1u) != 0u ? 50.0f : 0.0f;
                F<uint8_t>(kBannerFlags) = static_cast<uint8_t>(bits & 0xFEu);
                switch (static_cast<uint32_t>(static_cast<int32_t>(F<int8_t>(kBannerState))))
                {
                case 0u:
                    if (F<int16_t>(kBannerCount) != int16_t{0})
                        nextState();
                    break;
                case 1u:
                    drop(low);
                    break;
                case 2u:
                    grow();
                    break;
                case 3u:
                    show();
                    break;
                case 4u:
                    shrink();
                    break;
                case 5u:
                    slideOut();
                    break;
                case 6u:
                    pop();
                    break;
                default:
                    break;
                }
                finish();
            }
            // The plate falls to its place, spinning (3 pi times the share of the way it has done).
            void drop(float low)
            {
                const float step = perFrame(0x41200000u, 0x40A00000u, Per::Div); // [fr] 10 a 30 FPS frame
                const uint32_t w1 = work(0);
                const float y = M<float>(w1 + kEntPosY);
                M<float>(w1 + kEntPosY) = fadd(y, step);
                const uint32_t w2 = work(0);
                const uint32_t src = M<uint32_t>(w2 + kEntSrc);
                const float now = M<float>(w2 + kEntPosY), home = M<float>(src + 0xCu);
                const float span = fsub(home, -50.0f);
                const float left = fsub(home, now);
                const float share = fsub(1.0f, FPU_DIV_S(left, span));
                M<float>(w2 + kEntRot) = fmul(share, bitsToFloat(0x4116CBE2u));
                const uint32_t w3 = work(0);
                const uint32_t src3 = M<uint32_t>(w3 + kEntSrc);
                const float now3 = M<float>(w3 + kEntPosY), home3 = M<float>(src3 + 0xCu);
                if (!flt(fadd(home3, low), now3))
                    return;
                M<uint32_t>(w3 + kEntRot) = 0u;
                const uint32_t w4 = work(0);
                const uint32_t src4 = M<uint32_t>(w4 + kEntSrc);
                const float home4 = M<float>(src4 + 0xCu);
                M<float>(w4 + kEntPosY) = fadd(home4, low);
                nextState();
            }
            void grow()
            {
                const float step = perFrame(0x3E99999Au, 0x3E19999Au, Per::Div); // [fr] 0.3 a 30 FPS frame
                const uint32_t w1 = work(1);
                const float x = M<float>(w1 + kEntSclX);
                M<float>(w1 + kEntSclX) = fadd(x, step);
                const uint32_t w2 = work(1);
                this->clearFlag(w2, kNoDraw);
                const uint32_t w3 = work(1);
                const float full = bitsToFloat(0x3FA66666u);
                if (!flt(full, M<float>(w3 + kEntSclX)))
                    return;
                M<float>(w3 + kEntSclX) = full;
                F<uint16_t>(kBannerTimer) = uint16_t{0x5A};
                nextState();
            }
            void show()
            {
                const uint16_t msg = F<uint16_t>(kBannerMsgs);
                const uint32_t state = M<uint32_t>(kMessageState);
                M<uint16_t>(state + 0xBEEu) = msg;
                const uint32_t w1 = work(2);
                M<uint16_t>(w1 + 0x90u) = uint16_t{0x30F0};
                const uint32_t w2 = work(2);
                this->clearFlag(w2, kNoDraw);
                this->countDown(F<int16_t>(kBannerTimer)); // [fr] the 90 counts a 30 FPS frame's
                if (F<int16_t>(kBannerTimer) >= int16_t{0})
                    return;
                const uint32_t w3 = work(2);
                this->setFlag(w3, kNoDraw);
                nextState();
            }
            void shrink()
            {
                const float step = perFrame(0x3E99999Au, 0x3E19999Au, Per::Div); // [fr]
                const uint32_t w1 = work(1);
                const float x = M<float>(w1 + kEntSclX);
                M<float>(w1 + kEntSclX) = fsub(x, step);
                const uint32_t w2 = work(1);
                if (!flt(M<float>(w2 + kEntSclX), 0.0f))
                    return;
                this->setFlag(w2, kNoDraw);
                const uint32_t w3 = work(1);
                M<float>(w3 + kEntSclX) = 0.0f;
                nextState();
            }
            void slideOut()
            {
                const float step = perFrame(0x41200000u, 0x40A00000u, Per::Div); // [fr]
                const uint32_t w1 = work(0);
                const float x = M<float>(w1 + kEntPosX);
                M<float>(w1 + kEntPosX) = fsub(x, step);
                const uint32_t w2 = work(0);
                if (!flt(M<float>(w2 + kEntPosX), -50.0f))
                    return;
                M<float>(w2 + kEntPosY) = -50.0f;
                nextState();
            }
            // The queues move up one; the screens start over.
            void pop()
            {
                const int32_t more = static_cast<int32_t>(F<int16_t>(kBannerCount)) - 1;
                if (more != 0)
                {
                    uint64_t j = 0;
                    for (;;)
                    {
                        const uint16_t m = F<uint16_t>(kBannerMsgs + 2u * static_cast<uint32_t>(j) + 2u);
                        F<uint16_t>(kBannerMsgs + 2u * static_cast<uint32_t>(j)) = m;
                        ++j;
                        const uint16_t k = F<uint16_t>(kBannerKinds + 2u * static_cast<uint32_t>(j - 1u) + 2u);
                        F<uint16_t>(kBannerKinds + 2u * static_cast<uint32_t>(j - 1u)) = k;
                        const uint64_t limit = static_cast<uint64_t>(static_cast<int64_t>(F<int16_t>(kBannerCount)) - 1);
                        if (!(j < limit))
                            break;
                        backEdge(this->env);
                    }
                }
                const uint32_t last = static_cast<uint32_t>(static_cast<int32_t>(F<int16_t>(kBannerCount)) - 1);
                F<uint16_t>(kBannerMsgs + 2u * last) = uint16_t{0};
                const uint32_t last2 = static_cast<uint32_t>(static_cast<int32_t>(F<int16_t>(kBannerCount)) - 1);
                F<uint16_t>(kBannerKinds + 2u * last2) = uint16_t{0};
                const uint16_t count = F<uint16_t>(kBannerCount);
                F<uint16_t>(kBannerCount) = static_cast<uint16_t>(count - 1u);
                call(kBannerReset, 0x146DB8u, {s()});
                F<uint8_t>(kBannerState) = uint8_t{0};
            }
            void finish()
            {
                const int8_t state = F<int8_t>(kBannerState);
                if (state == 0 || state == 6)
                    return;
                const uint16_t kind = F<uint16_t>(kBannerKinds);
                const uint32_t w = work(3);
                if (kind == 0u)
                {
                    M<uint16_t>(w + 0x90u) = uint16_t{0x30F1};
                    call(kMove2, 0x146DECu, {s()});
                }
                else
                {
                    M<uint16_t>(w + 0x90u) = uint16_t{0x30C5};
                    call(kMove2, 0x146E04u, {word(self + kBannerPart2)});
                }
            }
        };

        template <class Env>
        bool banner(Env &env, R5900Context *ctx)
        {
            Banner<Env> h(env, ctx, 0x50u);
            if (!h.enter(0x108u, 0x50u))
                return false;
            h.run();
            return h.leave();
        }

        // ---- func_001471F0 (001471f0.c): a notice's picture grows in, shows its message, shrinks out ----
        template <class Env>
        struct Notice : Screen<Env>
        {
            using S = Screen<Env>;
            using S::ptr, S::self, S::call, S::s;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return S::template M<T>(address); }

            void run()
            {
                if (F<uint32_t>(0xB0u) == 0u)
                    return;
                const int8_t step = static_cast<int8_t>(F<uint8_t>(0xB8u) - 1u);
                switch (step)
                {
                case 0:
                    call(kRestartAnim, 0x147248u, {s()});
                    F<uint8_t>(0x1Cu) = uint8_t{1};
                    F<uint8_t>(0xB8u) = uint8_t{2};
                    grow();
                    break;
                case 1:
                    grow();
                    break;
                case 2:
                    message();
                    break;
                case 3:
                    shrink();
                    break;
                case 4:
                    F<uint8_t>(0xB8u) = uint8_t{0};
                    F<uint16_t>(0xACu) = uint16_t{0xFFFF};
                    break;
                default:
                    break;
                }
                this->moveScreen(0x147450u);
            }
            void grow()
            {
                const float d = perFrame(0x3DCCCCCDu, 0x3D4CCCCDu, Per::Div); // [fr] 0.1 a 30 FPS frame
                const uint32_t p1 = ptr(0x90u);
                const float x = M<float>(p1 + kEntSclX);
                M<float>(p1 + kEntSclX) = fadd(x, d);
                const uint32_t p2 = ptr(0x90u);
                const float y = M<float>(p2 + kEntSclY);
                M<float>(p2 + kEntSclY) = fadd(y, d);
                const uint32_t p3 = ptr(0x90u);
                const uint32_t src = M<uint32_t>(p3 + kEntSrc);
                const float now = M<float>(p3 + kEntSclX);
                const float full = M<float>(src + 0x28u);
                if (!flt(full, now))
                    return;
                M<float>(p3 + kEntSclX) = full;
                const uint32_t p4 = ptr(0x90u);
                const uint32_t src2 = M<uint32_t>(p4 + kEntSrc);
                const float fullY = M<float>(src2 + 0x2Cu);
                M<float>(p4 + kEntSclY) = fullY;
                const uint32_t t1 = ptr(0x94u);
                const uint16_t msg = F<uint16_t>(0xACu);
                M<uint16_t>(t1 + 0x90u) = msg;
                const uint32_t t2 = ptr(0x98u);
                const uint16_t msg2 = F<uint16_t>(0xACu);
                M<uint16_t>(t2 + 0x90u) = msg2;
                F<uint8_t>(0xB8u) = uint8_t{3};
            }
            // The message (0x2000 + n) picks which two entries show it.
            void message()
            {
                const uint32_t a = ptr(0x94u);
                this->clearFlag(a, kNoDraw);
                const uint32_t b = ptr(0x98u);
                this->clearFlag(b, kNoDraw);
                const uint32_t n = static_cast<uint32_t>(F<uint16_t>(0xACu)) - 0x2000u;
                if (n >= 6u)
                    return;
                const uint16_t shown = static_cast<uint16_t>(0x2006u + n);
                const uint32_t e1 = ptr(0x9Cu);
                M<uint16_t>(e1 + 0x90u) = shown;
                const uint32_t e2 = ptr(0xA0u);
                M<uint16_t>(e2 + 0x90u) = shown;
                if (n == 0u)
                    this->clearFlag(ptr(0xA4u), kNoDraw);
                else if (n == 4u)
                    this->clearFlag(ptr(0xA8u), kNoDraw);
            }
            void shrink()
            {
                const float d = perFrame(0x3DCCCCCDu, 0x3D4CCCCDu, Per::Div); // [fr]
                const uint32_t a = ptr(0x94u);
                this->setFlag(a, kNoDraw);
                const uint32_t b = ptr(0x98u);
                this->setFlag(b, kNoDraw);
                const uint32_t p1 = ptr(0x90u);
                const float x = M<float>(p1 + kEntSclX);
                M<float>(p1 + kEntSclX) = fsub(x, d);
                const uint32_t p2 = ptr(0x90u);
                const float y = M<float>(p2 + kEntSclY);
                M<float>(p2 + kEntSclY) = fsub(y, d);
                const uint32_t p3 = ptr(0x90u);
                if (!flt(M<float>(p3 + kEntSclX), 0.0f))
                    return;
                M<float>(p3 + kEntSclX) = 0.0f;
                const uint32_t p4 = ptr(0x90u);
                M<float>(p4 + kEntSclY) = 0.0f;
                F<uint8_t>(0xB8u) = uint8_t{5};
            }
        };

        template <class Env>
        bool notice(Env &env, R5900Context *ctx)
        {
            Notice<Env> h(env, ctx, 0x20u);
            if (!h.enter(0xB9u, 0x20u))
                return false;
            h.run();
            return h.leave();
        }

        // ---- func_001680D8 (001680d8.c): the shop's panel fades in and out, and its cursor follows the choice ----
        constexpr uint32_t kShopGlobal = 0x3BD930u; // D_003BD930: a pointer; +0xEDD holds the choice shown (0 / 1)

        template <class Env>
        struct ShopPanel : Screen<Env>
        {
            using S = Screen<Env>;
            using S::ptr, S::self, S::call, S::s;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return S::template M<T>(address); }

            // The fade's step (16 a 30 FPS frame): the update's share of it.
            int32_t fade(int32_t whole) const
            {
                return rate::k() == 1u ? whole : rate::splitPart(whole, subStep(this->env)); // [fr] immSplit (k = 2: whole - whole / 2, whole / 2)
            }
            void run()
            {
                const int8_t state = F<int8_t>(0x5Au);
                if (state == 1)
                    F<uint8_t>(0x90u) = uint8_t{0x80};
                else if (state == 0)
                {
                    const int32_t v = static_cast<int32_t>(F<uint8_t>(0x90u)) + fade(0x10);
                    F<uint8_t>(0x90u) = static_cast<uint8_t>(v);
                    if ((static_cast<uint32_t>(v) & 0xFFu) > 0x80u)
                    {
                        F<uint8_t>(0x5Au) = uint8_t{1};
                        F<uint8_t>(0x90u) = uint8_t{0x80};
                    }
                }
                else if (state == 2)
                {
                    if (F<uint8_t>(0x64u) == uint8_t{1})
                    {
                        F<uint8_t>(0x90u) = uint8_t{0x80};
                        F<int32_t>(0x60u) = 0xA;
                        F<uint8_t>(0x5Au) = uint8_t{0};
                    }
                    const int32_t v = static_cast<int32_t>(F<uint8_t>(0x90u)) + fade(-0x10);
                    if (v < 0)
                    {
                        F<uint8_t>(0x90u) = uint8_t{0};
                        F<int32_t>(0x60u) = -1;
                        F<uint8_t>(0x5Au) = uint8_t{0};
                    }
                    else
                        F<uint8_t>(0x90u) = static_cast<uint8_t>(v);
                }
                const uint32_t frame = ptr(0x80u);
                const uint8_t alpha = F<uint8_t>(0x90u);
                M<uint8_t>(frame + 0x4Fu) = alpha;
                const int8_t choice = F<int8_t>(0x91u);
                if (choice == -1)
                {
                    this->clearFlag(ptr(0x84u), kNoDraw);
                    this->setFlag(ptr(0x88u), kNoDraw);
                    M<uint8_t>(M<uint32_t>(kShopGlobal) + 0xEDDu) = uint8_t{0};
                }
                else if (choice == 0 || choice == 1)
                {
                    this->setFlag(ptr(0x84u), kNoDraw);
                    this->clearFlag(ptr(0x88u), kNoDraw);
                    const uint32_t cursor = ptr(0x88u);
                    M<float>(cursor + kEntPosX) = choice == 0 ? -184.0f : 44.0f;
                    M<uint8_t>(M<uint32_t>(kShopGlobal) + 0xEDDu) = static_cast<uint8_t>(choice);
                }
                this->moveScreen(0x168298u);
            }
        };

        template <class Env>
        bool shopPanel(Env &env, R5900Context *ctx)
        {
            ShopPanel<Env> h(env, ctx, 0x10u);
            if (!h.enter(0x92u, 0x10u))
                return false;
            h.run();
            return h.leave();
        }

        // ---- func_00163598 (00163598.c): a choice row's three fades in, then unhides its marks and ends (a leaf) ----
        constexpr uint32_t kPointTable = 0x3BD880u; // D_003BD880[3]

        template <class Env>
        struct ChoiceRow : Screen<Env>
        {
            using S = Screen<Env>;
            using S::ptr, S::self;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return S::template M<T>(address); }

            void run()
            {
                const int8_t state = F<int8_t>(0x5Cu);
                if (state == 0)
                {
                    begin();
                    ramp(0x108u);
                }
                else if (state == 1)
                    ramp(0x108u);
                else if (state == 2)
                    ramp(0x118u);
                else if (state == 3)
                {
                    unhide();
                    finish();
                }
                else if (state == 4)
                    finish();
            }
            // Both points start at D_003BD880; the first then sits on the chosen mark's right edge, the second on its left.
            void begin()
            {
                const float d0 = M<float>(kPointTable);
                F<float>(0x100u) = d0;
                const float d1 = M<float>(kPointTable + 4u);
                F<float>(0x104u) = d1;
                const float d2 = M<float>(kPointTable + 8u);
                F<float>(0x108u) = d2;
                const float e0 = M<float>(kPointTable);
                F<float>(0x110u) = e0;
                const float e1 = M<float>(kPointTable + 4u);
                F<float>(0x114u) = e1;
                const float e2 = M<float>(kPointTable + 8u);
                F<float>(0x118u) = e2;
                const uint32_t slot = self + 0x80u + 4u * static_cast<uint32_t>(static_cast<int32_t>(F<int8_t>(0xF0u)) + 8);
                const uint8_t next = static_cast<uint8_t>(F<uint8_t>(0x5Cu) + 1u);
                const uint32_t m1 = M<uint32_t>(slot);
                const float width = M<float>(m1 + 0x68u), scl = M<float>(m1 + kEntSclX), left = M<float>(m1 + kEntPosX);
                F<float>(0x100u) = fadd(left, fmul(width, scl));
                const uint32_t m2 = M<uint32_t>(slot);
                const float top = M<float>(m2 + kEntPosY);
                F<float>(0x104u) = top;
                const uint32_t m3 = M<uint32_t>(slot);
                const float x = M<float>(m3 + kEntPosX);
                F<float>(0x110u) = x;
                const uint32_t m4 = M<uint32_t>(slot);
                const float y = M<float>(m4 + kEntPosY);
                F<uint8_t>(0x5Cu) = next;
                F<float>(0x114u) = y;
            }
            void ramp(uint32_t at)
            {
                const float d = perFrame(0x3DCCCCCDu, 0x3D4CCCCDu, Per::Div); // [fr] 0.1 a 30 FPS frame
                const float v = fadd(F<float>(at), d);
                F<float>(at) = v;
                if (!flt(1.0f, v))
                    return;
                if (at == 0x118u)
                    backEdge(this->env); // the second ramp reaches its end through a backward branch
                F<float>(at) = 1.0f;
                F<uint8_t>(0x5Cu) = static_cast<uint8_t>(F<uint8_t>(0x5Cu) + 1u);
            }
            void unhide()
            {
                static constexpr uint8_t kMarks[8][3] = {{0x84, 0xA4, 0}, {0x88, 0xA8, 0}, {0x8C, 0xAC, 0}, {0x90, 0xB0, 0},
                                                         {0x94, 0xB4, 0x98}, {0x9C, 0xB8, 0}, {0xA0, 0xBC, 0}, {0xC0, 0, 0}};
                const uint32_t n = static_cast<uint8_t>(F<uint8_t>(0xF0u) - 1u);
                const int8_t i = static_cast<int8_t>(n);
                if (i < 0 || i >= 8)
                    return;
                for (const uint8_t o : kMarks[i])
                    if (o != 0u)
                        this->clearFlag(ptr(o), kNoDraw);
            }
            void finish()
            {
                F<uint8_t>(0x5Cu) = uint8_t{0};
                F<uint8_t>(0x5Bu) = static_cast<uint8_t>(F<uint8_t>(0x5Bu) + 1u);
            }
        };

        template <class Env>
        bool choiceRow(Env &env, R5900Context *ctx)
        {
            ChoiceRow<Env> h(env, ctx, 0u);
            if (!recordAt(h.self, 0x11Cu, h.at))
                return false;
            h.run();
            return returnToCaller(ctx);
        }

        // ---- func_00163840 (00163840.c): the choice row's slide in along the route, then its marks ----
        constexpr uint32_t kSlideTimer = 0x3BD9D0u, kSlideTimerKept = 0x3BD9D4u; // D_003BD9D0 / D_003BD9D4: floats
        constexpr uint32_t kRouteCurve = 0x567D70u;                              // D_00567D70
        constexpr uint32_t kMarkRows = 0x41F630u;                                // D_0041F630[n]: four floats a row
        constexpr uint32_t kGameState = 0x7474A0u;                               // D_007474A0

        template <class Env>
        struct Slide : Screen<Env>
        {
            using S = Screen<Env>;
            using S::ptr, S::self, S::call;
            using S::S;
            template <class T>
            view::Field<Env, T> F(uint32_t offset) const { return S::template F<T>(offset); }
            template <class T>
            view::Field<Env, T> M(uint32_t address) const { return S::template M<T>(address); }
            template <class T>
            view::Field<Env, T> L(uint32_t offset) const { return this->template local<T>(offset); } // of the stack frame

            void nextState() const { F<uint8_t>(0x5Cu) = static_cast<uint8_t>(F<uint8_t>(0x5Cu) + 1u); }

            void run()
            {
                this->storeVec(this->localAddress(0u), this->loadVec(kPointTable)); // frame[0..3] = D_003BD880
                const int8_t state = F<int8_t>(0x5Cu);
                if (state == 0)
                {
                    M<uint32_t>(kSlideTimer) = 0u;
                    nextState();
                    travel();
                }
                else if (state == 1)
                    travel();
                else if (state == 2)
                    marks();
                else if (state == 3)
                    nextState();
                else if (state == 4)
                {
                    F<uint8_t>(0x5Cu) = uint8_t{0};
                    F<uint8_t>(0x5Bu) = static_cast<uint8_t>(F<uint8_t>(0x5Bu) + 1u);
                }
                tail();
            }
            // The plate follows the route by the timer (a hundred steps of 0.01).
            void travel()
            {
                if (F<int8_t>(0xF0u) == int8_t{-1})
                {
                    nextState();
                    return;
                }
                const float from = F<float>(0x120u);
                const float to = F<float>(0x124u);
                const float timer = M<float>(kSlideTimer);
                const float t = fadd(from, fmul(fsub(to, from), timer));
                call(kRoute, 0x1638ECu, {word(this->localAddress(0x10u)), word(kRouteCurve)}, {t});
                const float x = L<float>(0x10u), y = L<float>(0x14u), z = L<float>(0x18u);
                L<float>(0u) = x;
                L<float>(4u) = y;
                L<float>(8u) = z;
                const uint32_t e1 = ptr(0x80u);
                const float px = L<float>(0u);
                M<float>(e1 + kEntPosX) = px;
                const float py = L<float>(4u);
                const uint32_t e2 = ptr(0x80u);
                M<float>(e2 + kEntPosY) = fsub(py, 16.0f);
                const float step = perFrame(0x3C23D70Au, 0x3BA3D70Au, Per::Div); // [fr] 0.01 a 30 FPS frame
                const float now = fadd(M<float>(kSlideTimer), step);
                M<float>(kSlideTimer) = now;
                const uint32_t p = ptr(0xDCu);
                const uint32_t src = M<uint32_t>(p + kEntSrc);
                const float home = M<float>(src + 8u);
                M<float>(p + kEntPosX) = fadd(fmul(now, 623.0f), home);
                if (!flt(1.0f, M<float>(kSlideTimer)))
                    return;
                const float kept = F<float>(0x124u);
                M<float>(kSlideTimerKept) = kept;
                const uint32_t e3 = ptr(0x80u);
                const float x3 = M<float>(e3 + kEntPosX), y3 = M<float>(e3 + kEntPosY);
                F<float>(0x128u) = x3;
                F<float>(0x12Cu) = y3;
                nextState();
            }
            // Four marks, one shown by the selection; the plate sits on the first two or at a fixed place.
            void marks()
            {
                this->clearFlag(ptr(0xE0u), kNoDraw);
                this->clearFlag(ptr(0xC4u), kNoDraw);
                this->setFlag(ptr(0xCCu), kNoDraw);
                this->setFlag(ptr(0xD8u), kNoDraw);
                this->setFlag(ptr(0xD4u), kNoDraw);
                this->setFlag(ptr(0xD0u), kNoDraw);
                static constexpr uint32_t kShown[4] = {0xCCu, 0xD0u, 0xD4u, 0xD8u};
                const int16_t choice = F<int16_t>(0x130u);
                if (choice >= 0 && choice < 4)
                {
                    const uint32_t row = M<uint32_t>(kGameState + 0x56Cu);
                    const uint32_t line = ptr(0xC8u);
                    const float y = M<float>(kMarkRows + (row << 4) + 4u * static_cast<uint32_t>(choice));
                    M<float>(line + kEntPosY) = y;
                    this->clearFlag(ptr(kShown[choice]), kNoDraw);
                    F<uint8_t>(0x132u) = choice < 2 ? uint8_t{0} : uint8_t{1};
                }
                if (F<uint8_t>(0x132u) == uint8_t{0})
                {
                    const float x = F<float>(0x128u);
                    const uint32_t e1 = ptr(0x80u);
                    M<float>(e1 + kEntPosX) = x;
                    const uint32_t e2 = ptr(0x80u);
                    const float y = F<float>(0x12Cu);
                    M<float>(e2 + kEntPosY) = y;
                }
                if (F<uint8_t>(0x132u) == uint8_t{1})
                {
                    const uint32_t e1 = ptr(0x80u);
                    M<float>(e1 + kEntPosX) = 255.0f;
                    const uint32_t e2 = ptr(0x80u);
                    M<float>(e2 + kEntPosY) = 283.0f;
                }
                if ((M<uint32_t>(kGameState + 0x1A0u) & 0x10000000u) != 0u)
                    nextState();
            }
            void tail()
            {
                if (F<int8_t>(0x5Cu) != int8_t{1})
                {
                    const float step = perFrame(0x3C23D70Au, 0x3BA3D70Au, Per::Div); // [fr]
                    const float v = fadd(M<float>(kSlideTimer), step);
                    M<float>(kSlideTimer) = v;
                }
                const uint32_t p = ptr(0xDCu);
                const float timer = M<float>(kSlideTimer);
                const uint32_t src = M<uint32_t>(p + kEntSrc);
                const float home = M<float>(src + 8u);
                M<float>(p + kEntPosX) = fadd(fmul(timer, 623.0f), home);
                if (flt(2.0f, M<float>(kSlideTimer)))
                    M<uint32_t>(kSlideTimer) = 0u;
            }
        };

        template <class Env>
        bool slide(Env &env, R5900Context *ctx)
        {
            Slide<Env> h(env, ctx, 0x60u);
            if (!h.enter(0x133u, 0x60u))
                return false;
            h.run();
            return h.leave();
        }

        template <class Env>
        bool pummelled(Env &env, R5900Context *ctx)
        {
            Pummelled<Env> h(env, ctx);
            if (!h.enter(0x1688u, 0x50u))
                return false;
            h.run();
            return h.leave();
        }
    }

    namespace
    {
        void add(const char *name, uint32_t address, uint32_t size, bool (*real)(RealEnv &, R5900Context *), bool (*shadow)(ShadowEnv &, R5900Context *))
        {
            kamite::native::registerFunction(handlerNative(name, address, size, "cockpit", true, real, shadow));
        }
        // A leaf (no calls, sp isn't moved): no fiber.
        void addLeaf(const char *name, uint32_t address, uint32_t size, bool (*real)(RealEnv &, R5900Context *), bool (*shadow)(ShadowEnv &, R5900Context *))
        {
            NativeFunction fn = handlerNative(name, address, size, "cockpit", true, real, shadow);
            fn.flags = NativeFunction::kRenderPath;
            kamite::native::registerFunction(fn);
        }
    }

    // Family "cockpit" (KAMITE_NATIVE_COCKPIT=0 / KAMITE_NATIVE_OFF=cockpit: the recompiled functions with their hooks).
    void registerCockpitNatives()
    {
        kamite::native::registerFunction(handlerNative("func_0011FD10", 0x11FD10u, 0x8C8u, "gene_mash", true, &guest::onFiber<&pummelled<RealEnv>>,
                                                       &pummelled<ShadowEnv>));
        add("func_0013C950", 0x13C950u, 0x5D0u, &guest::onFiber<&bossBar<RealEnv>>, &bossBar<ShadowEnv>);
        add("IconScreen_stepGrow", 0x13D698u, 0x118u, &guest::onFiber<&iconGrow<RealEnv>>, &iconGrow<ShadowEnv>);
        add("func_0013E260", 0x13E260u, 0x98u, &guest::onFiber<&markers<RealEnv>>, &markers<ShadowEnv>);
        add("func_00145460", 0x145460u, 0x3B0u, &guest::onFiber<&rowsOpen<RealEnv>>, &rowsOpen<ShadowEnv>);
        addLeaf("func_00145FC8", 0x145FC8u, 0x1C8u, &rowsLeaf<RealEnv, RowsPop<RealEnv>>, &rowsLeaf<ShadowEnv, RowsPop<ShadowEnv>>);
        addLeaf("func_00146190", 0x146190u, 0x198u, &rowsLeaf<RealEnv, RowsClose<RealEnv>>, &rowsLeaf<ShadowEnv, RowsClose<ShadowEnv>>);
        add("func_00146A18", 0x146A18u, 0x408u, &guest::onFiber<&banner<RealEnv>>, &banner<ShadowEnv>);
        add("func_001471F0", 0x1471F0u, 0x270u, &guest::onFiber<&notice<RealEnv>>, &notice<ShadowEnv>);
        add("func_001680D8", 0x1680D8u, 0x1D0u, &guest::onFiber<&shopPanel<RealEnv>>, &shopPanel<ShadowEnv>);
        addLeaf("func_00163598", 0x163598u, 0x2A8u, &choiceRow<RealEnv>, &choiceRow<ShadowEnv>);
        add("func_00163840", 0x163840u, 0x418u, &guest::onFiber<&slide<RealEnv>>, &slide<ShadowEnv>);
        add("func_0013EE58", 0x13EE58u, 0x218u, &guest::onFiber<&uvScroll<RealEnv>>, &uvScroll<ShadowEnv>);
    }
}
