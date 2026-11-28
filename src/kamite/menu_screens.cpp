// Mouse in the game's sub screens beyond the pause menu (menu_screens.h; K, Nov 28; claude/menu-mouse.md "Screens").
#include "kamite/menu_screens.h"

#include "kamite/function_hooks.h"
#include "kamite/game_layout.h"
#include "kamite/log.h"
#include "kamite/menu_mouse.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "runtime/ee_scheduler.h"
#include "runtime/ps2_memory.h" // PS2_RAM_MASK

#include <array>
#include <cmath>
#include <cstring>

namespace kamite::menu_screens
{
    namespace
    {
        namespace ent = game::IDBaseEnt;
        namespace idb = game::IDBase;
        constexpr uint32_t kSePlay = 0x2CB8A0u;  // (0x5FEE00, 0, id, -1, -1, 0, 0): the menus' sound calls
        constexpr uint32_t kSeManager = 0x5FEE00u;
        constexpr uint16_t kSeMove = 0x15Fu;     // what the screens' own up / down / left / right play

        uint8_t *g_ram = nullptr;
        uint8_t *at(uint32_t a) { return g_ram + (a & PS2_RAM_MASK); }
        uint32_t rd32(uint32_t a)
        {
            uint32_t v;
            std::memcpy(&v, at(a), 4);
            return v;
        }
        float rdf(uint32_t a)
        {
            float v;
            std::memcpy(&v, at(a), 4);
            return v;
        }
        bool valid(uint32_t a, uint32_t bytes = 4u) { return a >= 0x100000u && a + bytes <= PS2_RDRAM_SIZE; }

        // A guest function run to its end on a copy of the registers (as options_screen.cpp's).
        void sound(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint16_t id)
        {
            if (!runtime || !runtime->hasFunction(kSePlay))
                return;
            PS2Runtime::RecompiledFunction fn = runtime->lookupFunction(kSePlay);
            if (!fn)
                return;
            const R5900Context saved = *ctx;
            const uint32_t args[] = {kSeManager, 0u, id, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u, 0u};
            for (int i = 0; i < 7; ++i)
                SET_GPR_U32(ctx, 4 + i, args[i]);
            ctx->pc = kSePlay;
            runtime->eeScheduler().beginHostCall();
            fn(rdram, ctx, runtime);
            runtime->eeScheduler().endHostCall();
            *ctx = saved;
        }

        // One item: the cursor value it is, and the layout entries (indices) whose drawn extents make it.
        constexpr int kItemEntries = 6, kItems = 10;
        struct Item
        {
            int value;
            int entries[kItemEntries]; // -1 ends the list
        };
        struct Screen
        {
            const char *name;
            uint32_t move;
            bool (*active)(uint32_t self); // the state the items take the mouse in
            uint32_t cursor;               // the cursor field
            int width;                     // 1 (signed byte) or 2 (signed halfword)
            bool allDrawn;                 // only while every item is drawn (a layout variant not seen in the dumps: off)
            int itemCount;
            Item items[kItems];
            uint32_t layout = 0u;          // the items' cIDBase: the screen object + this
            bool (*allows)(uint32_t self, int value) = nullptr; // a value the screen cannot take now (a list's rows
                                                                 // past its end) is no item
            // A cursor of more than one field (the value encodes them), instead of cursor / width.
            int (*read)(uint32_t self) = nullptr;
            void (*write)(uint32_t self, int value) = nullptr;
            // Items at fixed places (the game positions them from a table), instead of entries.
            bool (*place)(uint32_t self, int value, menu_mouse::Rect &out) = nullptr;
        };

        // The stage-clear map (cSubScrMap, kind 3, vtable 0x41F5E0; K's F6 dump 8). Its move 0x164140 runs mode +0x64:
        // 0 func_001641B8 (the map alone), 1 func_00164238 (the list once +0x5B == +0x5C == 2), 2 / 3 func_001643F8 (the
        // list at once; K, Nov 28: the stage-clear menu, which mode 1 alone missed). Both lists: up / down on the repeat
        // word move +0x130 (halfword) with 0x15F, 0..3 wrapping, but 1..3 in func_001643F8 while GameWork +0x584 bit 6
        // is set (no Save); OK 0x15E. Rows: entries 30..33 (y 197 / 241 / 285 / 331, x 344..484), 0..3 top down.
        bool mapActive(uint32_t self)
        {
            const uint8_t mode = *at(self + 0x64u);
            return (mode == 1u && static_cast<int8_t>(*at(self + 0x5Bu)) == 2 && static_cast<int8_t>(*at(self + 0x5Cu)) == 2) ||
                   mode == 2u || mode == 3u;
        }
        bool mapAllows(uint32_t, int value) { return value != 0 || ((rd32(0x007474A0u + 0x584u) >> 6) & 1u) == 0u; }
        // The shop's entrance (cSubScrShopEntrance, kind 8, vtable 0x41FC60; dump 11). Its move 0x1682C8, in state +0x5A
        // == 1: +0x91 (signed byte) 0 the left choice, 1 the right one (left / right on the trigger word, from either), -1
        // the bottom one (down; up from it goes to 0), each with 0x15F; OK 0x15E: -1 leaves (+0x5A = 2), 0 / 1 enter (+0x60
        // = 7). Left (Buy): entries 8, 11; right (Sell): 7, 10; bottom (Leave): 9, 12. Entries 4-6 are the selection's
        // frame, which moves to the choice selected: never part of an item (K, Nov 28: with it Buy covered Sell and the
        // two took the cursor from each other every frame).
        bool entranceActive(uint32_t self) { return *at(self + 0x5Au) == 1u; }
        // The shop (cSubScrShopMain, kind 7, vtable 0x41FDF8; dumps 12-15). Its move 0x16AE38 runs state +0x5A (jump table
        // 0x41FD90); states 3 / 4 / 5 call func_0016B1F8 with the list's length (the word at 0x5FEC68, +0x202, +0x204), which
        // in sub-state +0x5B == 1 moves the row +0x1D2 (halfword, 0..5 on screen) on up / down with 0x15F, scrolling +0x1D0
        // past the ends (left / right page). The list is its own cIDBase at +0xD0 (cIDBase_trans a0 = s4 + 0xD0 at
        // 0x16ADF8); its rows are entries 25..30 (x 23.5..318.5, y 151.5 / 184.5 ... 316.5), the rows past the list's end
        // no items.
        bool shopListActive(uint32_t self)
        {
            const uint8_t state = *at(self + 0x5Au);
            return state >= 3u && state <= 5u && static_cast<int8_t>(*at(self + 0x5Bu)) == 1;
        }
        bool shopListAllows(uint32_t self, int value)
        {
            const uint8_t state = *at(self + 0x5Au);
            int16_t half;
            int32_t length = 0;
            if (state == 3u)
                length = static_cast<int32_t>(rd32(0x005FEC68u));
            else
            {
                std::memcpy(&half, at(self + (state == 4u ? 0x202u : 0x204u)), 2);
                length = half;
            }
            int16_t top;
            std::memcpy(&top, at(self + 0x1D0u), 2);
            return value < length - top;
        }

        // The shop's category tabs (state +0x5A == 1, its move from 0x16AE7C): left / right on the trigger word move +0x1B4
        // (byte) with 0x15F, 0..3 wrapping (0..1 while cSubScr +0xEDD == 1); OK 0x15E. The update (0x168E70) puts the
        // tab's marker (entry +0x88) at x = the float table 0x41FE50[+0x1B4]: 19 / 148 / 278 / 407, y 21..55 as drawn
        // (dumps 13-15). A tab: from its x to the next one's (the last as wide, to the screen's edge).
        constexpr float kShopTabX[4] = {19.0f, 148.0f, 278.0f, 407.0f};
        bool shopTabsActive(uint32_t self) { return *at(self + 0x5Au) == 1u; }
        bool shopTabsAllow(uint32_t, int value)
        {
            const uint32_t sub = rd32(0x003BD930u) & PS2_RAM_MASK; // cSubScr
            return valid(sub, 0xEE0u) && value <= (*at(sub + 0xEDDu) == 1u ? 1 : 3);
        }
        bool shopTabPlace(uint32_t, int value, menu_mouse::Rect &out)
        {
            if (value < 0 || value > 3)
                return false;
            const float x1 = value < 3 ? kShopTabX[value + 1] : std::fmin(512.0f, kShopTabX[3] + (kShopTabX[3] - kShopTabX[2]));
            out = {kShopTabX[value], 21.0f, x1, 55.0f};
            return true;
        }
        // Techniques (cSubScrWaza, kind 1, vtable 0x41FF44: move 0x16DF38, update 0x16C730; dumps 5-6). State +0x5A == 0,
        // the slots: column +0x284 (0 / 1, left / right) and row +0x25C (bytes; up / down skip slots func_001FB830 says
        // are out; -1 none, 4 the column's foot). The update puts the highlight (+0x84) at the float pairs 0x420000 +
        // row * 8 + column * 0x30 (x 11 / 195, y 30 + 40 * row): the slots are entries 14..17 (column 0, rows 0..3) and
        // 32..35 (column 1), drawn x 41..173 / 227..359, y 119 + 40 * row. Value = column * 8 + row.
        bool techniquesActive(uint32_t self) { return *at(self + 0x5Au) == 0u; }
        int techniquesRead(uint32_t self) { return static_cast<int8_t>(*at(self + 0x284u)) * 8 + static_cast<int8_t>(*at(self + 0x25Cu)); }
        void techniquesWrite(uint32_t self, int value)
        {
            *at(self + 0x284u) = static_cast<uint8_t>(value / 8);
            *at(self + 0x25Cu) = static_cast<uint8_t>(value % 8);
        }
        // Its move list (state 1, the picker; its own cIDBase at +0x170, cIDBase_trans a0 = s4 + 0x170 at 0x16DD6C):
        // up / down move +0x25E (halfword, rows 0..7 on screen) with 0x15F, scrolling +0x260 past the ends; the list's
        // length is the word at 0x5FEC68 (0x5FEC58 + 0x10). Rows: entries 26, 25 ... 19 top down (y 110 + 33 * row,
        // x 174.7..339.1; 18 is the highlight).
        bool pickerActive(uint32_t self) { return *at(self + 0x5Au) == 1u; }
        bool pickerAllows(uint32_t self, int value)
        {
            int16_t top;
            std::memcpy(&top, at(self + 0x260u), 2);
            return value + top < static_cast<int32_t>(rd32(0x005FEC68u));
        }

        // The roulette setup (cSubScrGodReel, kind 2, vtable 0x41F388: move 0x162298, update 0x161D08; dump 7). State +0x5A
        // == 0, the slots: row +0xEC (up / down, -1..4 wrapping; -1 is no slot) and column +0xED (left / right), bytes, with
        // 0x15F. The update puts the slot highlight (+0x80, drawn 149 x 41 about its place) at x = 0x41F3F8[column] (96 /
        // 254), y = 0x41F3E0[row] (132 / 178 / 225 / 270 / 317): the slots are those places. Value = column * 8 + row.
        constexpr float kReelX[2] = {96.0f, 254.0f}, kReelY[5] = {132.0f, 178.0f, 225.0f, 270.0f, 317.0f};
        bool reelSlotsActive(uint32_t self) { return *at(self + 0x5Au) == 0u; }
        int reelSlotsRead(uint32_t self) { return static_cast<int8_t>(*at(self + 0xEDu)) * 8 + static_cast<int8_t>(*at(self + 0xECu)); }
        void reelSlotsWrite(uint32_t self, int value)
        {
            *at(self + 0xEDu) = static_cast<uint8_t>(value / 8);
            *at(self + 0xECu) = static_cast<uint8_t>(value % 8);
        }
        bool reelSlotPlace(uint32_t, int value, menu_mouse::Rect &out)
        {
            const int column = value / 8, row = value % 8;
            if (column < 0 || column > 1 || row < 0 || row > 4)
                return false;
            out = {kReelX[column] - 74.5f, kReelY[row] - 20.5f, kReelX[column] + 74.5f, kReelY[row] + 20.5f};
            return true;
        }
        // Its move list (state 1): up / down move +0xEE (byte, rows 0..5 on screen) with 0x15F, scrolling +0xEF past the
        // ends, the list's length +0xF0. Rows: entries 30, 29 ... 25 top down (x 343..487, y 107 + 40.6 * row).
        bool reelListActive(uint32_t self) { return *at(self + 0x5Au) == 1u; }
        bool reelListAllows(uint32_t self, int value)
        {
            return value + static_cast<int8_t>(*at(self + 0xEFu)) < static_cast<int8_t>(*at(self + 0xF0u));
        }

        const Screen kScreens[] = {
            {"stage-clear map", 0x00164140u, &mapActive, 0x130u, 2, false, 4,
             {{0, {30, -1}}, {1, {31, -1}}, {2, {32, -1}}, {3, {33, -1}}}, 0u, &mapAllows},
            {"shop entrance", 0x001682C8u, &entranceActive, 0x91u, 1, false, 3,
             {{0, {8, 11, -1}}, {1, {7, 10, -1}}, {-1, {9, 12, -1}}}},
            {"shop list", 0x0016AE38u, &shopListActive, 0x1D2u, 2, false, 6,
             {{0, {25, -1}}, {1, {26, -1}}, {2, {27, -1}}, {3, {28, -1}}, {4, {29, -1}}, {5, {30, -1}}}, 0xD0u, &shopListAllows},
            {"shop tabs", 0x0016AE38u, &shopTabsActive, 0x1B4u, 1, false, 4, {{0, {-1}}, {1, {-1}}, {2, {-1}}, {3, {-1}}}, 0u,
             &shopTabsAllow, nullptr, nullptr, &shopTabPlace},
            {"Techniques", 0x0016DF38u, &techniquesActive, 0u, 0, false, 8,
             {{0, {14, -1}}, {1, {15, -1}}, {2, {16, -1}}, {3, {17, -1}}, {8, {32, -1}}, {9, {33, -1}}, {10, {34, -1}}, {11, {35, -1}}},
             0u, nullptr, &techniquesRead, &techniquesWrite},
            {"Techniques list", 0x0016DF38u, &pickerActive, 0x25Eu, 2, false, 8,
             {{0, {26, -1}}, {1, {25, -1}}, {2, {24, -1}}, {3, {23, -1}}, {4, {22, -1}}, {5, {21, -1}}, {6, {20, -1}}, {7, {19, -1}}},
             0x170u, &pickerAllows},
            {"roulette setup", 0x00162298u, &reelSlotsActive, 0u, 0, false, 10,
             {{0, {-1}}, {1, {-1}}, {2, {-1}}, {3, {-1}}, {4, {-1}}, {8, {-1}}, {9, {-1}}, {10, {-1}}, {11, {-1}}, {12, {-1}}},
             0u, nullptr, &reelSlotsRead, &reelSlotsWrite, &reelSlotPlace},
            {"roulette setup list", 0x00162298u, &reelListActive, 0xEEu, 1, false, 6,
             {{0, {30, -1}}, {1, {29, -1}}, {2, {28, -1}}, {3, {27, -1}}, {4, {26, -1}}, {5, {25, -1}}}, 0u, &reelListAllows},
        };
        constexpr int kScreenCount = static_cast<int>(sizeof(kScreens) / sizeof(kScreens[0]));
        GuestFunction g_original[kScreenCount] = {};

        void hover(int n, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t self)
        {
            const Screen &s = kScreens[n];
            if (!s.active(self))
                return;
            const uint32_t layout = self + s.layout;
            const uint32_t entries = rd32(layout + idb::kEnt) & PS2_RAM_MASK;
            const int32_t count = static_cast<int32_t>(rd32(layout + idb::kEntNum));
            if (!valid(entries) || count <= 0 || count > 512)
                return;
            // Every entry of the items measured (menu_mouse keeps each one's last drawn extent).
            uint32_t watched[24];
            int w = 0;
            for (int i = 0; i < s.itemCount; ++i)
                for (int k = 0; k < kItemEntries && s.items[i].entries[k] >= 0; ++k)
                    if (s.items[i].entries[k] < count && w < 24)
                        watched[w++] = entries + ent::kSize * static_cast<uint32_t>(s.items[i].entries[k]);
            menu_mouse::watch(watched, w);
            std::array<menu_mouse::Rect, kItems> rects{};
            std::array<int, kItems> values{};
            int n_items = 0;
            for (int i = 0; i < s.itemCount; ++i)
            {
                const Item &item = s.items[i];
                if (s.allows && !s.allows(self, item.value))
                    continue;
                menu_mouse::Rect r{1e9f, 1e9f, -1e9f, -1e9f};
                bool any = false, hidden = false;
                if (s.place)
                {
                    if (s.place(self, item.value, r))
                        any = true;
                }
                for (int k = 0; !s.place && k < kItemEntries && item.entries[k] >= 0; ++k)
                {
                    const int index = item.entries[k];
                    if (index >= count)
                        continue;
                    const uint32_t e = entries + ent::kSize * static_cast<uint32_t>(index);
                    menu_mouse::Rect rel;
                    if (!menu_mouse::drawn(e, rel, true)) // on screen now (the no-draw flag is no guide)
                    {
                        hidden = true;
                        continue;
                    }
                    const float dx = rdf(e + ent::kDrawX), dy = rdf(e + ent::kDrawY);
                    if (!std::isfinite(dx) || !std::isfinite(dy))
                        continue;
                    r = {std::fmin(r.x0, dx + rel.x0), std::fmin(r.y0, dy + rel.y0), std::fmax(r.x1, dx + rel.x1), std::fmax(r.y1, dy + rel.y1)};
                    any = true;
                }
                if (s.allDrawn && hidden)
                {
                    menu_mouse::hover(rdram, nullptr, 0); // the input side stays on (right click, wheel), no items
                    return;
                }
                if (any && n_items < kItems)
                {
                    rects[static_cast<size_t>(n_items)] = r;
                    values[static_cast<size_t>(n_items)] = item.value;
                    ++n_items;
                }
            }
            const menu_mouse::Hover h = menu_mouse::hover(rdram, rects.data(), n_items);
            if (!h.take || h.item < 0)
                return;
            const int value = values[static_cast<size_t>(h.item)];
            const int now = s.read ? s.read(self)
                            : s.width == 2 ? static_cast<int16_t>(rd32(self + s.cursor) & 0xFFFFu) : static_cast<int8_t>(*at(self + s.cursor));
            if (value == now)
                return;
            if (s.write)
                s.write(self, value);
            else if (s.width == 2)
            {
                const int16_t v = static_cast<int16_t>(value);
                std::memcpy(at(self + s.cursor), &v, 2);
            }
            else
                *at(self + s.cursor) = static_cast<uint8_t>(static_cast<int8_t>(value));
            sound(rdram, ctx, runtime, kSeMove);
        }

        // One hook per move function; each of its screens tries (one is in its state at a time).
        template <int N>
        void moveHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            const uint32_t self = GPR_U32(ctx, 4) & PS2_RAM_MASK;
            if (valid(self, 0x300u))
                for (int i = 0; i < kScreenCount; ++i)
                    if (kScreens[i].move == kScreens[N].move)
                        hover(i, rdram, ctx, runtime, self); // before the move reads its cursor: a click confirms the item
            g_original[N](rdram, ctx, runtime);
        }

        template <int N>
        void hookAll(PS2Runtime &runtime)
        {
            if constexpr (N < kScreenCount)
            {
                const Screen &s = kScreens[N];
                bool first = true;
                for (int i = 0; i < N; ++i)
                    first = first && kScreens[i].move != s.move;
                if (first) // else hooked with an earlier screen
                {
                    if (runtime.hasFunction(s.move) && (g_original[N] = runtime.lookupFunction(s.move)) &&
                        FunctionHooks::instance().replace(s.move, std::string(s.name) + " move (menu mouse)", &moveHook<N>,
                                                          ReplacementStatus::Native, "the mouse in the game's menus"))
                        KM_INFO(Input, "menu mouse: " << s.name << " hooked");
                    else
                        KM_WARN(Input, "menu mouse: " << s.name << " move 0x" << std::hex << s.move << " not hooked");
                }
                hookAll<N + 1>(runtime);
            }
        }
    }

    void install(PS2Runtime &runtime)
    {
        g_ram = runtime.memory().getRDRAM();
        hookAll<0>(runtime);
    }
}
