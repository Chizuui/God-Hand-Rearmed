#pragma once

#include <cstdint>
#include <map>

// The halved rate off cEmManage's list (Dec 11, claude/f1-map.md "The halved rate"; K's choice "General"), part of the
// frame-rate module. An object's speed rate +0x5A8 is the per-update value (1 / k of the 30 FPS frame's; slow motion's 0.1
// is 0.1 / k) when cEmManage_Main hands it out (the list) or when the object's own code stores cEmManage_GetSpeedRate there,
// or copies a holder's / owner's that is per update, every update (the weapons, the familiar, the boulders, the kinds' own
// updates: tools/fps60/halved_rate_census.py, src/kamite/fps60_halved_rate_sites.inc). The rules that turn the rate back
// into the 30 FPS value (x k: SetMotion's first frame, the voices' slow owner) ask halvedRate(): listed, or the record says
// the object's current +0x5A8 is the per-update value its code stored. Every other store into it (a constant, Gene's copy)
// drops the record; a different value or class at the address (a new object) doesn't match it.
namespace kamite::game::rate::halved
{
    // cEmManage's list holds `obj` (manager 0x5864F0, its slots from +0x500).
    bool listed(const uint8_t *rdram, uint32_t obj);
    // `obj`'s +0x5A8 is the per-update rate (game thread).
    bool halvedRate(const uint8_t *rdram, uint32_t obj);

    // A store of `bits` into `obj` +0x5A8 (game thread, k > 1: the hooks and the natives that make such a store):
    // per update or not.
    void stored(const uint8_t *rdram, uint32_t obj, uint32_t bits, bool perUpdate);
    // A store of `source`'s +0x5A8 (per update when halvedRate(source)); `source` 0: GetSpeedRate's, per update, when
    // `zeroIsSpeedRate` (the code tested it: the census's copy0), else nothing per update.
    void copied(const uint8_t *rdram, uint32_t obj, uint32_t bits, uint32_t source, bool zeroIsSpeedRate);

    // The records (tools: the fuzzer and shadow_test compare them). Dropped on a save-state load.
    struct Entry
    {
        uint32_t vt = 0, bits = 0; // the object's class (+0x214) and the value stored
        bool operator==(const Entry &) const = default;
    };
    struct State
    {
        uint32_t loads = 0;
        std::map<uint32_t, Entry> perUpdate; // object -> its last per-update store
        bool operator==(const State &o) const { return perUpdate == o.perUpdate; }
    };
    State &state();
}
