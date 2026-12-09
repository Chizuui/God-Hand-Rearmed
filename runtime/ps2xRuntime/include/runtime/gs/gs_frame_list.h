#pragma once

// The swap's step 2 (the tech deck's claude/swap-plan.md "Step 2"): a frame of our own. The port's GS front end
// (gs_frontend.cpp) turns the GIF stream it already reads into a renderer-neutral list in the game's order: draws (our
// batching: a run of primitives with the same GPU state, ended by a state change, a transfer or palette load over what
// the draw uses, a screen op, a read back or the frame's end), transfers, palette loads, screen ops, the vsync's display
// registers, resets. Step 2 builds it in dev replays only (render.txt) and hands it to the GS inside the GIF stream as
// GIF NOP packets (any GS ignores them), where pcsx2gs's check (compat/NativeFrame.cpp) holds every primitive the GS
// draws against it. Not in the precompiled header's includes (keep it so: the cloud lab's cache).
#include "runtime/ps2_native_draw.h"

#include <cstdint>
#include <vector>

namespace ps2x::gs::frame
{
    // A chunk of the list: a GIF packet (REGLIST, one register: NOP; NLOOP = its words) whose first data word is kMagic,
    // then the payload's size in bytes, then the payload (records, padded to 8 bytes).
    constexpr uint64_t kMagic = 0x3154534C4D52464Bull; // "KFRMLST1"

    // A record: its kind (one byte), then its body.
    enum Kind : uint8_t
    {
        K_DRAW = 1,  // State, u8 primitive class (0 point, 1 line, 2 triangle, 3 sprite), u8 pad[3], u32 vertices,
                     // u32 indices, Vertex[vertices], u32 index[indices] (n per primitive by class: 1, 2, 3, 2)
        K_TRANSFER,  // u64 BITBLTBUF, TRXPOS, TRXREG, u8 TRXDIR (0 upload, 1 download, 2 local copy)
        K_PALETTE,   // u64 TEX0 (or TEX2 merged into the context's TEX0) whose CLD loads the palette, u8 context
        K_SCREEN,    // u32 the screen op's kind (runtime/ps2_native_screen.h), u32 its value
        K_VSYNC,     // u64 the privileged registers PMODE .. BGCOLOR (15), then CSR
        K_RESET,     // a GS reset or a state load: the GS's memory and registers start over
    };

    // A draw's GPU state: the registers that decide how it draws, each zero where the draw does not use it (the GS's own
    // rule for when a change matters, GSState::TestDrawChanged). TEX0 without CLD. The context's registers are the
    // one PRIM.CTXT picks.
    struct State
    {
        uint64_t prim; // PRIM's bits 0-10 (PRMODE's when PRMODECONT.AC is 0), the type left in
        uint64_t frame, zbuf, test, alpha, tex0, tex1, clamp, miptbp1, miptbp2, scissor, xyoffset, fba;
        uint64_t texa, fogcol, pabe, dthe, dimx, colclamp, scanmsk;
        bool operator==(const State &o) const;
        bool sameDraw(const State &o) const; // the same GPU state: PRIM's type may differ within its class
    };
    static_assert(sizeof(State) == 20 * 8, "State layout");

    // A vertex as the GS takes it (every field raw): ST and Q as written (Q: PACKED STQ's or RGBAQ's), RGBA, X and Y
    // (12.4, XYOFFSET not removed), Z (32 bits: XYZ2's; XYZF2's 24), UV (U bits 0-13, V 16-29), F.
    struct Vertex
    {
        uint32_t s, t, q; // float bits
        uint32_t rgba;
        uint16_t x, y;
        uint32_t z;
        uint32_t uv;
        uint8_t fog;
        uint8_t pad[3];
    };
    static_assert(sizeof(Vertex) == 32, "Vertex layout");

    // Switched on by the dev replays' report (src/kamite/render/native_render.cpp); off: every call returns at once.
    void enable(bool on);
    bool on();

    // The front end's calls, in stream order (its state mutex held).
    void tag(uint64_t tagLo);                         // a GIF tag starts (Q = 1)
    void reg(uint8_t addr, uint64_t value);           // a register write (A+D, REGLIST, PACKED's register descriptors)
    void packed(uint8_t desc, uint64_t lo, uint64_t hi); // a PACKED vertex descriptor (RGBA, STQ, UV, XYZF2, XYZ2, FOG, XYZF3, XYZ3)
    void record(const NativeDraw &draw);              // a native draw's record (programs 0-6): its primitives
    void recordPacket(bool inside);                   // the packet behind a record: the record stands for it
    void screen(const NativeDraw &draw);              // a screen op (program 7)
    void vsync(const uint64_t *regset1, uint64_t csr); // the frame ends
    void reset();

    // The bytes to hand the back end as a GIF packet now (a chunk), if any; whole = take everything (the frame's end).
    bool take(std::vector<uint8_t> &out, bool whole);

    // Totals for render.txt: draws, primitives, vertices, records by kind, bytes sent, the builder's time.
    struct Stats
    {
        uint64_t frames = 0, draws = 0, primitives = 0, vertices = 0, transfers = 0, palettes = 0, screens = 0,
                 resets = 0, bytes = 0, chunks = 0, nanoseconds = 0;
        uint64_t fromRecords = 0, fromPackets = 0; // primitives
        uint64_t endedBy[8] = {}; // why a draw ended: 0 state, 1 transfer, 2 palette, 3 screen, 4 vsync, 5 reset, 6 read back
        // draws whose texture lies on a buffer drawn to before (a target: render to texture); the first few: TEX0, the
        // target's FRAME / ZBUF, the draw's FRAME
        uint64_t fromTarget = 0;
        uint64_t fromTargetSeen[8][3] = {};
    };
    Stats stats();
}
