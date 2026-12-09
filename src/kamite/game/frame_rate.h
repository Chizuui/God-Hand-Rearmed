#pragma once

#include <cstdint>

// The frame-rate module (claude/native-60-plan.md decisions 11-12): k, the updates per 30 FPS frame, and the frame30
// grid every 60 FPS rule steps on. The game updates once per displayed frame; the 30 FPS frame's discrete work (a
// countdown's step, a staggered think) happens on its first update, the tick. Natives read tick() and k() from here;
// frame_patches.cpp keeps the grid up to date (rate switches, loads) and its hooks read oddHalf().
//
// k = 1 at 30 FPS (the PS2's rate: tick() is true at every update, the decomp's logic), 2 at 60 FPS. The grid and the
// rules that remember an earlier update of the frame are written for any k (claude/arbitrary-rates.md); only 30 / 60 can
// be picked until every site reads k (plan decision 12).
namespace kamite::game::rate
{
    // Updates per 30 FPS frame. Game thread.
    uint32_t k();
    // A 30 FPS frame's share of one update: 1 / k, rounded to nearest (the game thread rounds toward zero).
    float perUpdate();

    // A factor applied every 30 FPS frame (x *= f), as one update's share: f^(1/k), so k updates multiply by f.
    float root(float f);
    // A pull toward a target every 30 FPS frame (x += (target - x) a), as one update's share: 1 - (1 - a)^(1/k).
    float pull(float a);

    // Which update of its 30 FPS frame the coming one is: 0..k-1 on the grid (the game's frame counter, GameWork
    // +0x210, relative to the base a rate switch or a load sets). Game thread.
    uint32_t subStep(const uint8_t *rdram);
    // The same from the counter's value (natives read it through their env: game_native.h tick()).
    uint32_t subStepAt(uint32_t counter);

    // The update that does the 30 FPS frame's discrete work: subStep 0, so always at k = 1.
    bool tick(const uint8_t *rdram);

    // An update after its 30 FPS frame's first, as frame_patches' hooks have always read it (at 30, where those hooks are
    // off, it counts as at 60): skipFrame / thinkSkipped.
    bool oddHalf(const uint8_t *rdram);

    // `at` is an earlier update of `counter`'s own 30 FPS frame (at k = 2: the tick just before a second half; never on a
    // tick or at k = 1). What the tick noted for the updates after it is good for exactly those.
    bool earlierThisFrame(uint32_t at, uint32_t counter);

    // The 30 FPS frame count: kept across rate switches and in save states, so a state thinks on the same frames.
    uint32_t frame30(const uint8_t *rdram);

    // The counter value the grid counts from (the fuzzer puts its calls on the grid's updates).
    uint32_t counterBase();

    // cEmManage_Main's speed rate (manager +0x548, handed to every listed enemy, then reset): the tick hands out the
    // manager's rate and resets it; the k - 1 updates after it hand out the tick's rate and leave +0x548 alone, so a
    // rate set during any update of a 30 FPS frame reaches the enemies on the next tick, as at 30 (frame_patches.cpp
    // km_fps60_em_rate_read / _reset, the native in game/enemies/cEmManage.cpp). Game thread.
    // true (and `rate`) on an update after a tick that handed a rate out (`counter` = the game's frame counter).
    bool enemyRateHeld(bool tick, uint32_t counter, float &rate);
    // A tick's rate as handed out (kept for the updates after it). Callers: k > 1 only.
    void enemyRateTick(bool tick, uint32_t counter, float rate);

    // The effects' rate an update for what follows the game's slow motion (cEmManage_SetSpeedRate: the roulette 0.029, its
    // moves 0.1 / 0.05 of a 30 FPS frame, already / k; 1 / k when nothing is slowed). RAM's 0x741DC0 holds the plain 1 / k
    // then, for the effects that ignore it at 30 (frame_patches.cpp effectRateForFlag). Game thread, k > 1, inside MoveEffect.
    float effectSlowRate();

    // ---- upkeep: frame_patches.cpp only ----
    // MoveEffect's start: 0x741DC0 as the game left it (over 1 / k: the 30 FPS reset's 1.0 after a rate switch or a load).
    void setEffectSlowRate(float rate);
    // The rate in effect this frame (frame_patches' g_fps60, mirrored at each change): 1 = 30 FPS, 2 = 60 FPS.
    void setK(uint32_t updates);
    inline void setFps60(bool on) { setK(on ? 2u : 1u); }
    // A switch to 60 FPS: the grid starts at the coming update (its first half).
    void restartGrid(const uint8_t *rdram);
    // The "kamite.frame30" save-state chunk (version 2: the frame and its half).
    void installSaveState(uint8_t *rdram);
    // After a load (before the game runs): the 30 FPS frame count from the state (a state without it: its counter).
    void afterLoad(uint8_t *rdram);
}
