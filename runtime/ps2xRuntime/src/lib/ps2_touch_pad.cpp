// Android's on-screen controller (ps2_touch_pad.h).
#include "ps2_touch_pad.h"

#include <algorithm>
#include <cmath>

namespace ps2_touch_pad
{
    // GLFW buttons: 0 cross, 1 circle, 2 square, 3 triangle, 4 L1, 5 R1, 6 select, 7 start, 11-14 d-pad up right down
    // left. Each side keeps to the bars beside the 4:3 picture where it can: shoulders on top (L2 / R2 outermost),
    // select and start under them, the d-pad and the face diamond, then the sticks.
    const std::array<Button, 14> kButtons = {{
        {Label, "L2", -1, 4, Left, 0.11f, 0.07f, 0.17f, 0.08f},
        {Label, "L1", 4, -1, Left, 0.31f, 0.07f, 0.17f, 0.08f},
        {Label, "R1", 5, -1, Right, -0.31f, 0.07f, 0.17f, 0.08f},
        {Label, "R2", -1, 5, Right, -0.11f, 0.07f, 0.17f, 0.08f},
        {Label, "SELECT", 6, -1, Left, 0.22f, 0.17f, 0.17f, 0.06f},
        {Label, "START", 7, -1, Right, -0.22f, 0.17f, 0.17f, 0.06f},
        {Up, nullptr, 11, -1, Left, 0.22f, 0.305f, 0.09f, 0.09f},
        {RightArrow, nullptr, 12, -1, Left, 0.315f, 0.40f, 0.09f, 0.09f},
        {Down, nullptr, 13, -1, Left, 0.22f, 0.495f, 0.09f, 0.09f},
        {LeftArrow, nullptr, 14, -1, Left, 0.125f, 0.40f, 0.09f, 0.09f},
        {Triangle, nullptr, 3, -1, Right, -0.22f, 0.32f, 0.115f, 0.115f},
        {Circle, nullptr, 1, -1, Right, -0.12f, 0.42f, 0.115f, 0.115f},
        {Cross, nullptr, 0, -1, Right, -0.22f, 0.52f, 0.115f, 0.115f},
        {Square, nullptr, 2, -1, Right, -0.32f, 0.42f, 0.115f, 0.115f},
    }};
    const Stick kLeftStick = {Left, 0.22f, 0.78f, 0.12f};
    const Stick kRightStick = {Right, -0.22f, 0.78f, 0.10f}; // God Hand's dodges

    void stickAxes(float dx, float dy, float &x, float &y)
    {
        // A dead zone at the centre (a resting thumb drifts), full tilt from the edge on, the direction kept.
        constexpr float kDeadZone = 0.15f;
        const float length = std::hypot(dx, dy);
        const float tilt = std::clamp((length - kDeadZone) / (1.0f - kDeadZone), 0.0f, 1.0f);
        x = length > 0.0f ? dx / length * tilt : 0.0f;
        y = length > 0.0f ? dy / length * tilt : 0.0f;
    }

    namespace
    {
        constexpr float kButtonReach = 1.15f;    // a finger this far out (in half sizes) still presses a button
        constexpr float kRightStickReach = 1.4f; // and this many radii from the right stick still takes it

        void place(Anchor anchor, float x, float y, float width, float height, float out[2])
        {
            out[0] = (anchor == Left ? 0.0f : anchor == Centre ? width * 0.5f : width) + x * height;
            out[1] = y * height;
        }

        // The button under (x, y), the nearest when two reach it; -1 for none.
        int buttonAt(float x, float y, float width, float height)
        {
            int best = -1;
            float bestDistance = 0.0f;
            for (size_t i = 0; i < kButtons.size(); ++i)
            {
                float centre[2];
                place(kButtons[i].anchor, kButtons[i].x, kButtons[i].y, width, height, centre);
                const float nx = (x - centre[0]) / (0.5f * kButtons[i].w * height);
                const float ny = (y - centre[1]) / (0.5f * kButtons[i].h * height);
                const float distance = nx * nx + ny * ny;
                if (std::fabs(nx) <= kButtonReach && std::fabs(ny) <= kButtonReach && (best < 0 || distance < bestDistance))
                {
                    best = static_cast<int>(i);
                    bestDistance = distance;
                }
            }
            return best;
        }
    }

    Pad Tracker::update(const Finger *fingers, int count, float width, float height)
    {
        Pad pad;
        held = {};
        leftHeld = rightHeld = false;
        float leftRest[2], right[2];
        place(kLeftStick.anchor, kLeftStick.x, kLeftStick.y, width, height, leftRest);
        place(kRightStick.anchor, kRightStick.x, kRightStick.y, width, height, right);
        const float leftRadius = kLeftStick.radius * height, rightRadius = kRightStick.radius * height;
        std::copy_n(leftRest, 2, leftCentre);
        std::copy_n(leftRest, 2, leftKnob);
        std::copy_n(right, 2, rightCentre);
        std::copy_n(right, 2, rightKnob);

        // The roles of the fingers still down; a finger new this frame gets one from where it landed.
        std::array<Owner, 10> owners{};
        int owned = 0;
        for (int f = 0; f < count && owned < static_cast<int>(owners.size()); ++f)
        {
            const Finger &finger = fingers[f];
            const Owner *before = std::find_if(m_owners.begin(), m_owners.begin() + m_count,
                                               [&](const Owner &o) { return o.id == finger.id; });
            const bool isNew = before == m_owners.begin() + m_count;
            Owner owner = isNew ? Owner{finger.id, 0u, finger.x, finger.y} : *before;
            if (isNew && buttonAt(finger.x, finger.y, width, height) < 0)
            {
                if (std::hypot(finger.x - right[0], finger.y - right[1]) <= rightRadius * kRightStickReach)
                    owner.role = 2u;
                else if (finger.x < kLeftZoneRight * width && finger.y > kLeftZoneTop * height)
                    owner.role = 1u; // the left stick floats: its centre where the finger landed
            }
            // One finger per stick: a second one on it presses buttons (none there) instead.
            if ((owner.role == 1u && leftHeld) || (owner.role == 2u && rightHeld))
                owner.role = 0u;
            owners[static_cast<size_t>(owned++)] = owner;

            if (owner.role == 0u)
            {
                const int b = buttonAt(finger.x, finger.y, width, height);
                if (b < 0)
                    continue;
                const Button &button = kButtons[static_cast<size_t>(b)];
                held[static_cast<size_t>(b)] = true;
                if (button.button >= 0)
                    pad.buttons[static_cast<size_t>(button.button)] = 1u;
                if (button.trigger >= 0)
                    pad.axes[static_cast<size_t>(button.trigger)] = 1.0f;
                continue;
            }
            const bool isLeft = owner.role == 1u;
            float *centre = isLeft ? leftCentre : rightCentre;
            float *knob = isLeft ? leftKnob : rightKnob;
            const float radius = isLeft ? leftRadius : rightRadius;
            (isLeft ? leftHeld : rightHeld) = true;
            if (isLeft)
            {
                centre[0] = owner.ox;
                centre[1] = owner.oy;
            }
            const float dx = (finger.x - centre[0]) / radius, dy = (finger.y - centre[1]) / radius;
            stickAxes(dx, dy, pad.axes[isLeft ? 0u : 2u], pad.axes[isLeft ? 1u : 3u]);
            const float length = std::hypot(dx, dy), shown = length > 1.0f ? 1.0f / length : 1.0f; // knob stays on the base
            knob[0] = centre[0] + dx * shown * radius;
            knob[1] = centre[1] + dy * shown * radius;
        }
        m_owners = owners;
        m_count = owned;
        return pad;
    }
}

#if defined(__ANDROID__)
#include "pcsx2gs_api.h"
#include "raylib.h"
#include "runtime/gs/gs_pcsx2_backend.h"

#include <android/input.h>
#include <android/log.h>
#include <android_native_app_glue.h>

#include <string>
#include <vector>

extern "C" struct android_app *GetAndroidApp(void); // raylib

namespace ps2_touch_pad
{
    namespace
    {
        struct Touch
        {
            Finger finger;
            bool seen; // by update() at least once
        };
        // Main thread only: the touch events arrive in raylib's event polling, update() runs in the same host frame.
        std::array<Touch, 10> g_down{};
        int g_downCount = 0;
        // ponytail: a tap lifted before any frame saw it presses for one host frame; hold it two if the game turns
        // out to miss such taps.
        std::array<Finger, 10> g_lifted{};
        int g_liftedCount = 0;
        int32_t (*g_raylibInput)(android_app *, AInputEvent *) = nullptr;
        bool g_hooked = false;
        int g_viewWidth = 0, g_viewHeight = 0; // the last logged
        Tracker g_tracker;
        Pad g_pad;

        // Ahead of raylib's own handler: the touchscreen is this pad's alone. raylib would make the first finger the
        // mouse (its left button is square in the default bindings); every other event stays raylib's: keys,
        // controllers, a real mouse. Positions are the view's pixels (the content rect's space), whatever size the
        // rendering buffers are.
        int32_t onInput(android_app *app, AInputEvent *event)
        {
            if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION ||
                (AInputEvent_getSource(event) & AINPUT_SOURCE_TOUCHSCREEN) != AINPUT_SOURCE_TOUCHSCREEN)
                return g_raylibInput ? g_raylibInput(app, event) : 0;
            const int32_t action = AMotionEvent_getAction(event);
            const int32_t kind = action & AMOTION_EVENT_ACTION_MASK;
            const bool lift = kind == AMOTION_EVENT_ACTION_UP || kind == AMOTION_EVENT_ACTION_POINTER_UP;
            const size_t lifting = lift ? static_cast<size_t>((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                                                              AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT)
                                        : SIZE_MAX;
            const float left = static_cast<float>(app->contentRect.left), top = static_cast<float>(app->contentRect.top);
            std::array<Touch, 10> down{};
            int count = 0;
            for (size_t i = 0; i < AMotionEvent_getPointerCount(event) && kind != AMOTION_EVENT_ACTION_CANCEL; ++i)
            {
                const Finger finger{AMotionEvent_getPointerId(event, i), AMotionEvent_getX(event, i) - left,
                                    AMotionEvent_getY(event, i) - top};
                bool seen = false;
                for (int k = 0; k < g_downCount; ++k)
                    if (g_down[static_cast<size_t>(k)].finger.id == finger.id)
                        seen = g_down[static_cast<size_t>(k)].seen;
                if (i == lifting)
                {
                    if (!seen && g_liftedCount < static_cast<int>(g_lifted.size()))
                        g_lifted[static_cast<size_t>(g_liftedCount++)] = finger;
                    continue;
                }
                if (count < static_cast<int>(down.size()))
                    down[static_cast<size_t>(count++)] = {finger, seen};
            }
            g_down = down;
            g_downCount = count;
            return 1;
        }

        constexpr uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return a << 24 | b << 16 | g << 8 | r; }
        constexpr uint32_t kFill = rgba(0, 0, 0, 80), kHeldFill = rgba(255, 255, 255, 110);
        constexpr uint32_t kOutline = rgba(255, 255, 255, 150), kInk = rgba(255, 255, 255, 230);
        constexpr float kOutlineWidth = 0.0045f; // view heights

        // The pad over the picture, all plain shapes: rounded boxes, lines, triangles and labels in the OSD's font.
        // Nothing while a real controller is there (the fingers still work).
        void draw(float width, float height)
        {
            if (IsGamepadAvailable(0))
            {
                GSPcsx2Backend::SetTouchScreen(nullptr, 0u, nullptr, 0u);
                return;
            }
            std::vector<Pcsx2GsScreenItem> items;
            std::string strings(1, '\0'); // offset 0: "", a text's font (the OSD's) and a line's image (none)
            // Pixels in, the view's fractions out (x of its width, y and sizes of its height).
            const auto box = [&](float cx, float cy, float hw, float hh, float rounding, uint32_t fill, uint32_t stroke,
                                 float strokeWidth)
            {
                Pcsx2GsScreenItem item{};
                item.kind = PCSX2GS_SCREEN_ROUNDED;
                item.x = (cx - hw) / width;
                item.y = (cy - hh) / height;
                item.x1 = (cx + hw) / width;
                item.y1 = (cy + hh) / height;
                item.size = rounding / height;
                item.fill = fill;
                item.stroke = stroke;
                item.stroke_width = strokeWidth / height;
                items.push_back(item);
            };
            const auto line = [&](float ax, float ay, float bx, float by, float thickness, uint32_t colour)
            {
                Pcsx2GsScreenItem item{};
                item.kind = PCSX2GS_SCREEN_LINE;
                item.x = ax / width;
                item.y = ay / height;
                item.x1 = bx / width;
                item.y1 = by / height;
                item.fill = colour;
                item.stroke_width = thickness / height;
                items.push_back(item);
            };
            const auto triangle = [&](float ax, float ay, float bx, float by, float cx, float cy, uint32_t colour)
            {
                Pcsx2GsScreenItem item{};
                item.kind = PCSX2GS_SCREEN_TRIANGLE;
                item.x = ax / width;
                item.y = ay / height;
                item.x1 = bx / width;
                item.y1 = by / height;
                item.x2 = cx / width;
                item.y2 = cy / height;
                item.fill = colour;
                items.push_back(item);
            };
            const auto label = [&](float cx, float cy, float cap, const char *text)
            {
                Pcsx2GsScreenItem item{};
                item.kind = PCSX2GS_SCREEN_TEXT;
                item.align = PCSX2GS_ALIGN_CENTRE;
                item.text = static_cast<uint32_t>(strings.size());
                strings += text;
                strings.push_back('\0');
                item.x = cx / width;
                item.y = (cy + 0.5f * cap) / height; // the baseline: the capitals centred
                item.size = cap / height;
                item.scale_x = 1.0f;
                item.fill = kInk;
                items.push_back(item);
            };
            const float outline = kOutlineWidth * height;

            for (size_t i = 0; i < kButtons.size(); ++i)
            {
                const Button &button = kButtons[i];
                float c[2];
                place(button.anchor, button.x, button.y, width, height, c);
                const float hw = 0.5f * button.w * height, hh = 0.5f * button.h * height;
                const uint32_t fill = g_tracker.held[i] ? kHeldFill : kFill;
                if (button.look == Label)
                {
                    box(c[0], c[1], hw, hh, hh, fill, kOutline, outline);
                    label(c[0], c[1], 0.42f * 2.0f * hh, button.label);
                    continue;
                }
                if (button.look >= Up)
                {
                    // A d-pad arm: a rounded square and its arrow.
                    box(c[0], c[1], hw, hh, 0.25f * hw, fill, kOutline, outline);
                    const float a = 0.42f * hw;
                    const float d[4][2] = {{0.0f, -1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f}}; // up right down left
                    const float *v = d[button.look - Up];
                    // Its tip along v, its base across it.
                    triangle(c[0] + v[0] * a, c[1] + v[1] * a, c[0] - v[0] * 0.6f * a - v[1] * a, c[1] - v[1] * 0.6f * a + v[0] * a,
                             c[0] - v[0] * 0.6f * a + v[1] * a, c[1] - v[1] * 0.6f * a - v[0] * a, kInk);
                    continue;
                }
                // A face button: a disc and its symbol in PlayStation's colours.
                box(c[0], c[1], hw, hh, hw, fill, kOutline, outline);
                const float s = 0.42f * hw, t = 0.075f * 2.0f * hw;
                switch (button.look)
                {
                case Triangle:
                {
                    const uint32_t ink = rgba(64, 226, 160, 240);
                    const float ax = c[0], ay = c[1] - 1.05f * s, bx = c[0] + s, by = c[1] + 0.68f * s, cx = c[0] - s;
                    line(ax, ay, bx, by, t, ink);
                    line(bx, by, cx, by, t, ink);
                    line(cx, by, ax, ay, t, ink);
                    break;
                }
                case Circle:
                    box(c[0], c[1], s, s, s, 0u, rgba(255, 102, 102, 240), t);
                    break;
                case Cross:
                {
                    const uint32_t ink = rgba(124, 178, 255, 240);
                    line(c[0] - 0.9f * s, c[1] - 0.9f * s, c[0] + 0.9f * s, c[1] + 0.9f * s, t, ink);
                    line(c[0] - 0.9f * s, c[1] + 0.9f * s, c[0] + 0.9f * s, c[1] - 0.9f * s, t, ink);
                    break;
                }
                default: // Square
                    box(c[0], c[1], 0.85f * s, 0.85f * s, 0.15f * s, 0u, rgba(255, 125, 210, 240), t);
                    break;
                }
            }
            // The sticks: a ring and its knob, brighter while a finger holds it.
            const auto stick = [&](const float centre[2], const float knob[2], float radius, bool active)
            {
                box(centre[0], centre[1], radius, radius, radius, active ? rgba(0, 0, 0, 90) : rgba(0, 0, 0, 55),
                    active ? kOutline : rgba(255, 255, 255, 90), outline);
                const float k = 0.42f * radius;
                box(knob[0], knob[1], k, k, k, active ? rgba(255, 255, 255, 170) : rgba(255, 255, 255, 90), 0u, 0.0f);
            };
            stick(g_tracker.leftCentre, g_tracker.leftKnob, kLeftStick.radius * height, g_tracker.leftHeld);
            stick(g_tracker.rightCentre, g_tracker.rightKnob, kRightStick.radius * height, g_tracker.rightHeld);
            GSPcsx2Backend::SetTouchScreen(items.data(), static_cast<uint32_t>(items.size()), strings.data(),
                                           static_cast<uint32_t>(strings.size()));
        }
    }

    void update()
    {
        android_app *app = GetAndroidApp();
        if (!app)
            return;
        if (!g_hooked)
        {
            g_raylibInput = app->onInputEvent;
            app->onInputEvent = onInput;
            g_hooked = true;
        }
        // The view's size in the touches' pixels (not the window's buffers: raylib makes them its render size).
        const ARect view = app->contentRect;
        const int viewWidth = view.right - view.left, viewHeight = view.bottom - view.top;
        if (!app->window || viewWidth < 1 || viewHeight < 1)
        {
            g_pad = Pad{}; // away, or no layout yet: nothing held
            return;
        }
        if (viewWidth != g_viewWidth || viewHeight != g_viewHeight)
        {
            g_viewWidth = viewWidth;
            g_viewHeight = viewHeight;
            __android_log_print(ANDROID_LOG_INFO, "GHR", "touch controls: view %dx%d", viewWidth, viewHeight);
        }
        std::array<Finger, 20> fingers{};
        int count = 0;
        for (int i = 0; i < g_downCount; ++i)
        {
            g_down[static_cast<size_t>(i)].seen = true;
            fingers[static_cast<size_t>(count++)] = g_down[static_cast<size_t>(i)].finger;
        }
        for (int i = 0; i < g_liftedCount; ++i)
            fingers[static_cast<size_t>(count++)] = g_lifted[static_cast<size_t>(i)];
        g_liftedCount = 0;
        g_pad = g_tracker.update(fingers.data(), count, static_cast<float>(viewWidth), static_cast<float>(viewHeight));
        draw(static_cast<float>(viewWidth), static_cast<float>(viewHeight));
    }

    bool present() { return true; }
    const Pad &pad() { return g_pad; }
}
#else
namespace ps2_touch_pad
{
    void update() {}
    bool present() { return false; }
    const Pad &pad()
    {
        static const Pad none;
        return none;
    }
}
#endif
