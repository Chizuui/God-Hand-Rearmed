// Enemies' hit reactions, mode 1 handlers (Native 60 FPS family "em_hits"; decomp src/cod/00102a80.c, 002580b8.c, 00258d80.c, 002591f8.c,
// 00259a88.c, 0025a3e8.c, 0025a920.c, 0025ab70.c, 0025adc0.c). Each is a step machine on cEm00's step byte (+0x2F6): step 0 picks a motion
// pair from the pack and starts it, the next steps play it and hand the enemy back to a phase.
//
// Frame-rate lines are marked [fr]; at k = 1 (30 FPS) they do nothing. At k > 1 they are the recompiled functions' hooks
// (recomp/kamite.toml): km_fps60_step_ft_* (the step stored where the code runs on into the next step: stepInto / nextStepInto),
// km_fps60_em_cd_* (exact timer loads: exactLoad).

#include "kamite/game/enemies/enemy_handler.h"
#include "kamite/game_options.h"

#include <cstring>
#include <iterator>

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::NativeFunction;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kSetPriority = 0x135210u; // cCollisionSolidManage_SetPriority(&D_00462FC0, self, n)
        constexpr uint32_t kSetActive = 0x1351D8u;   // cCollisionSolidManage_SetActive(&D_00462FC0, self, 0)
        constexpr uint32_t kBlendFrames = 0x276468u; // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kRecover = 0x2705D8u;     // func_002705D8(self)
        constexpr uint32_t kCounter = 0x274238u;     // func_00274238(self, 0)
        constexpr uint32_t kRelease = 0x26ECD0u;     // func_0026ECD0(self, 0)
        constexpr uint32_t kCollision = 0x462FC0u;   // D_00462FC0

        // kPair25AB70: jump table 0x4435a0, emNo 0x200..0x27e; out of range: group 7 (groups by target: 0=0x25abe4 .. 7=0x25ac54)
        constexpr uint8_t kPair25AB70[0x7f] = {7, 7, 7, 7, 7, 3, 3, 3, 3, 4, 1, 1, 1, 1, 1, 7, 7, 7, 7, 7, 0, 0, 7, 7, 1, 7, 0, 0, 0, 0, 0, 4, 5, 5, 5, 6, 3, 0, 7, 7, 7, 7, 7, 7, 0, 0, 0, 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 3, 7, 7, 7, 1, 1, 1, 0, 0, 7, 7, 0, 0, 0, 1, 1, 1, 0, 7, 7, 7, 7, 7, 7, 7, 0, 7, 7, 7, 7, 7, 2, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 1, 1, 7, 7, 7, 7, 7};
        // the pack's record offsets of each group
        constexpr uint32_t kPairOffsets25AB70[8][2] = {{0x1124u, 0x1128u}, {0x894u, 0x898u}, {0x894u, 0x898u}, {0x15CCu, 0x15D0u},
                                                       {0x15CCu, 0x15D0u}, {0x1BC0u, 0x1BC4u}, {0x2E34u, 0x2E38u}, {0x11Cu, 0x120u}};

        // kClass2591F8: jump table 0x442c40, emNo 0x205..0x27e; out of range: group 0
        // groups by target: 0=0x259288, 1=0x25929c, 2=0x2592b0, 3=0x2592c4, 4=0x2592d8, 5=0x2592ec, 6=0x259348, 7=0x25935c, 8=0x259370, 9=0x259384, 10=0x259398, 11=0x2593ac, 12=0x2593c0, 13=0x2593d4, 14=0x2593e8, 15=0x2593fc
        constexpr uint8_t kClass2591F8[0x7a] = {9, 9, 9, 9, 11, 4, 4, 4, 4, 4, 12, 12, 12, 0, 0, 1, 1, 0, 0, 4, 0, 15, 15, 15, 15, 15, 11, 13, 13, 13, 14, 9, 15, 12, 0, 0, 0, 0, 0, 15, 15, 15, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 2, 2, 2, 4, 4, 4, 15, 15, 0, 0, 15, 15, 15, 4, 5, 5, 15, 0, 0, 0, 3, 0, 0, 0, 15, 0, 0, 0, 0, 0, 6, 0, 0, 0, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 12, 12, 12, 12, 0, 0, 0, 4, 4, 0, 0, 0, 0, 3};
        // the pack's record offsets of each group
        constexpr uint32_t kPairOffsets2591F8[16][2] = {{0x640u, 0x644u},   {0x1B98u, 0x1B9Cu}, {0x36B0u, 0x36B4u}, {0x2BC0u, 0x2BC4u},
                                                        {0xB6Cu, 0xB70u},   {0xB6Cu, 0xB70u},   {0xB6Cu, 0xB70u},   {0x326Cu, 0x3270u},
                                                        {0x3724u, 0x3728u}, {0x17F0u, 0x17F4u}, {0x3B14u, 0x3B18u}, {0x3474u, 0x3478u},
                                                        {0xF24u, 0xF28u},   {0x640u, 0x644u},   {0x2EDCu, 0x2EE0u}, {0x13D0u, 0x13D4u}};

        // kClass25ADC0: jump table 0x4437a0, emNo 0x205..0x279; out of range: group 0
        // groups by target: 0=0x25ae44, 1=0x25ae54, 2=0x25ae64, 3=0x25ae74, 4=0x25ae84, 5=0x25ae94, 6=0x25aea4
        constexpr uint8_t kClass25ADC0[0x75] = {6, 6, 6, 6, 6, 1, 1, 1, 1, 1, 5, 5, 5, 0, 0, 4, 4, 0, 0, 1, 0, 4, 4, 4, 4, 4, 6, 0, 0, 0, 0, 6, 4, 5, 0, 0, 0, 0, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 1, 1, 1, 4, 4, 0, 0, 4, 4, 4, 1, 2, 2, 4, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 5, 5, 5, 5, 0, 0, 0, 1, 1};
        constexpr uint32_t kPairOffsets25ADC0[7][2] = {{0x124u, 0x128u}, {0x89Cu, 0x8A0u}, {0x89Cu, 0x8A0u}, {0x89Cu, 0x8A0u},
                                                       {0x112Cu, 0x1130u}, {0x124u, 0x128u}, {0x15D4u, 0x15D8u}};
        constexpr uint32_t kChkLine = 0x131E10u; // ChkLine(a, b, out, 0, kind, flags, 0, 0, five more on the stack)
        constexpr uint32_t kSetSolidFlags = 0x262750u; // func_00262750(self, 4)

        // kClass258D80: jump table 0x442a60, emNo 0x205..0x279; out of range: group 0
        // groups by target: 0=0x258df8, 1=0x258e24, 2=0x258e50, 3=0x258ec0, 4=0x258eec, 5=0x258f18, 6=0x258f44, 7=0x258f70, 8=0x258f9c, 9=0x258fc8, 10=0x258ff4, 11=0x259020, 12=0x25904c
        constexpr uint8_t kClass258D80[0x75] = {6, 6, 6, 6, 8, 1, 1, 1, 1, 1, 9, 9, 9, 0, 0, 0, 0, 0, 0, 1, 0, 12, 12, 12, 12, 12, 8, 10, 10, 10, 11, 6, 12, 9, 0, 0, 0, 0, 0, 12, 12, 12, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 1, 1, 1, 12, 12, 0, 0, 12, 12, 12, 1, 2, 2, 12, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9, 9, 9, 0, 0, 0, 1, 1};
        // the pack's record offsets of each group: the pair taken when irand() & 1, and the pair when not
        constexpr uint32_t kPairOffsets258D80[13][2][2] = {
            {{0x5F8u, 0x5FCu}, {0x600u, 0x604u}},     {{0xAF4u, 0xAF8u}, {0xAFCu, 0xB00u}},     {{0xAF4u, 0xAF8u}, {0xAFCu, 0xB00u}},
            {{0xAF4u, 0xAF8u}, {0xAFCu, 0xB00u}},     {{0x3300u, 0x3304u}, {0x3300u, 0x3304u}}, {{0x3818u, 0x381Cu}, {0x3818u, 0x381Cu}},
            {{0x1778u, 0x177Cu}, {0x1780u, 0x1784u}}, {{0x3ACCu, 0x3AD0u}, {0x3AD4u, 0x3AD8u}}, {{0x1778u, 0x177Cu}, {0x1780u, 0x1784u}},
            {{0xF24u, 0xF28u}, {0xF2Cu, 0xF30u}},     {{0x5F8u, 0x5FCu}, {0x600u, 0x604u}},     {{0x2E34u, 0x2E38u}, {0x2E3Cu, 0x2E40u}},
            {{0x1350u, 0x1354u}, {0x1358u, 0x135Cu}}};
        // the irand call's return address of each group
        constexpr uint32_t kRandRa258D80[13] = {0x258E00u, 0x258E2Cu, 0x258E58u, 0x258EC8u, 0x258EF4u, 0x258F20u, 0x258F4Cu,
                                                0x258F78u, 0x258FA4u, 0x258FD0u, 0x258FFCu, 0x259028u, 0x259054u};

        // kClass25A3E8: jump table 0x443390, emNo 0x205..0x27e; out of range: group 9
        // groups by target: 0=0x25a4f4, 1=0x25a504, 2=0x25a514, 3=0x25a56c, 4=0x25a57c, 5=0x25a590, 6=0x25a5a4, 7=0x25a5b4, 8=0x25a5c4, 9=0x25a5e4, 10=0x25a5fc
        constexpr uint8_t kClass25A3E8[0x7a] = {6, 6, 6, 6, 7, 1, 1, 1, 1, 1, 9, 9, 9, 9, 9, 9, 8, 9, 9, 1, 9, 8, 8, 8, 8, 8, 7, 9, 9, 9, 10, 6, 8, 9, 9, 9, 9, 9, 9, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 6, 9, 9, 9, 1, 1, 1, 8, 8, 9, 9, 8, 8, 8, 1, 2, 2, 8, 9, 9, 9, 0, 9, 9, 9, 8, 9, 9, 9, 9, 9, 3, 9, 9, 9, 4, 5, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 1, 1, 9, 9, 9, 9, 0};
        constexpr uint32_t kPairOffsets25A3E8[11][2] = {{0x2A28u, 0x2A2Cu}, {0xB5Cu, 0xB60u},   {0xB5Cu, 0xB60u},   {0xB5Cu, 0xB60u},
                                                        {0x326Cu, 0x3270u}, {0x3818u, 0x381Cu}, {0x17D0u, 0x17D4u}, {0x17D0u, 0x17D4u},
                                                        {0x13B0u, 0x13B4u}, {0x638u, 0x63Cu},   {0x2E34u, 0x2E38u}};
        // groups that mark the reaction as a counter (stepArg = 1): 264, 265, the 0x13B0 pair, 223
        constexpr bool kCounter25A3E8[11] = {false, false, false, false, true, true, false, false, true, false, true};
        constexpr uint32_t kKill = 0x274FE8u;      // func_00274FE8(self)
        constexpr uint32_t kHeldCheck = 0x2740D8u; // func_002740D8(self)
        constexpr uint32_t kReleaseTag = 0x26B1E8u; // ReleaseField6ECByTag564_26B1E8(self)

        // kPre259A88: jump table 0x443010, emNo 0x213..0x25a; out of range: 2. 0 = the 25% chance of step 2, 1 = the hard-level chance of step 8, 2 = neither
        constexpr uint8_t kPre259A88[0x48] = {1, 2, 2, 2, 1, 2, 2, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 0, 0, 0, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 0, 0, 2, 2, 0, 2, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 0};
        // kClass259A88: jump table 0x443170, emNo 0x205..0x279; out of range: group 0
        // groups by target: 0=0x259be0, 1=0x259c08, 2=0x259c30, 3=0x259ca0, 4=0x259cc8, 5=0x259cf0, 6=0x259d18, 7=0x259d40, 8=0x259d68, 9=0x259d90, 10=0x259db8, 11=0x259de0, 12=0x259e08
        constexpr uint8_t kClass259A88[0x75] = {6, 6, 6, 6, 8, 1, 1, 1, 1, 1, 9, 9, 9, 0, 0, 0, 0, 0, 0, 1, 0, 12, 12, 12, 12, 12, 8, 10, 10, 10, 11, 6, 12, 9, 0, 0, 0, 0, 0, 12, 12, 12, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 1, 1, 1, 12, 12, 0, 0, 12, 12, 12, 1, 2, 2, 12, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 3, 0, 0, 0, 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 9, 9, 9, 9, 0, 0, 0, 1, 1};
        // the pack's record offsets of each group: the pair taken when seqFlags & 0x200, and the pair when not
        constexpr uint32_t kPairOffsets259A88[13][2][2] = {
            {{0x618u, 0x61Cu}, {0x620u, 0x624u}},     {{0xB2Cu, 0xB30u}, {0xB34u, 0xB38u}},     {{0xB2Cu, 0xB30u}, {0xB34u, 0xB38u}},
            {{0xB2Cu, 0xB30u}, {0xB34u, 0xB38u}},     {{0x326Cu, 0x3270u}, {0x326Cu, 0x3270u}}, {{0x3818u, 0x381Cu}, {0x3818u, 0x381Cu}},
            {{0x17A8u, 0x17ACu}, {0x17A8u, 0x17ACu}}, {{0x3AECu, 0x3AF0u}, {0x3AECu, 0x3AF0u}}, {{0x17A8u, 0x17ACu}, {0x17A8u, 0x17ACu}},
            {{0xF54u, 0xF58u}, {0xF5Cu, 0xF60u}},     {{0x618u, 0x61Cu}, {0x618u, 0x61Cu}},     {{0x2E7Cu, 0x2E80u}, {0x2E7Cu, 0x2E80u}},
            {{0x1380u, 0x1384u}, {0x1388u, 0x138Cu}}};
        // the step-12 timer by (level - 1), jump table 0x443350: levels 1 and out of range 60, 2: 90, 3..5: 120
        constexpr uint32_t kFastRand259A88 = 0x31D000u; // fRand0_1()
        constexpr uint32_t kGameLevel = 0x1FA010u;      // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kCoreSave = 0x569B70u;       // D_00569B70
        constexpr uint32_t kPlayer = 0x2DB6B0u;         // Getplayer()
        constexpr uint32_t kTurnDest = 0x2DA038u;       // Turn_dest(from, rot, to, step): the turn toward, in f0
        constexpr uint32_t kAdjustTheta = 0x1F7D48u;    // Adjust_theta(rot): in f0
        constexpr uint32_t kArmSignal = 0x26BEF0u;      // func_0026BEF0(self, 0x12, 0)
        constexpr uint32_t kLinkState = 0x1D0698u;      // Obj1D00_SetState_7_E_a1(o, flag)
        constexpr uint32_t kLinkState14 = 0x1D06F8u;    // Obj1D00_SetState_7_14(o)
        constexpr uint32_t kLinkState10 = 0x1D06B8u;    // Obj1D00_SetState_7_10(o)
        constexpr uint32_t kLinkState12 = 0x1D06D8u;    // Obj1D00_SetState_7_12(o)

        // kStart2580B8: jump table 0x442670, emNo 0x205..0x27e; out of range: group 0
        // groups by target: 0=0x2581fc, 1=0x25820c, 2=0x25821c, 3=0x25822c, 4=0x25823c, 5=0x25824c, 6=0x25825c, 7=0x25826c, 8=0x25827c
        constexpr uint8_t kStart2580B8[0x7a] = {3, 3, 3, 3, 4, 2, 2, 2, 2, 2, 5, 5, 5, 0, 0, 0, 0, 0, 0, 2, 0, 7, 7, 7, 7, 7, 4, 6, 6, 6, 0, 3, 7, 5, 0, 0, 0, 0, 0, 7, 7, 7, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 2, 2, 2, 7, 7, 0, 0, 7, 7, 7, 2, 2, 2, 7, 0, 0, 0, 1, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 5, 5, 5, 5, 0, 0, 0, 2, 2, 0, 0, 0, 0, 1};
        constexpr uint32_t kPairOffsets2580B8Start[9][2] = {{0x5F0u, 0x5F4u},   {0x2908u, 0x290Cu}, {0xADCu, 0xAE0u},   {0x1770u, 0x1774u}, {0x1770u, 0x1774u},
                                                            {0xF1Cu, 0xF20u},   {0x5F0u, 0x5F4u},   {0x1348u, 0x134Cu}, {0x38A8u, 0x38ACu}};
        // kRest2580B8: jump table 0x442860, emNo 0x202..0x27e; out of range: group 0
        // groups by target: 0=0x25886c, 1=0x25887c, 2=0x25888c, 3=0x25889c, 4=0x2588ac, 5=0x2588bc, 6=0x2588cc, 7=0x2588dc, 8=0x2588ec, 9=0x2588fc, 10=0x25890c, 11=0x25891c, 12=0x25892c, 13=0x25893c, 14=0x25894c, 15=0x25895c, 16=0x25896c, 17=0x25899c, 18=0x2589ac, 19=0x2589bc, 20=0x2589cc, 21=0x2589dc
        constexpr uint8_t kRest2580B8[0x7d] = {1, 1, 0, 10, 10, 10, 10, 12, 7, 7, 9, 7, 7, 17, 17, 18, 0, 1, 4, 4, 1, 1, 7, 0, 4, 4, 4, 4, 4, 12, 19, 19, 19, 20, 10, 5, 17, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 2, 2, 2, 7, 7, 7, 4, 4, 0, 1, 4, 5, 4, 9, 13, 13, 6, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 14, 0, 0, 0, 15, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 17, 17, 17, 17, 17, 21, 21, 0, 8, 8, 0, 0, 0, 0, 3};
        constexpr uint32_t kPairOffsets2580B8Rest[22][2] = {
            {0x98u, 0x9Cu},     {0x648u, 0x64Cu},   {0x35CCu, 0x35D0u}, {0x25ACu, 0x25B0u}, {0x10A8u, 0x10ACu}, {0x3C88u, 0x3C8Cu}, {0x24ECu, 0x24F0u}, {0x828u, 0x82Cu},
            {0x1FB0u, 0x1FB4u}, {0x1EACu, 0x1EB0u}, {0x1560u, 0x1564u}, {0x3A00u, 0x3A04u}, {0x3418u, 0x341Cu}, {0x18F0u, 0x18F4u}, {0x3038u, 0x303Cu}, {0x326Cu, 0x3270u},
            {0x3724u, 0x3728u}, {0xCF8u, 0xCFCu},   {0x244Cu, 0x2450u}, {0x1BC0u, 0x1BC4u}, {0x2D38u, 0x2D3Cu}, {0x2274u, 0x2278u}};
        // Steps 2, 4 and 6 (the raise / hold / get up of the enemies that lie down): the pair of each enemy class, by step 2 / 4 / 6.
        // Class: 0 = the rest (0x270, 0x271 too), 1 = 0x223, 2 = 0x260, 3 = 0x264, 4 = 0x241, 5 = 0x26A.
        constexpr uint32_t kLieOffsets2580B8[3][6][2] = {
            {{0x2390u, 0x2394u}, {0x2E54u, 0x2E58u}, {0x31ACu, 0x31B0u}, {0x3380u, 0x3384u}, {0x3AB4u, 0x3AB8u}, {0x3DFCu, 0x3E00u}},
            {{0x2398u, 0x239Cu}, {0x2E5Cu, 0x2E60u}, {0x31B4u, 0x31B8u}, {0x3388u, 0x338Cu}, {0x3ABCu, 0x3AC0u}, {0x3E04u, 0x3E08u}},
            {{0x23A0u, 0x23A4u}, {0x2E64u, 0x2E68u}, {0x31BCu, 0x31C0u}, {0x3390u, 0x3394u}, {0x3AC4u, 0x3AC8u}, {0x3E0Cu, 0x3E10u}}};
        constexpr uint32_t kLieRa2580B8[3][4] = {{0x2583D4u, 0x258420u, 0x258434u, 0x258448u}, // the 0x264 call, then the three of 0x26A
                                                 {0x2585A4u, 0x2585E8u, 0x2585FCu, 0x258610u},
                                                 {0x258730u, 0x258774u, 0x258788u, 0x25879Cu}};
        constexpr uint32_t kRaiseSub = 0x27DBF8u;    // func_0027DBF8(sub 0x740, n)
        constexpr uint32_t kBodySub = 0x281500u;     // func_00281500(sub 0x748, n)
        constexpr uint32_t kPartSub = 0x2833D8u;     // func_002833D8(sub 0x74C / 0x750, n)
        constexpr uint32_t kSupported = 0x26F1D8u;   // func_0026F1D8(self): nonzero while the enemy is still held
        constexpr uint32_t kAnimForward = 0x27EA50u; // ForwardAnimParamPairByIndex_27EA50(0x744, 0)
        constexpr uint32_t kEndHold = 0x26EE40u;     // func_0026EE40(self, 0, 0)
        constexpr uint32_t kKillEffect = 0x306200u;  // KillEffect(self, 1, 2)
        constexpr uint32_t kDownCheck = 0x274150u;   // func_00274150(self)

        template <class Env>
        struct HitC : Enemy<Env>
        {
            using E = Enemy<Env>;
            using E::em, E::s, E::self, E::at, E::env;

            HitC(Env &e, R5900Context *c, uint32_t frame) : E(e, c, frame) {}

            // func_002A8578's usual call: blend frames from func_00276468 (read before the pack's records? see each function)
            uint32_t blendFrames(uint32_t ra) { return this->call(kBlendFrames, ra, {s()}) & 0xFFFFu; }

            // ---- func_00258C40 ----
            void run258C40()
            {
                em().emFlags() = em().emFlags() | 0x4000;
                switch (em().step())
                {
                case 0:
                {
                    // every enemy number picks the same pair
                    const uint32_t a = this->record(0xC4Cu), c = this->record(0xC50u);
                    const uint32_t nb = blendFrames(0x258CF8u);
                    this->startMotion(0x258D18u, a, c, 10u, 0.0f, nb);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (this->moveMotion(0x258D2Cu))
                        this->setState(0, 0x6E, 0, 0);
                    this->nullSpeeds(0x258D58u, 0x258D64u);
                    break;
                default:
                    break;
                }
            }

            // ---- func_0025A920 ----
            void run25A920()
            {
                this->call(kSetActive, 0x25A94Cu, {word(kCollision), s(), word(0u)});
                switch (em().step())
                {
                case 0:
                {
                    const uint32_t a = this->record(0x1084u), c = this->record(0x1088u);
                    this->startMotion(0x25A9A0u, a, c, 3u, 0.0f, 0u);
                    const uint32_t se = this->call(fn::kSeBase, 0x25A9B0u, {s()});
                    this->sound(0x25A9D8u, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(se))));
                    this->template field<uint8_t>(0x1866u) = static_cast<uint8_t>(this->template field<uint8_t>(0x1866u) + 1u);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (this->moveMotion(0x25A9F8u))
                        this->nextStep();
                    this->nullSpeeds(0x25AA20u, 0x25AA2Cu);
                    break;
                case 2:
                {
                    const uint32_t a = this->record(0x107Cu), c = this->record(0x1080u);
                    this->startMotion(0x25AA60u, a, c, 3u, 0.0f, 0u);
                    em().timer() = 150.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 3:
                {
                    this->moveMotion(0x25AA88u);
                    this->nullSpeeds(0x25AA94u, 0x25AAA0u);
                    const float t = fsub(em().timer(), em().speedRate());
                    em().timer() = t;
                    if (fle(t, 0.0f))
                        this->nextStep();
                    break;
                }
                case 4:
                {
                    const uint32_t a = this->record(0x1094u), c = this->record(0x1098u);
                    this->startMotion(0x25AAFCu, a, c, 3u, 0.0f, 0u);
                    em().hitFlash() = 5.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 5:
                    if (this->moveMotion(0x25AB1Cu))
                        this->call(kRecover, 0x25AB2Cu, {s()});
                    this->nullSpeeds(0x25AB40u, 0x25AB4Cu);
                    break;
                default:
                    break;
                }
                em().seqFlags() = static_cast<uint16_t>(em().seqFlags() | 0x400u);
            }

            // ---- cEm00_stepMotionThenTimedEnd (0x25AB70) ----
            // A float field's raw bits (lwc1 / swc1 move bits).
            uint32_t raw(uint32_t offset) const { return this->template field<uint32_t>(offset); }
            void setRaw(uint32_t offset, uint32_t bits) const { this->template field<uint32_t>(offset) = bits; }
            // object[to].xyz = a.xyz - b.xyz (the quadwords at guest addresses a and b: lqc2, vsub.xyz), stored as three words
            void subXyzTo(uint32_t to, uint32_t a, uint32_t b) const
            {
                const __m128 d = PS2_VSUB(this->loadVec(a), this->loadVec(b));
                uint32_t w[4];
                std::memcpy(w, &d, 16);
                setRaw(to, w[0]);
                setRaw(to + 4u, w[1]);
                setRaw(to + 8u, w[2]);
            }
            void run25AB70()
            {
                em().emFlags2() = em().emFlags2() | 0x40u;
                switch (em().step())
                {
                case 0:
                {
                    const int32_t no = em().emNo();
                    const uint32_t group = static_cast<uint32_t>(no - 0x200) < 0x7Fu ? kPair25AB70[static_cast<uint32_t>(no - 0x200)] : 7u;
                    const uint32_t a = this->record(kPairOffsets25AB70[group][0]), c = this->record(kPairOffsets25AB70[group][1]);
                    this->call(kSetPriority, 0x25AC7Cu, {word(kCollision), s(), word(0u)});
                    // unk580 = unk6D0 - *pos
                    subXyzTo(0x580u, self + 0x6D0u, em().pos());
                    setRaw(0x104u, raw(0x6E0u)); // rot.y
                    const uint32_t nb = blendFrames(0x25ACD4u);
                    this->startMotion(0x25ACF4u, a, c, 3u, 0.0f, nb);
                    em().timer() = 150.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    this->moveMotion(0x25AD1Cu);
                    this->nullSpeeds(0x25AD2Cu, 0x25AD38u);
                    const float t = fsub(em().timer(), em().speedRate());
                    em().timer() = t;
                    if (fle(t, 0.0f))
                    {
                        this->call(kSetPriority, 0x25AD68u, {word(kCollision), s(), word(5u)});
                        if (this->template field<uint8_t>(0x17BBu) != 0u && fle(bitsToFloat(raw(0x1740u)), 0.0f))
                            this->call(kCounter, 0x25AD90u, {s(), word(0u)});
                        else
                            this->call(kRecover, 0x25ADA0u, {s()});
                    }
                    break;
                }
                default:
                    break;
                }
            }

            // ---- func_002591F8 ----
            // The attacker watch (the decomp's pointer chain at +0x698): timerA = 0, or 10 while the attacker's position is followed.
            void watchAttacker()
            {
                em().timerA() = 0;
                const uint32_t link = this->template field<uint32_t>(0x698u);
                if (link == 0u)
                    return;
                const uint32_t watched = this->template mem<uint32_t>(link + 0x34u);
                if (watched == 0u)
                    return;
                em().timerA() = 10;
                const uint32_t pos = this->template mem<uint32_t>(watched + 0xF0u);
                if (self + 0x5D0u == pos)
                    return;
                for (uint32_t k = 0; k < 12u; k += 4u)
                    setRaw(0x5D0u + k, this->template mem<uint32_t>(pos + k));
            }
            // sound(1, (short)(GetSeqSEBase(self) + add))
            void seBase(uint32_t raBase, uint32_t raCall, uint32_t add)
            {
                const uint32_t se = this->call(fn::kSeBase, raBase, {s()}) + add;
                this->sound(raCall, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(static_cast<uint16_t>(se)))));
            }
            void run2591F8()
            {
                switch (em().step())
                {
                case 0:
                {
                    const uint32_t nb = blendFrames(0x259244u);
                    if (em().hp() <= 0)
                        em().hp() = 1;
                    const int32_t no = em().emNo();
                    const uint32_t group = static_cast<uint32_t>(no - 0x205) < 0x7Au ? kClass2591F8[static_cast<uint32_t>(no - 0x205)] : 0u;
                    const uint32_t a = this->record(kPairOffsets2591F8[group][0]), c = this->record(kPairOffsets2591F8[group][1]);
                    if (group == 5u)
                        seBase(0x259314u, 0x259340u, 0x23u);
                    this->startMotion(0x259438u, a, c, 5u, 0.0f, nb);
                    seBase(0x259440u, 0x259468u, 0u);
                    watchAttacker();
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    const uint32_t t = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s3_5f0
                    if (t != 0u)
                    {
                        em().timerA() = static_cast<int32_t>(t - 1u);
                        this->turnTo(0x2594E8u, self + 0x5D0u, bitsToFloat(0x3EC90FDBu)); // pi / 8
                    }
                    if (this->moveMotion(0x2594F0u))
                        this->call(kRecover, 0x259500u, {s()});
                    this->nullSpeeds(0x259514u, 0x259520u);
                    break;
                }
                default:
                    break;
                }
            }

            // ---- func_0025ADC0 ----
            // v.xyz = v.xyz * k, w kept (vmulx.xyz)
            static __m128 mulXyz(__m128 v, float k)
            {
                return PS2_VBLEND(v, PS2_VMUL(v, _mm_set1_ps(k)), _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)));
            }
            // v.xyz -= d.xyz, w kept (vsub.xyz)
            void subXyz(uint32_t v, uint32_t d) const
            {
                const __m128 a = this->loadVec(v), diff = PS2_VSUB(a, this->loadVec(d));
                this->storeVec(v, PS2_VBLEND(a, diff, _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))));
            }
            // the frame vector at `at` = (0, 0, 0, 1) (sqc2 vf0), then its xyz = the three words at the guest address `from`
            void frameVec(uint32_t at, uint32_t from)
            {
                this->setLocalVec(at, 0.0f, 0.0f, 0.0f, 1.0f);
                for (uint32_t k = 0; k < 12u; k += 4u)
                    this->template local<uint32_t>(at + k) = this->template mem<uint32_t>(from + k);
            }
            void run25ADC0()
            {
                this->template field<uint8_t>(0x617u) = 1;
                switch (em().step())
                {
                case 0:
                {
                    const uint32_t nb = blendFrames(0x25AE14u);
                    const int32_t no = em().emNo();
                    const uint32_t group = static_cast<uint32_t>(no - 0x205) < 0x75u ? kClass25ADC0[static_cast<uint32_t>(no - 0x205)] : 0u;
                    const uint32_t a = this->record(kPairOffsets25ADC0[group][0]), c = this->record(kPairOffsets25ADC0[group][1]);
                    this->call(kSetPriority, 0x25AECCu, {word(kCollision), s(), word(5u)});
                    this->startMotion(0x25AEECu, a, c, 3u, 0.0f, nb);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    em().hitFlash() = 3.0f;
                    em().emFlags() = em().emFlags() | 0x1000;
                    this->call(kSetSolidFlags, 0x25AF1Cu, {s(), word(4u)});
                    em().emFlags() = em().emFlags() | 0x10000 | 0x20000;
                    // pos += (unk580 * 0.1) * speedRate; unk580 -= the same
                    const uint32_t step = this->localAddress(0x30u);
                    this->storeVec(step, mulXyz(mulXyz(this->loadVec(self + 0x580u), bitsToFloat(0x3DCCCCCDu)), em().speedRate()));
                    this->addXyz(em().pos(), step);
                    subXyz(self + 0x580u, step);
                    if (this->moveMotion(0x25AFE8u))
                    {
                        em().hp() = 0;
                        this->setState(2, 2, 0, 1);
                    }
                    this->nullSpeeds(0x25B01Cu, 0x25B028u);
                    if (em().seqFlags() & 0x10u)
                    {
                        // line from posA + 0.5 up to the position: the hit point lands in the third vector
                        const uint32_t vb = this->localAddress(0x40u), vc = this->localAddress(0x50u), vd = this->localAddress(0x60u);
                        this->setLocalVec(0x60u, 0.0f, 0.0f, 0.0f, 1.0f);
                        frameVec(0x40u, self + 0x490u);
                        frameVec(0x50u, em().pos());
                        this->template local<float>(0x44u) = fadd(this->template local<float>(0x44u), 0.5f);
                        this->template local<uint32_t>(0x00u) = 0u;
                        this->template local<uint32_t>(0x08u) = 0u;
                        this->template local<uint32_t>(0x10u) = 0u;
                        this->template local<uint32_t>(0x18u) = 0u;
                        this->template local<uint32_t>(0x20u) = 1u;
                        const uint32_t r = this->call(kChkLine, 0x25B0DCu, {word(vb), word(vc), word(vd), word(0u), word(2u), word(0x400u), word(0u), word(0u)});
                        if (r == 1u)
                        {
                            this->template mem<uint32_t>(em().pos() + 4u) = this->template local<uint32_t>(0x64u);
                            this->callEntry(static_cast<uint32_t>(this->template mem<uint32_t>(self + 0x214u)) + 0xA8u, 0x25B118u, {word(0x32u), word(0u), word(0u), word(0u)});
                            this->setState(static_cast<uint8_t>(r), 8, 2, 0);
                        }
                    }
                    break;
                }
                default:
                    break;
                }
            }

            // ---- func_00258D80 ----
            void run258D80()
            {
                switch (em().step())
                {
                case 0:
                {
                    const uint32_t nb = blendFrames(0x258DC8u);
                    const int32_t no = em().emNo();
                    const uint32_t group = static_cast<uint32_t>(no - 0x205) < 0x75u ? kClass258D80[static_cast<uint32_t>(no - 0x205)] : 0u;
                    const uint32_t pick = (this->irand(kRandRa258D80[group]) & 1u) != 0u ? 0u : 1u;
                    const uint32_t a = this->record(kPairOffsets258D80[group][pick][0]), c = this->record(kPairOffsets258D80[group][pick][1]);
                    if (group == 2u)
                        seBase(0x258E8Cu, 0x258EB8u, 0x23u);
                    this->startMotion(0x2590A4u, a, c, 3u, 0.0f, nb);
                    seBase(0x2590ACu, 0x2590D4u, 0u);
                    watchAttacker();
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                {
                    const uint32_t t = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s3_5f0
                    if (t != 0u)
                    {
                        em().timerA() = static_cast<int32_t>(t - 1u);
                        this->turnTo(0x259154u, self + 0x5D0u, bitsToFloat(0x3EC90FDBu)); // pi / 8
                    }
                    if (this->moveMotion(0x25915Cu))
                    {
                        const int32_t no = em().emNo();
                        if (no == 0x20E || no == 0x213 || no == 0x217)
                        {
                            this->template field<int32_t>(0x16E8u) = this->template field<int32_t>(0x16E8u) + 0x3E7;
                            this->call(kRelease, 0x2591ACu, {s(), word(0u)});
                        }
                        this->call(kRecover, 0x2591B4u, {s()});
                    }
                    this->nullSpeeds(0x2591C8u, 0x2591D4u);
                    break;
                }
                default:
                    break;
                }
            }

            // ---- func_0025A3E8 ----
            // func_002740D8 != 0: 17C3 = irand() & 1; the motion's blend frames; then the tag release
            uint32_t prepare(uint32_t raCheck, uint32_t raRand, uint32_t raBlend, uint32_t raRelease)
            {
                if (this->call(kHeldCheck, raCheck, {s()}) != 0u)
                    this->template field<uint8_t>(0x17C3u) = (this->irand(raRand) & 1u) != 0u ? uint8_t{1} : uint8_t{0};
                const uint32_t nb = blendFrames(raBlend);
                this->call(kReleaseTag, raRelease, {s()});
                return nb;
            }
            // the two enemy sounds of a hit
            void hitSounds(uint32_t ra1, uint32_t ra2)
            {
                this->sound(ra1, 0u, 0x2Du);
                this->sound(ra2, 0u, 0x32u);
            }
            void run25A3E8()
            {
                if (em().step() == 0)
                {
                    const int32_t no = em().emNo();
                    if ((no >= 0x20F && no <= 0x211) || no == 0x226 || (no >= 0x270 && no <= 0x274))
                        this->stepInto(2); // [fr]
                }
                switch (em().step())
                {
                case 0:
                {
                    const uint32_t nb = prepare(0x25A48Cu, 0x25A49Cu, 0x25A4BCu, 0x25A4C8u);
                    const int32_t no = em().emNo();
                    uint32_t group = static_cast<uint32_t>(no - 0x205) < 0x7Au ? kClass25A3E8[static_cast<uint32_t>(no - 0x205)] : 9u;
                    const uint32_t pack = this->em().pack();
                    // [Game] BallBusterWomen: the women whose pack has the men's motion play it
                    if (ballBusterWomenFor(static_cast<uint32_t>(no)) && pack != 0u && static_cast<uint32_t>(this->template mem<uint32_t>(pack + 0x638u)) != 0u &&
                        static_cast<uint32_t>(this->template mem<uint32_t>(pack + 0x63Cu)) != 0u)
                        group = 9u;
                    const uint32_t a = this->record(kPairOffsets25A3E8[group][0]), c = this->record(kPairOffsets25A3E8[group][1]);
                    if (group == 2u)
                        seBase(0x25A538u, 0x25A564u, 0x23u);
                    if (kCounter25A3E8[group])
                        em().stepArg() = 1;
                    this->startMotion(0x25A638u, a, c, 3u, 0.0f, nb);
                    if (em().stepArg() == 0)
                        hitSounds(0x25A670u, 0x25A694u);
                    if (em().hp() <= 0)
                        em().hp() = 1;
                    this->template field<int32_t>(0x16ECu) = 0;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (em().stepArg() == 0)
                        em().emFlags() = em().emFlags() | 0x40000;
                    if (this->moveMotion(0x25A6D8u))
                    {
                        if (em().stepArg() == 0)
                            this->call(kRecover, 0x25A6F4u, {s()});
                        else
                            this->setState(0, 0x6B, 0, 1);
                    }
                    this->nullSpeeds(0x25A838u, 0x25A844u);
                    break;
                case 2:
                {
                    const uint32_t nb = prepare(0x25A71Cu, 0x25A72Cu, 0x25A74Cu, 0x25A758u);
                    this->startMotion(0x25A784u, this->record(0xF84u), this->record(0xF88u), 0u, 0.0f, nb);
                    hitSounds(0x25A7B0u, 0x25A7D4u);
                    if (em().hp() <= 0)
                        em().hp() = 1;
                    this->template field<int32_t>(0x16ECu) = 0;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 3:
                    em().emFlags() = em().emFlags() | 0x40000;
                    if (this->moveMotion(0x25A810u))
                        this->nextStep();
                    this->nullSpeeds(0x25A838u, 0x25A844u);
                    break;
                case 4:
                {
                    const uint32_t nb = blendFrames(0x25A854u);
                    this->startMotion(0x25A880u, this->record(0xF8Cu), this->record(0xF90u), 0u, 0.0f, nb);
                    em().timer() = 150.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 5:
                {
                    em().emFlags() = em().emFlags() | 0x40000;
                    this->moveMotion(0x25A8B8u);
                    this->nullSpeeds(0x25A8C4u, 0x25A8D0u);
                    const float t = fsub(em().timer(), em().speedRate());
                    em().timer() = t;
                    if (fle(t, 0.0f))
                        this->call(kKill, 0x25A8F8u, {s()});
                    break;
                }
                default:
                    break;
                }
            }

            // ---- func_00259A88 ----
            // the linked object at +0x708, 0 when none
            uint32_t linked() const { return this->template field<uint32_t>(0x708u); }
            // (the attacker's) player position pointer: Getplayer()->pos
            uint32_t playerPos(uint32_t ra)
            {
                const uint32_t player = this->call(kPlayer, ra, {});
                return this->template mem<uint32_t>(player + 0xF0u);
            }
            // the motion of two pack records of the pack's table, blend frames 0
            void motion(uint32_t ra, uint32_t offsetA, uint32_t offsetB)
            {
                this->startMotion(ra, this->record(offsetA), this->record(offsetB), 3u, 0.0f, 0u);
            }
            // the null speeds every step ends with when it has nothing of its own
            void nullStep() { this->nullSpeeds(0x25A18Cu, 0x25A198u); }
            void run259A88()
            {
                // the two chances that start a different step
                const int32_t preNo = em().emNo();
                const uint32_t pre = static_cast<uint32_t>(preNo - 0x213) < 0x48u ? kPre259A88[static_cast<uint32_t>(preNo - 0x213)] : 2u;
                if (pre == 0u && em().step() == 0)
                {
                    this->call(kFastRand259A88, 0x259AF0u, {});
                    if (flt(this->f0(), 0.25f))
                        em().step() = 2;
                }
                else if (pre == 1u && em().step() == 0)
                {
                    const int32_t level = static_cast<int32_t>(this->call(kGameLevel, 0x259B2Cu, {word(kCoreSave)}));
                    if (level >= 3 && (this->irand(0x259B40u) & 1u) != 0u)
                        em().step() = 8;
                }
                switch (em().step())
                {
                case 0:
                {
                    if (this->call(kHeldCheck, 0x259B80u, {s()}) != 0u)
                        this->template field<uint8_t>(0x17C3u) = (this->irand(0x259B90u) & 1u) != 0u ? uint8_t{1} : uint8_t{0};
                    const uint32_t nb = blendFrames(0x259BB0u);
                    const int32_t no = em().emNo();
                    const uint32_t group = static_cast<uint32_t>(no - 0x205) < 0x75u ? kClass259A88[static_cast<uint32_t>(no - 0x205)] : 0u;
                    const uint32_t pick = (em().seqFlags() & 0x200u) != 0u ? 0u : 1u;
                    const uint32_t a = this->record(kPairOffsets259A88[group][pick][0]), c = this->record(kPairOffsets259A88[group][pick][1]);
                    if (group == 2u)
                        seBase(0x259C6Cu, 0x259C98u, 0x23u);
                    em().timer() = 1.0f;
                    if (this->template field<uint8_t>(0x17C1u) != 0u)
                        em().timer() = 1.5f;
                    this->startMotion(0x259E78u, a, c, 3u, 0.0f, nb);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    if (this->moveMotion(0x259E8Cu))
                        this->call(kRecover, 0x259E9Cu, {s()});
                    this->call(fn::kNullRotation, 0x259EACu, {s()}, {1.0f});
                    this->call(fn::kNullSpeed, 0x259EB8u, {s()}, {em().timer()}); // the timer is the speed scale
                    if ((em().seqFlags() & 8u) != 0u)
                        em().hitFlash() = 2.0f;
                    break;
                case 2:
                    motion(0x259F04u, 0x1400u, 0x1404u);
                    em().hitFlash() = 10.0f;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 3:
                    em().emFlags2() = em().emFlags2() | 0x80000u;
                    if (this->moveMotion(0x259F34u))
                        em().step() = 4;
                    nullStep();
                    break;
                case 4:
                    motion(0x259F70u, 0x1408u, 0x140Cu);
                    this->template field<uint16_t>(0x568u) = 5;
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 5:
                {
                    em().emFlags2() = em().emFlags2() | 0x80000u;
                    const uint32_t to = playerPos(0x259F98u);
                    const float rot = bitsToFloat(raw(0x104u));
                    this->call(kTurnDest, 0x259FBCu, {word(to), word(em().pos())}, {rot, fmul(em().speedRate(), bitsToFloat(0x3DC90FDBu))}); // pi / 32
                    const float turned = fadd(bitsToFloat(raw(0x104u)), this->f0()); // the rotation is read again after the call
                    this->template field<float>(0x104u) = turned;
                    this->call(kAdjustTheta, 0x259FD0u, {}, {turned});
                    setRaw(0x104u, floatToBits(this->f0()));
                    if (this->moveMotion(0x259FDCu))
                    {
                        const uint16_t left = static_cast<uint16_t>(this->template field<uint16_t>(0x568u) - 1u);
                        this->template field<uint16_t>(0x568u) = left;
                        if (static_cast<int16_t>(left) <= 0)
                            em().step() = 6;
                    }
                    nullStep();
                    break;
                }
                case 6:
                    motion(0x25A02Cu, 0x1410u, 0x1414u);
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 7:
                    if (this->moveMotion(0x25A040u))
                        this->call(kRecover, 0x25A050u, {s()});
                    nullStep();
                    break;
                case 8:
                {
                    const bool first = (em().seqFlags() & 0x200u) != 0u;
                    const uint32_t a = this->record(first ? 0x2F74u : 0x2F7Cu), c = this->record(first ? 0x2F78u : 0x2F80u);
                    if (linked() != 0u)
                        this->call(kLinkState, first ? 0x25A08Cu : 0x25A0B8u, {word(linked()), word(first ? 1u : 0u)});
                    this->startMotion(0x25A0D8u, a, c, 3u, 0.0f, 0u);
                    em().hitFlash() = 10.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 9:
                    if (this->moveMotion(0x25A0F8u))
                        em().step() = 0xA;
                    nullStep();
                    break;
                case 10:
                    motion(0x25A134u, 0x2F94u, 0x2F98u);
                    if (linked() != 0u)
                        this->call(kLinkState14, 0x25A148u, {word(linked())});
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 11:
                    em().emFlags() = em().emFlags() | 0x800000;
                    if (this->moveMotion(0x25A16Cu))
                        em().step() = 0xC;
                    nullStep();
                    break;
                case 12:
                {
                    motion(0x25A1CCu, 0x2F84u, 0x2F88u);
                    this->template field<uint16_t>(0x568u) = 5;
                    if (linked() != 0u)
                        this->call(kLinkState10, 0x25A1E4u, {word(linked())});
                    em().timer() = 3.0f;
                    const uint32_t level = this->call(kGameLevel, 0x25A1FCu, {word(kCoreSave)}) - 1u;
                    em().timer2() = level == 1u ? 90.0f : level >= 2u && level < 5u ? 120.0f : 60.0f; // jump table 0x443350
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 13:
                {
                    const uint32_t to = playerPos(0x25A268u);
                    this->turnTo(0x25A294u, to, bitsToFloat(0x3D490FDBu)); // pi / 64
                    this->moveMotion(0x25A29Cu);
                    this->template field<float>(0x338u) = fmul(em().speedRate(), bitsToFloat(0xBD4CCCCDu));
                    this->nullSpeeds(0x25A2C0u, 0x25A2CCu);
                    const float t = fsub(em().timer(), em().speedRate());
                    em().timer() = t;
                    if (fle(t, 0.0f))
                    {
                        this->call(kArmSignal, 0x25A2F8u, {s(), word(0x12u), word(0u)});
                        em().timer() = 20.0f;
                    }
                    const float t2 = fsub(em().timer2(), em().speedRate());
                    em().timer2() = t2;
                    if (fle(t2, 0.0f))
                        em().step() = 0xE;
                    break;
                }
                case 14:
                    motion(0x25A35Cu, 0x2F8Cu, 0x2F90u);
                    if (linked() != 0u)
                        this->call(kLinkState12, 0x25A370u, {word(linked())});
                    this->nextStepInto(); // [fr]
                    [[fallthrough]];
                case 15:
                    if (this->moveMotion(0x25A384u))
                        this->setState(0, 0x49, 2, 0);
                    this->nullSpeeds(0x25A3B4u, 0x25A3C0u);
                    break;
                default:
                    break;
                }
            }

            // ---- func_002580B8 ----
            // step 2 / 4 / 6 (`which` 0 / 1 / 2): the record pair of the enemy's class and what the class does first
            void lieDown(uint32_t which, uint32_t& recA, uint32_t& recB)
            {
                const int32_t no = em().emNo();
                const uint32_t cls = no == 0x264 ? 3u : no == 0x241 ? 4u : no == 0x223 ? 1u : no == 0x260 ? 2u : no == 0x26A ? 5u : 0u;
                recA = this->record(kLieOffsets2580B8[which][cls][0]);
                recB = this->record(kLieOffsets2580B8[which][cls][1]);
                const uint32_t n = which == 0u ? 0u : which == 1u ? 1u : 2u;
                if (cls == 3u)
                {
                    const uint32_t sub = this->template field<uint32_t>(0x740u);
                    if (sub != 0u)
                        this->call(kRaiseSub, kLieRa2580B8[which][0], {word(sub), word(n)});
                }
                else if (cls == 5u)
                {
                    const uint32_t flag = which == 0u ? 0u : 1u;
                    if (this->template field<uint32_t>(0x748u) != 0u)
                        this->call(kBodySub, kLieRa2580B8[which][1], {word(this->template field<uint32_t>(0x748u)), word(flag)});
                    if (this->template field<uint32_t>(0x74Cu) != 0u)
                        this->call(kPartSub, kLieRa2580B8[which][2], {word(this->template field<uint32_t>(0x74Cu)), word(flag)});
                    if (this->template field<uint32_t>(0x750u) != 0u)
                        this->call(kPartSub, kLieRa2580B8[which][3], {word(this->template field<uint32_t>(0x750u)), word(flag)});
                }
                if (which == 0u)
                {
                    if (cls == 2u || cls == 3u)
                        em().timer() = 30.0f;
                    else if (cls == 5u)
                        em().timer() = 60.0f;
                }
            }
            // step 3 / 7: while timer > 0: flag 0x800000 and timer -= speedRate
            void timerGuard()
            {
                const float d = em().timer();
                if (flt(0.0f, d))
                {
                    em().emFlags() = em().emFlags() | 0x800000;
                    em().timer() = fsub(d, em().speedRate());
                }
            }
            void run2580B8()
            {
                if (em().step() == 0)
                {
                    const int32_t no = em().emNo();
                    if (no == 0x264)
                    {
                        this->stepInto(2); // [fr]
                        if ((em().emFlags2() & 0x10000000u) != 0u)
                            this->stepInto(4); // [fr]
                    }
                    else if (no == 0x265)
                    {
                        if ((em().emFlags2() & 0x20000000u) != 0u)
                            this->stepInto(0xA); // [fr]
                    }
                    else if (no == 0x223 || no == 0x241 || no == 0x260 || no == 0x26A || no == 0x275 || no == 0x276)
                        this->stepInto(2); // [fr]
                }
                switch (em().step())
                {
                case 0:
                {
                    const int32_t no = em().emNo();
                    const uint32_t group = static_cast<uint32_t>(no - 0x205) < 0x7Au ? kStart2580B8[static_cast<uint32_t>(no - 0x205)] : 0u;
                    const uint32_t a = this->record(kPairOffsets2580B8Start[group][0]), c = this->record(kPairOffsets2580B8Start[group][1]);
                    this->call(kReleaseTag, 0x258298u, {s()});
                    const uint32_t nb = blendFrames(0x2582A0u);
                    this->startMotion(0x2582C0u, a, c, 3u, 0.0f, nb);
                    em().timerA() = 1;
                    this->template field<int32_t>(0x16ECu) = 0;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 1:
                    this->moveMotion(0x2582E8u);
                    this->nullSpeeds(0x2582F4u, 0x258300u);
                    if (this->call(kSupported, 0x258308u, {s()}) == 0u)
                        em().step() = 8;
                    break;
                case 2:
                {
                    em().timer() = 0.0f;
                    uint32_t a = 0, c = 0;
                    lieDown(0u, a, c);
                    this->call(kReleaseTag, 0x258460u, {s()});
                    const uint32_t nb = blendFrames(0x258468u);
                    this->startMotion(0x258488u, a, c, 3u, 0.0f, nb);
                    em().timerA() = 1;
                    em().emFlags2() = em().emFlags2() | 0x10000000u;
                    this->template field<int32_t>(0x16ECu) = 0;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 3:
                    timerGuard();
                    if (this->moveMotion(0x2584ECu))
                        this->nextStep();
                    this->nullSpeeds(0x258B54u, 0x258B60u);
                    break;
                case 4:
                {
                    uint32_t a = 0, c = 0;
                    lieDown(1u, a, c);
                    const uint32_t nb = blendFrames(0x258618u);
                    this->startMotion(0x258638u, a, c, 3u, 0.0f, nb);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 5:
                    this->moveMotion(0x258654u);
                    this->nullSpeeds(0x258660u, 0x25866Cu);
                    if (this->call(kSupported, 0x258674u, {s()}) == 0u)
                        this->nextStep();
                    break;
                case 6:
                {
                    uint32_t a = 0, c = 0;
                    lieDown(2u, a, c);
                    const uint32_t nb = blendFrames(0x2587A4u);
                    this->startMotion(0x2587C4u, a, c, 3u, 0.0f, nb);
                    em().timer() = 30.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 7:
                    timerGuard();
                    if (this->moveMotion(0x258818u))
                    {
                        if (em().emNo() == 0x26A)
                        {
                            this->call(kRecover, 0x258AA8u, {s()});
                            break;
                        }
                        em().step() = 8;
                    }
                    this->nullSpeeds(0x258B54u, 0x258B60u);
                    break;
                case 8:
                {
                    const uint32_t nb = blendFrames(0x25883Cu);
                    const int32_t no = em().emNo();
                    const uint32_t group = static_cast<uint32_t>(no - 0x202) < 0x7Du ? kRest2580B8[static_cast<uint32_t>(no - 0x202)] : 0u;
                    uint32_t a = this->record(kPairOffsets2580B8Rest[group][0]), c = this->record(kPairOffsets2580B8Rest[group][1]);
                    if (group == 16u && this->template field<uint32_t>(0x744u) != 0u)
                        this->call(kAnimForward, 0x258994u, {word(this->template field<uint32_t>(0x744u)), word(0u)});
                    if (this->template field<uint32_t>(0x6ECu) != 0u)
                    {
                        a = this->record(0x44Cu);
                        c = this->record(0x450u);
                    }
                    this->startMotion(0x258A30u, a, c, 0xAu, 0.0f, nb);
                    em().timer() = 15.0f;
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 9:
                {
                    this->moveMotion(0x258A58u);
                    this->nullSpeeds(0x258A64u, 0x258A70u);
                    const float d = fsub(em().timer(), em().speedRate());
                    em().timer() = d;
                    if (fle(d, 0.0f))
                    {
                        this->call(kEndHold, 0x258AA0u, {s(), word(0u), word(0u)});
                        this->call(kRecover, 0x258AA8u, {s()});
                    }
                    break;
                }
                case 10:
                {
                    const uint32_t a = this->record(0x3978u), c = this->record(0x397Cu);
                    const uint32_t nb = blendFrames(0x258ACCu);
                    this->startMotion(0x258AECu, a, c, 3u, 0.0f, nb);
                    em().emFlags2() = em().emFlags2() & 0xDFFFFFFFu;
                    this->call(kKillEffect, 0x258B10u, {s(), word(1u), word(2u)});
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 11:
                    em().emFlags() = em().emFlags() | 0x800000;
                    if (this->moveMotion(0x258B34u))
                        em().step() = 0xC;
                    this->nullSpeeds(0x258B54u, 0x258B60u);
                    break;
                case 12:
                {
                    const uint32_t a = this->record(0x3980u), c = this->record(0x3984u);
                    const uint32_t nb = blendFrames(0x258B84u);
                    this->startMotion(0x258BA4u, a, c, 3u, 0.0f, nb);
                    this->nextStepInto(); // [fr]
                }
                    [[fallthrough]];
                case 13:
                    if (this->moveMotion(0x258BB8u))
                        em().step() = 0;
                    this->nullSpeeds(0x258BD4u, 0x258BE0u);
                    break;
                default:
                    break;
                }
                if (this->call(kDownCheck, 0x258BE8u, {s()}) != 0u || flt(0.0f, bitsToFloat(raw(0x1734u))))
                    this->setState(0, 0x89, 0, 0);
            }
        };

        // One native: the frame size (the original's first addiu sp) and the step machine.
        template <class Env, uint32_t Frame, void (HitC<Env>::*Run)()>
        bool native(Env &env, R5900Context *ctx)
        {
            HitC<Env> h(env, ctx, Frame);
            if (!h.enter(view::cEm00Layout::size, Frame))
                return false;
            (h.*Run)();
            return h.leave();
        }
        template <uint32_t Frame, void (HitC<RealEnv>::*RunR)(), void (HitC<ShadowEnv>::*RunS)()>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(handlerNative(name, address, size, "em_hits", true, &guest::onFiber<&native<RealEnv, Frame, RunR>>,
                                                           &native<ShadowEnv, Frame, RunS>));
        }
    }

    // Family "em_hits".
    void registerHitCNatives()
    {
        add<0x50u, &HitC<RealEnv>::run258C40, &HitC<ShadowEnv>::run258C40>("func_00258C40", 0x258C40u, 0x140u);
        add<0x80u, &HitC<RealEnv>::run2591F8, &HitC<ShadowEnv>::run2591F8>("func_002591F8", 0x2591F8u, 0x350u);
        add<0xE0u, &HitC<RealEnv>::run25ADC0, &HitC<ShadowEnv>::run25ADC0>("func_0025ADC0", 0x25ADC0u, 0x398u);
        add<0x70u, &HitC<RealEnv>::run258D80, &HitC<ShadowEnv>::run258D80>("func_00258D80", 0x258D80u, 0x478u);
        add<0x70u, &HitC<RealEnv>::run25A3E8, &HitC<ShadowEnv>::run25A3E8>("func_0025A3E8", 0x25A3E8u, 0x538u);
        add<0x70u, &HitC<RealEnv>::run259A88, &HitC<ShadowEnv>::run259A88>("func_00259A88", 0x259A88u, 0x960u);
        add<0x60u, &HitC<RealEnv>::run2580B8, &HitC<ShadowEnv>::run2580B8>("func_002580B8", 0x2580B8u, 0xB88u);
        add<0x40u, &HitC<RealEnv>::run25A920, &HitC<ShadowEnv>::run25A920>("func_0025A920", 0x25A920u, 0x250u);
        add<0x70u, &HitC<RealEnv>::run25AB70, &HitC<ShadowEnv>::run25AB70>("cEm00_stepMotionThenTimedEnd", 0x25AB70u, 0x250u);
    }
}
