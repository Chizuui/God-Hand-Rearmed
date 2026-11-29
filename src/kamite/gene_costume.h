#pragma once
// [Mods] Costume while Gene plays (K, Nov 29): the launcher's Costume row for Gene. "0", "2", "4", "6" = the game's
// costume number for an outfit (cCoreSave_getCostumeNo answers it, keeping the save's own odd bit: the odd numbers
// look like the even ones with three motions swapped, likely the last level's; so the game loads and treats Gene as
// wearing the outfit, and the save's own number is left as it is); anything else ("save", the default): the save's.
// Not for other characters (Xavier looks the same in every costume; Olivia has her own).
#include "ps2_runtime.h"

namespace kamite::gene_costume
{
    // The costume picked for Gene (0..7), or -1: the save's (KAMITE_CHARACTER gene or unset, KAMITE_COSTUME a digit).
    int picked();
    // The costume the game sees: the pick's outfit with the save's odd bit, else the save's own (the byte +0xAE).
    uint32_t seen(uint32_t saveValue);
    // Hooks cCoreSave_getCostumeNo (0x1FC0A8) when a costume is picked.
    void install(PS2Runtime &runtime);
}
