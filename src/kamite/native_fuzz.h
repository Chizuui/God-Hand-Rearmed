#pragma once

#include <cstdint>

class PS2Runtime;

// The natives' fuzzer (rate-lab builds only, -DKAMITE_RATE_LAB=ON; claude/native-60-playbook.md "The fuzzer"): a native that
// calls guest code (kGuestCalls) against its recompiled original, inside the real game: a case's RAM, the original's own
// 60 FPS hooks, every callee replaced by a stub that logs the call, writes to the object and returns what the spec says.
// Compared after every update: the whole guest RAM (the call's dead stack aside), the calls and their arguments, the
// registers that last, the cycles, the step hold's and the countdowns' records.
//
// The natives come from plugins (one source file each, as it is or with a planted bug), so a changed native needs no GHR
// build: tools/native/fuzz.py makes and runs them.
//     KAMITE_NATIVE_OFF=all KAMITE_NATIVE_SHADOW=none KAMITE_FUZZ=<spec> KAMITE_FUZZ_SO=<a file of plugin paths> [KAMITE_FUZZ_PLANTS=1]
//     [KAMITE_FUZZ_CALLS=n] [KAMITE_FUZZ_ONLY=<name>] [KAMITE_FUZZ_SEED=n] [KAMITE_FUZZ_SHOW=n] [KAMITE_FUZZ_OPTIONS=1] KAMITE_FUZZ_OUT=<report> GHR --headless --replay-case <case> --fps60 0|1
namespace kamite::native_fuzz
{
#ifdef KAMITE_RATE_LAB
    bool on();
    void run(uint8_t *rdram, PS2Runtime &runtime); // once, with the case's state loaded; the process ends after it
#else
    constexpr bool on() { return false; }
    inline void run(uint8_t *, PS2Runtime &) {}
#endif
}
