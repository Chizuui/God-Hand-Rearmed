#pragma once

#include "ps2x/state_io.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>

// The SPU2 the IOP reaches (native audio step 2 part 2, the tech deck's audio-map.md "Step 2 part 2"): the model lives in
// the port's native audio layer (src/kamite/audio/spu2.h) and registers itself before the IOP is made. Until the IOP is
// switched off (native-next.md item 6 step 3) the IOP's register window (IopMemory readSpu2 / writeSpu2) and its SPU2 DMA
// (channels 4 / 7: uploads, CRI's ADMA) forward to it, and its clock is the IOP's cycles (catch-up per access and at the
// end of each IOP batch). The model saves its whole state in its own save-state section; an IOP-era state's SPU2 section
// ("ISPU", inside the IOP's) is handed to importIopSection at its place.
namespace ps2x::iop
{
    inline constexpr uint32_t kSpu2Base = 0x1F900000u; // the register window (physical)
    inline constexpr uint32_t kSpu2End = 0x1F900800u;
    inline constexpr uint64_t kSpu2CyclesPerSample = 768u; // IOP cycles per 48 kHz sample

    [[nodiscard]] constexpr bool spu2Owns(uint32_t physical) noexcept { return physical >= kSpu2Base && physical < kSpu2End; }

    class Spu2Device
    {
    public:
        virtual ~Spu2Device() = default;

        virtual void reset() = 0;
        // IOP RAM, where ADMA blocks are read from as they play (base + the transfer's address): at every IOP reset and load.
        virtual void attachIopRam(const uint8_t *ram, uint32_t size) = 0;
        virtual void setAudioSink(std::function<void(std::span<const int16_t>)> sink) = 0;

        [[nodiscard]] virtual uint16_t read16(uint32_t physical, uint64_t cycle) = 0;
        virtual void write16(uint32_t physical, uint16_t value, uint64_t cycle) = 0;
        // A register as last written, with no catch-up (logs).
        [[nodiscard]] virtual uint16_t peek16(uint32_t physical) const = 0;

        [[nodiscard]] virtual bool autoDma(uint32_t core) const = 0;
        virtual void dmaStarted(uint32_t core) = 0;
        // AutoDMA (ADMA): IOP RAM at `address` holds blocks of 256 left + 256 right samples (0x400 bytes) that the core plays
        // as its sound data input at 48 kHz, read lazily as they are mixed, like the hardware FIFO.
        virtual void admaStart(uint32_t core, uint32_t address, size_t bytes, uint64_t cycle) = 0;
        virtual void dmaWrite(uint32_t core, const uint8_t *source, size_t bytes, uint64_t cycle) = 0;
        virtual void dmaRead(uint32_t core, uint8_t *destination, size_t bytes, uint64_t cycle) = 0;

        virtual void advanceTo(uint64_t cycle) = 0;

        // The IOP-era "ISPU" section's contents (its tag already read): what the model imports from an old state or case.
        virtual void importIopSection(ps2x::state::Reader &in) = 0;
    };

    // Before the IOP is made (the IOP takes it at each reset). nullptr = none: the IOP then has no SPU2.
    void registerSpu2Device(Spu2Device *device);
    [[nodiscard]] Spu2Device *spu2Device();
}
