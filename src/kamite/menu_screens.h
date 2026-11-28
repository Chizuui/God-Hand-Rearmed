#pragma once

class PS2Runtime;

// Mouse in the game's sub screens beyond the pause menu (K, Nov 28; claude/menu-mouse.md "Screens"): each screen's
// move observed at its entry; while the screen is in a state with a list, the item under the pointer becomes its
// cursor (the game's own move sound) and a left click begun over it is OK (menu_mouse.h). A screen is a table: its
// move function, the state the mouse applies in, the cursor field, and which of its layout's entries (cIDBase: the
// screen object, entries at +0x04, 0xAC each; indices from K's F6 dumps and the screens' .idd layouts) make each item.
// Items are where the game draws them this frame, or at fixed places; click items (a scroll arrow, another tab while a
// list is open, a list's row clicked before a slot) do the screen's own action instead of OK.
namespace kamite::menu_screens
{
    void install(PS2Runtime &runtime);
}
