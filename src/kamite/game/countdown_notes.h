#pragma once

#include <cstdint>

// The exact countdowns' 1 -> 0 step, part of the frame-rate module (Native 60 FPS batch C, K's grill Dec 6: moved
// unchanged from frame_patches.cpp's countdownLoadExact / countdownGuard, Nov 7; claude/countdown-step.md).
//
// A hooked countdown steps on the tick, so on the update after it already reads 0 where the 30 FPS frame still had 1:
// `if (n > 0) n--; else { act }` then acted an update early, and in a chain of states (an enemy's wait -> attack ->
// wait) every wait after the first came out a whole 30 FPS frame short (r505's sparks: 5 steps ahead in 17 s). The tick
// notes each such counter it reads at the threshold (1, or 0 for `if (n < 0)` guards); on the frame's other updates the
// counter one below it reads as the threshold again, so the second half runs the counting path as the 30 FPS frame did. Only
// for sites with no one-shot test of the new value after the decrement (those would fire twice): the census sorted
// them. The hooks and the natives read it here; a shadowed native only reads (the original's hooks note).
namespace kamite::game::rate::countdown
{
    // An exact countdown's load (unsigned, 1, 2 or 4 bytes: countdownLoadAny plus the 1 -> 0 step): on the tick its
    // value (noted at 1 when `note`); on the update after, the value + 1 if it is not 0 or the tick noted it.
    // `addr` = the counter's RAM offset (the key), `counter` = GameWork's frame count, `held` = not the tick.
    uint32_t load(uint32_t value, uint32_t addr, uint32_t counter, bool held, bool note);
    // A signed load that only tests a countdown whose decrement is counted elsewhere (`lh v0; beqz v0; ...`):
    // threshold 1 for beqz / blez / bgtz guards, 0 for bgez. On the update after the tick stepped it from the
    // threshold, the guard sees the threshold again.
    int32_t guard(int32_t value, int32_t threshold, uint32_t addr, uint32_t counter, bool held, bool note);

    // The notes (tools: shadow_test seeds and compares them).
    struct State
    {
        uint32_t frame = 0xFFFFFFFFu, count = 0;
        uint32_t addr[128] = {};
        bool operator==(const State &o) const;
    };
    State &state();
}

// A toggle the game flips every frame while a window lasts (`if (n) { n = 0; act } else n = 1`: family 20, the bites and hit
// sparks), moved unchanged from frame_patches.cpp's toggleLoad. On an update after the tick the code sees 0 (it stores 1 and
// doesn't act) and the value n had is noted; the next tick sees the noted value, so n flips once a 30 FPS frame.
namespace kamite::game::rate::toggle
{
    uint32_t load(uint32_t value, uint32_t addr, uint32_t counter, bool held, bool note); // the arguments as countdown::load's

    struct State
    {
        uint32_t frame = 0xFFFFFFFFu, count = 0;
        uint32_t addr[16] = {}, value[16] = {};
        bool operator==(const State &o) const;
    };
    State &state();
}
