#pragma once

// The screen-copies rung (the tech deck's claude/copies-map.md): the game's full-screen effects as native passes. Its
// screen filters (classCFILTER_TAG_Filter_main: the depth of field, the motion blur, the cutscenes' sepia and black and
// white) are one packet of up to 180 draws, the glow (esp06) seven packets, the heat haze, the hits' zoom blur and the attacks'
// afterimages fans of the last or the current picture; the copy to the shown picture and the clear come between frames; a movie's
// frame (claude/movies-map.md) is 40 uploads and a sprite. Each is noted at its queue call and read when
// the frame's chain is walked: its draws, put together again from the PS2's page-wide strips, matched against what the
// game's code can write, and sent as what they do (NativeScreenOp), then the registers the packet leaves. Any other shape
// runs as the packet it is.

#include "runtime/ps2_native_screen.h"

#include <cstdint>
#include <cstdio>
#include <vector>

class PS2Memory;

namespace kamite::native::screen_draws
{
    extern bool g_enabled;

    // As hud_draws.h's: the queue call (game thread), the chain's walk (game thread), the VU thread.
    bool writer(uint32_t ra);
    constexpr uint32_t kFanBytes = 0x1D0u;
    bool pictureFan(const uint8_t *packet); // an effect writer's packet (0x2FF748), kFanBytes of it: a fan of the last shown picture or its copy
    void queued(uint32_t head, uint32_t tail, uint64_t headTag, uint32_t half);
    uint32_t recordAt(const uint8_t *ram, uint32_t head, uint32_t tail);
    constexpr uint32_t kRecord = 0xC0000000u;
    bool replace(PS2Memory &memory, uint32_t record);
    void appendOp(std::vector<uint8_t> &out, const NativeScreenOp &op, bool packetFollows = false); // as a side packet

    // One packet as its effects and the registers it leaves (an A+D GIF packet). Public for the offline test.
    struct Packet
    {
        std::vector<NativeScreenOp> ops;
        std::vector<uint64_t> after;
        uint32_t movie = 0u, size = 0u, depth = 0u; // a movie's frame: its copy's number, its width | height << 16, the depth it leaves | its shape << 16
    };
    class Reader
    {
    public:
        bool direct(const uint8_t *gif, uint32_t size); // a DIRECT's data
        bool end(Packet &out);

    private:
        // One rectangle: a sprite's (or a strip's) two corners, its strips side by side joined by their scissors.
        struct Quad
        {
            uint64_t frame, zbuf, test, alpha, tex0, tex1, clamp;
            uint32_t prim, colour, xy0, xy1, uv0, uv1, z, left, right, top, bottom;
            const uint8_t *image; // an upload of 1,024 bytes (the palette) instead: where it lies
            bool operator==(const Quad &) const = default;
        };
        struct Vertex
        {
            uint32_t xy, z, uv, colour;
        };
        bool write(uint64_t value, uint32_t reg);
        bool vertex(uint64_t xyz, bool draws);
        bool filters(std::vector<NativeScreenOp> &ops) const;
        bool glow(std::vector<NativeScreenOp> &ops) const;

        std::vector<Quad> quads;
        uint64_t reg[0x64] = {}, seen[2] = {};
        Vertex v[4] = {};
        uint32_t vertices = 0u;
        bool fresh = false; // PRIM written since the last vertex: a strip starts anew
    };

    void enable(bool on); // render/native_render.cpp, after effect_draws::enable
    bool drawn();         // these draws are ours now, not the GS's
#if !defined(KAMITE_RELEASE)
    void report(std::FILE *file); // render.txt's line
#endif
}
