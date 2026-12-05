#pragma once

#include <cstdint>

// The frame-rate module (claude/native-60-plan.md decisions 11-12): k, the updates per 30 FPS frame, and the frame30
// grid every 60 FPS rule steps on. The game updates once per displayed frame; the 30 FPS frame's discrete work (a
// countdown's step, a staggered think) happens on its first update, the tick. Natives read tick() and k() from here;
// frame_patches.cpp keeps the grid up to date (rate switches, loads) and its hooks read oddHalf().
//
// k = 1 at 30 FPS (the PS2's rate: tick() is true at every update, the decomp's logic), 2 at 60 FPS. Higher rates are
// a later milestone (plan decision 12): only 30 / 60 until every site reads k.
namespace kamite::game::rate
{
    // Updates per 30 FPS frame: 1 or 2. Game thread.
    uint32_t k();

    // Which update of its 30 FPS frame the coming one is: 0..k-1 on the grid (the game's frame counter, GameWork
    // +0x210, relative to the base a rate switch or a load sets). Game thread.
    uint32_t subStep(const uint8_t *rdram);
    // The same from the counter's value (natives read it through their env: game_native.h tick()).
    uint32_t subStepAt(uint32_t counter);

    // The update that does the 30 FPS frame's discrete work: subStep 0, so always at k = 1.
    bool tick(const uint8_t *rdram);

    // The grid's second half at any rate, as frame_patches' hooks have always read it (its parity also alternates at
    // 30, where those hooks are off): skipFrame / thinkSkipped.
    bool oddHalf(const uint8_t *rdram);

    // The 30 FPS frame count: kept across rate switches and in save states, so a state thinks on the same frames.
    uint32_t frame30(const uint8_t *rdram);

    // The counter value the grid counts from (frame_patches' seqFrameStart tests the coming update's half).
    uint32_t counterBase();

    // ---- upkeep: frame_patches.cpp only ----
    // The 60 FPS mode in effect this frame (frame_patches' g_fps60, mirrored at each change).
    void setFps60(bool on);
    // A switch to 60 FPS: the grid starts at the coming update (its first half).
    void restartGrid(const uint8_t *rdram);
    // The "kamite.frame30" save-state chunk (version 2: the frame and its half).
    void installSaveState(uint8_t *rdram);
    // After a load (before the game runs): the 30 FPS frame count from the state (a state without it: its counter).
    void afterLoad(uint8_t *rdram);
}
