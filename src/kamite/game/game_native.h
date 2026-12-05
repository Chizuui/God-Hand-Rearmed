#pragma once

// What every readable game native (src/kamite/game/, claude/native-60-plan.md) shares: the frame rate read through
// the native's env, retail's cycle charges as marked lines, and the return to the guest caller.

#include "kamite/game/frame_rate.h"
#include "kamite/game/view/view.h"
#include "kamite/game_layout.h"
#include "kamite/native/ee_ctx.h"
#include "kamite/native/native_function.h"

namespace kamite::game
{
    namespace ee = kamite::native::ee;

    // The update that does the 30 FPS frame's discrete work (frame_rate.h). The game's frame counter is read through
    // the env, so the shadow harness records it as read and offline tests can set either half.
    template <class Env>
    KM_NATIVE_INLINE bool tick(Env &env)
    {
        constexpr uint32_t counter = GameWork::address(GameWork::kFrameCount) & PS2_RAM_MASK;
        return rate::subStepAt(ee::read32(env, counter)) == 0u;
    }

    // Retail's cycle charges (the recompiler's model: a back-edge is a checkpoint, a jal 8 cycles): a native charges
    // what the recompiled function would, so the EE's timing (thread switches, vblanks) stays the PS2 game's.
    template <class Env>
    KM_NATIVE_INLINE void backEdge(Env &env) { env.checkpoint(32u); }
    template <class Env>
    KM_NATIVE_INLINE void guestCall(Env &env) { env.call(); }

    // jr ra: back to the guest caller.
    KM_NATIVE_INLINE bool returnToCaller(R5900Context *ctx)
    {
        ctx->pc = ee::u32(ctx, ee::ra);
        ctx->in_delay_slot = false;
        return true;
    }

    // A record the native reads and writes: its RAM offset, or false when [address, address + size) is not plain RAM
    // (the native declines before doing anything: the recompiled function runs instead).
    KM_NATIVE_INLINE bool recordAt(uint32_t address, uint32_t size, uint32_t &offset)
    {
        return kamite::native::plainRam(address, size, offset);
    }
}
