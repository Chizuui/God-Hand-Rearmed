// Gene's mash moves, native (Native 60 FPS, family "gene_mash"; claude/native-60-map.md "Gene's mash moves"): he holds an
// enemy and the player hits a face button as fast as they can. Mode 0 phases 59 (Stinger), 61 (Cobra Twist), 62 (Spanking), 63, 64, 65 and 66 are one
// template in the decomp (src/cod/001179c8.c, 00118158.c, 00118690.c, 00118b68.c, 001191a0.c, 00119750.c, 00119bf0.c), so they are one here:
//
//     step 0 / 1   the catch: the two are placed against each other, the catch motion plays
//     step 2 / 3   the mash loop, at least 90 frames: the meter's level picks the motion's speed
//     step 4 / 5   the finish (6 / 7: the other one), then back to the neutral state
//
// The meter: `since` counts the frames from the last press, a press before the level's limit raises the level, one after it
// lowers it; with no press for 10 frames (then every 5) it drops.
//
// Frame-rate lines are marked [fr]: the counters step once a 30 FPS frame, and the steps that run on into the next tell the
// step hold (kamite/game/handler.h has each rule and the hook it stands for). At 30 they are the decomp's lines.

#include "kamite/game/handler.h"
#include "kamite/mash_assist.h"

#include <iterator>

namespace kamite::game::gene
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        // The callees (the decomp's names).
        constexpr uint32_t kSetActive = 0x1351D8u;      // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kSetPlCatched = 0x2930F0u;   // cEmManage_SetPlCatched(&D_005864F0)
        constexpr uint32_t kSetSlotWait = 0x292030u;    // cEmManage_SetSlotWait(&D_005864F0, 2)
        constexpr uint32_t kDropHeld = 0x12AC28u;       // CallWithAndClearField698_12AC28(self)
        constexpr uint32_t kCatchReset = 0x12B928u;     // func_0012B928(self)
        constexpr uint32_t kClearTarget = 0x124E58u;    // Obj0000_Clear_Fields_640_648_124E58(self)
        constexpr uint32_t kPlaceAt = 0x1299F0u;        // func_001299F0(self, enemy, offset[4], how, f12 angle)
        constexpr uint32_t kGetPlMotion = 0x23A300u;    // cEm00_GetPlMotion(enemy, motion, f12, f13): both get the pair's motion
        constexpr uint32_t kAddLevelPoint = 0x1FA280u;  // cCoreSave_addGameLevelPoint(&D_00569B70, 100)
        constexpr uint32_t kMashPrompt = 0x2DB7A8u;     // func_002DB7A8()
        constexpr uint32_t kFaceMotion = 0x124EC0u;     // func_00124EC0(self)
        constexpr uint32_t kMoveMotion = 0x157C18u;     // moveMotion(self): nonzero at the motion's end
        constexpr uint32_t kSetMotionStep = 0x158288u;  // SetMotionStep(self, f12)
        constexpr uint32_t kClearMotionCam = 0x124F60u; // pl00_clearMotionCam(self, 0, 0)
        constexpr uint32_t kNullRotation = 0x14F9F0u;   // cObjBase_addNullSpeed_Rotation(self, f12)
        constexpr uint32_t kNullSpeed = 0x14F928u;      // cObjBase_addNullSpeed(self, f12)
        constexpr uint32_t kInitRotY = 0x147988u;       // MtxInitRotY(mtx, f12)
        constexpr uint32_t kApplyMatrix = 0x30A2B0u;    // sceVu0ApplyMatrix(out, mtx, in)
        constexpr uint32_t kSetEffectPos = 0x306838u;   // SetEffectPos(0, effect, 0, pos, f12, -1)
        constexpr uint32_t kAdjustTheta = 0x1F7D48u;    // Adjust_theta(f12)

        constexpr uint32_t kCollision = 0x462FC0u, kEmManage = 0x5864F0u, kCoreSave = 0x569B70u;
        constexpr uint32_t kPadBtn = GameWork::address(GameWork::kPadBtn); // the buttons pressed this frame
        constexpr uint32_t kRoom = 0x747A50u;                              // D_007474A0.room (u16)
        constexpr uint32_t kFaceButtons = 0xF0u;

        // Gene's fields (pl00; the decomp's unkNNN).
        constexpr uint32_t kCaught = 0x694u;     // the enemy he holds
        constexpr uint32_t kLoopLeft = 0x568u;   // short: the loop's frames left
        constexpr uint32_t kHitToggle = 0x56Au;  // short
        constexpr uint32_t kFollowLeft = 0x56Eu; // short: the finish's frames that add his own move
        constexpr uint32_t kMove = 0x550u;       // cVec: an object's move this frame
        constexpr uint32_t kSince = 0x15B0u, kLevel = 0x15B4u, kDropWait = 0x15B8u, kFlags = 0x15F4u;
        constexpr float kPi = 3.14159274f;

        enum class Catch : uint8_t
        {
            Offset,    // func_001299F0 puts Gene at an offset from the enemy
            AtEnemy,   // phase 66: his place from the enemy's matrix, facing him
            PlaceBoth, // phase 64: the enemy at Gene's place (or the room's), Gene at an offset from there
        };
        struct Place // func_001299F0's arguments
        {
            float x, z;
            uint32_t how;
            float angle;
        };
        struct Move
        {
            uint32_t address, size, frame;
            uint32_t motion;      // the pair's catch, loop, finish motions: motion, + 1, then `finish`
            uint32_t finish[2];   // steps 4 and 6 (0: no step 6)
            float speed[5];       // the loop's motion speed by level
            Catch how;
            Place place;          // the catch's
            Place again[3];       // phase 63 places him again at steps 2, 4 and 6 (x = 0: it doesn't)
            bool toggle;          // step 0 sets +0x56A
            bool follow;          // Gene moves with the enemy in the catch and the loop, and 15 frames into the finish
            bool byHealth;        // phase 63: step 6's finish when the enemy has 30 HP or less
            uint32_t label[8];    // where each step's code starts
            const uint32_t (*sites)[2]; // the original's calls in address order: {return address, callee}
            int siteCount;
            bool finishFollows = true; // the finish adds his own move for 15 frames (with `follow`)
            uint32_t sparkPart = 0;    // phases 59 and 62: the part a hit spark shows at while the motion's hit window lasts
        };

        template <class Env>
        struct Mash : Handler<Env> // PLANTS FROM HERE
        {
            using H = Handler<Env>;
            using H::obj, H::s, H::self, H::at, H::env;
            const Move &m;
            uint32_t enemy = 0;
            uint32_t from; // the next call is the original's next one to that callee after this address

            Mash(Env &e, R5900Context *c, const Move &move) : H(e, c, move.frame), m(move), from(move.address) {}

            uint32_t to(uint32_t callee, std::initializer_list<Arg> args, std::initializer_list<float> floats = {})
            {
                uint32_t ra = 0;
                for (int i = 0; i < m.siteCount && ra == 0u; ++i)
                    if (m.sites[i][0] > from && m.sites[i][1] == callee)
                        ra = m.sites[i][0];
                from = ra;
                return H::call(callee, ra, args, floats);
            }
            void pairMotion(uint32_t motion) { to(kGetPlMotion, {word(enemy), word(motion)}, {0.0f, 0.0f}); }
            void place(const Place &p)
            {
                this->setLocalVec(0u, p.x, 0.0f, p.z, 1.0f);
                to(kPlaceAt, {s(), word(enemy), word(this->localAddress(0u)), word(p.how)}, {p.angle});
            }
            void followEnemy()
            {
                if (m.follow && enemy != 0u)
                    this->addXyz(obj().pos(), enemy + kMove);
            }
            void nullSpeeds()
            {
                to(kNullRotation, {s()}, {1.0f});
                to(kNullSpeed, {s()}, {1.0f});
            }
            bool motionEnds()
            {
                to(kFaceMotion, {s()});
                return to(kMoveMotion, {s()}) != 0u;
            }
            void turnTo(uint32_t who, float y) // who.rot.y = Adjust_theta(y)
            {
                this->template mem<float>(who + 0x104u) = y;
                to(kAdjustTheta, {}, {y});
                this->template mem<float>(who + 0x104u) = this->f0();
            }
            void copyXyz(uint32_t d, uint32_t from3) // CVEC_PUT
            {
                if (d != from3)
                    for (uint32_t i = 0; i < 12u; i += 4u)
                        this->template mem<uint32_t>(d + i) = static_cast<uint32_t>(this->template mem<uint32_t>(from3 + i));
            }

            void placeAtEnemy()
            {
                this->template field<int16_t>(0x5E0u) = int16_t{0}; // comboSlot, comboSet
                this->template field<int16_t>(0x5E2u) = int16_t{0};
                to(kClearTarget, {s()});
                if (enemy == 0u)
                    return;
                const uint32_t v = this->localAddress(0u);
                this->setLocalVec(0u, -0.01001f, 0.0f, 0.86998f, 1.0f);
                to(kApplyMatrix, {word(v), word(enemy + 0x80u), word(v)});
                this->template mem<float>(obj().pos() + 0u) = static_cast<float>(this->template local<float>(0u));
                this->template mem<float>(obj().pos() + 8u) = static_cast<float>(this->template local<float>(8u));
                turnTo(self, fadd(this->template mem<float>(enemy + 0x104u), kPi));
            }
            void placeBoth()
            {
                constexpr uint32_t kMtx = 0u, kPos = 0x40u, kOfs = 0x50u, kSum = 0x60u;
                const uint32_t room = this->template mem<uint16_t>(kRoom);
                if (room == 0x4Eu) // the catch happens at the origin
                    this->setLocalVec(kPos, 0.0f, 0.0f, 0.0f, 1.0f);
                else if (room == 0x602u) // ... at a fixed point
                    this->setLocalVec(kPos, 0.0f, -13.575f, -20.0f, 1.0f);
                else
                    copyXyz(this->localAddress(kPos), obj().pos());
                copyXyz(this->template mem<uint32_t>(enemy + 0xF0u), this->localAddress(kPos));
                const uint32_t ofs = this->localAddress(kOfs), mtx = this->localAddress(kMtx), sum = this->localAddress(kSum);
                to(kInitRotY, {word(mtx)}, {this->template field<float>(0x104u)});
                this->setLocalVec(kOfs, 1.8033f, 0.0f, -4.3902f, 1.0f);
                to(kApplyMatrix, {word(ofs), word(mtx), word(ofs)});
                this->storeVec(sum, this->loadVec(this->template mem<uint32_t>(enemy + 0xF0u)));
                this->addXyz(sum, ofs);
                copyXyz(obj().pos(), sum);
                turnTo(enemy, fadd(this->template field<float>(0x104u), kPi));
            }

            void meter()
            {
                const auto loopLeft = this->template field<int16_t>(kLoopLeft);
                const auto since = this->template field<int32_t>(kSince), level = this->template field<int32_t>(kLevel);
                const auto dropWait = this->template field<int32_t>(kDropWait);
                if (loopLeft != 0)
                    this->countDown(loopLeft); // [fr]
                if (dropWait != 0)
                    this->countDown(dropWait); // [fr]
                this->countUp(since);          // [fr]
                if constexpr (H::kReal)
                    mash_assist::beforeMoveRead(env.ram); // Mash Assistic: Circle held counts as presses
                if ((this->template mem<uint32_t>(kPadBtn) & kFaceButtons) != 0u)
                {
                    static constexpr int32_t kLimit[6] = {999, 6, 5, 4, 3, 2};
                    const uint32_t l = static_cast<uint32_t>(static_cast<int32_t>(level));
                    const int32_t limit = l < 6u ? kLimit[l] : 999;
                    if (since < limit)
                        level += 1;
                    if (limit < since)
                        level -= 1;
                    if (level < 0)
                        level = 0;
                    if (level >= 5)
                        level = 4;
                    since = 0;
                    dropWait = 10;
                }
                else if (dropWait <= 0)
                {
                    dropWait = 5;
                    level -= 1;
                    if (level < 0)
                        level = 0;
                }
                const uint32_t l = static_cast<uint32_t>(static_cast<int32_t>(level));
                obj().speedRate() = m.speed[l < 5u ? l : 0u];
                to(kSetMotionStep, {s()}, {obj().speedRate()});
            }

            void catchEnemy() // step 0
            {
                to(kDropHeld, {s()});
                to(kCatchReset, {s()});
                if (m.how == Catch::AtEnemy)
                    placeAtEnemy();
                else if (m.how == Catch::PlaceBoth)
                    placeBoth();
                else
                    place(m.place);
                pairMotion(m.motion);
                to(kAddLevelPoint, {word(kCoreSave), word(100u)});
                if (m.toggle)
                    this->template field<int16_t>(kHitToggle) = int16_t{1};
                this->nextStepInto(); // [fr]
            }
            void catchMotion() // step 1
            {
                if (m.follow)
                    to(kMashPrompt, {});
                followEnemy();
                if (motionEnds())
                    this->nextStep();
                nullSpeeds();
            }
            void startLoop() // step 2
            {
                if (m.again[0].x != 0.0f)
                    place(m.again[0]);
                pairMotion(m.motion + 1u);
                this->template field<int16_t>(kLoopLeft) = int16_t{90};
                this->template field<int32_t>(kSince) = 0;
                this->template field<int32_t>(kLevel) = 0;
                this->template field<int32_t>(kDropWait) = 0;
                this->nextStepInto(); // [fr]
            }
            void loop() // step 3
            {
                to(kMashPrompt, {});
                followEnemy();
                meter();
                if (motionEnds() && this->template field<int16_t>(kLoopLeft) <= 0)
                {
                    obj().step() = m.address == 0x118158u || m.sparkPart != 0u ? static_cast<uint8_t>(obj().step() + 1u) : uint8_t{4};
                    if (m.byHealth && enemy != 0u && this->template mem<int16_t>(enemy + 0x54Au) < 31)
                        obj().step() = uint8_t{6};
                }
                nullSpeeds();
            }
            void startFinish(int which) // steps 4 and 6
            {
                if (m.again[1 + which].x != 0.0f)
                    place(m.again[1 + which]);
                pairMotion(m.finish[which]);
                if (m.finishFollows)
                    this->template field<int16_t>(kFollowLeft) = int16_t{15};
                this->nextStepInto(); // [fr]
            }
            void finish() // steps 5 and 7
            {
                const auto left = this->template field<int16_t>(kFollowLeft);
                if (m.follow && m.finishFollows && left != 0 && enemy != 0u)
                {
                    this->countDown(left); // [fr]
                    this->addXyz(obj().pos(), self + kMove); // his own move, not the enemy's (retail's)
                }
                if (motionEnds())
                {
                    to(kClearMotionCam, {s(), word(0u), word(0u)});
                    this->setState(0, 0, 0, 0);
                }
                nullSpeeds();
            }

            // Phases 59 and 62, after the step: a spark every other frame while the motion's hit window is open.
            void sparks()
            {
                const auto toggle = this->template field<int16_t>(kHitToggle);
                if ((obj().seqFlags() & 1u) == 0u || this->toggleLoad(kHitToggle, 2u) == 0u) // [fr]
                {
                    toggle = int16_t{1};
                    return;
                }
                if (const uint32_t part = this->part(m.sparkPart); part != 0u)
                    to(kSetEffectPos, {word(0u), word(0x4Fu), word(0u), word(this->template mem<uint32_t>(part + 0xF0u)), word(0xFFFFFFFFu)}, {1.0f});
                toggle = int16_t{0};
            }

            void run()
            {
                steps();
                if (m.sparkPart != 0u)
                    sparks();
            }
            void steps()
            {
                obj().hitFlash() = 5.0f;
                obj().objFlags() = obj().objFlags() | 0x10000;
                enemy = this->template field<uint32_t>(kCaught);
                to(kSetActive, {word(kCollision), s(), word(0u)});
                to(kSetPlCatched, {word(kEmManage)});
                to(kSetSlotWait, {word(kEmManage), word(2u)});
                this->template field<uint32_t>(kFlags) = this->template field<uint32_t>(kFlags) | 0x80000u;
                const uint32_t step = obj().step();
                if (step >= (m.finish[1] != 0u ? 8u : 6u))
                    return;
                from = m.label[step];
                switch (step)
                {
                case 0:
                    catchEnemy();
                    [[fallthrough]];
                case 1:
                    return catchMotion();
                case 2:
                    startLoop();
                    [[fallthrough]];
                case 3:
                    return loop();
                case 4:
                case 6:
                    startFinish(step == 6u);
                    [[fallthrough]];
                default:
                    return finish();
                }
            }
        };

        // Generated from the ELF: each function's calls, the step table's targets (less 4: before their first instruction).
        constexpr uint32_t kSites118158[][2] = {
            {0x1181A8u, 0x1351D8u}, {0x1181B8u, 0x2930F0u}, {0x1181C4u, 0x292030u}, {0x118204u, 0x12AC28u}, {0x11820Cu, 0x12B928u}, {0x11825Cu, 0x1299F0u},
            {0x118270u, 0x23A300u}, {0x118280u, 0x1FA280u}, {0x118294u, 0x2DB7A8u}, {0x1182B8u, 0x124EC0u}, {0x1182C0u, 0x157C18u}, {0x1182E4u, 0x23A300u},
            {0x11830Cu, 0x2DB7A8u}, {0x1184E0u, 0x158288u}, {0x1184E8u, 0x124EC0u}, {0x1184F0u, 0x157C18u}, {0x118528u, 0x23A300u}, {0x118574u, 0x124EC0u},
            {0x11857Cu, 0x157C18u}, {0x118590u, 0x124F60u}, {0x1185B4u, 0x14F9F0u}, {0x1185C0u, 0x14F928u}, {0x1185DCu, 0x23A300u}, {0x118628u, 0x124EC0u},
            {0x118630u, 0x157C18u}, {0x118644u, 0x124F60u}, {0x118668u, 0x14F9F0u}, {0x118674u, 0x14F928u},
        };
        constexpr uint32_t kSites118B68[][2] = {
            {0x118BB8u, 0x1351D8u}, {0x118BC8u, 0x2930F0u}, {0x118BD4u, 0x292030u}, {0x118C14u, 0x12AC28u}, {0x118C1Cu, 0x12B928u}, {0x118C68u, 0x1299F0u},
            {0x118C7Cu, 0x23A300u}, {0x118C8Cu, 0x1FA280u}, {0x118CA8u, 0x2DB7A8u}, {0x118CCCu, 0x124EC0u}, {0x118CD4u, 0x157C18u}, {0x118D38u, 0x1299F0u},
            {0x118D4Cu, 0x23A300u}, {0x118D74u, 0x2DB7A8u}, {0x118F44u, 0x158288u}, {0x118F4Cu, 0x124EC0u}, {0x118F54u, 0x157C18u}, {0x118FD4u, 0x1299F0u},
            {0x118FE8u, 0x23A300u}, {0x119034u, 0x124EC0u}, {0x11903Cu, 0x157C18u}, {0x119050u, 0x124F60u}, {0x119074u, 0x14F9F0u}, {0x119080u, 0x14F928u},
            {0x1190D4u, 0x1299F0u}, {0x1190E8u, 0x23A300u}, {0x119134u, 0x124EC0u}, {0x11913Cu, 0x157C18u}, {0x119150u, 0x124F60u}, {0x119174u, 0x14F9F0u},
            {0x119180u, 0x14F928u},
        };
        constexpr uint32_t kSites1191A0[][2] = {
            {0x1191F8u, 0x1351D8u}, {0x119208u, 0x2930F0u}, {0x119214u, 0x292030u}, {0x119254u, 0x12AC28u}, {0x11925Cu, 0x12B928u}, {0x119300u, 0x147988u},
            {0x119334u, 0x30A2B0u}, {0x1193A4u, 0x1F7D48u}, {0x1193BCu, 0x23A300u}, {0x1193CCu, 0x1FA280u}, {0x1193E8u, 0x2DB7A8u}, {0x11940Cu, 0x124EC0u},
            {0x119414u, 0x157C18u}, {0x11943Cu, 0x23A300u}, {0x119464u, 0x2DB7A8u}, {0x119634u, 0x158288u}, {0x11963Cu, 0x124EC0u}, {0x119644u, 0x157C18u},
            {0x119670u, 0x14F9F0u}, {0x11967Cu, 0x14F928u}, {0x119698u, 0x23A300u}, {0x1196E4u, 0x124EC0u}, {0x1196ECu, 0x157C18u}, {0x119700u, 0x124F60u},
            {0x119724u, 0x14F9F0u}, {0x119730u, 0x14F928u},
        };
        constexpr uint32_t kSites119750[][2] = {
            {0x1197A0u, 0x1351D8u}, {0x1197B0u, 0x2930F0u}, {0x1197BCu, 0x292030u}, {0x1197FCu, 0x12AC28u}, {0x119804u, 0x12B928u}, {0x119850u, 0x1299F0u},
            {0x119864u, 0x23A300u}, {0x119874u, 0x1FA280u}, {0x119890u, 0x2DB7A8u}, {0x1198B4u, 0x124EC0u}, {0x1198BCu, 0x157C18u}, {0x1198E4u, 0x23A300u},
            {0x11990Cu, 0x2DB7A8u}, {0x119AD4u, 0x158288u}, {0x119ADCu, 0x124EC0u}, {0x119AE4u, 0x157C18u}, {0x119B10u, 0x14F9F0u}, {0x119B1Cu, 0x14F928u},
            {0x119B38u, 0x23A300u}, {0x119B84u, 0x124EC0u}, {0x119B8Cu, 0x157C18u}, {0x119BA0u, 0x124F60u}, {0x119BC4u, 0x14F9F0u}, {0x119BD0u, 0x14F928u},
        };
        constexpr uint32_t kSites119BF0[][2] = {
            {0x119C40u, 0x1351D8u}, {0x119C50u, 0x2930F0u}, {0x119C5Cu, 0x292030u}, {0x119C9Cu, 0x12AC28u}, {0x119CA4u, 0x12B928u}, {0x119CB4u, 0x124E58u},
            {0x119CF4u, 0x30A2B0u}, {0x119D2Cu, 0x1F7D48u}, {0x119D44u, 0x23A300u}, {0x119D54u, 0x1FA280u}, {0x119D70u, 0x124EC0u}, {0x119D78u, 0x157C18u},
            {0x119DA0u, 0x23A300u}, {0x119DC8u, 0x2DB7A8u}, {0x119F74u, 0x158288u}, {0x119F7Cu, 0x124EC0u}, {0x119F84u, 0x157C18u}, {0x119FB0u, 0x14F9F0u},
            {0x119FBCu, 0x14F928u}, {0x119FD8u, 0x23A300u}, {0x119FF4u, 0x124EC0u}, {0x119FFCu, 0x157C18u}, {0x11A010u, 0x124F60u}, {0x11A034u, 0x14F9F0u},
            {0x11A040u, 0x14F928u},
        };
        constexpr uint32_t kSites118690[][2] = {
            {0x1186E0u, 0x1351D8u}, {0x1186F0u, 0x2930F0u}, {0x1186FCu, 0x292030u}, {0x11873Cu, 0x12AC28u}, {0x118744u, 0x12B928u}, {0x118790u, 0x1299F0u},
            {0x1187A4u, 0x23A300u}, {0x1187B4u, 0x1FA280u}, {0x1187D0u, 0x2DB7A8u}, {0x1187F4u, 0x124EC0u}, {0x1187FCu, 0x157C18u}, {0x118820u, 0x23A300u},
            {0x118848u, 0x2DB7A8u}, {0x118A0Cu, 0x158288u}, {0x118A14u, 0x124EC0u}, {0x118A1Cu, 0x157C18u}, {0x118A50u, 0x14F9F0u}, {0x118A5Cu, 0x14F928u},
            {0x118A78u, 0x23A300u}, {0x118A8Cu, 0x124EC0u}, {0x118A94u, 0x157C18u}, {0x118AA8u, 0x124F60u}, {0x118ACCu, 0x14F9F0u}, {0x118AD8u, 0x14F928u},
            {0x118B38u, 0x306838u},
        };
        constexpr uint32_t kSites1179C8[][2] = {
            {0x117A18u, 0x1351D8u}, {0x117A28u, 0x2930F0u}, {0x117A34u, 0x292030u}, {0x117A74u, 0x12AC28u}, {0x117A7Cu, 0x12B928u}, {0x117AC8u, 0x1299F0u},
            {0x117ADCu, 0x23A300u}, {0x117AECu, 0x1FA280u}, {0x117B08u, 0x2DB7A8u}, {0x117B2Cu, 0x124EC0u}, {0x117B34u, 0x157C18u}, {0x117B90u, 0x1299F0u},
            {0x117BA4u, 0x23A300u}, {0x117BCCu, 0x2DB7A8u}, {0x117D9Cu, 0x158288u}, {0x117DA4u, 0x124EC0u}, {0x117DACu, 0x157C18u}, {0x117DE0u, 0x14F9F0u},
            {0x117DECu, 0x14F928u}, {0x117E40u, 0x1299F0u}, {0x117E54u, 0x23A300u}, {0x117EA0u, 0x124EC0u}, {0x117EA8u, 0x157C18u}, {0x117EBCu, 0x124F60u},
            {0x117EE0u, 0x14F9F0u}, {0x117EECu, 0x14F928u}, {0x117F4Cu, 0x306838u},
        };
        constexpr Move kMoves[] = {
            {0x118158u, 0x538u, 0x60u, 0x3Eu, {0x41u, 0x40u}, {0.699999988f, 1.0f, 1.39999998f, 1.79999995f, 2.20000005f}, Catch::Offset, {0.338200003f, -0.340299994f, 0u, kPi},
             {{0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}}, false, true, false,
             {0x1181F8u, 0x118288u, 0x1182CCu, 0x118300u, 0x118510u, 0x118538u, 0x1185C4u, 0x1185ECu}, kSites118158, static_cast<int>(std::size(kSites118158))}, // phase 61, Cobra Twist
            {0x118B68u, 0x638u, 0x60u, 0x45u, {0x47u, 0x48u}, {0.7f, 1.0f, 1.3f, 1.6f, 2.0f}, Catch::Offset, {0.005f, 1.5413f, 0u, 0.0f},
             {{-0.051f, 0.1946f, 1u, 0.0f}, {-0.051f, 0.2174f, 1u, 0.0f}, {-0.051f, 0.2174f, 1u, 0.0f}}, true, true, true,
             {0x118C08u, 0x118C9Cu, 0x118CE8u, 0x118D68u, 0x118F84u, 0x118FF8u, 0x119084u, 0x1190F8u}, kSites118B68, static_cast<int>(std::size(kSites118B68))}, // phase 63
            {0x1191A0u, 0x5B0u, 0xD0u, 0x49u, {0x4Bu, 0u}, {0.7f, 1.0f, 1.3f, 1.6f, 2.0f}, Catch::PlaceBoth, {0.0f, 0.0f, 0u, 0.0f},
             {{0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}}, true, true, false,
             {0x119248u, 0x1193DCu, 0x119424u, 0x119458u, 0x119680u, 0x1196A8u}, kSites1191A0, static_cast<int>(std::size(kSites1191A0))}, // phase 64
            {0x119750u, 0x4A0u, 0x60u, 0x4Cu, {0x4Eu, 0u}, {0.7f, 1.0f, 1.5f, 2.0f, 2.5f}, Catch::Offset, {0.0085f, 3.0808f, 0u, 0.0f},
             {{0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}}, true, true, false,
             {0x1197F0u, 0x119884u, 0x1198CCu, 0x119900u, 0x119B20u, 0x119B48u}, kSites119750, static_cast<int>(std::size(kSites119750))}, // phase 65
            {0x119BF0u, 0x470u, 0x60u, 0x4Fu, {0x51u, 0u}, {0.7f, 1.0f, 1.5f, 2.0f, 2.5f}, Catch::AtEnemy, {0.0f, 0.0f, 0u, 0.0f},
             {{0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}}, true, false, false,
             {0x119C90u, 0x119D64u, 0x119D88u, 0x119DBCu, 0x119FC0u, 0x119FE8u}, kSites119BF0, static_cast<int>(std::size(kSites119BF0))}, // phase 66
            {0x118690u, 0x4D8u, 0x60u, 0x42u, {0x44u, 0u}, {1.0f, 1.5f, 2.0f, 2.5f, 3.0f}, Catch::Offset, {0.303f, 0.5846f, 0u, 0.0f},
             {{0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}}, true, true, false,
             {0x118730u, 0x1187C4u, 0x118808u, 0x11883Cu, 0x118A60u, 0x118A80u}, kSites118690, static_cast<int>(std::size(kSites118690)), false, 10u}, // phase 62, Spanking
            {0x1179C8u, 0x5B0u, 0x60u, 0x3Au, {0x3Cu, 0u}, {0.699999988f, 1.0f, 1.29999995f, 1.60000002f, 2.0f}, Catch::Offset, {-0.181799993f, 1.17859995f, 0u, 0.0f},
             {{-0.233600006f, 1.21519995f, 1u, 0.0f}, {-0.254200011f, 1.16869998f, 1u, 0.0f}, {0.0f, 0.0f, 0u, 0.0f}}, true, true, false,
             {0x117A68u, 0x117AFCu, 0x117B40u, 0x117BC0u, 0x117DF0u, 0x117E64u}, kSites1179C8, static_cast<int>(std::size(kSites1179C8)), true, 23u}, // phase 59, Stinger
        };

        template <class Env, int M>
        bool mashMove(Env &env, R5900Context *ctx)
        {
            Mash<Env> h(env, ctx, kMoves[M]);
            if (!h.enter(0x1688u, kMoves[M].frame))
                return false;
            h.run();
            return h.leave();
        }
        template <int M>
        void add(const char *name)
        {
            kamite::native::registerFunction(handlerNative(name, kMoves[M].address, kMoves[M].size, "gene_mash", true,
                                                           &guest::onFiber<&mashMove<RealEnv, M>>, &mashMove<ShadowEnv, M>));
        }
    }

    // Family "gene_mash" (KAMITE_NATIVE_GENE_MASH=0 / KAMITE_NATIVE_OFF=gene_mash: the recompiled functions with their hooks).
    // Checked (Dec 7): the fuzzer at both rates, with Mash Assistic too, 58 of 58 visible planted bugs caught; the rate lab's
    // trials byte for byte the originals', in lockstep 0 mismatches; the cases' .ram.bin unchanged (none plays one).
    void registerMashNatives()
    {
        add<0>("func_00118158");
        add<1>("func_00118B68");
        add<2>("func_001191A0");
        add<3>("func_00119750");
        add<4>("func_00119BF0");
        add<5>("func_00118690");
        add<6>("func_001179C8");
    }
}
