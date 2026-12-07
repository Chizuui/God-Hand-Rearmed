#pragma once

// The effects rung (rung 6, the tech deck's claude/effects-map.md): the effects' native draws. A native effect writer
// (effects_billboard.inc, effects_trail.inc) makes a record beside the PS2 packet it writes: the GS state the draw needs
// and its vertices. The rare writers that stay recompiled (the aura, esp01 / 08 / 22 / 37) and a shadowed one's original
// get theirs from the finished packet when it is queued (queuedPacket), and so do the characters' blob shadows
// (cObjBase_KageDraw). The draw list carries the record's number with the packet through the DMA walk (draw_list.h,
// ps2_listed_packets.h); where the VU thread would run the packet, it sends the record instead: the registers, the native
// draw's side packet (ps2_native_draw.h, program 5) and the registers the packet puts back. The PS2 packet is still
// written and then not read (K, Dec 6), until the whole chain goes; with the records off (Direct3D 11,
// KAMITE_NATIVE_RENDER=0) it runs as before. The 2D's records (hud_draws.h) share the ring and the VU thread's side.

#include "runtime/ps2_native_draw.h"

#include <cstdint>
#include <cstdio>

namespace kamite::native::effect_draws
{
    // A texture upload (the 2D's): the GIF packet before its data (BITBLTBUF, TRXPOS, TRXREG, TRXDIR, the IMAGE tag) and
    // the data where it lies in RAM.
    struct Upload
    {
        uint64_t setup[12];
        const uint8_t *texels;
        uint32_t bytes;
    };

    // One triangle strip: the GS registers before it and the two its packet restores.
    struct Draw
    {
        uint32_t packet = 0u; // the PS2 packet's guest address; 0: nothing drawn
        uint32_t prim = 0x54u; // a strip, textured, blended; 0x5C: a colour a vertex (Gouraud)
        uint64_t frame = 0u, clamp = 0u, test = 0u, zbuf = 0u, alpha = 0u, tex0 = 0u;
        uint64_t zbufAfter = 0u, frameAfter = 0u;
        bool ownFrame = true, ownTex1 = false; // false: drawn with the FRAME / TEX1 in place
        uint64_t tex1 = 0u;                    // the blob shadows'
        uint32_t primAfter = 0u; // a triangle list's packet, drawn as a strip: the PRIM it leaves; 0: its own
        const NativeDrawVertex *v = nullptr; // the writer's own (copied by queued)
        uint32_t count = 0u;
        // the 2D (hud_draws.h): its image and palette, then alpha, test, clamp, tex0, tex1; FRAME and ZBUF in place, nothing
        // put back
        bool hud = false;
        Upload upload[2];
    };
    constexpr uint32_t kMaxVertices = 256u;        // a native writer's strip (the trails: 2 x 127)
    constexpr uint32_t kMaxPacketVertices = 2048u; // a read packet's (the aura: 744)

    // Game thread. queued: a live native committed the packet (headTag: its first 8 bytes as linked): listed with its
    // record. queuedPacket: a recompiled writer's packet (`at`: its RAM offset) at its queue call, one strip or triangle list
    // and the registers around it; any other shape runs as it is.
    void queued(const Draw &draw, uint32_t half, uint64_t headTag);
    void queuedPacket(uint32_t at, const uint8_t *packet, uint32_t size, uint32_t half);
    // The draw into the ring: its record's number, or 0 (a Z past the record's 24 bits: the packet runs).
    uint32_t store(const Draw &draw);
    extern bool g_enabled; // the records are on (enable)

    // render/native_render.cpp, after draw_list::begin: the records are sent as native draws (off: every packet runs as it
    // is). alone: no GS packet behind a record (live); else its own follows (KAMITE_NATIVE_RENDER=shadow's comparison)
    void enable(bool on, bool alone);
#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file); // render.txt's lines
#endif
}
