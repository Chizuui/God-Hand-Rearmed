#pragma once

// The effects rung (rung 6, the tech deck's claude/effects-map.md): the effects' native draws. A native effect writer
// (effects_billboard.inc) makes a record beside the PS2 packet it writes: the GS state the draw needs and its vertices.
// The draw list carries the record's number with the packet through the DMA walk (draw_list.h, ps2_listed_packets.h);
// where the VU thread would run the packet, it sends the record instead: the registers, the native draw's side packet
// (ps2_native_draw.h, program 5) and the registers the packet puts back. The PS2 packet is still written and then not
// read (K, Dec 6), until the whole chain goes; with the records off (Direct3D 11, KAMITE_NATIVE_RENDER=0) it runs as
// before.

#include "runtime/ps2_native_draw.h"

#include <cstdint>
#include <cstdio>

namespace kamite::native::effect_draws
{
    // A textured particle's quad (a triangle strip of 4): the GS registers before it and the two its packet restores.
    struct Quad
    {
        uint32_t packet = 0u; // the PS2 packet's guest address; 0: nothing drawn
        uint64_t frame = 0u, clamp = 0u, test = 0u, zbuf = 0u, alpha = 0u, tex0 = 0u;
        uint64_t zbufAfter = 0u, frameAfter = 0u;
        NativeDrawVertex v[4] = {};
    };

    // Game thread. queued: a live native committed the packet (headTag: its first 8 bytes as linked): listed with its
    // record. pending: a shadowed native's record, kept until the original's own queue call reaches the same packet
    // (takePending, from packet.cpp's link: the record is checked against the packet's bytes, then listed).
    void queued(const Quad &quad, uint32_t half, uint64_t headTag);
    void pending(const Quad &quad);
    extern uint32_t g_pendingPacket; // the pending record's packet (RAM offset), 0: none
    void takePending(uint32_t half, const uint8_t *packet);

    // render/native_render.cpp, after draw_list::begin: the records are sent as native draws (off: every packet runs as it
    // is). alone: no GS packet behind a record (live); else its own follows (KAMITE_NATIVE_RENDER=shadow's comparison)
    void enable(bool on, bool alone);
#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file); // render.txt's lines
#endif
}
