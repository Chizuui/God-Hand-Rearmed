// The cloth step's 60 FPS pace (func_00104010; claude/rung4-cloth-map.md "K2: the map", grill 8), shared by the twelve
// fps60 hooks in the recompiled step (frame_patches.cpp) and the step's native (native/cloth.cpp), so the native's paced
// numbers are the hooks' by construction. The maths is the host's (the game thread's MXCSR), not the PS2 ops: with the
// fps60 flag on these replace the asm's instruction on every frame, the even frames included (display false).
#pragma once

#include <algorithm>
#include <cmath>

namespace kamite::cloth_pace
{
    struct Pace
    {
        bool paced = false;   // the fps60 flag: the hooks' maths instead of the asm's PS2 ops
        bool display = false; // an odd frame's half step (step fraction 0.5; else 1)
    };

    // The pace clothBegin (the entry observer of 0x104010) set for the step being called. frame_patches.cpp in the
    // game, the bench in tools/native/shadow_test.cpp.
    Pace current();

    // sub.s A - B: the gravity steps (0x1044E4, 0x1044F8): B x f^2.
    inline float gravity(float a, float b, bool display) { return a - b * (display ? 0.25f : 1.0f); }
    // add.s (A + B): a push's swing factor (0x104560, 0x10465C, 0x10482C): x f^2.
    inline float swing(float a, float b, bool display) { return (a + b) * (display ? 0.25f : 1.0f); }
    // add.s A + B: the swing phase steps (0x104224, 0x10425C): B x f.
    inline float phase(float a, float b, bool display) { return a + b * (display ? 0.5f : 1.0f); }
    // mfc1 t0,f20 (0x105F24): the velocity's damping, d^f.
    inline float damp(float d, bool display) { return display ? std::sqrt(std::max(d, 0.0f)) : d; }
    // lwc1 f,0x4C(s4) (0x105374, 0x105590, 0x1057A8, 0x1059B8): the springs' k, 1 - (1 - k)^f.
    inline float spring(float k, bool display)
    {
        return (!display || k >= 1.0f) ? k : 1.0f - std::sqrt(std::max(1.0f - k, 0.0f));
    }
}
