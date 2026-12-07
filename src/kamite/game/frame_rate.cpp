// The frame-rate module: frame_rate.h says what it is. The grid's state and its save-state chunk moved here unchanged
// from frame_patches.cpp (Dec 5, Native 60 FPS pilot): same values, same chunk, same order of upkeep.

#include "kamite/game/frame_rate.h"

#include "kamite/game_layout.h"
#include "ps2_runtime.h"
#include "runtime/ps2_save_state.h"

#include <cmath>
#include <cstring>

namespace kamite::game::rate
{
    namespace
    {
        constexpr uint32_t kFrameCount = GameWork::address(GameWork::kFrameCount);
        constexpr uint32_t kFrameDivider = GameWork::address(GameWork::kVblankDivider); // 1 = 60 frames/s

        bool g_fps60 = false;
        // The grid (frame_patches.cpp's comments, Oct 31 - Nov 1): the first half of a 30 FPS frame is
        // (counter - g_counterBase) even; g_frame30Base is the 30 FPS frame count at the base.
        uint32_t g_frame30Base = 0, g_counterBase = 0, g_frame30Saved = 0, g_frame30Half = 0;
        bool g_frame30Loaded = false;
        uint8_t *g_rdram = nullptr;

        uint32_t counter(const uint8_t *rdram)
        {
            uint32_t value = 0;
            std::memcpy(&value, rdram + (kFrameCount & PS2_RAM_MASK), sizeof(value));
            return value;
        }
    }

    uint32_t k()
    {
        return g_fps60 ? 2u : 1u;
    }

    float root(float f)
    {
        const uint32_t n = k();
        if (n == 1u || f <= 0.0f)
            return f;
        return n == 2u ? std::sqrt(f) : std::pow(f, 1.0f / static_cast<float>(n));
    }

    float pull(float a)
    {
        return a < 1.0f ? (k() == 1u ? a : 1.0f - root(1.0f - a)) : a;
    }

    uint32_t subStepAt(uint32_t value)
    {
        return g_fps60 ? (value - g_counterBase) & 1u : 0u;
    }

    uint32_t subStep(const uint8_t *rdram)
    {
        return subStepAt(counter(rdram));
    }

    bool tick(const uint8_t *rdram)
    {
        return subStep(rdram) == 0u;
    }

    bool oddHalf(const uint8_t *rdram)
    {
        return ((counter(rdram) - g_counterBase) & 1u) != 0u;
    }

    uint32_t frame30(const uint8_t *rdram)
    {
        return g_frame30Base + ((counter(rdram) - g_counterBase) >> 1);
    }

    uint32_t counterBase()
    {
        return g_counterBase;
    }

    // cEmManage's rate (moved here unchanged from frame_patches.cpp's managerRateRead / Reset, Dec 6: the native reads
    // it too). Not in save states, as before.
    namespace
    {
        uint32_t g_enemyRateAt = ~0u;
        float g_enemyRate = 0.5f;
    }

    bool enemyRateHeld(bool tick, uint32_t counter, float &rate)
    {
        if (tick || g_enemyRateAt + 1u != counter)
            return false;
        rate = g_enemyRate;
        return true;
    }

    void enemyRateTick(bool tick, uint32_t counter, float rate)
    {
        if (tick)
            g_enemyRate = rate, g_enemyRateAt = counter;
    }

    namespace
    {
        float g_effectSlowRate = 0.5f; // set again at every MoveEffect: not in save states
    }

    float effectSlowRate()
    {
        return g_effectSlowRate;
    }

    void setEffectSlowRate(float rate)
    {
        g_effectSlowRate = rate < 0.5f ? rate : 0.5f;
    }

    void setFps60(bool on)
    {
        g_fps60 = on;
    }

    void restartGrid(const uint8_t *rdram)
    {
        g_frame30Base = counter(rdram) + 1u, g_counterBase = counter(rdram) + 1u;
    }

    void installSaveState(uint8_t *rdram)
    {
        g_rdram = rdram;
        ps2x::savestate::registerExtension(
            "kamite.frame30",
            [](ps2x::state::Writer &out) {
                // version 2 adds the half: 1 when the saved frame was the first half of its 30 FPS frame (the next
                // update is that frame's second half), so a load resumes on the same grid as the run that saved it
                // (the test cases' live runs never reload their state: without it about half of all 60 FPS
                // recordings replayed every hold and staggered think a vblank off the live run's grid).
                uint32_t version = 2u, frame = g_rdram ? (g_fps60 ? frame30(g_rdram) : counter(g_rdram)) : 0u;
                uint32_t half = g_rdram && g_fps60 ? (((counter(g_rdram) - g_counterBase) & 1u) == 0u ? 1u : 0u) : 0u;
                ps2x::state::fields(out, version, frame, half);
            },
            [](ps2x::state::Reader &in) {
                uint32_t version = 0u;
                ps2x::state::fields(in, version, g_frame30Saved);
                g_frame30Half = 0u;
                if (version >= 2u)
                    ps2x::state::fields(in, g_frame30Half);
                g_frame30Loaded = true;
            });
    }

    // At 60 the state's frame count is the base; at 30 a state saved at 60 gets it as the game's counter.
    void afterLoad(uint8_t *rdram)
    {
        const uint32_t now = counter(rdram);
        const uint32_t frame = g_frame30Loaded ? g_frame30Saved : now;
        // The game counts the frame up before its update: the first update after the load sees counter + 1. A state
        // saved on a first half resumes on that 30 FPS frame's second half (same 30 FPS frame, base one earlier).
        const uint32_t half = g_frame30Loaded ? g_frame30Half : 0u;
        if (g_fps60)
            g_frame30Base = half ? frame : frame + 1u, g_counterBase = now + 1u - half;
        else if (g_frame30Loaded && rdram[kFrameDivider & PS2_RAM_MASK] == 1u)
            std::memcpy(rdram + (kFrameCount & PS2_RAM_MASK), &frame, sizeof(frame));
        g_frame30Loaded = false;
    }
}
