#pragma once

// Native draws (the renderer rung, claude/native-next.md item 5 and claude/rung5-map.md in the tech deck): a draw a
// native program hands to the renderer instead of (live) or beside (shadow) the GS packet it kicks. Renderer-neutral and
// in the GS's own encodings, so a consumer reproduces exactly what the GS would draw: the program's transform stays on
// the CPU (K, Dec 3), the GPU only rasterizes. The GS context (TEX0, ALPHA, TEST, FRAME, ZBUF, ...) is not in the record:
// it is the GS's state at the point the packet would have reached the GS, which the consumer reads where it runs.
#include <cstdint>
#include <cstring>
#include <vector>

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
    uint64_t tag[2] = {0u, 0u}; // the packet's GIF tag as the program wrote it (rung 5 step 6: the GS's tag step)
    bool packetOmitted = false; // step 6b: no packet follows the record (the GS takes everything from it)
    const NativeDrawVertex *vertices = nullptr; // valid during the sink call only
};

enum : uint32_t
{
    kNativeDrawScenery = 1,   // the scenery strip (src/kamite/render/scenery_strip.cpp)
    kNativeDrawCharacter = 2, // the plain character program (src/kamite/render/character_skin.cpp)
    kNativeDrawCharacterSpecular = 3, // character + specular (src/kamite/render/character_specular.cpp)
    kNativeDrawClipScenery = 4, // clip scenery: its strip and each clipped piece (a fan; src/kamite/render/clip_scenery.cpp)
    kNativeDrawEffects = 5, // the effects' billboards (the game's side: src/kamite/native/effect_draws.cpp; no VU1 program)
    kNativeDrawHud = 6, // the 2D: HUD, menus (src/kamite/native/hud_draws.cpp; no VU1 program)
};

// Called by a native VU1 program for each packet it kicks, before the kick (shadow: the GS still draws the packet).
using NativeDrawSink = void (*)(void *user, const NativeDraw &draw);

// The side packet (rung 5 build 1): a native draw travels to the GS frontend in front of its own GIF packet, in the same
// submit, so every queue and the PATH arbitration keep the two together and in the GS's order. It is a GIF packet the GS
// would ignore (REGLIST, one register: NOP; EOP clear, so the path keeps the bus), its words: kNativeDrawMagic, then
// program | kickPc << 32, then prim | packetOmitted << 62 | hasPrim << 63, then count, then the packet's GIF tag (two
// words), then the vertices (28 bytes each). The GS frontend takes it out before anything else sees the stream
// (GS::processGIFPacket); dev digests skip it (nativeDrawPacketSize).
constexpr uint64_t kNativeDrawMagic = 0x3257415244564E4Bull; // "KNVDRAW2" (step 6: the tag and the omitted bit)
constexpr uint32_t kNativeDrawHeadWords = 6u;

// Step 6b: the packet a record stands for, rebuilt (the tag, then PACKED STQ / RGBAQ / XYZF2 per vertex, every bit the
// GS reads: ST, Q, RGBA's four low bytes, X, Y, Z (bits 68-91), F (100-107), ADC (111)); for the front end when the
// stream needs the packet's bytes after all (a GIF continuation open, the full parse). pcsx2gs builds the same.
inline void appendNativeDrawRebuiltPacket(std::vector<uint8_t> &out, const NativeDraw &draw)
{
    const size_t at = out.size();
    out.resize(at + 16u + 48u * static_cast<size_t>(draw.count));
    uint8_t *p = out.data() + at;
    std::memcpy(p, draw.tag, 16);
    p += 16;
    for (uint32_t i = 0; i < draw.count; ++i)
    {
        const NativeDrawVertex &r = draw.vertices[i];
        uint32_t sb, tb, qb;
        std::memcpy(&sb, &r.s, 4);
        std::memcpy(&tb, &r.t, 4);
        std::memcpy(&qb, &r.q, 4);
        const uint64_t w[6] = {sb | static_cast<uint64_t>(tb) << 32, qb,
                               (r.rgba & 0xFFu) | static_cast<uint64_t>((r.rgba >> 8) & 0xFFu) << 32,
                               ((r.rgba >> 16) & 0xFFu) | static_cast<uint64_t>(r.rgba >> 24) << 32,
                               r.x | static_cast<uint64_t>(r.y) << 32,
                               static_cast<uint64_t>(r.z & 0xFFFFFFu) << 4 | static_cast<uint64_t>(r.fog) << 36 |
                                   static_cast<uint64_t>(r.adc ? 1u : 0u) << 47};
        std::memcpy(p, w, 48);
        p += 48;
    }
}

inline uint32_t nativeDrawPacketBytes(uint32_t count)
{
    const uint32_t words = kNativeDrawHeadWords + (28u * count + 7u) / 8u;
    return 16u + (words * 8u + 15u) / 16u * 16u;
}

// Appends draw's side packet to out.
inline void appendNativeDrawPacket(std::vector<uint8_t> &out, const NativeDraw &draw)
{
    const uint32_t words = kNativeDrawHeadWords + (28u * draw.count + 7u) / 8u;
    const size_t at = out.size();
    out.resize(at + nativeDrawPacketBytes(draw.count), 0u);
    uint8_t *p = out.data() + at;
    const uint64_t lo = static_cast<uint64_t>(words) | (1ull << 58) | (1ull << 60); // NLOOP, FLG REGLIST, NREG 1
    const uint64_t hi = 0xFull;                                                      // NOP
    const uint64_t head[kNativeDrawHeadWords] = {
        kNativeDrawMagic, static_cast<uint64_t>(draw.program) | static_cast<uint64_t>(draw.kickPc) << 32,
        (draw.prim & 0x7FFull) | (draw.packetOmitted ? 1ull << 62 : 0ull) | (draw.hasPrim ? 1ull << 63 : 0ull), draw.count,
        draw.tag[0], draw.tag[1]};
    std::memcpy(p, &lo, 8);
    std::memcpy(p + 8, &hi, 8);
    std::memcpy(p + 16, head, sizeof(head));
    if (draw.count)
        std::memcpy(p + 16 + 8 * kNativeDrawHeadWords, draw.vertices, 28u * draw.count);
}

// The side packet at data, if there is one: its size in bytes (0: none); draw and vertices filled when not null.
inline uint32_t nativeDrawPacketSize(const uint8_t *data, uint32_t size, NativeDraw *draw = nullptr,
                                     std::vector<NativeDrawVertex> *vertices = nullptr)
{
    if (!data || size < 16u + 8u * kNativeDrawHeadWords)
        return 0u;
    uint64_t lo, hi, magic, word1, word2, count;
    std::memcpy(&lo, data, 8);
    std::memcpy(&hi, data + 8, 8);
    std::memcpy(&magic, data + 16, 8);
    if (magic != kNativeDrawMagic || ((lo >> 58) & 3u) != 1u || ((lo >> 60) & 0xFu) != 1u || (hi & 0xFu) != 0xFu ||
        ((lo >> 15) & 1u) != 0u)
        return 0u;
    std::memcpy(&word1, data + 24, 8);
    std::memcpy(&word2, data + 32, 8);
    std::memcpy(&count, data + 40, 8);
    if (count > 0xFFFFu || nativeDrawPacketBytes(static_cast<uint32_t>(count)) > size ||
        (lo & 0x7FFFu) != kNativeDrawHeadWords + (28u * count + 7u) / 8u)
        return 0u;
    if (draw)
    {
        draw->program = static_cast<uint32_t>(word1);
        draw->kickPc = static_cast<uint32_t>(word1 >> 32);
        draw->prim = word2 & 0x7FFull;
        draw->hasPrim = (word2 >> 63) != 0u;
        draw->packetOmitted = ((word2 >> 62) & 1u) != 0u;
        draw->count = static_cast<uint32_t>(count);
        std::memcpy(draw->tag, data + 48, 16);
        draw->vertices = nullptr;
        if (vertices)
        {
            vertices->resize(static_cast<size_t>(count));
            if (count)
                std::memcpy(vertices->data(), data + 16 + 8 * kNativeDrawHeadWords, 28u * static_cast<size_t>(count));
            draw->vertices = vertices->data();
        }
    }
    return nativeDrawPacketBytes(static_cast<uint32_t>(count));
}
