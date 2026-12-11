// Android's on-screen controller (ps2_touch_pad.h).
#include "ps2_touch_pad.h"
#include "ps2_host_gamepads.h"
#include "ps2_host_input.h"
#include "runtime/ps2_input_options.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace ps2_touch_pad
{
    // Each side keeps to the bars beside a 4:3 picture where it can: shoulders on top (L2 / R2 outermost), select and
    // start under them, the d-pad and the face diamond, then the sticks.
    const std::array<GroupHome, GroupCount> kGroups = {{
        {"L2", Left, 0.11f, 0.07f},
        {"L1", Left, 0.31f, 0.07f},
        {"R1", Right, -0.31f, 0.07f},
        {"R2", Right, -0.11f, 0.07f},
        {"SELECT", Left, 0.22f, 0.17f},
        {"START", Right, -0.22f, 0.17f},
        {"DPAD", Left, 0.22f, 0.40f},
        {"FACE", Right, -0.22f, 0.42f},
        {"LSTICK", Left, 0.22f, 0.78f},
        {"RSTICK", Right, -0.22f, 0.78f},
    }};
    // GLFW buttons: 0 cross, 1 circle, 2 square, 3 triangle, 4 L1, 5 R1, 6 select, 7 start, 9 L3, 10 R3, 11-14 d-pad
    // up right down left. L3 / R3 sit above each stick, inwards, and move with it.
    const std::array<Button, kButtonCount> kButtons = {{
        {Pill, -1, 4, GroupL2, 0.0f, 0.0f, 0.17f, 0.08f},
        {Pill, 4, -1, GroupL1, 0.0f, 0.0f, 0.17f, 0.08f},
        {Pill, 5, -1, GroupR1, 0.0f, 0.0f, 0.17f, 0.08f},
        {Pill, -1, 5, GroupR2, 0.0f, 0.0f, 0.17f, 0.08f},
        {Pill, 6, -1, GroupSelect, 0.0f, 0.0f, 0.17f, 0.06f},
        {Pill, 7, -1, GroupStart, 0.0f, 0.0f, 0.17f, 0.06f},
        {Disc, 3, -1, GroupFace, 0.0f, -0.10f, 0.115f, 0.115f},
        {Disc, 1, -1, GroupFace, 0.10f, 0.0f, 0.115f, 0.115f},
        {Disc, 0, -1, GroupFace, 0.0f, 0.10f, 0.115f, 0.115f},
        {Disc, 2, -1, GroupFace, -0.10f, 0.0f, 0.115f, 0.115f},
        {Pill, 9, -1, GroupLeftStick, 0.17f, -0.16f, 0.12f, 0.06f},
        {Pill, 10, -1, GroupRightStick, -0.17f, -0.16f, 0.12f, 0.06f},
    }};
    const Stick kLeftStick = {GroupLeftStick, 0.12f};
    const Stick kRightStick = {GroupRightStick, 0.10f}; // God Hand's dodges
    const Stick kDpad = {GroupDpad, 0.14f};
    const std::array<ToolBox, ToolCount> kTools = {{
        {"-", -0.26f, 0.46f, 0.065f, 0.065f},
        {"+", 0.26f, 0.46f, 0.065f, 0.065f},
        {"RESET", -0.18f, 0.62f, 0.14f, 0.05f},
        {"DONE", 0.18f, 0.62f, 0.14f, 0.05f},
    }};

    uint8_t shownInput(const ps2_host_input::prompts::Snapshot &snapshot, size_t index)
    {
        namespace pr = ps2_host_input::prompts;
        // The button's own PS2 button, from what it presses (GLFW: cross circle square triangle L1 R1 select start).
        static constexpr uint8_t kByGlfw[11] = {pr::Cross, pr::Circle, pr::Square, pr::Triangle, pr::L1, pr::R1,
                                                pr::Select, pr::Start, pr::Cross, pr::L3, pr::R3}; // 8 (guide): none
        const Button &button = kButtons[index];
        const uint8_t own = button.trigger >= 0 ? (button.trigger == 4 ? pr::L2 : pr::R2) : kByGlfw[button.button];
        const uint8_t on = pr::inputOnPlace(snapshot, own);
        return on <= pr::Select ? on : own;
    }

    namespace
    {
        constexpr float kButtonReach = 1.15f; // a finger this far out (in half sizes or radii) still presses a button or the d-pad
        constexpr float kStickReach = 1.4f;   // and this many radii from a stick still takes it

        // A finger's distance from a box in its half sizes (<= reach on both axes: inside), squared; -1 outside.
        float boxDistance(float x, float y, const float centre[2], float halfW, float halfH, float reach)
        {
            const float nx = (x - centre[0]) / halfW, ny = (y - centre[1]) / halfH;
            return std::fabs(nx) <= reach && std::fabs(ny) <= reach ? nx * nx + ny * ny : -1.0f;
        }

        // The button under (x, y), the nearest when two reach it; -1 for none.
        int buttonAt(float x, float y, float width, float height, const Layout &layout)
        {
            int best = -1;
            float bestDistance = 0.0f;
            for (size_t i = 0; i < kButtons.size(); ++i)
            {
                float centre[2], halfW, halfH;
                buttonBox(kButtons[i], layout, width, height, centre, halfW, halfH);
                const float distance = boxDistance(x, y, centre, halfW, halfH, kButtonReach);
                if (distance >= 0.0f && (best < 0 || distance < bestDistance))
                {
                    best = static_cast<int>(i);
                    bestDistance = distance;
                }
            }
            return best;
        }

        // The editor's: the group under (x, y) (a button's box or a stick's base), the nearest; -1 for none.
        int groupAt(float x, float y, float width, float height, const Layout &layout)
        {
            int best = -1;
            float bestDistance = 0.0f;
            const auto consider = [&](int group, float distance)
            {
                if (distance >= 0.0f && (best < 0 || distance < bestDistance))
                {
                    best = group;
                    bestDistance = distance;
                }
            };
            for (const Button &button : kButtons)
            {
                float centre[2], halfW, halfH;
                buttonBox(button, layout, width, height, centre, halfW, halfH);
                consider(button.group, boxDistance(x, y, centre, halfW, halfH, 1.0f));
            }
            for (const Stick *stick : {&kLeftStick, &kRightStick, &kDpad})
            {
                float centre[2];
                groupCentre(stick->group, layout, width, height, centre);
                const float radius = stickRadius(*stick, layout, height);
                consider(stick->group, boxDistance(x, y, centre, radius, radius, 1.0f));
            }
            return best;
        }

        int toolAt(float x, float y, float width, float height)
        {
            for (size_t i = 0; i < kTools.size(); ++i)
            {
                const float centre[2] = {0.5f * width + kTools[i].x * height, kTools[i].y * height};
                if (boxDistance(x, y, centre, kTools[i].halfW * height, kTools[i].halfH * height, 1.1f) >= 0.0f)
                    return static_cast<int>(i);
            }
            return -1;
        }
    }

    std::string layoutText(const Layout &layout)
    {
        std::string text = "# God Hand: Rearmed's touch controls (CONTROLS > TOUCH CONTROLS): a group, how far it moved "
                           "from its own place (x, y in screen heights) and its size.\n";
        char line[96];
        for (size_t g = 0; g < layout.size(); ++g)
        {
            const Place &place = layout[g];
            if (place.dx == 0.0f && place.dy == 0.0f && place.scale == 1.0f)
                continue;
            std::snprintf(line, sizeof(line), "%s %.4f %.4f %.2f\n", kGroups[g].name, place.dx, place.dy, place.scale);
            text += line;
        }
        return text;
    }

    Layout parseLayout(const std::string &text)
    {
        Layout layout;
        std::istringstream lines(text);
        std::string line;
        while (std::getline(lines, line))
        {
            char name[16];
            float dx, dy, scale;
            if (std::sscanf(line.c_str(), "%15s %f %f %f", name, &dx, &dy, &scale) != 4 ||
                !std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(scale))
                continue;
            for (size_t g = 0; g < kGroups.size(); ++g)
                if (std::strcmp(name, kGroups[g].name) == 0)
                    layout[g] = {std::clamp(dx, -4.0f, 4.0f), std::clamp(dy, -1.0f, 1.0f), std::clamp(scale, kMinScale, kMaxScale)};
        }
        return layout;
    }

    void groupCentre(Group group, const Layout &layout, float width, float height, float out[2])
    {
        const GroupHome &home = kGroups[group];
        out[0] = (home.anchor == Left ? 0.0f : width) + (home.x + layout[group].dx) * height;
        out[1] = (home.y + layout[group].dy) * height;
    }

    void buttonBox(const Button &button, const Layout &layout, float width, float height, float centre[2], float &halfW,
                   float &halfH)
    {
        const float scale = layout[button.group].scale * height;
        groupCentre(button.group, layout, width, height, centre);
        centre[0] += button.dx * scale;
        centre[1] += button.dy * scale;
        halfW = 0.5f * button.w * scale;
        halfH = 0.5f * button.h * scale;
    }

    float stickRadius(const Stick &stick, const Layout &layout, float height)
    {
        return stick.radius * layout[stick.group].scale * height;
    }

    void stickAxes(float dx, float dy, float &x, float &y)
    {
        // A dead zone at the centre (a resting thumb drifts), full tilt from the edge on, the direction kept.
        constexpr float kDeadZone = 0.15f;
        const float length = std::hypot(dx, dy);
        const float tilt = std::clamp((length - kDeadZone) / (1.0f - kDeadZone), 0.0f, 1.0f);
        x = length > 0.0f ? dx / length * tilt : 0.0f;
        y = length > 0.0f ? dy / length * tilt : 0.0f;
    }

    uint8_t dpadDirections(float dx, float dy)
    {
        // Each axis on past sin 22.5 degrees of the direction: eight sectors of 45, the diagonals pressing two.
        constexpr float kDeadZone = 0.25f, kSide = 0.3827f;
        const float length = std::hypot(dx, dy);
        if (length < kDeadZone)
            return 0u;
        const float x = dx / length, y = dy / length;
        return static_cast<uint8_t>((y < -kSide ? 1u : 0u) | (x > kSide ? 2u : 0u) | (y > kSide ? 4u : 0u) | (x < -kSide ? 8u : 0u));
    }

    Pad Tracker::update(const Finger *fingers, int count, float width, float height, const Layout &layout)
    {
        Pad pad;
        held = {};
        dpad = 0u;
        dpadHeld = leftHeld = rightHeld = false;
        float left[2], right[2], cross[2];
        groupCentre(kLeftStick.group, layout, width, height, left);
        groupCentre(kRightStick.group, layout, width, height, right);
        groupCentre(kDpad.group, layout, width, height, cross);
        const float leftRadius = stickRadius(kLeftStick, layout, height), rightRadius = stickRadius(kRightStick, layout, height);
        const float crossRadius = stickRadius(kDpad, layout, height);
        std::copy_n(left, 2, leftKnob);
        std::copy_n(right, 2, rightKnob);

        // The roles of the fingers still down; a finger new this frame gets one from where it landed.
        std::array<Owner, 10> owners{};
        int owned = 0;
        for (int f = 0; f < count && owned < static_cast<int>(owners.size()); ++f)
        {
            const Finger &finger = fingers[f];
            const auto end = m_owners.begin() + m_count;
            const auto before = std::find_if(m_owners.begin(), end, [&](const Owner &o) { return o.id == finger.id; });
            const bool isNew = before == end;
            Owner owner = isNew ? Owner{finger.id, 0u} : *before;
            if (isNew && buttonAt(finger.x, finger.y, width, height, layout) < 0)
            {
                if (std::hypot(finger.x - right[0], finger.y - right[1]) <= rightRadius * kStickReach)
                    owner.role = 2u;
                else if (std::hypot(finger.x - left[0], finger.y - left[1]) <= leftRadius * kStickReach)
                    owner.role = 1u;
                else if (std::hypot(finger.x - cross[0], finger.y - cross[1]) <= crossRadius * kButtonReach)
                    owner.role = 3u;
                else
                    owner.role = 4u; // the open screen: a swipe (it no longer slides onto a button)
            }
            // One finger per stick and d-pad: a second one on it presses buttons (none there) instead.
            if ((owner.role == 1u && leftHeld) || (owner.role == 2u && rightHeld) || (owner.role == 3u && dpadHeld) ||
                (owner.role == 4u && pad.look))
                owner.role = 0u;
            owners[static_cast<size_t>(owned++)] = owner;

            if (owner.role == 4u)
            {
                pad.look = true;
                pad.lookX = finger.x / width;
                pad.lookY = finger.y / height;
                continue;
            }

            if (owner.role == 0u)
            {
                const int b = buttonAt(finger.x, finger.y, width, height, layout);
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
            if (owner.role == 3u)
            {
                dpadHeld = true;
                dpad = dpadDirections((finger.x - cross[0]) / crossRadius, (finger.y - cross[1]) / crossRadius);
                for (size_t d = 0; d < 4; ++d)
                    if (dpad >> d & 1u)
                        pad.buttons[11 + d] = 1u;
                continue;
            }
            const bool isLeft = owner.role == 1u;
            const float *centre = isLeft ? left : right;
            float *knob = isLeft ? leftKnob : rightKnob;
            const float radius = isLeft ? leftRadius : rightRadius;
            (isLeft ? leftHeld : rightHeld) = true;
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

    bool Editor::update(const Finger *fingers, int count, float width, float height, Layout &layout)
    {
        bool done = false, dragging = false;
        std::array<int32_t, 10> down{};
        int downCount = 0;
        for (int f = 0; f < count; ++f)
        {
            const Finger &finger = fingers[f];
            const bool isNew = std::find(m_down.begin(), m_down.begin() + m_downCount, finger.id) == m_down.begin() + m_downCount;
            if (downCount < static_cast<int>(down.size()))
                down[static_cast<size_t>(downCount++)] = finger.id;
            if (finger.id == m_dragId && picked >= 0)
            {
                // The picked group follows the finger, its centre kept on the screen.
                dragging = true;
                const GroupHome &home = kGroups[static_cast<size_t>(picked)];
                const float homeX = (home.anchor == Left ? 0.0f : width) / height + home.x;
                Place &place = layout[static_cast<size_t>(picked)];
                place.dx = std::clamp(m_start.dx + (finger.x - m_from[0]) / height, -homeX, width / height - homeX);
                place.dy = std::clamp(m_start.dy + (finger.y - m_from[1]) / height, -home.y, 1.0f - home.y);
                continue;
            }
            if (!isNew)
                continue;
            switch (toolAt(finger.x, finger.y, width, height))
            {
            case ToolSmaller:
            case ToolBigger:
                if (picked >= 0)
                {
                    const float step = toolAt(finger.x, finger.y, width, height) == ToolBigger ? 0.1f : -0.1f;
                    float &scale = layout[static_cast<size_t>(picked)].scale;
                    scale = std::clamp(std::round((scale + step) * 10.0f) / 10.0f, kMinScale, kMaxScale);
                }
                continue;
            case ToolReset:
                layout = Layout{};
                continue;
            case ToolDone:
                done = true;
                continue;
            default:
                break;
            }
            if (const int group = groupAt(finger.x, finger.y, width, height, layout); group >= 0)
            {
                picked = group;
                m_dragId = finger.id;
                m_from[0] = finger.x;
                m_from[1] = finger.y;
                m_start = layout[static_cast<size_t>(group)];
                dragging = true;
            }
        }
        if (!dragging)
            m_dragId = -1;
        m_down = down;
        m_downCount = downCount;
        return done;
    }
}

#if defined(__ANDROID__)
#include "pcsx2gs_api.h"
#include "raylib.h"
#include "runtime/gs/gs_pcsx2_backend.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <vector>

namespace ps2_touch_pad
{
    namespace
    {
        struct Touch
        {
            Finger finger; // x and y as SDL gives them: 0..1 of the view (update() makes them its pixels)
            bool seen;     // by update() at least once
        };
        // The fingers arrive on Android's UI thread (SDL's event watch), update() reads them on the main thread: the
        // four below are g_touchMutex's.
        std::mutex g_touchMutex;
        std::array<Touch, 10> g_down{};
        int g_downCount = 0;
        // ponytail: a tap lifted before any frame saw it presses for one host frame; hold it two if the game turns
        // out to miss such taps.
        std::array<Finger, 10> g_lifted{};
        int g_liftedCount = 0;
        // Fingers down when the editor opened or closed: they press nothing until they lift (the tap that opened it,
        // the tap on DONE).
        std::array<int32_t, 10> g_ignored{};
        int g_ignoredCount = 0;
        bool g_loaded = false;
        Layout g_layout;
        Tracker g_tracker;
        Editor g_editor;
        Pad g_pad;
        std::atomic<bool> g_editRequest{false}, g_editing{false};

        std::string layoutPath()
        {
            const char *home = std::getenv("KAMITE_HOME");
            return std::string(home && *home ? home : ".") + "/touch_layout.ini";
        }

        // Android's UI thread, for each finger SDL hears of (onFinger). The touch screen is this pad's alone: SDL makes no
        // mouse of it (raylib's SDL platform turns that off) and raylib never sees it (the filter); a real mouse or a
        // pen come as their own touch devices and are left out.
        void fingerEvent(const SDL_Event &event)
        {
            const SDL_TouchFingerEvent &touch = event.tfinger;
            if (touch.touchID == SDL_MOUSE_TOUCHID || touch.touchID == SDL_PEN_TOUCHID)
                return;
            const Finger finger{static_cast<int32_t>(touch.fingerID), touch.x, touch.y};
            std::lock_guard<std::mutex> lock(g_touchMutex);
            int at = -1; // this finger's place in g_down, -1 if it is not there
            for (int k = 0; k < g_downCount; ++k)
                if (g_down[static_cast<size_t>(k)].finger.id == finger.id)
                    at = k;
            switch (event.type)
            {
            case SDL_EVENT_FINGER_DOWN:
                if (at < 0 && g_downCount < static_cast<int>(g_down.size()))
                    g_down[static_cast<size_t>(g_downCount++)] = {finger, false};
                else if (at >= 0)
                    g_down[static_cast<size_t>(at)].finger = finger;
                break;
            case SDL_EVENT_FINGER_MOTION:
                if (at >= 0)
                    g_down[static_cast<size_t>(at)].finger = finger;
                break;
            default: // up, or cancelled (Android took the touch away, e.g. Home mid-press: no press at all)
                if (at < 0)
                    break;
                // Lifted before any frame saw it: a tap, still pressed for one frame.
                if (event.type == SDL_EVENT_FINGER_UP && !g_down[static_cast<size_t>(at)].seen &&
                    g_liftedCount < static_cast<int>(g_lifted.size()))
                    g_lifted[static_cast<size_t>(g_liftedCount++)] = finger;
                // Shifted down, not swapped: of two fingers on one stick, the one down first keeps it (Tracker).
                std::copy(g_down.begin() + at + 1, g_down.begin() + g_downCount, g_down.begin() + at);
                --g_downCount;
                break;
            }
        }

        void ignoreFingersDown()
        {
            g_ignoredCount = 0;
            for (int i = 0; i < g_downCount; ++i)
                g_ignored[static_cast<size_t>(g_ignoredCount++)] = g_down[static_cast<size_t>(i)].finger.id;
        }

        bool ignored(int32_t id)
        {
            return std::find(g_ignored.begin(), g_ignored.begin() + g_ignoredCount, id) != g_ignored.begin() + g_ignoredCount;
        }

        constexpr uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return a << 24 | b << 16 | g << 8 | r; }
        constexpr uint32_t kFill = rgba(0, 0, 0, 80), kHeldFill = rgba(255, 255, 255, 110);
        constexpr uint32_t kOutline = rgba(255, 255, 255, 150), kInk = rgba(255, 255, 255, 230);
        constexpr uint32_t kPicked = rgba(255, 205, 70, 255), kDark = rgba(20, 20, 20, 240);
        constexpr float kOutlineWidth = 0.0045f; // view heights

        // The pad over the picture, all plain shapes: rounded boxes, lines, triangles and labels in the OSD's font.
        // Editing: the screen dimmed, the picked group outlined, the tools in the middle. Nothing while a real
        // controller is there, a mapped gamepad or a raw joystick (ps2_host_gamepads::realControllerPresent), and
        // nobody is editing (the fingers still work); back when it goes.
        void draw(float width, float height, bool editing)
        {
            if (ps2_host_gamepads::realControllerPresent() && !editing)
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
            const auto label = [&](float cx, float cy, float cap, const char *text, uint32_t colour)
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
                item.fill = colour;
                items.push_back(item);
            };
            const float outline = kOutlineWidth * height;
            const int picked = editing ? g_editor.picked : -1;
            if (editing)
                box(0.5f * width, 0.5f * height, 0.5f * width, 0.5f * height, 0.0f, rgba(0, 0, 0, 150), 0u, 0.0f);

            // What each button shows, read again when the bindings change (CONTROLS > BUTTON MAPPING).
            namespace pr = ps2_host_input::prompts;
            static uint32_t shownFor = ~0u;
            static std::array<uint8_t, kButtonCount> shown{};
            if (const uint32_t generation = pr::generation(); generation != shownFor)
            {
                shownFor = generation;
                const pr::Snapshot snapshot = pr::snapshot();
                for (size_t i = 0; i < kButtons.size(); ++i)
                    shown[i] = shownInput(snapshot, i);
            }
            static constexpr const char *kText[pr::Select + 1] = {"", "", "", "", "L1", "R1", "L2", "R2", "L3", "R3", "START", "SELECT"};

            for (size_t i = 0; i < kButtons.size(); ++i)
            {
                const Button &button = kButtons[i];
                float c[2], hw, hh;
                buttonBox(button, g_layout, width, height, c, hw, hh);
                const bool lit = button.group == picked || (!editing && g_tracker.held[i]);
                const uint32_t fill = lit ? kHeldFill : kFill;
                const uint32_t stroke = button.group == picked ? kPicked : kOutline;
                box(c[0], c[1], hw, hh, button.shape == Disc ? hw : hh, fill, stroke, outline);
                // Its PS2 button: a face button's symbol in PlayStation's colours, any other's name.
                const float r = std::min(hw, hh), s = 0.42f * r, t = 0.15f * r;
                switch (shown[i])
                {
                case pr::Triangle:
                {
                    const uint32_t ink = rgba(64, 226, 160, 240);
                    const float ax = c[0], ay = c[1] - 1.05f * s, bx = c[0] + s, by = c[1] + 0.68f * s, cx = c[0] - s;
                    line(ax, ay, bx, by, t, ink);
                    line(bx, by, cx, by, t, ink);
                    line(cx, by, ax, ay, t, ink);
                    break;
                }
                case pr::Circle:
                    box(c[0], c[1], s, s, s, 0u, rgba(255, 102, 102, 240), t);
                    break;
                case pr::Cross:
                {
                    const uint32_t ink = rgba(124, 178, 255, 240);
                    line(c[0] - 0.9f * s, c[1] - 0.9f * s, c[0] + 0.9f * s, c[1] + 0.9f * s, t, ink);
                    line(c[0] - 0.9f * s, c[1] + 0.9f * s, c[0] + 0.9f * s, c[1] - 0.9f * s, t, ink);
                    break;
                }
                case pr::Square:
                    box(c[0], c[1], 0.85f * s, 0.85f * s, 0.15f * s, 0u, rgba(255, 125, 210, 240), t);
                    break;
                default:
                    label(c[0], c[1], (button.shape == Disc ? 0.6f : 0.84f) * hh, kText[shown[i]], kInk);
                    break;
                }
            }
            // The d-pad: a disc with an arrow each way; the sector pressed (one of eight) lit.
            {
                float c[2];
                groupCentre(kDpad.group, g_layout, width, height, c);
                const float r = stickRadius(kDpad, g_layout, height);
                const bool isPicked = kDpad.group == picked;
                box(c[0], c[1], r, r, r, isPicked ? kHeldFill : kFill, isPicked ? kPicked : kOutline, outline);
                const float d[4][2] = {{0.0f, -1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f}}; // up right down left
                if (!editing && g_tracker.dpad)
                {
                    float vx = 0.0f, vy = 0.0f;
                    for (size_t i = 0; i < 4; ++i)
                        if (g_tracker.dpad >> i & 1u)
                        {
                            vx += d[i][0];
                            vy += d[i][1];
                        }
                    // A 45 degree wedge as two triangles (their chords within 2% of the arc).
                    const float mid = std::atan2(vy, vx), edge = 0.96f * r, step = 0.3927f; // 22.5 degrees
                    for (int half = -1; half <= 0; ++half)
                    {
                        const float a0 = mid + static_cast<float>(half) * step, a1 = a0 + step;
                        triangle(c[0], c[1], c[0] + std::cos(a0) * edge, c[1] + std::sin(a0) * edge, c[0] + std::cos(a1) * edge,
                                 c[1] + std::sin(a1) * edge, kHeldFill);
                    }
                }
                const float a = 0.16f * r;
                for (const auto &v : d)
                {
                    // Its tip along v, its base across it, 0.62 of the way out.
                    const float px = c[0] + v[0] * 0.62f * r, py = c[1] + v[1] * 0.62f * r;
                    triangle(px + v[0] * a, py + v[1] * a, px - v[0] * 0.6f * a - v[1] * a, py - v[1] * 0.6f * a + v[0] * a,
                             px - v[0] * 0.6f * a + v[1] * a, py - v[1] * 0.6f * a - v[0] * a, kInk);
                }
            }
            // The sticks: a ring and its knob, brighter while a finger holds it (or picked in the editor).
            const auto stick = [&](const Stick &which, const float knob[2], bool active)
            {
                float centre[2];
                groupCentre(which.group, g_layout, width, height, centre);
                const float radius = stickRadius(which, g_layout, height);
                const bool isPicked = which.group == picked;
                box(centre[0], centre[1], radius, radius, radius, active || isPicked ? rgba(0, 0, 0, 90) : rgba(0, 0, 0, 55),
                    isPicked ? kPicked : active ? kOutline : rgba(255, 255, 255, 90), outline);
                const float k = 0.42f * radius;
                box(knob[0], knob[1], k, k, k, active || isPicked ? rgba(255, 255, 255, 170) : rgba(255, 255, 255, 90), 0u, 0.0f);
            };
            stick(kLeftStick, g_tracker.leftKnob, !editing && g_tracker.leftHeld);
            stick(kRightStick, g_tracker.rightKnob, !editing && g_tracker.rightHeld);

            if (editing)
            {
                const float mid = 0.5f * width;
                label(mid, 0.32f * height, 0.034f * height, "DRAG A CONTROL TO MOVE IT", kInk);
                char size[32];
                std::snprintf(size, sizeof(size), "SIZE %d%%",
                              picked >= 0 ? static_cast<int>(std::lround(g_layout[static_cast<size_t>(picked)].scale * 100.0f)) : 100);
                label(mid, kTools[ToolSmaller].y * height, 0.04f * height, size, kInk);
                for (size_t i = 0; i < kTools.size(); ++i)
                {
                    const ToolBox &tool = kTools[i];
                    const float cx = mid + tool.x * height, cy = tool.y * height;
                    const float hw = tool.halfW * height, hh = tool.halfH * height;
                    const bool done = i == ToolDone;
                    box(cx, cy, hw, hh, hh, done ? kPicked : rgba(255, 255, 255, 60), done ? 0u : kOutline, outline);
                    label(cx, cy, (i <= ToolBigger ? 0.9f : 0.75f) * hh, tool.label, done ? kDark : kInk);
                }
            }
            GSPcsx2Backend::SetTouchScreen(items.data(), static_cast<uint32_t>(items.size()), strings.data(),
                                           static_cast<uint32_t>(strings.size()));
        }
    }

    void onFinger(const SDL_Event &event)
    {
        fingerEvent(event);
    }

    void update()
    {
        auto *window = static_cast<SDL_Window *>(GetWindowHandle()); // raylib's, on its SDL platform
        if (!window)
            return;
        if (!g_loaded)
        {
            g_loaded = true;
            if (std::ifstream in{layoutPath(), std::ios::binary}; in)
                g_layout = parseLayout(std::string(std::istreambuf_iterator<char>(in), {}));
        }
        // The view's size in pixels (SDL's surface: not raylib's render size), which SDL's fingers are fractions of.
        int pixelsWide = 0, pixelsHigh = 0;
        SDL_GetWindowSizeInPixels(window, &pixelsWide, &pixelsHigh);
        const float width = static_cast<float>(pixelsWide), height = static_cast<float>(pixelsHigh);
        if (width < 1.0f || height < 1.0f)
        {
            g_pad = Pad{}; // no window size yet: nothing held
            return;
        }
        // The fingers down and the taps lifted since the last frame, less the ignored ones (forgotten once lifted), in
        // the view's pixels.
        std::array<Finger, 20> fingers{};
        int count = 0;
        {
            std::lock_guard<std::mutex> lock(g_touchMutex);
            if (g_editRequest.exchange(false) && !g_editing.load())
            {
                ignoreFingersDown();
                g_editor = Editor{};
                g_editing = true;
            }
            const auto pixels = [&](Finger f) { return Finger{f.id, f.x * width, f.y * height}; };
            int stillIgnored = 0;
            for (int i = 0; i < g_downCount; ++i)
            {
                Touch &touch = g_down[static_cast<size_t>(i)];
                touch.seen = true;
                if (ignored(touch.finger.id))
                    g_ignored[static_cast<size_t>(stillIgnored++)] = touch.finger.id;
                else
                    fingers[static_cast<size_t>(count++)] = pixels(touch.finger);
            }
            g_ignoredCount = stillIgnored;
            for (int i = 0; i < g_liftedCount; ++i)
                fingers[static_cast<size_t>(count++)] = pixels(g_lifted[static_cast<size_t>(i)]);
            g_liftedCount = 0;
        }

        if (g_editing.load())
        {
            g_pad = Pad{};
            g_tracker.update(nullptr, 0, width, height, g_layout); // the sticks at rest, as drawn
            if (g_editor.update(fingers.data(), count, width, height, g_layout))
            {
                std::ofstream(layoutPath(), std::ios::binary | std::ios::trunc) << layoutText(g_layout);
                std::lock_guard<std::mutex> lock(g_touchMutex);
                ignoreFingersDown();
                g_editing = false;
            }
        }
        else
            g_pad = g_tracker.update(fingers.data(), count, width, height, g_layout);
        draw(width, height, g_editing.load());
    }

    bool present() { return true; }
    const Pad &pad() { return g_pad; }
}

namespace ps2_host_input
{
    bool hasTouchControls() { return true; }
    void editTouchControls() { ps2_touch_pad::g_editRequest = true; }
    bool editingTouchControls() { return ps2_touch_pad::g_editing.load() || ps2_touch_pad::g_editRequest.load(); }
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

namespace ps2_host_input
{
    bool hasTouchControls() { return false; }
    void editTouchControls() {}
    bool editingTouchControls() { return false; }
}
#endif
