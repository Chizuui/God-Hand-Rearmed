// The halved rate off cEmManage's list (halved_rate.h).

#include "kamite/game/halved_rate.h"

#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "runtime/ps2_save_state.h"

#include <cstring>

namespace kamite::game::rate::halved
{
    namespace
    {
        constexpr uint32_t kManager = 0x5864F0u, kSlots = 0x500u; // cEmManage: its list's first slot (next +4, object +8)
        constexpr uint32_t kRate = 0x5A8u, kClass = 0x214u;
        State g_state;

        uint32_t word(const uint8_t *rdram, uint32_t address)
        {
            uint32_t v;
            std::memcpy(&v, rdram + (address & PS2_RAM_MASK), sizeof(v));
            return v;
        }
        bool object(uint32_t obj) { return obj >= 0x100000u && obj < PS2_RDRAM_SIZE - 0x1A00u; }
        // A load drops the records: their objects are another run's.
        void afterLoad()
        {
            if (const uint32_t loads = ps2x::savestate::loadCount(); loads != g_state.loads)
            {
                g_state.loads = loads;
                g_state.perUpdate.clear();
            }
        }
    }

    State &state() { return g_state; }

    bool listed(const uint8_t *rdram, uint32_t obj)
    {
        uint32_t slot = word(rdram, kManager + kSlots);
        for (int guard = 0; guard < 128 && slot >= 0x100000u && slot < PS2_RDRAM_SIZE - 16u; ++guard)
        {
            if (word(rdram, slot + 8u) == obj)
                return obj != 0u;
            slot = word(rdram, slot + 4u);
        }
        return false;
    }

    bool halvedRate(const uint8_t *rdram, uint32_t obj)
    {
        if (listed(rdram, obj))
            return true;
        afterLoad();
        const auto it = g_state.perUpdate.find(obj);
        return it != g_state.perUpdate.end() && object(obj) && it->second.vt == word(rdram, obj + kClass) &&
               it->second.bits == word(rdram, obj + kRate);
    }

    void stored(const uint8_t *rdram, uint32_t obj, uint32_t bits, bool perUpdate)
    {
        afterLoad();
        if (!object(obj))
            return;
        if (perUpdate)
            g_state.perUpdate[obj] = Entry{word(rdram, obj + kClass), bits};
        else
            g_state.perUpdate.erase(obj);
    }

    void copied(const uint8_t *rdram, uint32_t obj, uint32_t bits, uint32_t source, bool zeroIsSpeedRate)
    {
        stored(rdram, obj, bits, source == 0u ? zeroIsSpeedRate : halvedRate(rdram, source));
    }
}
