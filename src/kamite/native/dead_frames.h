#pragma once

// The dead-frames diagnostic (claude/sweep-map.md (1); dev builds only, KAMITE_NATIVE_FILL): before a live native runs,
// the stack its original would use below the entry sp ([sp - reach, sp), its whole static call tree) is filled with a
// tag; what the native writes as the original overwrites it, so a tag that survives marks a byte the native leaves
// unwritten. A replay line that moves then says the game reads such a byte. A decline puts the saved bytes back.

#include "runtime/ps2_memory.h"

#include <cstdint>
#include <cstring>

namespace kamite::native::dead_frames
{
    struct Reach
    {
        uint32_t address; // the native's entry
        uint32_t reach;   // the original's reach below its entry sp (bytes)
    };

    // From the ELF (the sandbox's frames.py on SLUS_215.03, Dec 2): the 83 live natives with a frame. A native that is
    // not listed has none (a leaf) or is newer than this table: not filled.
    inline constexpr Reach kReach[] = {
        {0x00101E28u, 0x010u}, // Tramp_001F7DF8_00101E28
        {0x00104010u, 0x760u}, // func_00104010
        {0x00106218u, 0x240u}, // func_00106218
        {0x001067B8u, 0x250u}, // func_001067B8
        {0x00107360u, 0x1A0u}, // func_00107360
        {0x00107C68u, 0x0D0u}, // func_00107C68
        {0x0012ED60u, 0x3D0u}, // func_0012ED60
        {0x0012F288u, 0x040u}, // func_0012F288
        {0x0012F4C8u, 0x0C0u}, // func_0012F4C8
        {0x0012F750u, 0x2E0u}, // func_0012F750
        {0x0012FC20u, 0x420u}, // func_0012FC20
        {0x00130700u, 0x2F0u}, // func_00130700
        {0x001311A0u, 0x3C0u}, // func_001311A0
        {0x00131E10u, 0x550u}, // ChkLine
        {0x001321D8u, 0x510u}, // func_001321D8
        {0x001329C0u, 0x6C0u}, // func_001329C0
        {0x00135348u, 0x1A0u}, // func_00135348
        {0x00135B18u, 0x230u}, // SphereTriangle
        {0x00135D50u, 0x240u}, // SphereSquare
        {0x00135EC8u, 0x0B0u}, // func_00135EC8
        {0x00136030u, 0x0C0u}, // func_00136030
        {0x001361A0u, 0x150u}, // func_001361A0
        {0x00136458u, 0x180u}, // func_00136458
        {0x001365B8u, 0x190u}, // HitProbe_probeHitPoint
        {0x00147528u, 0x010u}, // MtxCopy
        {0x00147548u, 0x010u}, // MtxMultiply
        {0x00147728u, 0x060u}, // MtxInitRotVec
        {0x00147A48u, 0x120u}, // MtxInitCoord
        {0x00147B18u, 0x080u}, // MtxMulTransVec
        {0x00147B60u, 0x0D0u}, // MtxMulRotVec
        {0x00147BF8u, 0x080u}, // MtxMulScaleVec
        {0x00147C88u, 0x150u}, // func_00147C88
        {0x00148160u, 0x010u}, // MtxGetScaleVec
        {0x00148690u, 0x240u}, // func_00148690
        {0x00148BD8u, 0x230u}, // func_00148BD8
        {0x00148D30u, 0x230u}, // func_00148D30
        {0x00149EB8u, 0x550u}, // cModel_calcParts
        {0x0014A038u, 0x590u}, // cModel_calcWorldParts
        {0x0014AAB8u, 0x600u}, // cModel_Tag_set_scr
        {0x0014AC90u, 0x610u}, // cModel_Tag_set_rate
        {0x0014B4D0u, 0x250u}, // cModel_setNodeMaterial
        {0x0014B5D8u, 0x240u}, // ForwardAttackByMode_14B5D8
        {0x0014B810u, 0x020u}, // func_0014B810
        {0x0014B9A0u, 0x0E0u}, // func_0014B9A0
        {0x0014C5A0u, 0x050u}, // func_0014C5A0
        {0x0014C6B8u, 0x050u}, // cModel_queuePacket
        {0x0014C7E8u, 0x560u}, // func_0014C7E8
        {0x0014D0E8u, 0x560u}, // func_0014D0E8
        {0x00150138u, 0x100u}, // cParts_calcLocal
        {0x001501D0u, 0x3B0u}, // func_001501D0
        {0x00150DC8u, 0x020u}, // func_00150DC8
        {0x00150F68u, 0x020u}, // func_00150F68
        {0x00151398u, 0x180u}, // func_00151398
        {0x00151688u, 0x110u}, // func_00151688
        {0x00151990u, 0x0F0u}, // func_00151990
        {0x00151CC0u, 0x100u}, // func_00151CC0
        {0x00152A20u, 0x700u}, // IK_InverseKinematics
        {0x00153158u, 0x410u}, // func_00153158
        {0x00153808u, 0x470u}, // cModel_aimIkPart
        {0x00153B00u, 0x140u}, // func_00153B00
        {0x00154240u, 0x1D0u}, // func_00154240
        {0x00156D70u, 0x4F0u}, // func_00156D70
        {0x00158328u, 0x180u}, // func_00158328
        {0x00158CD0u, 0x0A0u}, // func_00158CD0
        {0x001599B0u, 0x060u}, // RecDecode_readHeader
        {0x00159AD0u, 0x0B0u}, // func_00159AD0
        {0x00159DA0u, 0x050u}, // QuantBox_decodeBounds
        {0x0015A190u, 0x170u}, // func_0015A190
        {0x0015A6A0u, 0x310u}, // func_0015A6A0
        {0x0015ABA0u, 0x240u}, // func_0015ABA0
        {0x0015ADA0u, 0x050u}, // Quat_rotatePoint
        {0x0015AF30u, 0x0E0u}, // func_0015AF30
        {0x001F8140u, 0x010u}, // capVu0Acos
        {0x001F8DF8u, 0x150u}, // func_001F8DF8
        {0x002D7E50u, 0x0B0u}, // func_002D7E50
        {0x002D8008u, 0x030u}, // func_002D8008
        {0x0030A8C8u, 0x0B0u}, // sceVu0CameraMatrix
        {0x0030A978u, 0x060u}, // sceVu0NormalLightMatrix
        {0x0030AA40u, 0x0A0u}, // func_0030AA40
        {0x0031A600u, 0x010u}, // func_0031A600
        {0x0031A650u, 0x010u}, // func_0031A650
        {0x003A1AE8u, 0x2A0u}, // tanf
        {0x003A1B78u, 0x0E0u}, // func_003A1B78
    };
    inline constexpr uint32_t kMaxReach = 0x800u; // the largest reach above fits (the saved bytes' buffer)

    // Not filled: the stack bytes [sp - to, sp - from) a native reads before writing them itself, as its original does
    // (the sandbox's fill probe, 10,000 ordinary calls each with no input in the window: with them filled its own
    // result changes, so a move would name the reader, not a writer; whole quadwords); `to` = 0: the whole native (0x104010: the step is generated from the asm, its frames written as the
    // original's by construction; its self-reads can't be probed without the cases' RAM).
    struct Keep
    {
        uint32_t address;
        uint32_t from, to;
    };
    inline constexpr Keep kKeep[] = {
        {0x00104010u, 0u, 0u},       // func_00104010 (the cloth step)
        {0x001329C0u, 0x0E0u, 0x0F0u}, // func_001329C0 (the floor): its frame +0x80..+0x8F
        {0x001329C0u, 0x100u, 0x110u}, // func_001329C0: its frame +0x60..+0x6F
        {0x00152A20u, 0x100u, 0x120u}, // IK_InverseKinematics: its frame +0x90..+0xAF
        {0x00152A20u, 0x130u, 0x140u}, // IK_InverseKinematics: its frame +0x70..+0x7F
    };

    inline uint32_t reachOf(uint32_t address)
    {
        for (const Keep &k : kKeep)
            if (k.address == address && k.to == 0u)
                return 0u;
        for (const Reach &r : kReach)
            if (r.address == address)
                return r.reach;
        return 0u;
    }

    // The tag: 0xC4E5 (a float of about -1833; as a pointer KSEG2, which the runtime doesn't map), the native's slot,
    // the word's own address >> 2 (low byte): a tag found at another address was copied there.
    inline uint32_t tag(uint32_t slot, uint32_t offset) { return 0xC4E50000u | ((slot & 0xFFu) << 8) | ((offset >> 2) & 0xFFu); }
    inline bool isTag(uint32_t word) { return (word >> 16) == 0xC4E5u; }

    // The bytes to fill: [top - reach, top) for the RAM offset `top` of the entry sp, clamped to the thread's stack
    // [stackLow, stackHigh) (RAM offsets). False (nothing to fill) when sp is unaligned or outside that stack.
    inline bool bounds(uint32_t top, uint32_t reach, uint32_t stackLow, uint32_t stackHigh, uint32_t &low)
    {
        if ((top & 0xFu) != 0u || top <= stackLow || top > stackHigh || reach == 0u || reach > kMaxReach)
            return false;
        low = top - stackLow < reach ? stackLow : top - reach;
        return true;
    }

    // Does a0-a3, t0-t3 or s0-s7 point into [low - 0x40, top) (RAM offsets)? Then the call isn't filled: a caller in
    // play keeps no data below its sp, but a pointer there would be the native's input, not its dead frame.
    template <class Ctx>
    inline bool argumentIn(const Ctx *ctx, uint32_t low, uint32_t top)
    {
        static constexpr int kRegs[] = {4, 5, 6, 7, 8, 9, 10, 11, 16, 17, 18, 19, 20, 21, 22, 23};
        for (int r : kRegs)
        {
            uint32_t v;
            std::memcpy(&v, &ctx->r[r], 4);
            const uint32_t o = v & PS2_RAM_MASK;
            if (o + 0x40u > low && o < top)
                return true;
        }
        return false;
    }

    // Saves [low, top) into `saved`, then writes the tags there (word by word: low and top are 4-aligned), but the
    // native's kKeep ranges.
    inline void fill(uint8_t *ram, uint32_t low, uint32_t top, uint32_t slot, uint8_t *saved, uint32_t address)
    {
        std::memcpy(saved, ram + low, top - low);
        for (uint32_t o = low; o < top; o += 4u)
        {
            bool keep = false;
            for (const Keep &k : kKeep)
                keep |= k.address == address && o + k.to >= top && o + k.from < top;
            if (keep)
                continue;
            const uint32_t w = tag(slot, o);
            std::memcpy(ram + o, &w, 4);
        }
    }

    inline void restore(uint8_t *ram, uint32_t low, uint32_t top, const uint8_t *saved) { std::memcpy(ram + low, saved, top - low); }
}
