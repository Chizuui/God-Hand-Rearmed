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
        bool paced = false;     // the fps60 flag: the hooks' maths instead of the asm's PS2 ops
        bool display = false;   // a picture-only step between two 30 FPS steps (else a real step: fraction 1)
        float fraction = 0.5f;  // a display step's share of the 30 FPS frame: update j of k shows the cloth at j / k
    };

    // The pace clothBegin (the entry observer of 0x104010) set for the step being called. frame_patches.cpp in the
    // game, the bench in tools/native/shadow_test.cpp.
    Pace current();

    // The step's fraction f of a 30 FPS frame: 1 for a real step, j / k for update j's picture (k = 2: 0.5, whose forms
    // below are the ones 60 FPS has always used, bit for bit).
    inline float fractionOf(bool display, float fraction) { return display ? fraction : 1.0f; }
    inline float fractionOf(const Pace &p) { return fractionOf(p.display, p.fraction); }

    // sub.s A - B: the gravity steps (0x1044E4, 0x1044F8): B x f^2.
    inline float gravity(float a, float b, float f) { return a - b * (f == 1.0f ? 1.0f : f == 0.5f ? 0.25f : f * f); }
    // add.s (A + B): a push's swing factor (0x104560, 0x10465C, 0x10482C): x f^2.
    inline float swing(float a, float b, float f) { return (a + b) * (f == 1.0f ? 1.0f : f == 0.5f ? 0.25f : f * f); }
    // add.s A + B: the swing phase steps (0x104224, 0x10425C): B x f.
    inline float phase(float a, float b, float f) { return a + b * f; }
    // mfc1 t0,f20 (0x105F24): the velocity's damping, d^f.
    inline float damp(float d, float f)
    {
        return f == 1.0f ? d : f == 0.5f ? std::sqrt(std::max(d, 0.0f)) : std::pow(std::max(d, 0.0f), f);
    }
    // lwc1 f,0x4C(s4) (0x105374, 0x105590, 0x1057A8, 0x1059B8): the springs' k, 1 - (1 - k)^f.
    inline float spring(float k, float f)
    {
        if (f == 1.0f || k >= 1.0f)
            return k;
        return 1.0f - (f == 0.5f ? std::sqrt(std::max(1.0f - k, 0.0f)) : std::pow(std::max(1.0f - k, 0.0f), f));
    }

    // The same through a pace (the native's generated step) or a plain display flag (fraction 0.5: the sandbox's bench).
    inline float gravity(float a, float b, const Pace &p) { return gravity(a, b, fractionOf(p)); }
    inline float swing(float a, float b, const Pace &p) { return swing(a, b, fractionOf(p)); }
    inline float phase(float a, float b, const Pace &p) { return phase(a, b, fractionOf(p)); }
    inline float damp(float d, const Pace &p) { return damp(d, fractionOf(p)); }
    inline float spring(float k, const Pace &p) { return spring(k, fractionOf(p)); }
    inline float gravity(float a, float b, bool display) { return gravity(a, b, fractionOf(display, 0.5f)); }
    inline float swing(float a, float b, bool display) { return swing(a, b, fractionOf(display, 0.5f)); }
    inline float phase(float a, float b, bool display) { return phase(a, b, fractionOf(display, 0.5f)); }
    inline float damp(float d, bool display) { return damp(d, fractionOf(display, 0.5f)); }
    inline float spring(float k, bool display) { return spring(k, fractionOf(display, 0.5f)); }
}
