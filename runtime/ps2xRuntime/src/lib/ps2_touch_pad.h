#pragma once

// Android's on-screen controller: the touchscreen's fingers as a PlayStation pad, drawn over the picture by PCSX2's GS
// (GSPcsx2Backend::SetTouchScreen) from plain shapes. ps2_host_gamepads.cpp merges it into controller 0, so bindings,
// button prompts and menus treat it like a real pad. The player moves and sizes its groups of controls in the layout
// editor (CONTROLS > TOUCH CONTROLS), kept in <play folder>/touch_layout.ini. The layout, the fingers' roles (Tracker)
// and the editor's logic are plain code; the touch events and the drawing are Android's only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

union SDL_Event;

namespace ps2_host_input::prompts
{
    struct Snapshot;
}

namespace ps2_touch_pad
{
    // In GLFW's gamepad shape (ps2_host_gamepads.cpp): buttons A B X Y, LB RB, Back Start Guide, LS RS, d-pad up right
    // down left; axes left x y, right x y (-1..1, y down), L2 R2 (-1 released .. 1 pressed).
    struct Pad
    {
        std::array<unsigned char, 15> buttons{};
        std::array<float, 6> axes{0.0f, 0.0f, 0.0f, 0.0f, -1.0f, -1.0f};
        // A finger that landed on none of the controls: the pad's touchpad (0..1 of the view), so Trackpad Tango's
        // free camera turns by a swipe and the right stick stays the dodge.
        bool look = false;
        float lookX = 0.0f, lookY = 0.0f;
    };

    struct Finger
    {
        int32_t id;
        float x, y; // view pixels
    };

    enum Anchor : uint8_t
    {
        Left,  // x from the view's left edge
        Right, // x from its right edge (negative: inwards)
    };

    // What moves and sizes as one in the editor.
    enum Group : uint8_t
    {
        GroupL2,
        GroupL1,
        GroupR1,
        GroupR2,
        GroupSelect,
        GroupStart,
        GroupDpad,
        GroupFace,
        GroupLeftStick,
        GroupRightStick,
        GroupCount,
    };

    // A group's name in touch_layout.ini and its own place: its centre, x from its anchor, y from the top, in view
    // heights.
    struct GroupHome
    {
        const char *name;
        Anchor anchor;
        float x, y;
    };

    // A button's shape. What it shows is the PS2 button the controller's mapping puts on it (shownInput).
    enum Shape : uint8_t
    {
        Pill, // the shoulders, Select, Start
        Disc, // the face buttons
    };

    // A button: its shape, what it presses (a GLFW button, or the L2 / R2 axis), its centre from its group's and its
    // size, in view heights at the group's own size.
    struct Button
    {
        Shape shape;
        int8_t button;     // GLFW button index, -1: none
        int8_t trigger;    // 4 (L2) or 5 (R2), -1: none
        Group group;
        float dx, dy, w, h;
    };

    // A round control, fixed at its group's place: a stick (the radius its knob travels) or the d-pad (its disc);
    // view heights at the group's own size.
    struct Stick
    {
        Group group;
        float radius;
    };

    extern const std::array<GroupHome, GroupCount> kGroups;
    constexpr size_t kButtonCount = 12;
    extern const std::array<Button, kButtonCount> kButtons;
    extern const Stick kLeftStick;
    extern const Stick kRightStick;
    extern const Stick kDpad;

    // What button `index` (kButtons) shows (a ps2_host_input::prompts::Input): the PS2 button CONTROLS > BUTTON MAPPING
    // puts on the controller button it presses (the touch pad is controller 0), or its own when that holds none of the
    // twelve it can show (nothing, or a stick direction set in the launcher).
    uint8_t shownInput(const ps2_host_input::prompts::Snapshot &snapshot, size_t index);

    // The player's place for a group: moved by dx dy (view heights) from its own, sized by scale.
    struct Place
    {
        float dx = 0.0f, dy = 0.0f, scale = 1.0f;
    };
    using Layout = std::array<Place, GroupCount>;
    constexpr float kMinScale = 0.5f, kMaxScale = 2.0f;

    // touch_layout.ini's text: a line per group moved or sized ("DPAD 0.120 -0.050 1.30"); unknown names, bad numbers
    // and sizes out of range are skipped or clamped.
    std::string layoutText(const Layout &layout);
    Layout parseLayout(const std::string &text);

    // Where things are in a width x height view (pixels).
    void groupCentre(Group group, const Layout &layout, float width, float height, float out[2]);
    void buttonBox(const Button &button, const Layout &layout, float width, float height, float centre[2], float &halfW,
                   float &halfH);
    float stickRadius(const Stick &stick, const Layout &layout, float height);

    // A finger's offset from a stick's centre in knob radii (1 = the edge; beyond it when the finger has gone past)
    // to that stick's axes, each -1..1.
    void stickAxes(float dx, float dy, float &x, float &y);

    // A finger's offset from the d-pad's centre (in its radii) to the directions it presses: bit 0 up, 1 right, 2
    // down, 3 left (GLFW buttons 11-14). Eight ways, 45 degrees each; none near the centre.
    uint8_t dpadDirections(float dx, float dy);

    // The fingers' roles from one frame to the next: a finger that lands on a stick or the d-pad keeps it until it
    // lifts (steering from wherever it goes); any other presses whichever button it is over (it may slide from one to
    // the next).
    class Tracker
    {
    public:
        // Main thread, each host frame: the fingers down now (or lifted since the last frame) in a width x height view.
        Pad update(const Finger *fingers, int count, float width, float height, const Layout &layout);

        // For drawing, after update: each button held, the d-pad's directions (dpadDirections) and each stick's knob
        // (view pixels), and whether a finger holds the d-pad and each stick.
        std::array<bool, kButtonCount> held{};
        uint8_t dpad = 0;
        float leftKnob[2] = {}, rightKnob[2] = {};
        bool dpadHeld = false, leftHeld = false, rightHeld = false;

    private:
        struct Owner
        {
            int32_t id;
            uint8_t role; // 0: buttons, 1: left stick, 2: right stick, 3: d-pad, 4: the touchpad (Pad::look)
        };
        std::array<Owner, 10> m_owners{};
        int m_count = 0;
    };

    // The layout editor's tools, in the middle of the view: their boxes (centre x from the middle, y from the top, half
    // sizes; view heights).
    enum Tool : uint8_t
    {
        ToolSmaller,
        ToolBigger,
        ToolReset,
        ToolDone,
        ToolCount,
    };
    struct ToolBox
    {
        const char *label;
        float x, y, halfW, halfH;
    };
    extern const std::array<ToolBox, ToolCount> kTools;

    // The editor: a finger that lands on a group picks it and drags it; on - / + it sizes the picked group; RESET puts
    // every group back; DONE ends the editing.
    class Editor
    {
    public:
        // Main thread, each host frame while editing. True when DONE was pressed.
        bool update(const Finger *fingers, int count, float width, float height, Layout &layout);
        int picked = GroupDpad; // the group - / + size (-1: none)

    private:
        std::array<int32_t, 10> m_down{};
        int m_downCount = 0;
        int32_t m_dragId = -1;
        float m_from[2] = {};
        Place m_start;
    };

    // Main thread, each host frame (ps2_host_input sample()): the fingers read and the pad drawn. Nothing off Android.
    void update();
    // Android, from SDL's event filter (ps2_runtime.cpp; Android's UI thread): one finger event, SDL_EVENT_FINGER_DOWN
    // to _CANCELED.
    void onFinger(const SDL_Event &event);
    // Whether this build has the touch pad (Android), and the pad as the fingers hold it now (nothing while editing).
    bool present();
    const Pad &pad();
}
