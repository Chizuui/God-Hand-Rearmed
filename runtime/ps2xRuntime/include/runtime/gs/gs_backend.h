#pragma once

#include "runtime/ps2_native_draw.h"

#include "runtime/gs/gs_types.h"

#include <cstdint>
#include <vector>

// Privileged registers at a vsync, PS2 map order (PMODE ... BGCOLOR at 0x12000000 + 0x10 * i), then CSR, IMR, BUSDIR,
// SIGLBLID. Same layout as pcsx2gs_api.h's Pcsx2GsPrivRegs.
struct GSVSyncRegs
{
    uint64_t regset1[15]{};
    uint64_t csr = 0;
    uint64_t imr = 0;
    uint64_t busdir = 0;
    uint64_t siglblid = 0;
};

class GSRasterBackend
{
public:
    virtual ~GSRasterBackend() = default;

    virtual void Initialize(uint8_t *vram, uint32_t vramSize) = 0;
    virtual void Reset() = 0;

    virtual void Submit(const GSPrimitiveBatch &batch) = 0;
    virtual void LoadClut(const GSTex0Reg &tex0, const GSTexClutReg &texclut) = 0;

    virtual void BeginTransfer(const GSTransferCommand &command) = 0;
    virtual void UploadImage(const uint8_t *data, uint32_t sizeBytes) = 0;

    virtual void Flush() = 0;
    virtual void TextureFlush() = 0;
    virtual void Sync(GSSyncReason reason) = 0;
    virtual PresentationFrame Present(const GSPresentationRequest &request) = 0;

    virtual bool ClearFramebuffer(const GSContext &context, uint32_t rgba) = 0;
    virtual uint32_t ConsumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes) = 0;

    virtual uint32_t ReadVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y) const = 0;
    virtual void WriteVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y, uint32_t value) = 0;
    virtual void SnapshotVram(std::vector<uint8_t> &out) const = 0;
    virtual GSTransferSnapshot GetTransferSnapshot() const = 0;

    // Back ends that take the GIF stream itself (PCSX2's GS, gs_pcsx2_backend.cpp) instead of the decoded primitives:
    // the front end still parses the stream (SIGNAL/FINISH/LABEL, transfers) but sends no draws, CLUT loads or image
    // data, and passes the bytes it consumed, the vsyncs and GS resets here.
    virtual bool WantsRawGif() const { return false; }
    virtual void RawGif(const uint8_t *data, uint32_t sizeBytes) {}
    virtual void VSync(const GSVSyncRegs &regs) {}
    virtual void GsReset() {}

    // Rung 5 (runtime/ps2_native_draw.h): a native draw, then the GIF packet it stands for (through RawGif as usual), then
    // NativeDrawEnd. The back end may draw it natively (shadow: beside the packet, to compare; live: instead of it).
    virtual void NativeDrawBegin(const NativeDraw &draw) {}
    // The same record as its side packet's bytes (appendNativeDrawPacket's layout), for a back end that can pass them on
    // without decoding and re-encoding them (rung 5 step 6's speed round 2: the threaded back end)
    virtual void NativeDrawRaw(const uint8_t *side, uint32_t bytes, const NativeDraw &draw) { (void)side; (void)bytes; NativeDrawBegin(draw); }
    virtual void NativeDrawEnd() {}
    // A record with no packet behind it (step 6b): its side packet and the end of the pair, as one call, so a queueing back
    // end takes its lock once per draw instead of twice (the threaded back end: Android profile, Dec 13).
    virtual void NativeDrawAlone(const uint8_t *side, uint32_t bytes, const NativeDraw &draw)
    {
        NativeDrawRaw(side, bytes, draw);
        NativeDrawEnd();
    }
};
