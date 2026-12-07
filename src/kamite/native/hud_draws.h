#pragma once

// The 2D / HUD rung (the tech deck's claude/hud-map.md): the game's 2D as native draws. All of it (HUD, menus, text, shops,
// card games, fades) goes through ten packet writers; polyFT4 (0x15BCF0, a textured quad) makes 91% of the packets. The
// writers hand their packet back and the callers change its TEST register after it is queued, so a packet is noted at
// its queue call and read into a record (effect_draws.h's ring) when the frame's chain is walked. The record names the
// quad's image and palette by where they lie in RAM; the VU thread turns them back into the packet's uploads (K, Dec 7)
// until the renderer has a texture cache of its own. Listed packets are read in place: the game thread copies none.
// Step 1: polyFT4, in dev replays or with KAMITE_NATIVE_RENDER=live. Any other shape runs as the packet it is.

#include <cstdint>
#include <cstdio>

namespace kamite::native::hud_draws
{
    extern bool g_enabled;
    constexpr uint32_t kQuadTail = 0x280u; // polyFT4's packet: its last tag

    // packet.cpp's queue native (game thread). writer: ra is one of polyFT4's two queue calls. queued: its packet (RAM
    // offset, the head tag's first 8 bytes) for this half.
    inline bool writer(uint32_t ra) { return ra == 0x15C3B8u || ra == 0x15C3D8u; }
    void queued(uint32_t head, uint64_t headTag, uint32_t half);
    // draw_list's lookup (game thread, the chain's walk): the record of the packet at `head` as it is now; 0: it runs as
    // it is.
    uint32_t recordAt(const uint8_t *ram, uint32_t head);

    void enable(bool on); // render/native_render.cpp, after effect_draws::enable
#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file); // render.txt's line
#endif
}
