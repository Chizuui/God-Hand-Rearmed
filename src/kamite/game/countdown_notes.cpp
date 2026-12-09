// The exact countdowns' notes (countdown_notes.h), moved from frame_patches.cpp's cdNote / cdNoted (Dec 6, batch C).

#include "kamite/game/countdown_notes.h"

#include "kamite/game/frame_rate.h"

namespace kamite::game::rate::countdown
{
    namespace
    {
        State g_notes;

        void note(uint32_t addr, uint32_t counter)
        {
            if (g_notes.frame != counter)
            {
                g_notes.frame = counter;
                g_notes.count = 0;
            }
            for (uint32_t i = 0; i < g_notes.count; ++i)
                if (g_notes.addr[i] == addr)
                    return;
            if (g_notes.count < 128u)
                g_notes.addr[g_notes.count++] = addr;
        }
        bool noted(uint32_t addr, uint32_t counter)
        {
            if (!earlierThisFrame(g_notes.frame, counter)) // the tick's notes are for the updates after it
                return false;
            for (uint32_t i = 0; i < g_notes.count; ++i)
                if (g_notes.addr[i] == addr)
                    return true;
            return false;
        }
    }

    bool State::operator==(const State &o) const
    {
        if (frame != o.frame || count != o.count)
            return false;
        for (uint32_t i = 0; i < count && i < 128u; ++i)
            if (addr[i] != o.addr[i])
                return false;
        return true;
    }
    State &state() { return g_notes; }

    uint32_t load(uint32_t value, uint32_t addr, uint32_t counter, bool held, bool doNote)
    {
        if (!held)
        {
            if (value == 1u && doNote)
                note(addr, counter);
            return value;
        }
        return value != 0u || noted(addr, counter) ? value + 1u : value;
    }

    int32_t guard(int32_t value, int32_t threshold, uint32_t addr, uint32_t counter, bool held, bool doNote)
    {
        if (!held)
        {
            if (value == threshold && doNote)
                note(addr, counter);
        }
        else if (value == threshold - 1 && noted(addr, counter))
            value = threshold;
        return value;
    }
}

namespace kamite::game::rate::toggle
{
    namespace
    {
        State g_notes;
    }

    bool State::operator==(const State &o) const
    {
        if (frame != o.frame || count != o.count)
            return false;
        for (uint32_t i = 0; i < count && i < 16u; ++i)
            if (addr[i] != o.addr[i] || value[i] != o.value[i])
                return false;
        return true;
    }
    State &state() { return g_notes; }

    uint32_t load(uint32_t value, uint32_t addr, uint32_t counter, bool held, bool note)
    {
        // `frame`: the tick of the 30 FPS frame whose later updates made the notes (at k = 2: the update before the second
        // half that noted). The next tick sees them; every later update of that frame keeps the first update's value.
        if (!held)
        {
            if (g_notes.frame + k() == counter)
                for (uint32_t i = 0; i < g_notes.count; ++i)
                    if (g_notes.addr[i] == addr)
                        return g_notes.value[i];
            return value;
        }
        if (!note)
            return 0u;
        if (const uint32_t tick = counter - subStepAt(counter); g_notes.frame != tick)
        {
            g_notes.frame = tick;
            g_notes.count = 0;
        }
        bool noted = false;
        for (uint32_t i = 0; i < g_notes.count && !noted; ++i)
            noted = g_notes.addr[i] == addr;
        if (!noted && g_notes.count < 16u)
        {
            g_notes.addr[g_notes.count] = addr;
            g_notes.value[g_notes.count++] = value;
        }
        return 0u;
    }
}
