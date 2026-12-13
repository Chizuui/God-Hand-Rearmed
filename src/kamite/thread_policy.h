#pragma once

// Host thread placement. GENERIC: the Urban Reign port's src/urban/thread_policy.h (only the namespace renamed); it
// places the runtime's named threads, nothing game-specific. GHR.ini sets PS2X_THREAD_POLICY=off for boot tests.

namespace kamite::threadpolicy
{
    // PS2X_THREAD_POLICY=off|auto|spread|ccx (default auto): places the emulator's heavy threads on the CPU by the
    // topology read at run time (physical cores, SMT siblings, L3 groups/CCX, hybrid P/E cores), inside the process
    // affinity mask:
    // - GameThread alone on a physical core (not core 0, which takes most interrupts), priority above normal;
    // - VUThread, GIFThread, GSThread, the main (window/present) thread and IOPThread on other cores, SMT siblings only
    //   when the cores run out; the game core's sibling is left free.
    // auto = ideal processor hints (SetThreadIdealProcessorEx), VU/GIF first in the game core's L3 group, and hard
    // masks (one physical core) on the two OpenGL threads, MainThread and GSThread (PS2X_THREAD_HARD=<names>|none);
    // spread = the same, VU/GIF first in other L3 groups; ccx = hard affinity masks on every thread.
    // PS2X_THREAD_PRIORITY=0 keeps every thread at normal priority. PS2X_PROCESS_AFFINITY=0-7 restricts the process.
    // Linux: auto / spread give GameThread one physical core to itself and the helpers the other cores; ccx pins each
    // helper to one core too (sched_setaffinity; priorities unchanged). Fewer than 3 cores: left to the scheduler.
    // Android: GameThread and IOPThread on the fastest CPUs (two at least), every other thread left to the scheduler.
    // Call from the main thread before the runtime starts: it names it "MainThread" and starts a small thread that looks
    // for the named threads every second or two and applies the policy to new ones.
    void startFromEnvironment();
    // Applies a new PS2X_THREAD_POLICY value ("off"|"auto"|"spread"|"ccx") live from the in-game Debug Settings UI.
    void setMode(const char *mode);
    // The 60 FPS mode (frame_patches setFps60): VU1's work per field doubles, so on a 2-big-core phone auto stops
    // keeping VUThread on the little cores (Redmi 13C, Dec 13: 14-23 ms a field there in busy fights, speed 52-75%).
    // PS2X_VU_LITTLE=1 keeps it there anyway, 0 never puts it there.
    void setVuFree(bool free);
}
