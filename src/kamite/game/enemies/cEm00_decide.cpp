// The enemies' attack decision, native (family "em_decision"; the decomp's src/cod/00262aa8.c, func_00262AA8): the enemy
// step functions call it while the enemy is free to act. It returns 1 when it moved the enemy to another action (mode,
// phase, step and stepArg set) and 0 when the enemy keeps what it is doing. In order:
//   1. reactions that do not depend on the player (the slide, the timers at 0x1734 and 0x770, the idle approach, the walks);
//   2. early exits (the player is dead or caught, the scene flag, the manager holds the enemies back);
//   3. rules for single kinds (emNo 0x208, 0x211, 0x22F, 0x256, 0x265, 0x278, 0x27E) and the bomb reaction;
//   4. the attack choice: switches on emNo pick an attack from the squared distance to the player (playerDist), the angle to
//      the player and to the wall point, the game level and irand().
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) the decomp's logic; at k > 1 what the fps60 hook of the recompiled
// function did (recomp/kamite.toml): the staggered think (km_fps60_think_v0_v1). The Modern camera's enemy view (patch flag
// enemy_view, kamite/enemy_view.h) widens the attack cones (km_em_lunge / km_em_hold_f0 / km_em_hold_f1) and turns Gene's
// facing yaw to the free camera's (km_em_facing), as its hooks did.

#include "kamite/enemy_view.h"
#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::NativeFunction;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kFrame = 0x130u;
        constexpr uint32_t kManage = 0x5864F0u;     // D_005864F0, cEmManage
        constexpr uint32_t kSave = 0x569B70u;       // D_00569B70, cCoreSave
        constexpr uint32_t kThinkClock = 0x7476B0u; // D_007476B0: the 30 FPS frame count the staggered thinks read
        constexpr uint32_t kWallPoint = 0x1690u;    // cEm00::wallPoint
        constexpr uint32_t kAnchor = 0x5850B0u;     // D_005850B0: a point the 0x26A kind keeps near

        // The decomp's callees (names and addresses).

        namespace C
        {
            constexpr uint32_t IsByte2F5Eq7_WhenByte2F4Zero_10B670 = 0x10B670U;
            constexpr uint32_t func_0012C4F0 = 0x12C4F0U;
            constexpr uint32_t Obj0000_IsSet_Field_15F4_Bit_1000_12C530 = 0x12C530U;
            constexpr uint32_t Obj1D00_IsSet_Byte_2F4_EqFour_Byte_2F5_1D0B08 = 0x1D0B08U;
            constexpr uint32_t capVu0MagnitudeSqXZ = 0x1F7EB0U;
            constexpr uint32_t capVu0Atan2 = 0x1F8180U;
            constexpr uint32_t cCoreSave_getGameLevel = 0x1FA010U;
            constexpr uint32_t cOmBase_countGroupsInAction211 = 0x260650U;
            constexpr uint32_t func_00268068 = 0x268068U;
            constexpr uint32_t func_00268408 = 0x268408U;
            constexpr uint32_t ReleaseField6ECByTag564_26B1E8 = 0x26B1E8U;
            constexpr uint32_t cEm00_startIdleApproach = 0x26E258U;
            constexpr uint32_t cEm00_startGotoToFire = 0x26E458U;
            constexpr uint32_t func_0026E588 = 0x26E588U;
            constexpr uint32_t cEm00_startGotoToNearEma2 = 0x26E6B0U;
            constexpr uint32_t func_0026E7D8 = 0x26E7D8U;
            constexpr uint32_t func_0026EE40 = 0x26EE40U;
            constexpr uint32_t func_0026F1D8 = 0x26F1D8U;
            constexpr uint32_t func_00270C78 = 0x270C78U;
            constexpr uint32_t func_00270D00 = 0x270D00U;
            constexpr uint32_t func_00272588 = 0x272588U;
            constexpr uint32_t func_00273960 = 0x273960U;
            constexpr uint32_t func_00273C38 = 0x273C38U;
            constexpr uint32_t ObjList_findActor3D1 = 0x274018U;
            constexpr uint32_t func_00274150 = 0x274150U;
            constexpr uint32_t func_00274F50 = 0x274F50U;
            constexpr uint32_t Obj0000_Get_Field_1560_Bit0_27DD00 = 0x27DD00U;
            constexpr uint32_t Obj2810_ClearState_5 = 0x281338U;
            constexpr uint32_t Obj2810_GetField1560_Bit0 = 0x2815C0U;
            constexpr uint32_t func_00291010 = 0x291010U;
            constexpr uint32_t func_002919C0 = 0x2919C0U;
            constexpr uint32_t cEmManage_CkPlBombHit = 0x2930E0U;
            constexpr uint32_t cEmManage_CkPlCatched = 0x293100U;
            constexpr uint32_t cEmManage_CkPlSorry = 0x293120U;
            constexpr uint32_t func_00293138 = 0x293138U;
            constexpr uint32_t func_002937C0 = 0x2937C0U;
            constexpr uint32_t func_00293C40 = 0x293C40U;
            constexpr uint32_t func_00294488 = 0x294488U;
            constexpr uint32_t func_00294968 = 0x294968U;
            constexpr uint32_t func_00294970 = 0x294970U;
            constexpr uint32_t func_00294A78 = 0x294A78U;
            constexpr uint32_t Turn_dest = 0x2DA038U;
            constexpr uint32_t Getplayer = 0x2DB6B0U;
            constexpr uint32_t getItemNumInRoom = 0x2DDDF8U;
            constexpr uint32_t SetEffect = 0x306528U;
            constexpr uint32_t irand = 0x31CFE0U;
        } // namespace C

        // the game level 1..5 -> a value (level 0 and 6 and above take the level 1 one): the jump tables of the arms
        constexpr float kWallConeByLevel[5] = {0.5235988f, 1.0471976f, 1.2217305f, 1.5707964f, 2.3561945f};
        constexpr float kPlayerConeByLevel[5] = {1.0471976f, 1.5707964f, 2.3561945f, 2.3561945f, 3.1415927f};
        constexpr float kConeByLevel[5] = {0.5235988f, 0.7853982f, 1.0471976f, 1.0471976f, 1.5707964f};
        constexpr uint32_t kKindByLevel[5] = {1, 2, 3, 4, 5};
        constexpr uint32_t kStepByLevel[5] = {4, 8, 0xC, 0xC, 0x10};

        constexpr float kWaitByLevel[5] = {1500.0f, 1200.0f, 900.0f, 900.0f, 600.0f};

        // jump table D_00444140 (emNo 0x209..0x279; out of range: the switch's default); one group a case label
        constexpr uint8_t k444140[0x71 + 1] = {0, 0, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 4, 0, 4, 4, 4, 0, 4, 4, 1, 4, 4, 4, 4, 4, 0,
                                               4, 4, 4, 4, 4, 4, 0, 0, 0, 0, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,
                                               4, 4, 0, 0, 0, 4, 4, 4, 4, 4, 0, 4, 0, 4, 4, 0, 4, 4, 4, 4, 4, 4, 4, 0, 4, 4, 4, 4, 4,
                                               4, 4, 4, 4, 2, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 0, 0, 4};
        // jump table D_00444330 (emNo 0x208..0x27E; out of range: the switch's default); one group a case label
        constexpr uint8_t k444330[0x77 + 1] = {1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1, 0, 0,
                                               0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                               0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0,
                                               0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 1, 0};
        // jump table D_00444530 (emNo 0x227..0x25A; out of range: the switch's default); one group a case label
        constexpr uint8_t k444530[0x34 + 1] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1,
                                               1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1};
        // jump table D_00444600 (emNo 0x202..0x25A; out of range: the switch's default); one group a case label
        constexpr uint8_t k444600[0x59 + 1] = {0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 0, 0, 0, 0, 0, 1,
                                               1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                                               1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 2};
        // jump table D_00444770 (emNo 0x200..0x27E; out of range: the switch's default); one group a case label
        constexpr uint8_t k444770[0x7F + 1] = {0,  0,  3,  3,  0,  24, 25, 24, 24, 27, 11, 19, 17, 12, 18, 30, 31, 32, 29, 4,  0,  0,  3,  4,  13, 29,
                                               20, 20, 22, 20, 20, 28, 34, 35, 34, 36, 24, 21, 31, 0,  0,  3,  3,  0,  20, 20, 20, 20, 29, 29, 29, 29,
                                               29, 29, 29, 29, 29, 29, 0,  0,  29, 29, 29, 29, 0,  26, 2,  2,  2,  11, 13, 14, 20, 20, 0,  3,  20, 21,
                                               20, 17, 7,  7,  23, 29, 29, 29, 37, 29, 29, 29, 20, 1,  29, 29, 29, 29, 8,  29, 29, 29, 9,  10, 29, 29,
                                               29, 29, 38, 29, 29, 29, 29, 29, 33, 33, 33, 33, 33, 6,  5,  29, 15, 16, 29, 29, 29, 29, 37, 29};
        // jump table D_004449B0 (emNo 0x204..0x24A; out of range: the switch's default); one group a case label
        constexpr uint8_t k4449B0[0x47 + 1] = {0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0,
                                               0, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 0, 1};
        // jump table D_00444BD0 (emNo 0x205..0x27E; out of range: the switch's default); one group a case label
        constexpr uint8_t k444BD0[0x7A + 1] = {17, 19, 17, 20, 31, 3,  13, 9,  10, 11, 14, 15, 33, 33, 12, 0,  0,  33, 12, 33, 33, 24, 24, 27, 24,
                                               24, 32, 21, 22, 22, 23, 17, 24, 15, 33, 1,  33, 33, 33, 24, 24, 24, 26, 33, 33, 33, 33, 33, 33, 33,
                                               33, 33, 33, 33, 33, 33, 33, 33, 33, 33, 18, 33, 33, 33, 4,  33, 3,  24, 25, 33, 33, 24, 24, 25, 9,
                                               2,  2,  28, 33, 33, 33, 30, 33, 33, 33, 24, 33, 33, 33, 33, 33, 5,  33, 33, 33, 6,  7,  33, 33, 33,
                                               33, 33, 33, 33, 33, 33, 33, 16, 16, 16, 16, 16, 29, 29, 33, 8,  33, 33, 33, 33, 33, 30, 33};

        // A jump table's group of an emNo; the table's last entry is the group of an emNo outside it (the switch's default)
        template <size_t N> KM_NATIVE_INLINE uint32_t group(const uint8_t (&table)[N], int32_t first, int32_t emNo)
        {
            const uint32_t i = static_cast<uint32_t>(emNo) - static_cast<uint32_t>(first);
            return i < N - 1 ? table[i] : table[N - 1];
        }

        template <class Env> struct Decide : Enemy<Env>
        {
            using E = Enemy<Env>;
            using E::call;
            using E::irand;
            Decide(Env &e, R5900Context *c) : E(e, c, kFrame) {}

            bool begin() { return this->enter(view::cEm00Layout::size, kFrame); }

            template <class T> view::Field<Env, T> f(uint32_t offset) const { return this->template field<T>(offset); }
            template <class T> view::Field<Env, T> mgr(uint32_t offset) const { return mem<T>(kManage + offset); }
            template <class T> view::Field<Env, T> mem(uint32_t address) const { return this->E::template mem<T>(address); }

            // cEm00's fields (the decomp's names)

            view::Field<Env, uint32_t> pos() const { return f<uint32_t>(0xF0u); }
            view::Field<Env, uint8_t> mode() const { return f<uint8_t>(0x2F4u); }
            view::Field<Env, uint8_t> phase() const { return f<uint8_t>(0x2F5u); }
            view::Field<Env, uint8_t> step() const { return f<uint8_t>(0x2F6u); }
            view::Field<Env, uint8_t> stepArg() const { return f<uint8_t>(0x2F7u); }
            view::Field<Env, uint16_t> actorId() const { return f<uint16_t>(0x2FEu); }
            view::Field<Env, uint32_t> groundKind() const { return f<uint32_t>(0x474u); }
            view::Field<Env, int16_t> hpMax() const { return f<int16_t>(0x548u); }
            view::Field<Env, int16_t> hp() const { return f<int16_t>(0x54Au); }
            view::Field<Env, float> hitFlash() const { return f<float>(0x54Cu); }
            view::Field<Env, int32_t> emNo() const { return f<int32_t>(0x564u); }
            view::Field<Env, float> speedRate() const { return f<float>(0x5A8u); }
            view::Field<Env, float> playerDist() const { return f<float>(0x618u); }
            view::Field<Env, uint32_t> unk6EC() const { return f<uint32_t>(0x6ECu); }
            view::Field<Env, uint32_t> weapon366() const { return f<uint32_t>(0x6F0u); }
            view::Field<Env, uint32_t> weapon36D() const { return f<uint32_t>(0x6F4u); }
            view::Field<Env, uint32_t> fx4() const { return f<uint32_t>(0x700u); }
            view::Field<Env, uint32_t> subA() const { return f<uint32_t>(0x740u); }
            view::Field<Env, uint32_t> unk744() const { return f<uint32_t>(0x744u); }
            view::Field<Env, uint32_t> sub0() const { return f<uint32_t>(0x748u); }
            view::Field<Env, float> unk768() const { return f<float>(0x768u); }
            view::Field<Env, float> unk770() const { return f<float>(0x770u); }
            view::Field<Env, uint32_t> wallPoint() const { return f<uint32_t>(0x1690u); }
            view::Field<Env, float> slideTime() const { return f<float>(0x16C0u); }
            view::Field<Env, int32_t> emFlags() const { return f<int32_t>(0x16D0u); }
            view::Field<Env, uint32_t> emFlags2() const { return f<uint32_t>(0x16D4u); }
            view::Field<Env, uint32_t> unk16D8() const { return f<uint32_t>(0x16D8u); }
            view::Field<Env, int32_t> unk16DC() const { return f<int32_t>(0x16DCu); }
            view::Field<Env, int32_t> unk16E0() const { return f<int32_t>(0x16E0u); }
            view::Field<Env, float> idleTimer() const { return f<float>(0x16E4u); }
            view::Field<Env, int32_t> unk16EC() const { return f<int32_t>(0x16ECu); }
            view::Field<Env, float> unk1714() const { return f<float>(0x1714u); }
            view::Field<Env, int32_t> unk1718() const { return f<int32_t>(0x1718u); }
            view::Field<Env, float> unk171C() const { return f<float>(0x171Cu); }
            view::Field<Env, float> unk1728() const { return f<float>(0x1728u); }
            view::Field<Env, float> unk1730() const { return f<float>(0x1730u); }
            view::Field<Env, float> unk1734() const { return f<float>(0x1734u); }
            view::Field<Env, float> unk174C() const { return f<float>(0x174Cu); }
            view::Field<Env, float> unk1750() const { return f<float>(0x1750u); }
            view::Field<Env, float> unk1764() const { return f<float>(0x1764u); }
            view::Field<Env, uint32_t> unk17A0() const { return f<uint32_t>(0x17A0u); }
            view::Field<Env, int32_t> unk17A8() const { return f<int32_t>(0x17A8u); }
            view::Field<Env, int32_t> unk17D0() const { return f<int32_t>(0x17D0u); }
            view::Field<Env, uint8_t> unk1864() const { return f<uint8_t>(0x1864u); }
            view::Field<Env, int8_t> unk1869() const { return f<int8_t>(0x1869u); }
            view::Field<Env, uint8_t> unk186B() const { return f<uint8_t>(0x186Bu); }
            float rotY() const { return f<float>(0x104u); }
            float scaleY() const { return f<float>(0x114u); }
            uint32_t allyEmNo(uint32_t ally) const { return this->template mem<uint32_t>(ally + 0x564u); }
            uint32_t allyMode(uint32_t ally) const { return this->template mem<uint8_t>(ally + 0x2F4u); }
            uint32_t allyActorId(uint32_t ally) const { return this->template mem<uint16_t>(ally + 0x2FEu); }

            // ---- guest calls ----
            uint32_t player(uint32_t ra) { return call(C::Getplayer, ra, {}); }
            static bool levelIs2to5(int32_t level) { return level >= 2 && level <= 5; } // not 1, not 0 or below, not 6 or above
            template <class T> T byLevel(uint32_t ra, const T (&byLevel5)[5])
            {
                const int32_t level = gameLevel(ra);
                return byLevel5[(level >= 1 && level <= 5) ? level - 1 : 0];
            }
            int32_t gameLevel(uint32_t ra) { return static_cast<int32_t>(call(C::cCoreSave_getGameLevel, ra, {word(kSave)})); }
            float callF(uint32_t target, uint32_t ra, std::initializer_list<Arg> args, std::initializer_list<float> floats = {})
            {
                call(target, ra, args, floats);
                return this->f0();
            }
            // cEffectParam_init + the fields the 0x249 arm sets (a cEffectParam of 0x80 bytes at frame +kParam): white, unit scale,
            // `size`, the rest zero
            static constexpr uint32_t kParam = 0x30u;
            void effectParam(uint32_t at, float size) const
            {
                for (uint32_t i = 0; i < 16u; i += 4u)
                {
                    this->template local<float>(at + i) = 1.0f;         // color
                    this->template local<float>(at + 0x30u + i) = 1.0f; // scale
                }
                this->setLocalVec(at + 0x10u, 0.0f, 0.0f, 0.0f, 1.0f); // unk10 (cVec_zero: vf0)
                this->setLocalVec(at + 0x20u, 0.0f, 0.0f, 0.0f, 1.0f); // unk20
                this->setLocalVec(at + 0x60u, 0.0f, 0.0f, 0.0f, 1.0f); // unk60
                this->template local<float>(at + 0x40u) = size;
                this->template local<int32_t>(at + 0x44u) = 0;
                this->template local<int32_t>(at + 0x48u) = 0; // flags
                this->template local<int8_t>(at + 0x4Cu) = int8_t{-1};
                this->template local<uint8_t>(at + 0x4Du) = uint8_t{0};
                this->template local<uint8_t>(at + 0x4Eu) = uint8_t{0};
                this->template local<uint8_t>(at + 0x4Fu) = uint8_t{0xFF};
                this->template local<int32_t>(at + 0x50u) = 0;
                this->template local<int16_t>(at + 0x70u) = int16_t{0};
                this->template local<int16_t>(at + 0x72u) = int16_t{0};
                this->template local<uint8_t>(at + 0x74u) = uint8_t{0};
                this->template local<int32_t>(at + 0x78u) = 0;
            }
            // the four stores that end most arms: the enemy's next action
            void setAction(uint8_t newPhase, uint8_t arg = 0) const
            {
                mode() = 0;
                phase() = newPhase;
                step() = 0;
                stepArg() = arg;
            }
            // func_0026EE40(self, a1, 0x1E)
            void wake(uint32_t ra, uint32_t a1) { call(C::func_0026EE40, ra, {this->s(), word(a1), word(0x1Eu)}); }

            // D_007476B0 & 7 == the enemy's own slot (+0x17D0 & 7) [fr] km_fps60_think_v0_v1: at 60 FPS the update after the 30 FPS
            // frame's first never thinks (own slot + 1 is never the slot), the first reads the 30 FPS frame count
            bool thinkNow()
            {
                const uint32_t slot = static_cast<uint32_t>(unk17D0());
                uint32_t clock = this->template mem<uint32_t>(kThinkClock);
                if (rate::k() > 1u)
                    clock = this->held() ? slot + 1u : rate::frame30At(frameCounter(this->env));
                return (clock & 7u) == (slot & 7u);
            }
            // The Modern camera's enemy view widens an attack cone (km_em_lunge / km_em_hold_f0 / km_em_hold_f1)
            float cone(float angle) const { return kamite::enemy_view::cone(angle, this->playerDist()); }
            // ... and judges in front / behind by the free camera's yaw (km_em_facing); its reads go through the env
            float facing(float geneYaw) const
            {
                const auto read32 = [this](uint32_t address) { return static_cast<uint32_t>(this->template mem<uint32_t>(address)); };
                return kamite::enemy_view::facingYaw(kamite::enemy_view::view(), read32, this->self, geneYaw);
            }

            // The partner look-up of the 0x213 / 0x217 / ... arms: a free enemy of the same actor group in front of this one
            // (func_00291010, 1.5 away, within 0.5236 rad of the direction to Gene), at levels 2..5, Gene 9..25 away.
            // d = Gene's position - own position (EM_VEC_SUB), on the frame: d +0, ret_ +0x10, tmp_ +0x20.
            // True when the partner's kind is one that starts the wait action.
            bool partnerNear(uint32_t raLevel, uint32_t raPlayer, uint32_t raAtan2, uint32_t raFind)
            {
                if (!levelIs2to5(gameLevel(raLevel)))
                    return false;
                if (!(flt(9.0f, playerDist()) && flt(playerDist(), 25.0f) && unk16E0() == 0))
                    return false;
                constexpr uint32_t kD = 0u, kRet = 0x10u, kTmp = 0x20u;
                this->setLocalVec(kD, 0.0f, 0.0f, 0.0f, 1.0f);
                const uint32_t gene = player(raPlayer);
                const uint32_t genePos = this->template mem<uint32_t>(gene + 0xF0u);
                const uint32_t ownPos = pos();
                this->setLocalVec(kTmp, 0.0f, 0.0f, 0.0f, 1.0f);
                const __m128 a = this->loadVec(genePos), diffV = PS2_VSUB(a, this->loadVec(ownPos));
                const __m128 v = PS2_VBLEND(a, diffV, _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)));
                this->storeVec(this->localAddress(kTmp), v);
                this->storeVec(this->localAddress(kRet), v);
                for (uint32_t i = 0; i < 12u; i += 4u) // d = ret_ (x, y, z)
                    this->template local<uint32_t>(kD + i) = this->template local<uint32_t>(kRet + i);
                const float dz = this->template local<float>(kD + 8u), dx = this->template local<float>(kD);
                const float yaw = callF(C::capVu0Atan2, raAtan2, {}, {dx, dz});
                this->storeVec(this->localAddress(kRet), this->loadVec(pos()));
                const uint32_t found =
                    call(C::func_00291010, raFind, {word(kManage), word(this->localAddress(kRet)), this->s(), word(0u), word(0u)}, {yaw, 1.5f, 0.5235988f});
                unk17A0() = found;
                if (found == 0u || allyMode(found) != 0u || allyActorId(found) != actorId())
                    return false;
                return partnerKind(static_cast<int32_t>(allyEmNo(found)));
            }
            // the kinds of partner that start the wait action
            static bool partnerKind(int32_t no)
            {
                if (no == 0x21F)
                    return false;
                if (no < 0x220)
                    return no < 0x205 || (no >= 0x20A && (no >= 0x212 || no < 0x20F));
                if (no == 0x241)
                    return false;
                if (no >= 0x242)
                    return no >= 0x275 || no < 0x270;
                return no != 0x224 && no != 0x226;
            }

            uint32_t pl = 0; // Gene's object (Getplayer() at the start)
            uint32_t plSub698() const { return this->template mem<uint32_t>(pl + 0x698u); }
            uint32_t plUnk690() const { return this->template mem<uint32_t>(pl + 0x690u); }

            uint32_t run()
            {
                float diff = 0.0f, absDy = 0.0f, angLimit = 0.0f, distLimit = 0.0f, wallTurn = 0.0f, plTurn = 0.0f, anchorDist = 0.0f;
                int32_t count = 0, level2 = 0, level4 = 0, level5 = 0, level6 = 0, level7 = 0;
                uint32_t pick = 0, step4 = 0, kind = 0, plPos = 0;

                pl = player(0x262AD8U);
                if (emNo() == 0x279)
                {
                    call(C::ReleaseField6ECByTag564_26B1E8, 0x262AF4U, {this->s()});
                }
                if (flt(0.0f, slideTime()))
                {
                    setAction(0x13);
                    return 1;
                }
                if (call(C::func_00274150, 0x262B18U, {this->s()}) != 0)
                {
                    setAction(0x89);
                    return 1;
                }
                if (flt(0.0f, unk1734()))
                {
                    setAction(0x89);
                    return 1;
                }
                if (call(C::func_00274F50, 0x262B3CU, {this->s()}) != 0)
                {
                    return 1;
                }
                if (call(C::cEm00_startIdleApproach, 0x262B4CU, {this->s()}) != 0)
                {
                    return 1;
                }
                if (call(C::cEm00_startGotoToFire, 0x262B5CU, {this->s()}) != 0)
                {
                    return 1;
                }
                if (call(C::func_0026E588, 0x262B6CU, {this->s()}) != 0)
                {
                    return 1;
                }
                if (call(C::cEm00_startGotoToNearEma2, 0x262B7CU, {this->s()}) != 0)
                {
                    return 1;
                }
                if (flt(0.0f, unk770()))
                {
                    setAction(0x36);
                    return 1;
                }
                const uint32_t geneNow = player(0x262BA8U);
                if (mem<int16_t>(geneNow + 0x54Au) <= 0)
                { // Getplayer()->hp
                    return 0;
                }
                if (mem<int32_t>(0x747A84u) & 0x01000000)
                {
                    return 0;
                }
                if (mgr<uint8_t>(0x5B5u) != 0)
                {
                    return 0;
                }
                if (call(C::cEmManage_CkPlSorry, 0x262BE8U, {word(kManage)}) != 0)
                {
                    if (emNo() == 0x26A)
                    {
                        return 0;
                    }
                    if (flt(playerDist(), 2.25f))
                    {
                        setAction(7, 1);
                        return 1;
                    }
                    setAction(0x6C);
                    return 1;
                }
                if (emNo() != 0x26A)
                {
                    if ((plSub698() != 0u) && (flt(playerDist(), 16.0f)))
                    {
                        if (!(emFlags2() & 0x40000000) && (mem<uint16_t>(plSub698() + 0x2FEu) == 0x380))
                        {
                            emFlags2() = emFlags2() | 0x40000000;
                            setAction(0x6C, 1);
                            return 1;
                        }
                    }
                }
                if (call(C::cEmManage_CkPlCatched, 0x262CACU, {word(kManage)}) != 0)
                {
                    return 0;
                }
                if (call(C::func_0026F1D8, 0x262CBCU, {this->s()}) != 0)
                {
                    call(C::func_00270C78, 0x262CCCU, {this->s()});
                    return 1;
                }
                if ((emNo() == 0x208) || (emNo() == 0x22F))
                {
                    if ((fx4() != 0u) && (call(C::Obj1D00_IsSet_Byte_2F4_EqFour_Byte_2F5_1D0B08, 0x262CFCU, {word(fx4())}) != 0) &&
                        (callF(C::capVu0MagnitudeSqXZ, 0x262D14U, {word(mem<uint32_t>(fx4() + 0xF0u)), word(pos())}) < 0.64000005f))
                    {
                        phase() = 0xE;
                        step() = 4;
                        mode() = 0;
                        stepArg() = 0;
                        return 1;
                    }
                }
                if ((emNo() == 0x278) && (call(C::ObjList_findActor3D1, 0x262D68U, {this->s()}) != 0))
                {
                    setAction(0x1D);
                    return 1;
                }
                if (emNo() == 0x211)
                {
                    if (fle(unk1730(), 0.0f))
                    {
                        setAction(0x7E);
                        {
                            hitFlash() = 3.0f;
                            return 1;
                        }
                    }
                    if (call(C::func_0026E7D8, 0x262DC0U, {this->s()}) != 0)
                    {
                        return 1;
                    }
                }
                if ((emNo() == 0x256) || (emNo() == 0x27E))
                {
                    if (unk186B() != 4)
                    {
                        if (emFlags2() & 0x04000000)
                        {
                            if (!(fle(unk1750(), 0.0f)))
                            {
                                goto block_69;
                            }
                            emFlags() = emFlags() | 0x800000;
                            emFlags2() = emFlags2() & 0xFBFFFFFF;
                            unk174C() = 1500.0f;
                            unk174C() = byLevel(0x262E54U, kWaitByLevel); // jump table D_00444100
                            {
                                unk1750() = 0.0f;
                                setAction(0x8E);
                                return 1;
                            }
                        }
                        if (!(fle(unk174C(), 0.0f)))
                        {
                            goto block_70;
                        }
                        if (!((hpMax() / 2) >= hp()) && (emNo() != 0x27E))
                        {
                            goto block_70;
                        }
                        if ((mem<uint8_t>(0x5CB010u) != 0) && (flt(playerDist(), 16.0f)))
                        {
                            goto block_70;
                        }
                        emFlags2() = emFlags2() | 0x04000000;
                        emFlags() = emFlags() | 0x800000;
                        unk174C() = 0.0f;
                        unk1750() = 450.0f; // the same at every level (jump table D_00444120), but stored after the level's call
                        gameLevel(0x262F94U);
                        unk1750() = 450.0f;
                        setAction(0x8D);
                        return 1;
                    }
                block_69:;
                }
            block_70:
                if (emNo() == 0x265)
                {
                    if (!((hpMax() / 2) < hp()) && (unk744() == 0) && !(emFlags2() & 0x20000000) && (fle(unk1764(), 0.0f)))
                    {
                        setAction(0x9B);
                        return 1;
                    }
                }
                if (call(C::func_00268408, 0x263048U, {this->s()}) != 0)
                {
                    return 1;
                }
                if ((flt(playerDist(), 25.0f)) && (thinkNow()) && (call(C::func_00272588, 0x263094U, {this->s()}) != 0))
                {
                    return 1;
                }
                if ((emFlags() & 2) && (flt(playerDist(), 49.0f)) && (call(C::cEmManage_CkPlBombHit, 0x2630D4U, {word(kManage)}) != 0))
                {
                    setAction(0x6C);
                    return 1;
                }
                if ((emNo() == 0x23B) && (flt(0.0f, idleTimer())))
                {
                    return 0;
                }
                if (unk1864() != 0)
                {
                    return 0;
                }
                if (unk16DC() != 0)
                {
                    return 0;
                }
                if (mgr<int32_t>(0x514u) > 0)
                {
                    return 0;
                }
                if ((unk16EC() == 0) && (mgr<int32_t>(0x510u) > 0))
                {
                    return 0;
                }
                if (!(emFlags() & 0x200000))
                {
                    return 0;
                }
                if ((emNo() ^ 0x26A) != 0)
                {
                    const uint32_t geneForY = player(0x26316CU);
                    const float geneY = mem<float>(mem<uint32_t>(geneForY + 0xF0u) + 4u);
                    diff = fsub(mem<float>(pos() + 4u), geneY); // own y - Gene's y
                    absDy = (flt(diff, 0.0f)) ? -diff : diff;
                    if (flt(1.5f, absDy))
                    {
                        return 0;
                    }
                }
                wallTurn = callF(C::Turn_dest, 0x2631D0U, {word(pos()), word(this->self + kWallPoint)}, {rotY(), 3.1415927f});
                if (flt(wallTurn, 0.0f))
                {
                    wallTurn = -wallTurn;
                }
                switch (group(k444140, 0x209, emNo()))
                {       // jump table
                case 0: // 0x209, 0x20A, 0x20B, ... (22 kinds)
                    if (!(flt(2.3561945f, wallTurn)))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 6.25f)))
                    {
                        break;
                    }
                    setAction(0x44);
                    return 1;
                case 1: // 0x21F
                    if (emFlags2() & 0x100000)
                    {
                        break;
                    }
                    if (!(flt(2.3561945f, wallTurn)))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 6.25f)))
                    {
                        break;
                    }
                    setAction(0x44);
                    return 1;
                case 2: // 0x264
                    if (flt(0.0f, idleTimer()))
                    {
                        break;
                    }
                    if (!(flt(0.5235988f, wallTurn)))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 25.0f)))
                    {
                        break;
                    }
                    if (irand(0x26331CU) & 3)
                    {
                        setAction(0x44);
                        return 1;
                    }
                    if (subA() == 0u)
                    {
                        setAction(0x44);
                        return 1;
                    }
                    if (call(C::Obj0000_Get_Field_1560_Bit0_27DD00, 0x26333CU, {word(subA())}) != 0)
                    {
                        setAction(0x44);
                        return 1;
                    }
                    setAction(0x45);
                    return 1;
                case 3: // 0x265
                    if (flt(0.0f, idleTimer()))
                    {
                        break;
                    }
                    if (emFlags2() & 0x20000000)
                    {
                        if (!(flt(0.5235988f, wallTurn)))
                        {
                            break;
                        }
                        if (!(flt(playerDist(), 25.0f)))
                        {
                            break;
                        }
                        if (!(flt(playerDist(), 12.25f)))
                        {
                            break;
                        }
                        setAction(0x9E);
                        emFlags() = emFlags() | 0x800000;
                        return 1;
                    }
                    if (!(flt(0.5235988f, wallTurn)))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 25.0f)))
                    {
                        break;
                    }
                    if (irand(0x26343CU) & 3)
                    {
                        setAction(0x44);
                        return 1;
                    }
                    setAction(0x2F);
                    return 1;
                case 4: // 0x20F, 0x210, 0x211, ... (88 kinds) + the rest
                    break;
                }
                if (call(C::func_00268068, 0x26345CU, {this->s(), word(0u)}) != 0)
                {
                    return 1;
                }
                if (emNo() != 0x26A)
                {
                    angLimit = byLevel(0x26347CU, kWallConeByLevel); // jump table D_00444310
                    if (flt(angLimit, wallTurn))
                    {
                        return 0;
                    }
                }
                const uint32_t geneForPos = player(0x26351CU);
                plPos = mem<uint32_t>(geneForPos + 0xF0u);
                const uint32_t geneForYaw = player(0x263524U);
                float geneYaw = mem<float>(geneForYaw + 0x104u);
                geneYaw = facing(geneYaw); // km_em_facing
                plTurn = callF(C::Turn_dest, 0x263540U, {word(plPos), word(pos())}, {geneYaw, 3.1415927f});
                if (flt(plTurn, 0.0f))
                {
                    plTurn = -plTurn;
                }
                switch (group(k444330, 0x208, emNo()))
                {                                                      // jump table
                case 0:                                                // 0x209, 0x20A, 0x20C, ... (90 kinds) + the rest
                    angLimit = byLevel(0x263594U, kPlayerConeByLevel); // jump table D_00444510
                    angLimit = cone(angLimit);
                    if (flt(angLimit, plTurn))
                    {
                        if ((mem<int32_t>(0x747A0Cu) == 0) && (gameLevel(0x26362CU) < 3))
                        {
                            return 0;
                        }
                        diff = unk171C() - speedRate();
                        unk171C() = diff;
                        if (!(flt(0.0f, diff)))
                        {
                            break;
                        }
                        return 0;
                    }
                    unk171C() = (gameLevel(0x263668U) < 3) ? 600.0f : 300.0f;
                case 1: // 0x208, 0x20B, 0x213, ... (29 kinds)
                    break;
                }
                if (unk6EC() != 0)
                {
                    switch (group(k444530, 0x227, emNo()))
                    {       // jump table
                    case 0: // 0x227, 0x228, 0x229, ... (13 kinds)
                        if (!(flt(playerDist(), 20.25f)))
                        {
                            if (flt(playerDist(), 9.0f))
                                goto T47;
                            return 0;
                        }
                        if (!(irand(0x2636E8U) & 1))
                        {
                            goto block_160;
                        }
                        setAction(0x16);
                        wake(0x267C70U, 0x64);
                        return 1;
                    case 1: // 0x230, 0x231, 0x232, ... (39 kinds) + the rest
                        if (!(flt(playerDist(), 20.25f)))
                        {
                            if (flt(playerDist(), 9.0f))
                                goto T47;
                            return 0;
                        }
                        if (irand(0x263724U) & 7)
                        {
                            if (flt(playerDist(), 9.0f))
                                goto T47;
                            return 0;
                        }
                        setAction(0x16);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                T47:
                    setAction(0x47);
                    wake(0x267C70U, 0x64);
                    return 1;
                block_160:
                    if (flt(playerDist(), 9.0f))
                        goto T47;
                    return 0;
                }
                switch (group(k444600, 0x202, emNo()))
                {       // jump table
                case 0: // 0x202, 0x203, 0x216, ... (15 kinds)
                    if (emFlags() & 0x80000)
                    {
                        break;
                    }
                    if (unk16EC() > 0)
                    {
                        break;
                    }
                    if (hp() >= hpMax() / 3)
                        goto block_172;
                    if (!(flt(16.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 64.0f)))
                    {
                        break;
                    }
                    this->storeVec(this->localAddress(0u), this->loadVec(pos())); // d = own position
                    if (call(C::func_00291010, 0x263848U, {word(kManage), word(this->localAddress(0u)), this->s(), word(0u), word(0u)},
                             {rotY(), 8.0f, 3.1415927f}) != 0u)
                    {
                        break;
                    }
                    setAction(0x43);
                    emFlags() = emFlags() | 0x80000;
                    wake(0x263880U, 0);
                    unk16E0() = 0x12C;
                    return 1;
                case 1: // 0x204, 0x205, 0x206, ... (74 kinds)
                    break;
                }
            block_172:
                switch (group(k444770, 0x200, emNo()))
                {       // jump table
                case 0: // 0x200, 0x201, 0x204, ... (12 kinds)
                    if ((emNo() == 0x215) && (fle(idleTimer(), 0.0f)))
                    {
                        idleTimer() = 900.0f;
                        // the reach of the call: 300 at level 5, 210 at every other level (jump table D_00444970)
                        if (gameLevel(0x2638F8U) == 5)
                        {
                            call(C::func_00294968, 0x263948U, {word(kManage)}, {300.0f});
                        }
                        else
                        {
                            call(C::func_00294968, 0x263930U, {word(kManage)}, {210.0f});
                        }
                    }
                    if (!(static_cast<uint32_t>(emNo() - 0x214) >= 2u) && !(gameLevel(0x263964U) < 2) &&
                        (call(C::func_00294970, 0x263978U, {word(kManage)}) != 0))
                    {
                        if (flt(playerDist(), 9.0f))
                        {
                            setAction(0xA, 1);
                            return 1;
                        }
                        {
                            if (!(flt(playerDist(), 25.0f)))
                            {
                                return 0;
                            }
                            setAction(0x17, 1);
                            return 1;
                        }
                    }
                    if ((emNo() == 0x214) && (fle(idleTimer(), 0.0f)) && (call(C::func_00293138, 0x263A0CU, {word(kManage)}) != 0))
                    {
                        idleTimer() = 900.0f;
                        return 1;
                    }
                    if (call(C::func_0012C4F0, 0x263A2CU, {word(pl)}) != 0)
                    {
                        if (emNo() != 0x215)
                        {
                            goto block_196;
                        }
                        if (!(flt(6.25f, playerDist())))
                        {
                            goto block_197;
                        }
                        if (call(C::func_00270D00, 0x263A68U, {this->s()}) != 0)
                        {
                            setAction(0x4B);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                    }
                block_196:
                block_197:
                    if (partnerNear(0x263A80U, 0x263AF4U, 0x263B48U, 0x263B84U))
                    {
                        setAction(0x42);
                        unk16E0() = 0x12C;
                        wake(0x267C70U, 0);
                        return 1;
                    }
                    if (!(gameLevel(0x263C6CU) < 2))
                    {
                        angLimit = byLevel(0x263C80U, kConeByLevel); // jump table D_00444990
                        angLimit = cone(angLimit);
                        if (flt(unk768(), angLimit))
                        {
                            if (emNo() == 0x22B)
                            {
                                goto block_244;
                            }
                            if (!(emNo() >= 0x22C))
                            {
                                if (emNo() == 0x228)
                                {
                                    goto block_250;
                                }
                                goto block_258;
                            }
                            if (emNo() == 0x23A)
                            {
                                goto block_244;
                            }
                            if (emNo() != 0x24A)
                            {
                                goto block_258;
                            block_244:
                                if (!(flt(9.0f, playerDist())))
                                {
                                    goto block_258;
                                }
                                if (!(flt(playerDist(), 16.0f)))
                                {
                                    goto block_258;
                                }
                                unk16E0() = 0x12C;
                                setAction(0x17);
                                return 1;
                            }
                            if (!(flt(16.0f, playerDist())))
                            {
                                goto block_258;
                            }
                            if (!(flt(playerDist(), 25.0f)))
                            {
                                goto block_258;
                            }
                            unk16E0() = 0x12C;
                            setAction(0x17);
                            return 1;
                        block_250:
                            if (unk16E0() == 0)
                            {
                                if (irand(0x263DD8U) & 1)
                                {
                                    if (!(flt(9.0f, playerDist())))
                                    {
                                        goto block_258;
                                    }
                                    if (!(flt(playerDist(), 16.0f)))
                                    {
                                        goto block_258;
                                    }
                                    unk16E0() = 0x12C;
                                    setAction(0x17);
                                    return 1;
                                }
                                unk16E0() = 0x1E;
                            }
                        }
                    }
                block_258:
                    distLimit = 6.25f;
                    if (!(gameLevel(0x263E3CU) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (!(irand(0x263E6CU) & 7) && (call(C::func_00270D00, 0x263E80U, {this->s()}) != 0))
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    switch (group(k4449B0, 0x204, emNo()))
                    {       // jump table
                    case 0: // 0x204, 0x227, 0x228, ... (8 kinds)
                        if (irand(0x263EBCU) & 1)
                        {
                            setAction(0x16);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                    case 1: // 0x205, 0x206, 0x207, ... (63 kinds) + the rest
                        if (emNo() == 0x214)
                        {
                            if (!(irand(0x263EE0U) & 3))
                            {
                                setAction(0x16);
                                wake(0x267C70U, 0x64);
                                return 1;
                            }
                        }
                        if (emNo() != 0x215)
                        {
                            setAction(0x15);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (irand(0x263F08U) & 3)
                        {
                            setAction(0x15);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (call(C::func_00270D00, 0x263F1CU, {this->s()}) != 0)
                        {
                            setAction(0x4B);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                case 1: // 0x25B
                    if (!(gameLevel(0x263F40U) < 2))
                    {
                        angLimit = byLevel(0x263F54U, kConeByLevel); // jump table D_00444AD0
                        angLimit = cone(angLimit);
                        if (flt(unk768(), angLimit))
                        {
                            if ((flt(9.0f, playerDist())) && (flt(playerDist(), 16.0f)))
                            {
                                unk16E0() = 0x12C;
                                setAction(0x17);
                                return 1;
                            }
                        }
                    }
                    distLimit = 6.25f;
                    if (!(gameLevel(0x264024U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (irand(0x264054U) & 3)
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x16);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 2: // 0x242, 0x243, 0x244
                    distLimit = 9.0f;
                    if (!(gameLevel(0x26407CU) >= 2))
                    {
                        distLimit = 6.25f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (((irand(0x2640ACU) % 12U) == 0) && (call(C::func_00270D00, 0x2640D0U, {this->s()}) != 0))
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (!(emNo() >= 0x245))
                    {
                        if (emNo() < 0x243)
                        {
                            setAction(0x15);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (!(irand(0x2640F8U) & 3) && (call(C::func_00270D00, 0x26410CU, {this->s()}) != 0))
                        {
                            setAction(0x4B);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (irand(0x26411CU) & 1)
                        {
                            setAction(0x16);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 3: // 0x202, 0x203, 0x216, ... (6 kinds)
                    level2 = gameLevel(0x264144U);
                    if (level2 != 1)
                    {
                        if (!(level2 <= 0))
                        {
                            if (!(level2 >= 6) && (flt(playerDist(), 4.0f)) && (unk16E0() == 0) && !(irand(0x264190U) & 1))
                            {
                                if (groundKind() != 5)
                                {
                                    if (!(groundKind() >= 6U))
                                    {
                                        if (groundKind() == 1)
                                        {
                                            goto block_314;
                                        }
                                        goto block_316;
                                    }
                                    if (groundKind() >= 0xAU)
                                    {
                                        goto block_315;
                                    }
                                    if (groundKind() < 8U)
                                    {
                                        goto block_316;
                                    }
                                }
                            block_314:
                                setAction(0x18);
                                wake(0x2641F8U, 0);
                                unk16E0() = 0x12C;
                                return 1;
                            }
                        }
                    }
                block_315:
                block_316:
                    distLimit = 9.0f;
                    if (!(gameLevel(0x264214U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if (!(irand(0x264244U) & 7) && (call(C::func_00270D00, 0x264258U, {this->s()}) != 0))
                        {
                            setAction(0x4B);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (!(emNo() >= 0x22B))
                        {
                            if (emNo() >= 0x229)
                            {
                                goto block_331;
                            }
                            if (emNo() == 0x213)
                            {
                                goto block_331;
                            }
                            if (emNo() == 0x217)
                            {
                                goto block_331;
                            }
                            setAction(0x15);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (emNo() != 0x256)
                        {
                            if (!(emNo() >= 0x257))
                            {
                                if (emNo() == 0x24B)
                                {
                                    goto block_331;
                                }
                                setAction(0x15);
                                wake(0x267C70U, 0x64);
                                return 1;
                            }
                            if (emNo() != 0x27E)
                            {
                                setAction(0x15);
                                wake(0x267C70U, 0x64);
                                return 1;
                            }
                        }
                    block_331:
                        if (irand(0x2642C8U) & 1)
                        {
                            setAction(0x16);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (gameLevel(0x2642E4U) < 2)
                    {
                        break;
                    }
                    angLimit = byLevel(0x2642F8U, kConeByLevel); // jump table D_00444AF0
                    angLimit = cone(angLimit);
                    if (!(flt(unk768(), angLimit)))
                    {
                        break;
                    }
                    if (emNo() < 0x229)
                    {
                        break;
                    }
                    if (!(emNo() < 0x22B) && (emNo() != 0x24B))
                    {
                        break;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    setAction(0x17);
                    return 1;
                case 4: // 0x213, 0x217
                    if (partnerNear(0x2643F8U, 0x26446CU, 0x2644C0U, 0x2644FCU))
                    {
                        setAction(0x42);
                        unk16E0() = 0x12C;
                        wake(0x267C70U, 0);
                        return 1;
                    }
                    distLimit = 9.0f;
                    if (!(gameLevel(0x2645E0U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (!(irand(0x264610U) & 7) && (call(C::func_00270D00, 0x264624U, {this->s()}) != 0))
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (irand(0x264634U) & 1)
                    {
                        setAction(0x16);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (emNo() != 0x213)
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (irand(0x264658U) & 1)
                    {
                        setAction(0x16);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 5: // 0x276
                    distLimit = 25.0f;
                    if (!(flt(playerDist(), distLimit)))
                    {
                        goto block_388;
                    }
                    if (!(emFlags2() & 0x200))
                    {
                        goto block_388;
                    }
                    if (!(emFlags2() & 0x100) && !(irand(0x2646A8U) & 1))
                    {
                        goto block_388;
                    }
                    if (call(C::func_00270D00, 0x2646BCU, {this->s()}) != 0)
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                case 6: // 0x275
                block_388:
                    if (emFlags2() & 0x10000)
                    {
                        setAction(0x8A);
                        return 1;
                    }
                    if (!(unk1869() > 0))
                    {
                        setAction(0x8A);
                        return 1;
                    }
                    distLimit = 9.0f;
                    if (!(gameLevel(0x2646FCU) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if (!((hpMax() / 2) < hp()) && (irand(0x264754U) & 1) && !(emFlags2() & 0x10380))
                        {
                            setAction(0x16);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (!(flt(playerDist(), 6.25f)))
                        {
                            setAction(0x15);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (irand(0x2647A4U) & 3)
                        {
                            setAction(0x15);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (call(C::func_00273C38, 0x2647B8U, {this->s()}) != 0)
                        {
                            setAction(0xA, 1);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    if (!(emFlags2() & 0x100) || !(unk1869() > 0))
                    {
                        setAction(0x17);
                        return 1;
                    }
                    break;
                case 7: // 0x250, 0x251
                    if (!(flt(playerDist(), 9.0f)))
                    {
                        break;
                    }
                    if (((irand(0x26485CU) % 3U) == 0) && (unk16E0() == 0) && (irand(0x26488CU) & 1))
                    {
                        if ((emNo() == 0x251) && (irand(0x2648ACU) & 3))
                        {
                            setAction(0x22);
                            return 1;
                        }
                        setAction(0x21);
                        wake(0x2648DCU, 0x64);
                        unk16E0() = 0x12C;
                        return 1;
                    }
                    if ((irand(0x2648ECU) & 7) && (call(C::func_0012C4F0, 0x264900U, {word(pl)}) == 0))
                    {
                        if (call(C::IsByte2F5Eq7_WhenByte2F4Zero_10B670, 0x264910U, {word(pl)}) == 0)
                        {
                            goto block_421;
                        }
                        if (!(irand(0x264920U) & 1))
                        {
                            goto block_421;
                        }
                    }
                    if (call(C::func_00270D00, 0x264934U, {this->s()}) != 0)
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                block_421:
                    if ((irand(0x264944U) % 3U) == 1)
                    {
                        setAction(0x16);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 8: // 0x260
                    if (!(flt(playerDist(), 20.25f)))
                    {
                        break;
                    }
                    if ((irand(0x264994U) % 5U) == 3)
                    {
                        setAction(0x16);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if ((irand(0x2649C0U) % 5U) == 3)
                    {
                        setAction(0x22);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 9: // 0x264
                    if (flt(0.0f, idleTimer()))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    if ((irand(0x264A28U) % 3U) != 0)
                    {
                        setAction(0x15);
                        return 1;
                    }
                    if (call(C::func_00270D00, 0x264A4CU, {this->s()}) != 0)
                    {
                        setAction(0x4B);
                        return 1;
                    }
                    setAction(0x15);
                    return 1;
                case 10: // 0x265
                    if (flt(0.0f, idleTimer()))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 9.0f)))
                    {
                        break;
                    }
                    if (emFlags2() & 0x20000000)
                    {
                        if (!(irand(0x264AB0U) & 3) && (call(C::func_00270D00, 0x264AC4U, {this->s()}) != 0))
                        {
                            setAction(0x4B);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (irand(0x264AD4U) & 3)
                        {
                            setAction(0x15);
                            return 1;
                        }
                        setAction(0x23);
                        return 1;
                    }
                    if (!(irand(0x264AF0U) & 3))
                    {
                        setAction(0x23);
                        return 1;
                    }
                    if ((irand(0x264B0CU) % 5U) == 3)
                    {
                        setAction(0x2F);
                        return 1;
                    }
                    setAction(0x15);
                    return 1;
                case 11: // 0x20A, 0x245
                    distLimit = 6.25f;
                    if (!(gameLevel(0x264B48U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (irand(0x264B78U) & 7)
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (call(C::func_00270D00, 0x264B8CU, {this->s()}) != 0)
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 12: // 0x20D
                    distLimit = 6.25f;
                    if (!(gameLevel(0x264BB0U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (!(irand(0x264BE0U) & 7) && (call(C::func_00270D00, 0x264BF4U, {this->s()}) != 0))
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (irand(0x264C04U) & 7)
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x25);
                    return 1;
                case 13: // 0x218, 0x246
                    distLimit = 9.0f;
                    if (!(gameLevel(0x264C30U) >= 2))
                    {
                        distLimit = 6.25f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if ((irand(0x264C60U) & 7) && (call(C::func_0012C4F0, 0x264C74U, {word(pl)}) == 0))
                        {
                            if (call(C::IsByte2F5Eq7_WhenByte2F4Zero_10B670, 0x264C84U, {word(pl)}) == 0)
                            {
                                goto block_465;
                            }
                            if (!(irand(0x264C94U) & 1))
                            {
                                goto block_465;
                            }
                        }
                        if (call(C::func_00270D00, 0x264CA8U, {this->s()}) != 0)
                        {
                            setAction(0x4B);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                    block_465:
                        if (irand(0x264CB8U) & 1)
                        {
                            setAction(0x16);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    angLimit = byLevel(0x264D0CU, kConeByLevel); // jump table D_00444B10
                    angLimit = cone(angLimit);
                    if (!(flt(unk768(), angLimit)))
                    {
                        setAction(0x16);
                        return 1;
                    }
                    if (irand(0x264D98U) & 1)
                    {
                        setAction(0x17);
                        return 1;
                    }
                    setAction(0x16);
                    return 1;
                case 14: // 0x247
                    distLimit = 12.25f;
                    if (!(gameLevel(0x264DC0U) >= 2))
                    {
                        distLimit = 9.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (!(irand(0x264DF0U) & 3) && (call(C::func_00270D00, 0x264E04U, {this->s()}) != 0))
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if ((irand(0x264E14U) & 1) || flt(9.0f, playerDist()))
                    {
                        setAction(0x16);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    else
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                case 15: // 0x278
                    distLimit = 9.0f;
                    if (!(gameLevel(0x264E5CU) >= 2))
                    {
                        distLimit = 6.25f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if (((irand(0x264E8CU) % 3U) != 0) && (call(C::func_0012C4F0, 0x264EB0U, {word(pl)}) == 0))
                        {
                            if (call(C::IsByte2F5Eq7_WhenByte2F4Zero_10B670, 0x264EC0U, {word(pl)}) == 0)
                            {
                                setAction(0x15);
                                wake(0x267C70U, 0x64);
                                return 1;
                            }
                            if (!(irand(0x264ED0U) & 1))
                            {
                                setAction(0x15);
                                wake(0x267C70U, 0x64);
                                return 1;
                            }
                        }
                        if (call(C::func_00270D00, 0x264EE4U, {this->s()}) != 0)
                        {
                            setAction(0x4B);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    if ((irand(0x264F34U) % 6U) != 0)
                    {
                        setAction(0x17);
                        return 1;
                    }
                    if (call(C::func_00270D00, 0x264F58U, {this->s()}) != 0)
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x17);
                    return 1;
                case 16: // 0x279
                    distLimit = 9.0f;
                    if (!(gameLevel(0x264F7CU) >= 2))
                    {
                        distLimit = 6.25f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if (((irand(0x264FACU) % 6U) != 0) && (call(C::func_0012C4F0, 0x264FD0U, {word(pl)}) == 0))
                        {
                            if (call(C::IsByte2F5Eq7_WhenByte2F4Zero_10B670, 0x264FE0U, {word(pl)}) == 0)
                            {
                                goto block_510;
                            }
                            if (!(irand(0x264FF0U) & 1))
                            {
                                goto block_510;
                            }
                        }
                        if (call(C::func_00270D00, 0x265004U, {this->s()}) != 0)
                        {
                            setAction(0x4B);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                    block_510:
                        if ((irand(0x265014U) % 3U) == 0)
                        {
                            setAction(0x4A);
                            return 1;
                        }
                        if (irand(0x265038U) & 1)
                        {
                            setAction(0x16);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 20.25f)))
                    {
                        break;
                    }
                    if ((irand(0x26508CU) % 6U) != 0)
                    {
                        setAction(0x17);
                        return 1;
                    }
                    if (call(C::func_00270D00, 0x2650B0U, {this->s()}) != 0)
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x17);
                    return 1;
                case 17: // 0x20C, 0x24F
                    distLimit = 6.25f;
                    if (!(gameLevel(0x2650DCU) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if (irand(0x26510CU) & 7)
                        {
                            setAction(0x15);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (call(C::func_00270D00, 0x265120U, {this->s()}) != 0)
                        {
                            setAction(0x4B);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    angLimit = byLevel(0x265138U, kConeByLevel); // jump table D_00444B30
                    angLimit = cone(angLimit);
                    if (!(flt(unk768(), angLimit)))
                    {
                        break;
                    }
                    if (gameLevel(0x2651C4U) < 2)
                    {
                        break;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    setAction(0x17);
                    return 1;
                case 18: // 0x20E
                    distLimit = 6.25f;
                    if (!(gameLevel(0x265230U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if (irand(0x265260U) & 1)
                        {
                            setAction(0x28);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    if (call(C::func_00294A78, 0x2652B4U, {word(kManage)}) != 0)
                    {
                        break;
                    }
                    mgr<int8_t>(0x541u) = -0x6A;
                    angLimit = byLevel(0x2652CCU, kConeByLevel); // jump table D_00444B50
                    angLimit = cone(angLimit);
                    if (!(flt(unk768(), angLimit)))
                    {
                        break;
                    }
                    if (!(irand(0x265358U) & 1))
                    {
                        setAction(0x27);
                        backEdge(this->env);
                        return 1;
                    }
                    if (gameLevel(0x26536CU) >= 2)
                    {
                        setAction(0x17);
                        backEdge(this->env);
                        return 1;
                    }
                    setAction(0x27);
                    backEdge(this->env);
                    return 1;
                    setAction(0x17);
                    return 1;
                case 19: // 0x20B
                    distLimit = 6.25f;
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (gameLevel(0x2653A4U) < 2)
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (irand(0x2653B8U) & 3)
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x16);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 20: // 0x21A, 0x21B, 0x21D, ... (13 kinds)
                    distLimit = 6.25f;
                    if (!(gameLevel(0x2653E0U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (!(emNo() < 0x22C))
                    {
                        if (!(emNo() < 0x230) && (emNo() != 0x25A))
                        {
                            goto block_566;
                        }
                        if (irand(0x265430U) & 1)
                        {
                            setAction(0x16);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                    }
                block_566:
                    if ((irand(0x265444U) & 7) && (call(C::func_0012C4F0, 0x265458U, {word(pl)}) == 0))
                    {
                        if (call(C::IsByte2F5Eq7_WhenByte2F4Zero_10B670, 0x265468U, {word(pl)}) == 0)
                        {
                            setAction(0x15);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        if (!(irand(0x265478U) & 1))
                        {
                            setAction(0x15);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                    }
                    if (call(C::func_00270D00, 0x26548CU, {this->s()}) != 0)
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 21: // 0x225, 0x24D
                    distLimit = 6.25f;
                    if (!(gameLevel(0x2654B8U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if (irand(0x2654E8U) & 1)
                        {
                            setAction(0x16);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (emNo() != 0x225)
                    {
                        break;
                    }
                    angLimit = byLevel(0x265510U, kConeByLevel); // jump table D_00444B70
                    angLimit = cone(angLimit);
                    if (!(flt(unk768(), angLimit)))
                    {
                        break;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    if (gameLevel(0x2655D8U) < 2)
                    {
                        break;
                    }
                    setAction(0x17);
                    return 1;
                case 22: // 0x21C
                    distLimit = 6.25f;
                    if (!(gameLevel(0x265600U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (!(irand(0x265630U) & 3))
                    {
                        setAction(0x16);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (weapon366() == 0)
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if ((irand(0x265654U) % 3U) == 0)
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 23: // 0x252
                    distLimit = 6.25f;
                    if (!(gameLevel(0x26568CU) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (call(C::Obj0000_IsSet_Field_15F4_Bit_1000_12C530, 0x2656BCU, {word(pl)}) != 0)
                    {
                        setAction(0x15);
                        return 1;
                    }
                    if ((irand(0x2656CCU) & 7) && (call(C::func_0012C4F0, 0x2656E0U, {word(pl)}) == 0))
                    {
                        if (call(C::IsByte2F5Eq7_WhenByte2F4Zero_10B670, 0x2656F0U, {word(pl)}) == 0)
                        {
                            goto block_610;
                        }
                        if (!(irand(0x265700U) & 1))
                        {
                            goto block_610;
                        }
                    }
                    if (call(C::func_00270D00, 0x265714U, {this->s()}) != 0)
                    {
                        setAction(0x4B);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                block_610:
                    if (!(irand(0x265724U) & 7))
                    {
                        setAction(0x33);
                        emFlags() = emFlags() | 0x800000;
                        return 1;
                    }
                    if (!(irand(0x265754U) & 7))
                    {
                        setAction(0x45);
                        emFlags() = emFlags() | 0x800000;
                        return 1;
                    }
                    if (mode() == 1)
                    {
                        if (irand(0x265794U) & 1)
                        {
                            setAction(0x33);
                            emFlags() = emFlags() | 0x800000;
                            return 1;
                        }
                        setAction(0x45);
                        emFlags() = emFlags() | 0x800000;
                        return 1;
                    }
                    if (!(irand(0x2657E0U) & 7))
                    {
                        setAction(0x2C);
                        return 1;
                    }
                    if (irand(0x2657F4U) & 1)
                    {
                        setAction(0x16);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 24: // 0x205, 0x207, 0x208, ... (4 kinds)
                    distLimit = 6.25f;
                    if (!(gameLevel(0x26581CU) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if ((emNo() == 0x208) && (fle(idleTimer(), 0.0f)) && !(irand(0x265874U) & 3))
                    {
                        setAction(0x2D);
                        idleTimer() = 300.0f;
                        return 1;
                    }
                    if (!(irand(0x2658A0U) & 3))
                    {
                        setAction(0xA, 1);
                        return 1;
                    }
                    if ((fx4() != 0u) && (call(C::Obj1D00_IsSet_Byte_2F4_EqFour_Byte_2F5_1D0B08, 0x2658D0U, {word(fx4())}) != 0))
                    {
                        setAction(0x2B);
                        return 1;
                    }
                    if (!(irand(0x2658E0U) & 1))
                    {
                        setAction(0x15);
                    }
                    else
                    {
                        setAction(0x2B);
                    }
                    wake(0x267C70U, 0x64);
                    return 1;
                case 25: // 0x206
                    distLimit = 16.0f;
                    if (!(gameLevel(0x265920U) >= 2))
                    {
                        distLimit = 12.25f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 26: // 0x241
                    distLimit = 6.25f;
                    if (!(gameLevel(0x265964U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (irand(0x265994U) & 3)
                    {
                        if (call(C::IsByte2F5Eq7_WhenByte2F4Zero_10B670, 0x2659A8U, {word(pl)}) == 0)
                        {
                            goto block_650;
                        }
                        if (!(irand(0x2659B8U) & 1))
                        {
                            goto block_650;
                        }
                    }
                    if (call(C::func_00270D00, 0x2659CCU, {this->s()}) != 0)
                    {
                        setAction(0x4B);
                        return 1;
                    }
                block_650:
                    if (irand(0x2659DCU) & 1)
                    {
                        setAction(0x16);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 27: // 0x209
                    distLimit = 20.25f;
                    if (!(gameLevel(0x265A04U) >= 2))
                    {
                        distLimit = 16.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (irand(0x265A34U) & 1)
                    {
                        setAction(0x16);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 28: // 0x21F
                    distLimit = 20.25f;
                    if (!(gameLevel(0x265A5CU) >= 2))
                    {
                        distLimit = 16.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    if (emFlags2() & 0x100000)
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (irand(0x265A9CU) & 1)
                    {
                        setAction(0x16);
                        return 1;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 29: // 0x212, 0x219, 0x230, ... (43 kinds) + the rest
                    distLimit = 6.25f;
                    if (!(gameLevel(0x265AC4U) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (!(flt(playerDist(), distLimit)))
                    {
                        break;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 30: // 0x20F
                    if (!(flt(playerDist(), 20.25f)))
                    {
                        break;
                    }
                    if ((flt(0.0f, unk1714())) || (irand(0x265B38U) & 1))
                    {
                        if (flt(6.25f, playerDist()))
                        {
                            if (call(C::func_00270D00, 0x265B6CU, {this->s()}) == 0)
                            {
                                break;
                            }
                            if (irand(0x265B7CU) & 1)
                            {
                                setAction(0x4B);
                                backEdge(this->env);
                                return 1;
                            }
                            setAction(0x63);
                            backEdge(this->env);
                            return 1;
                            setAction(0x4B);
                            backEdge(this->env);
                            return 1;
                        }
                        if (irand(0x265B98U) & 1)
                        {
                            setAction(0x15);
                            return 1;
                        }
                        {
                            setAction(0xA, 1);
                            return 1;
                        }
                    }
                    if (irand(0x265BC0U) & 1)
                    {
                        setAction(0xA, 1);
                        backEdge(this->env);
                        return 1;
                    }
                    setAction(0x34);
                    backEdge(this->env);
                    return 1;
                case 31: // 0x210, 0x226
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    if (!(irand(0x265C0CU) & 1))
                    {
                        backEdge(this->env);
                        return 1;
                    }
                    setAction(0x15);
                    return 1;
                case 32: // 0x211
                    if (!(call(C::cOmBase_countGroupsInAction211, 0x265C28U, {this->s()}) >= 2) && (call(C::getItemNumInRoom, 0x265C3CU, {}) < 0xAU))
                    {
                        setAction(0x84);
                        return 1;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    if (call(C::func_00273960, 0x265C78U, {this->s()}, {6.0f}) != 0)
                    {
                        return 1;
                    }
                    {
                        setAction(0xA, 1);
                        return 1;
                    }
                case 33: // 0x270, 0x271, 0x272, ... (5 kinds)
                    if ((irand(0x265C98U) & 1) || (unk186B() == 3))
                    {
                        if (irand(0x265CB8U) & 1)
                        {
                            if (call(C::func_00294488, 0x265CCCU, {word(kManage)}) != 0)
                            {
                                return 1;
                            }
                            goto block_696;
                        }
                        if (call(C::func_00293C40, 0x265CE8U, {word(kManage), word(0u)}) != 0)
                        {
                            return 1;
                        }
                    }
                    else if (call(C::func_00293C40, 0x265CE8U, {word(kManage), word(1u)}) != 0)
                    {
                        return 1;
                    }
                block_696:
                    if (call(C::func_002937C0, 0x265CFCU, {word(kManage), this->s()}) != 0)
                    {
                        return 1;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    kind = byLevel(0x265D2CU, kKindByLevel); // jump table D_00444B90
                    if (!(static_cast<uint32_t>(unk16D8()) >= kind) && (flt(9.0f, playerDist())))
                    {
                        setAction(0x37);
                        return 1;
                    }
                    if (!(flt(playerDist(), 6.25f)))
                    {
                        break;
                    }
                    if (irand(0x265DC8U) & 3)
                    {
                        setAction(0x15);
                        return 1;
                    }
                    {
                        setAction(0xA, 1);
                        return 1;
                    }
                case 34: // 0x220, 0x222
                    if (!(flt(playerDist(), 9.0f)))
                    {
                        break;
                    }
                    if (gameLevel(0x265E10U) >= 2 && (irand(0x265E24U) % 5U) == 3)
                    {
                        setAction(0x16);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    else
                    {
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                case 35: // 0x221
                    if (!(flt(playerDist(), 9.0f)))
                    {
                        break;
                    }
                    setAction(0x15);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 36: // 0x223
                    distLimit = 9.0f;
                    if (weapon36D() == 0)
                    {
                        distLimit = 2.25f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if (((irand(0x265EACU) % 3U) == 0) && (call(C::func_00270D00, 0x265ED0U, {this->s()}) != 0))
                        {
                            setAction(0x4B);
                            return 1;
                        }
                        if (weapon36D() != 0)
                        {
                            setAction(0x16);
                        }
                        else
                        {
                            if (((irand(0x265EECU) % 3U) == 0) && (call(C::func_00270D00, 0x265F10U, {this->s()}) != 0))
                            {
                                setAction(0x4B);
                                return 1;
                            }
                            if (weapon36D() != 0)
                            {
                                setAction(0x16);
                            }
                            else if (irand(0x265F2CU) & 1)
                            {
                                setAction(0x16);
                            }
                            else
                            {
                                setAction(0x15);
                            }
                        }
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (weapon36D() == 0)
                    {
                        break;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    if (!(irand(0x265FA0U) & 1) || unk16E0() > 0)
                    {
                        setAction(0x17);
                        backEdge(this->env);
                        return 1;
                    }
                    setAction(0x24);
                    unk16E0() = 0x12C;
                    backEdge(this->env);
                    return 1;
                case 37: // 0x256, 0x27E
                    distLimit = 6.25f;
                    if (!(gameLevel(0x265FECU) >= 2))
                    {
                        distLimit = 4.0f;
                    }
                    if (flt(playerDist(), distLimit))
                    {
                        if ((irand(0x26601CU) & 3) && (call(C::func_0012C4F0, 0x266030U, {word(pl)}) == 0))
                        {
                            if (call(C::IsByte2F5Eq7_WhenByte2F4Zero_10B670, 0x266040U, {word(pl)}) == 0)
                            {
                                goto block_745;
                            }
                            if (!(irand(0x266050U) & 1))
                            {
                                goto block_745;
                            }
                        }
                        if (call(C::func_00270D00, 0x266064U, {this->s()}) != 0)
                        {
                            setAction(0x4B);
                            return 1;
                        }
                    block_745:
                        if (irand(0x266074U) & 1)
                        {
                            setAction(0x16);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                        setAction(0x15);
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        break;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        break;
                    }
                    if (irand(0x2660C8U) & 3)
                    {
                        setAction(0x17);
                        backEdge(this->env);
                        return 1;
                    }
                    setAction(0x16);
                    backEdge(this->env);
                    return 1;
                    setAction(0x17);
                    backEdge(this->env);
                    return 1;
                case 38: // 0x26A
                    if ((sub0() != 0u) && (call(C::Obj2810_GetField1560_Bit0, 0x2660F0U, {word(sub0())}) != 0))
                    {
                        break;
                    }
                    if ((flt(36.0f, playerDist())) && ((irand(0x266120U) % 3U) == 0) && (sub0() != 0u))
                    {
                        call(C::Obj2810_ClearState_5, 0x266150U, {word(sub0())});
                        return 0;
                    }
                    if ((fle(idleTimer(), 0.0f)) && !(call(C::getItemNumInRoom, 0x266178U, {}) >= 5U))
                    {
                        count = call(C::func_002919C0, 0x266194U, {word(kManage), word(0x220u), word(0x220u)}) +
                                call(C::func_002919C0, 0x2661A8U, {word(kManage), word(0x220u), word(0x221u)});
                        if (!((count + call(C::func_002919C0, 0x2661BCU, {word(kManage), word(0x220u), word(0x222u)})) >= 2))
                        {
                            setAction(0xAC);
                            {
                                idleTimer() = 5400.0f;
                                return 1;
                            }
                        }
                    }
                    const uint32_t geneForAnchor = player(0x2661F4U);
                    const uint32_t geneAtPos = mem<uint32_t>(geneForAnchor + 0xF0u);
                    anchorDist = callF(C::capVu0MagnitudeSqXZ, 0x266204U, {word(geneAtPos), word(kAnchor)});
                    if (!(unk16E0() > 0))
                    {
                        if (!(flt(64.0f, anchorDist)))
                        {
                            goto block_776;
                        }
                        if (flt(100.0f, playerDist()) && (irand(0x266250U) & 1))
                        {
                            setAction(0xA2);
                            return 1;
                        }
                        unk16E0() = 0x258;
                        setAction(0xA9);
                        return 1;
                    }
                block_776:
                    if (flt(playerDist(), 36.0f))
                    {
                        if (!(irand(0x266290U) & 7) && (sub0() != 0u))
                        {
                            backEdge(this->env);
                            call(C::Obj2810_ClearState_5, 0x266150U, {word(sub0())});
                            return 0;
                        }
                        switch (irand(0x2662B0U) % 5U)
                        { /* jump table D_00444BB0 */
                        case 0:
                        default:
                            setAction(0xA3);
                            backEdge(this->env);
                            return 1;
                        case 1:
                            setAction(0xA3);
                            backEdge(this->env);
                            return 1;
                        case 2:
                            setAction(0xA4);
                            backEdge(this->env);
                            return 1;
                        case 3:
                        case 4:
                            setAction(0xAA);
                            backEdge(this->env);
                            return 1;
                        }
                    }
                    if (flt(100.0f, playerDist()))
                    {
                        if (!((hpMax() / 2) < hp()))
                        {
                            pick = irand(0x266354U) % 3U;
                        }
                        else
                        {
                            pick = irand(0x266378U) & 1;
                        }
                        switch (pick)
                        {
                        case 1:
                            setAction(0xAB);
                            backEdge(this->env);
                            return 1;
                        case 2:
                            setAction(0xA8);
                            backEdge(this->env);
                            return 1;
                        case 0:
                        default:
                            setAction(0xA6);
                            backEdge(this->env);
                            return 1;
                        }
                        setAction(0xA6);
                        backEdge(this->env);
                        return 1;
                    }
                }
                if (unk16E0() != 0)
                {
                    return 0;
                }
                switch (group(k444BD0, 0x205, emNo()))
                {       // jump table
                case 0: // 0x214, 0x215
                    if (!(flt(9.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        return 0;
                    }
                    if (gameLevel(0x266424U) < 2)
                    {
                        return 0;
                    }
                    if (!((irand(0x266438U) ^ 1) & 1))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    unk16E0() = 0x12C;
                    setAction(0x17);
                    return 1;
                case 1: // 0x228
                    if (!(flt(12.25f, playerDist())))
                    {
                        return 0;
                    }
                    if (emFlags2() & 8)
                    {
                        setAction(0x10);
                    }
                    else
                    {
                        setAction(0xF);
                    }
                    unk16E0() = 0x12C;
                    return 1;
                case 2: // 0x250, 0x251
                    level4 = gameLevel(0x2664A8U);
                    if (!levelIs2to5(level4))
                    {
                        goto block_827;
                    }
                    if (!(flt(12.25f, playerDist())))
                    {
                        goto block_827;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        goto block_827;
                    }
                    if (((irand(0x26650CU) % 3U) == 0) || (emFlags2() & 0x800))
                    {
                        unk16E0() = 0x12C;
                        emFlags2() = emFlags2() & 0xFFFFF7FF;
                        if ((flt(12.25f, playerDist())) && (flt(playerDist(), 20.25f)) && ((irand(0x266580U) % 3U) == 0))
                        {
                            setAction(0x1E);
                            return 1;
                        }
                        if (flt(49.0f, playerDist()) || (irand(0x2665CCU) & 1))
                        {
                            if (emNo() == 0x251 && (irand(0x2665F0U) & 3))
                            {
                                setAction(0x23, 1);
                            }
                            else
                            {
                                setAction(0x23);
                            }
                        }
                        else
                        {
                            setAction(0x20);
                        }
                        backEdge(this->env);
                        return 1;
                    }
                    unk16E0() = 0x1E;
                case 3: // 0x20A, 0x247
                block_827:
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        return 0;
                    }
                    if (!(flt(36.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if (((irand(0x26667CU) % 3U) != 0) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    level5 = gameLevel(0x2666C4U);
                    if (level5 == 5)
                    {
                        goto block_844;
                    }
                    if (irand(0x2666E8U) & 3)
                    {
                        setAction(0x1A);
                        goto block_852;
                    }
                    if (static_cast<uint32_t>(emNo() - 0x250) < 2u && (irand(0x266710U) & 1))
                    {
                        if (emNo() == 0x251 && (irand(0x266730U) & 3))
                        {
                            setAction(0x23, 1);
                        }
                        else
                        {
                            setAction(0x23);
                        }
                    }
                    else
                    {
                        setAction(0x19);
                    }
                    goto block_852;
                block_844:
                    if (static_cast<uint32_t>(emNo() - 0x250) < 2u && (irand(0x26675CU) & 1))
                    {
                        if (emNo() == 0x251 && (irand(0x26677CU) & 3))
                        {
                            setAction(0x23, 1);
                        }
                        else
                        {
                            setAction(0x23);
                        }
                    }
                    else
                    {
                        setAction(0x19);
                    }
                block_852:
                    unk16E0() = 0x12C;
                    return 1;
                case 4: // 0x245
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        return 0;
                    }
                    if (!(flt(36.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 100.0f)))
                    {
                        return 0;
                    }
                    if (((irand(0x266828U) % 3U) != 0) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    {
                        emFlags2() = emFlags2() & 0xFFFFF7FF;
                        setAction(0x1C);
                        unk16E0() = 0x12C;
                        return 1;
                    }
                case 5: // 0x260
                    if (!(flt(12.25f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if (((irand(0x2668C4U) % 3U) != 0) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    unk16E0() = 0x12C;
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    if ((flt(playerDist(), 25.0f)) && (irand(0x266928U) & 1))
                    {
                        setAction(0x16);
                        return 1;
                    }
                    if (irand(0x26693CU) & 1)
                    {
                        setAction(0x23);
                        backEdge(this->env);
                        return 1;
                    }
                    setAction(0x1A);
                    backEdge(this->env);
                    return 1;
                case 6: // 0x264
                    if (flt(0.0f, idleTimer()))
                    {
                        return 0;
                    }
                    if (!(flt(49.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if (subA() == 0u)
                    {
                        return 0;
                    }
                    if (call(C::Obj0000_Get_Field_1560_Bit0_27DD00, 0x2669CCU, {word(subA())}) != 0)
                    {
                        return 0;
                    }
                    if (((irand(0x2669DCU) % 3U) != 0) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    if (irand(0x266A1CU) & 1)
                    {
                        setAction(0x45);
                        return 1;
                    }
                    unk16E0() = 0x12C;
                    setAction(0x1A);
                    return 1;
                case 7: // 0x265
                    if (flt(0.0f, idleTimer()))
                    {
                        return 0;
                    }
                    if (emFlags2() & 0x20000000)
                    {
                        if (!(flt(16.0f, playerDist())))
                        {
                            return 0;
                        }
                        if (!(flt(playerDist(), 144.0f)))
                        {
                            return 0;
                        }
                        step4 = byLevel(0x266AB4U, kStepByLevel); // jump table D_00444DC0
                        if (static_cast<uint32_t>(irand(0x266B00U) & 0x1Fu) >= step4)
                        {
                            unk16E0() = 0x1E;
                            return 0;
                        }
                        if (irand(0x266B18U) & 1)
                        {
                            setAction(0x17);
                        }
                        else
                        {
                            setAction(0x31);
                        }
                        unk16E0() = 0x384;
                        return 1;
                    }
                    if (!(flt(25.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 49.0f)))
                    {
                        return 0;
                    }
                    if ((irand(0x266B80U) % 5U) != 3)
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (irand(0x266BA8U) & 1)
                    {
                        setAction(0x30);
                    }
                    else
                    {
                        setAction(0x17);
                    }
                    unk16E0() = 0x12C;
                    return 1;
                case 8: // 0x278
                    if (mem<uint16_t>(0x747A50u) != 0x303)
                    {
                        return 0;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (hp() >= (hpMax() / 2))
                    {
                        return 0;
                    }
                    if (!(fle(unk1728(), 0.0f)))
                    {
                        return 0;
                    }
                    setAction(0x8C);
                    return 1;
                case 9: // 0x20C, 0x24F
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        return 0;
                    }
                    if (!(flt(36.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if (((irand(0x266CB4U) % 3U) != 0) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    {
                        emFlags2() = emFlags2() & 0xFFFFF7FF;
                        setAction(0x19);
                        unk16E0() = 0x12C;
                        return 1;
                    }
                case 10: // 0x20D
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        return 0;
                    }
                    if (!(flt(36.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if (((irand(0x266D70U) % 3U) != 0) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    {
                        emFlags2() = emFlags2() & 0xFFFFF7FF;
                        setAction(0x25);
                        unk16E0() = 0x12C;
                        return 1;
                    }
                case 11: // 0x20E
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if (call(C::func_00294A78, 0x266E2CU, {word(kManage)}) != 0)
                    {
                        return 0;
                    }
                    if (((irand(0x266E3CU) % 3U) != 0) && !(emFlags2() & 0x800))
                    {
                        goto block_1089;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    mgr<int8_t>(0x541u) = -0x6A;
                    {
                        setAction(0x27);
                        unk16E0() = 0x12C;
                        return 1;
                    }
                case 12: // 0x213, 0x217
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if (call(C::func_00294A78, 0x266F00U, {word(kManage)}) != 0)
                    {
                        return 0;
                    }
                    if (((irand(0x266F10U) % 3U) != 0) && !(emFlags2() & 0x800))
                    {
                        goto block_1089;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    mgr<int8_t>(0x541u) = -0x6A;
                    {
                        setAction(0x49);
                        unk16E0() = 0x12C;
                        return 1;
                    }
                case 13: // 0x20B
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (irand(0x266FD4U) & 1)
                    {
                        setAction(0x1F);
                    }
                    else
                    {
                        setAction(0x1B);
                    }
                    unk16E0() = 0x12C;
                    return 1;
                case 14: // 0x20F
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        return 0;
                    }
                    if (!(fle(unk1714(), 0.0f)))
                    {
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 36.0f)))
                    {
                        return 0;
                    }
                    if (hp() < (hpMax() / 2))
                    {
                        setAction(0x36);
                        return 1;
                    }
                    if ((irand(0x2670A4U) & 1) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 1;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    if ((irand(0x2670D4U) & 1) || flt(64.0f, playerDist()))
                    {
                        setAction(0x34);
                    }
                    else
                    {
                        setAction(0x63);
                    }
                    wake(0x267C70U, 0x64);
                    return 1;
                case 15: // 0x210, 0x226
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 64.0f)))
                    {
                        return 0;
                    }
                    if (((irand(0x267180U) % 3U) != 0) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 1;
                    }
                    setAction(0x32);
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    wake(0x267C70U, 0x64);
                    return 1;
                case 16: // 0x270, 0x271, 0x272, ... (5 kinds)
                    if (!(flt(36.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if (gameLevel(0x267224U) < 2)
                    {
                        return 0;
                    }
                    if (!(fle(idleTimer(), 0.0f)))
                    {
                        return 0;
                    }
                    if (!(irand(0x267254U) & 3) || (emFlags2() & 0x800))
                    {
                        idleTimer() = 300.0f;
                        {
                            emFlags2() = emFlags2() & 0xFFFFF7FF;
                            setAction(0x38);
                            return 1;
                        }
                    }
                    idleTimer() = 30.0f;
                    return 0;
                case 17: // 0x205, 0x207, 0x224
                    if (!(flt(6.25f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if ((irand(0x2672F4U) & 1) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    if ((irand(0x267324U) & 3) && (flt(16.0f, playerDist())) && (call(C::func_00294A78, 0x267358U, {word(kManage)}) == 0) &&
                        (flt(plTurn, cone(0.5235988f))))
                    {
                        switch (irand(0x267388U) & 1)
                        {
                        default:
                        case 0:
                            setAction(0xC);
                            break;
                        case 1:
                            setAction(0x11);
                            break;
                        }
                        wake(0x267C70U, 0x64);
                        return 1;
                    }
                    if (plUnk690() != this->self)
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (!(flt(playerDist(), 36.0f)))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (irand(0x267408U) & 1)
                    {
                        mode() = 0;
                        phase() = 0x29;
                        step() = 0;
                    }
                    else
                    {
                        mode() = 0;
                        phase() = 0xD;
                        step() = 0;
                    }
                    stepArg() = 0;
                    wake(0x267C70U, 0x64);
                    return 1;
                case 18: // 0x241
                    if (!(flt(9.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        return 0;
                    }
                    if (!(irand(0x267478U) & 1))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    unk16E0() = 0x12C;
                    setAction(0x17);
                    return 1;
                case 19: // 0x206
                    if (plUnk690() != this->self)
                    {
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 36.0f)))
                    {
                        return 0;
                    }
                    if ((irand(0x2674DCU) & 1) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    if (irand(0x26750CU) & 1)
                    {
                        setAction(0x29);
                    }
                    else
                    {
                        setAction(0xD);
                    }
                    wake(0x267C70U, 0x64);
                    return 1;
                case 20: // 0x208
                    if (!(flt(6.25f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if ((irand(0x26757CU) & 1) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    if (!(irand(0x2675ACU) & 3))
                    {
                        goto block_1022;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        goto block_1023;
                    }
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        goto block_1022;
                    }
                    if (fx4() == 0u)
                    {
                        goto block_1022;
                    }
                    if (call(C::Obj1D00_IsSet_Byte_2F4_EqFour_Byte_2F5_1D0B08, 0x267608U, {word(fx4())}) != 0)
                    {
                        goto block_1022;
                    }
                    setAction(0xE);
                    wake(0x267C70U, 0x64);
                    return 1;
                T2A:
                    setAction(0x2A);
                    wake(0x267C70U, 0x64);
                    return 1;
                block_1022:
                block_1023:
                    if (flt(playerDist(), 16.0f))
                        goto T2A;
                    unk16E0() = 0x1E;
                    return 0;
                case 21: // 0x220
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if ((irand(0x267680U) & 3) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    level6 = gameLevel(0x2676BCU);
                    if (!levelIs2to5(level6))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    setAction(0x23, 2);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 22: // 0x221, 0x222
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if ((irand(0x267744U) & 3) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    level7 = gameLevel(0x267780U);
                    if (!levelIs2to5(level7))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    setAction(0x2E);
                    wake(0x267C70U, 0x64);
                    return 1;
                case 23: // 0x223
                    if (!(flt(9.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 36.0f)))
                    {
                        return 0;
                    }
                    unk16E0() = 0x1E;
                    if ((irand(0x2677ECU) % 5U) != 3)
                    {
                        return 0;
                    }
                    unk16E0() = 0x12C;
                    setAction(0x24);
                    return 1;
                case 24: // 0x21A, 0x21B, 0x21D, ... (12 kinds)
                    if ((emNo() == 0x22C) || (emNo() == 0x25A))
                    {
                        if ((flt(6.25f, playerDist())) && (flt(playerDist(), 12.25f)) && !(gameLevel(0x267870U) < 2))
                        {
                            setAction(0x17);
                            return 1;
                        }
                    }
                    if (weapon366() == 0)
                    {
                        goto block_1056;
                    }
                block_1054:
                    if (!(flt(playerDist(), 25.0f)))
                    {
                        return 0;
                    }
                    goto block_1099;
                block_1056:
                    if (unk186B() < 4u)
                    {
                        return 0;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 25.0f)))
                    {
                        return 0;
                    }
                    if (emNo() == 0x21B)
                    {
                        return 0;
                    }
                    if (emNo() == 0x22D)
                    {
                        return 0;
                    }
                    if (irand(0x26791CU) & 3)
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (call(C::func_00270D00, 0x267930U, {this->s()}) == 0)
                    {
                        return 0;
                    }
                    unk16E0() = 0x12C;
                    setAction(0x4B);
                    return 1;
                case 25: // 0x249, 0x24E
                    if (weapon366() != 0)
                    {
                        backEdge(this->env);
                        goto block_1054;
                    }
                    if (emFlags() & 0x200)
                    {
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 36.0f)))
                    {
                        return 0;
                    }
                    if (hp() >= hpMax() / 3)
                    {
                        return 0;
                    }
                    if (!(irand(0x2679C4U) & 1))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    effectParam(kParam, scaleY());
                    call(C::SetEffect, 0x267A68U,
                         {word(0x58u), word(0xB1u), this->s(), word(this->localAddress(kParam)), word(0xBu), word(0xFFFFFFFFu)}); // EFFECT_FOLLOW_OWNER
                    unk16EC() = 0x3E7;
                    unk770() = 90.0f;
                    setAction(0x36);
                    unk1718() = 0;
                    return 1;
                case 26: // 0x22F
                    angLimit = 25.0f;
                    if (flt(playerDist(), angLimit) && weapon366() != 0)
                    {
                        setAction(0x48);
                        wake(0x267C98U, 0x64);
                        unk16E0() = 0x1E;
                        return 1;
                    }
                    if (!(flt(6.25f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 225.0f)))
                    {
                        return 0;
                    }
                    if ((irand(0x267B00U) & 1) && !(emFlags2() & 0x800))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    emFlags2() = emFlags2() & 0xFFFFF7FF;
                    if (!(irand(0x267B30U) & 3))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (!(flt(plTurn, cone(0.5235988f))))
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (fx4() == 0u)
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    if (call(C::Obj1D00_IsSet_Byte_2F4_EqFour_Byte_2F5_1D0B08, 0x267B90U, {word(fx4())}) != 0)
                    {
                        unk16E0() = 0x1E;
                        return 0;
                    }
                    setAction(0xE);
                    wake(0x267C70U, 0x64);
                    return 1;
                block_1089:
                    unk16E0() = 0x1E;
                    return 0;
                case 27: // 0x21C
                    if (!(flt(playerDist(), 20.25f)))
                    {
                        return 0;
                    }
                    if (weapon366() == 0)
                    {
                        return 0;
                    }
                    if ((irand(0x267BE0U) % 3U) == 0)
                    {
                        if (hp() < (hpMax() / 2))
                        {
                            setAction(0x16);
                            wake(0x267C70U, 0x64);
                            return 1;
                        }
                    }
                    if ((irand(0x267C2CU) % 3U) != 0)
                    {
                        setAction(0x48);
                        wake(0x267C98U, 0x64);
                        unk16E0() = 0x1E;
                        return 1;
                    }
                    setAction(0x4B);
                    wake(0x267C70U, 0x64);
                    return 1;
                block_1099:
                    setAction(0x48);
                    wake(0x267C98U, 0x64);
                    unk16E0() = 0x1E;
                    return 1;
                case 28: // 0x252
                    if (call(C::Obj0000_IsSet_Field_15F4_Bit_1000_12C530, 0x267CB0U, {word(pl)}) != 0)
                    {
                        return 0;
                    }
                    if ((flt(9.0f, playerDist())) && (flt(playerDist(), 25.0f)))
                    {
                        if (!(irand(0x267CFCU) & 3) && (call(C::func_00270D00, 0x267D10U, {this->s()}) != 0))
                        {
                            setAction(0x4B);
                            return 1;
                        }
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    setAction(0x23);
                    return 1;
                case 29: // 0x275, 0x276
                    if ((emFlags2() & 0x100) && !(unk1869() <= 0) && (flt(9.0f, playerDist())))
                    {
                        setAction(0x39);
                        return 1;
                    }
                    if ((emFlags2() & 0x380) != 0)
                    {
                        return 0;
                    }
                    if (!(flt(9.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (unk17A8() < 0x1F)
                    {
                        return 0;
                    }
                    setAction(0x3A);
                    return 1;
                case 30: // 0x256, 0x27E
                    if (emFlags2() & 0x04000000)
                    {
                        return 0;
                    }
                    if (!(flt(16.0f, playerDist())))
                    {
                        return 0;
                    }
                    unk16E0() = 0x1C2;
                    setAction(0x23);
                    return 1;
                case 31: // 0x209
                    if (!(flt(36.0f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 64.0f)))
                    {
                        return 0;
                    }
                    angLimit = byLevel(0x267E44U, kConeByLevel); // jump table D_00444DE0
                    angLimit = cone(angLimit);
                    if (!(flt(unk768(), angLimit)))
                    {
                        return 0;
                    }
                    setAction(0x17);
                    unk16E0() = 0x96;
                    return 1;
                case 32: // 0x21F
                    if (emFlags2() & 0x100000)
                    {
                        return 0;
                    }
                    if ((flt(9.0f, playerDist())) && (fle(idleTimer(), 0.0f)))
                    {
                        if (!(call(C::func_002919C0, 0x267F24U, {word(kManage), word(actorId()), word(emNo())}) >= 2U))
                        {
                            setAction(0x8B);
                            return 1;
                        }
                    }
                    angLimit = byLevel(0x267F54U, kConeByLevel); // jump table D_00444E00
                    angLimit = cone(angLimit);
                    if (!(flt(unk768(), angLimit)))
                    {
                        return 0;
                    }
                    if (!(flt(12.25f, playerDist())))
                    {
                        return 0;
                    }
                    if (!(flt(playerDist(), 16.0f)))
                    {
                        return 0;
                    }
                    setAction(0x17);
                    unk16E0() = 0x96;
                    return 1;
                case 33: // 0x211, 0x212, 0x216, ... (62 kinds) + the rest
                    return 0;
                }
                return 0; // not reached: every group returns
            }
        };

        template <class Env> bool decide(Env &env, R5900Context *ctx)
        {
            Decide<Env> h(env, ctx);
            if (!h.begin())
                return false;
            ee::setS32(ctx, ee::v0, h.run());
            return h.leave();
        }
    } // namespace

    // Family "em_decision" (KAMITE_NATIVE_OFF=em_decision: the recompiled function with its hooks).
    void registerDecideNatives()
    {
        kamite::native::NativeFunction fn =
            handlerNative("func_00262AA8", 0x262AA8u, 0x55C0u, "em_decision", true, &guest::onFiber<&decide<RealEnv>>, &decide<ShadowEnv>);
        fn.returns = kamite::native::NativeFunction::kReturnsV0;
        kamite::native::registerFunction(fn);
    }
} // namespace kamite::game::enemies
