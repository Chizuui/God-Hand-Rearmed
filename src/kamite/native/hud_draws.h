#pragma once

// The 2D / HUD rung (the tech deck's claude/hud-map.md): the game's 2D as native draws. All of it (HUD, menus, text, shops,
// card games, fades) goes through ten packet writers. They hand their packet back and the callers change its TEST
// register after it is queued, so a packet is noted at its queue call and read into a record when the frame's chain is
// walked: its uploads (image and palette named by where they lie in RAM), its GS state and its quads. A sprite becomes
// the strip the GS's renderer makes of it, text's texel coordinates become ST. The VU thread turns the textures back
// into the packet's uploads (K, Dec 7) until the renderer has a texture cache of its own. The packets are read in
// place: the game thread copies none. Dev replays or KAMITE_NATIVE_RENDER=live; lines, triangles and any other shape run
// as the packet they are.

#include <cstdint>
#include <cstdio>

class PS2Memory;

namespace kamite::native::hud_draws
{
    extern bool g_enabled;

    // packet.cpp's queue native (game thread). writer: ra is a 2D writer's queue call (func_0031A650 / func_0031A600).
    // queued: its packet (RAM offsets of its first and last tag, the first tag's first 8 bytes) for this half.
    bool writer(uint32_t ra);
    void queued(uint32_t head, uint32_t tail, uint64_t headTag, uint32_t half);
    // draw_list's lookup (game thread, the chain's walk): the record of the packet as it is now; 0: it runs as it is.
    uint32_t recordAt(const uint8_t *ram, uint32_t head, uint32_t tail);
    // effect_draws' VU-thread side, for the records with this bit.
    constexpr uint32_t kRecord = 0x80000000u;
    bool replace(PS2Memory &memory, uint32_t record);

    void enable(bool on); // render/native_render.cpp, after effect_draws::enable
#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file); // render.txt's line
#endif
}
