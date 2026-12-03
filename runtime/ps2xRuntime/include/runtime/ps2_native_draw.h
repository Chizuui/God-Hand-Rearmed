#pragma once

// Native draws (the renderer rung, claude/native-next.md item 5 and claude/rung5-map.md in the tech deck): a draw a
// native program hands to the renderer instead of (live) or beside (shadow) the GS packet it kicks. Renderer-neutral and
// in the GS's own encodings, so a consumer reproduces exactly what the GS would draw: the program's transform stays on
// the CPU (K, Dec 3), the GPU only rasterizes. The GS context (TEX0, ALPHA, TEST, FRAME, ZBUF, ...) is not in the record:
// it is the GS's state at the point the packet would have reached the GS, which the consumer reads where it runs.
#include <cstdint>

struct NativeDrawVertex
{
    float s, t, q;  // STQ as the GS takes it (PACKED STQ: S, T, Q floats)
    uint32_t rgba;  // R | G << 8 | B << 16 | A << 24 (PACKED RGBAQ: the low 8 bits of each lane)
    uint16_t x, y;  // 12.4 fixed, XYOFFSET not removed (PACKED XYZF2 bits 0-15, 32-47)
    uint32_t z;     // 24 bits (PACKED XYZF2 bits 68-91)
    uint8_t fog;    // PACKED XYZF2 bits 100-107
    uint8_t adc;    // 1: the vertex kicks no primitive (XYZF3; PACKED bit 111)
    uint16_t pad;
};
static_assert(sizeof(NativeDrawVertex) == 28, "NativeDrawVertex layout");

struct NativeDraw
{
    uint32_t program = 0;      // which native program made it (kNativeDrawScenery, ...)
    uint32_t kickPc = 0;       // the XGKICK it stands for (VU1 micro-memory byte address)
    uint64_t prim = 0;         // the PRIM register the GIF tag sets (valid when hasPrim)
    bool hasPrim = false;      // the tag's PRE bit; else the GS's current PRIM applies
    uint32_t count = 0;
    const NativeDrawVertex *vertices = nullptr; // valid during the sink call only
};

enum : uint32_t
{
    kNativeDrawScenery = 1, // the scenery strip (src/kamite/render/scenery_strip.cpp)
};

// Called by a native VU1 program for each packet it kicks, before the kick (shadow: the GS still draws the packet).
using NativeDrawSink = void (*)(void *user, const NativeDraw &draw);
