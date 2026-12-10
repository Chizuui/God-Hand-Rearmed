#pragma once

// Android's on-screen controller: the touchscreen's fingers as a PlayStation pad, drawn over the picture by PCSX2's GS
// (GSPcsx2Backend::SetTouchScreen) from plain shapes. ps2_host_gamepads.cpp merges it into controller 0, so bindings,
// button prompts and menus treat it like a real pad. The layout and the fingers' roles (Tracker) are plain logic; the
// touch events and the drawing are Android's only.
#include <array>
#include <cstdint>

namespace ps2_touch_pad
{
    // In GLFW's gamepad shape (ps2_host_gamepads.cpp): buttons A B X Y, LB RB, Back Start Guide, LS RS, d-pad up right
    // down left; axes left x y, right x y (-1..1, y down), L2 R2 (-1 released .. 1 pressed).
    struct Pad
    {
        std::array<unsigned char, 15> buttons{};
        std::array<float, 6> axes{0.0f, 0.0f, 0.0f, 0.0f, -1.0f, -1.0f};
    };

    struct Finger
    {
        int32_t id;
        float x, y; // view pixels
    };

    enum Anchor : uint8_t
    {
        Left,   // x from the view's left edge
        Centre, // x from its middle
        Right,  // x from its right edge (negative: inwards)
    };

    // What a button shows: a face button's symbol (round), a d-pad arrow (a rounded square) or its label (a pill).
    enum Look : uint8_t
    {
        Triangle,
        Circle,
        Cross,
        Square,
        Up,
        RightArrow,
        Down,
        LeftArrow,
        Label,
    };

    // A button: what it shows, what it presses (a GLFW button, or the L2 / R2 axis), its centre (x from its anchor, y
    // from the top) and its size, all in view heights.
    struct Button
    {
        Look look;
        const char *label; // Label only
        int8_t button;     // GLFW button index, -1: none
        int8_t trigger;    // 4 (L2) or 5 (R2), -1: none
        Anchor anchor;
        float x, y, w, h;
    };

    // A stick's rest place and the radius its knob travels (view heights). The left one floats: it starts where a
    // finger lands in the view's lower left (left of kLeftZoneRight, below kLeftZoneTop); the right one is fixed.
    struct Stick
    {
        Anchor anchor;
        float x, y, radius;
    };

    extern const std::array<Button, 14> kButtons;
    extern const Stick kLeftStick;
    extern const Stick kRightStick;
    constexpr float kLeftZoneRight = 0.40f; // fraction of the view's width
    constexpr float kLeftZoneTop = 0.55f;   // fraction of its height

    // A finger's offset from a stick's centre in knob radii (1 = the edge; beyond it when the finger has gone past)
    // to that stick's axes, each -1..1.
    void stickAxes(float dx, float dy, float &x, float &y);

    // The fingers' roles from one frame to the next: a finger that lands on a stick keeps it until it lifts; any other
    // presses whichever button it is over (it may slide from one to the next).
    class Tracker
    {
    public:
        // Main thread, each host frame: the fingers down now (or lifted since the last frame) in a width x height view.
        Pad update(const Finger *fingers, int count, float width, float height);

        // For drawing, after update: each button held, and each stick's centre and knob (view pixels) and whether a
        // finger holds it.
        std::array<bool, 14> held{};
        float leftCentre[2] = {}, leftKnob[2] = {}, rightCentre[2] = {}, rightKnob[2] = {};
        bool leftHeld = false, rightHeld = false;

    private:
        struct Owner
        {
            int32_t id;
            uint8_t role; // 0: buttons, 1: left stick, 2: right stick
            float ox, oy; // the left stick's centre while it floats
        };
        std::array<Owner, 10> m_owners{};
        int m_count = 0;
    };

    // Main thread, each host frame (ps2_host_input sample()): the fingers read and the pad drawn. Nothing off Android.
    void update();
    // Whether this build has the touch pad (Android), and the pad as the fingers hold it now.
    bool present();
    const Pad &pad();
}
