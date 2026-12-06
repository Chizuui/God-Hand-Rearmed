#pragma once

// Guest calls from natives (Native 60 FPS batch 2: claude/native-60-map.md "Batch 2 design", K's grill rounds 1-2).
//
// A native that still calls recompiled guest code (NativeFunction::kGuestCalls) runs on a fiber of its own. It charges
// what the original charges, where the original charges it: 8 cycles before each guest call, 32 at each back-edge. When
// a checkpoint comes due, or a callee yields part-way or waits (a thread switch, SleepThread, a semaphore), the fiber
// parks: the guest thread's context is left as the callee needs it, with ra = one of 24 return trampolines (guest
// addresses no game code uses: the padding between .text's end 0x3BBF20 and .data 0x3BBF80), and the native's guest
// caller unwinds as for any yield. When the callee returns (or the scheduler dispatches a parked back-edge), the
// trampoline resumes the fiber; the finished native returns to its own caller's ra through the scheduler, as the
// original does after a yield.
//
// Scaffolding for the hybrid (K, round 2): a native runs on a fiber only while its call list holds guest code; once
// its callees are native it is a plain C++ call, and this layer goes when no PS2 code (or PS2 thread wait) is left.
// A parked native's state is host-side: save states wait until none is parked (g_ps2xSaveStateBlocker).

#include "kamite/native/native_function.h"

namespace kamite::game::guest
{
    using Body = bool (*)(kamite::native::RealEnv &env, R5900Context *ctx);

    // A kGuestCalls native's real entry: runs `body` on a fiber (env.fiber / env.ctx set for it). true = it ran: it
    // finished (ctx->pc = its return address) or it is parked (ctx->pc is then the callee or a trampoline and the
    // thread comes back to it later); false = it declined at its entry (it changed nothing: the original runs). A
    // callee's throw (EeDispatcherTransfer from a blocking syscall) parks the fiber and is rethrown here, on the
    // resumer's stack.
    bool run(Body body, kamite::native::RealEnv &env, R5900Context *ctx);

    // NativeFunction::runReal for a kGuestCalls native.
    template <Body B>
    bool onFiber(kamite::native::RealEnv &env, R5900Context *ctx)
    {
        return run(B, env, ctx);
    }

    // Natives parked right now.
    int parked();

    // The caller a hook should see in `ra`: a native's call (ra = one of the trampolines) gives the original's return
    // address the native stated for it (kamite::native::Ra); anything else is ra itself. Hooks that compare ra (to tell
    // call sites apart) read it through this; a hook that returns to ra (ctx->pc = ra) keeps ra itself.
    uint32_t siteOf(uint32_t ra);

    // Tools only (shadow_test): forget every parked native (a park inside a recompiled callee, which the sandbox can't
    // resume). Never in the game: the thread would come back to a trampoline with nothing behind it.
    void abandonParked();

    // The return trampolines' guest addresses (tests).
    constexpr uint32_t kTrampolineBase = 0x3BBF20u;
    constexpr int kTrampolines = 24;
}
