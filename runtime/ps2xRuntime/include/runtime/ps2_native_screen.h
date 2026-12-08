// The screen effects' native draws. Apart from ps2_native_draw.h, which the recompiled code's precompiled header takes in:
// a change here doesn't rebuild the game.
#pragma once

#include "runtime/ps2_native_draw.h"

#include <cstdint>

constexpr uint32_t kNativeDrawScreen = 7u; // NativeDraw::program: no vertices, a NativeScreenOp in their place (src/kamite/native/screen_draws.cpp)

// A screen effect (the screen-copies rung, the tech deck's claude/copies-map.md): a full-screen pass over the finished 3D
// picture, as what it does rather than the PS2's draws for it. Travels as a side packet of kNativeDrawScreenUnits
// "vertices" (program 7, no GS packet behind it). pcsx2gs_api.h has the same layout.
enum : uint32_t
{
    kScreenDepthBlur = 1, // the depth of field: table[distance step] = the blurred picture's share, 0..128. Steps: 223 - (z >> 5) below
                          // z 0x1C00, 224 + ((z >> 5) & 31) from there on
    kScreenLastPicture,   // the motion blur: the last shown picture over this one, its share value / 128
    kScreenTone,          // sepia, black and white: table[the picture's green] = the colour, its share in the high byte (0..128)
    kScreenGlowPick,      // the glow's source: the picture where its alpha is over value, times alpha / 128, 128 x 112
    kScreenGlowBlurX,     // its blur, a pass each way: count taps, table[i] = weight (of 128) | (offset + 128) << 8
    kScreenGlowBlurY,
    kScreenGlowAdd,       // added to the picture, times value (R | G << 8 | B << 16, of 128)
    kScreenHaze,          // the heat haze: count puffs of 6 words each (the middle, 4 corners: x | y << 16 in 1/16 PS2 pixels from the
                          // screen's corner, signed; the middle's strength 0..128, none at the edge). value 1: more puffs follow. pad: how much
                          // the last op's puffs bend the picture, of 65536 (each a lens: 7% in the town)
};
struct NativeScreenOp
{
    uint32_t kind = 0u, value = 0u, count = 0u, pad = 0u;
    uint32_t table[256] = {};
};
constexpr uint32_t kNativeDrawScreenUnits = (sizeof(NativeScreenOp) + 27u) / 28u;
