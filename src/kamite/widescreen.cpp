// Any aspect ratio: a port of the PCSX2 widescreen patch (SLUS-21503_6FB69282.pnach "Widescreen 16:9", by
// nemesis2000 and Arapapa, PCSX2/pcsx2_patches), with the constants computed for the chosen ratio A instead of 16:9.
// The game still renders its 4:3 frame; the renderer shows it A wide, so 3D gets a wider camera and the 2D that would
// be stretched is drawn narrower:
//
//   pnach (16:9)                                   here (A = width / height; 4:3 = 1.3333)
//   30B8F0/4 lui/ori at = 1.2444 (was 0.9333)      camera horizontal view: 0.93333 * A / (4/3)    (hook on the ori)
//   2AF4F8/C lui/ori at = 0.675  (was 0.9)         font width:             0.9     * (4/3) / A    (hook on the ori)
//   14300C   lui at = 0.75       (was 1.0)         health gauge width:     1.0     * (4/3) / A    (hook on the lui)
//   gsaspectratio=16:9                             PS2X_PCSX2_ASPECT = A (PCSX2's custom aspect ratio)
//
// recomp/kamite.toml has the three hooks (flag "widescreen"); they replace the instruction and set $at to the
// computed float.
//
// The camera's own "on screen" test (func_00279F00 and its clones, cGameObj_isClip, cModel_isClip (0x14B470): virtual
// slot 0x30, called by cModel_Trans) clips the model's bounding box against the matrix cCamera_update builds from the
// camera's fov and from 0x586B88, the value the camera-width hook sets (a 1.6x margin around the visible screen, on
// the PS2 too). It decides only whether a model is drawn and animated: the enemies' decisions to attack never look at
// the camera (they go by Gene's facing, docs/enemy-ai.md); camera.cpp widens their facing cones with what the picture
// shows. The models' own clip test (camera +0xC0) keeps the PS2's height, or wider screens wrap them across the GS's
// range (modelClipHeight). The rest of the 2D (HUD widgets, menus, button prompts) is narrowed by hud_layout.cpp, which
// also decides whether the font and gauge hooks still narrow (HudLayout=off: only they do, as in the pnach).
#include "kamite/widescreen.h"
#include "kamite/camera.h"
#include "kamite/hud_layout.h"
#include "kamite/log.h"
#include "kamite/steam_deck.h"
#include "ps2_runtime_macros.h" // SET_GPR_U32, GPR_U32
#include "runtime/ps2_display_options.h"
#include "runtime/gs/gs_pcsx2_backend.h"
#if defined(__ANDROID__)
#include "kamite/android_platform.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__linux__) && !defined(__ANDROID__)
// GLFW, built into raylib (rglfw.c; raylib does not expose GLFW's header), as ps2_runtime.cpp's window probe uses it.
struct GLFWmonitor;
struct Ps2xGlfwVidMode
{
    int width, height, redBits, greenBits, blueBits, refreshRate;
};
extern "C" int glfwInit(void);
extern "C" void glfwTerminate(void);
extern "C" GLFWmonitor *glfwGetPrimaryMonitor(void);
extern "C" const Ps2xGlfwVidMode *glfwGetVideoMode(GLFWmonitor *monitor);
extern "C" bool IsWindowReady(void); // raylib
extern "C" int GetCurrentMonitor(void);
extern "C" int GetMonitorWidth(int monitor);
extern "C" int GetMonitorHeight(int monitor);
#endif

namespace kamite
{
    namespace
    {
        constexpr float kNative = 4.0f / 3.0f;
        constexpr uint32_t kCameraWidth = 0x3F6EEEEFu; // 0.93333 (0x30B8F0)
        constexpr uint32_t kFontWidth = 0x3F666666u;   // 0.9 (0x2AF4F8)
        float g_aspect = kNative;
        uint32_t g_camera = kCameraWidth, g_font = kFontWidth, g_gauge = 0x3F800000u;

        float asFloat(uint32_t bits)
        {
            float value;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }

        uint32_t asBits(float value)
        {
            uint32_t bits;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        }

        // "16:9", "21:9", "1.7778", "auto" (the primary monitor's shape), "4:3" / empty = the PS2's.
        // The primary monitor's shape (0 when unknown).
        float screenAspect()
        {
#if defined(_WIN32)
            const int width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN);
            if (width > 0 && height > 0)
                return static_cast<float>(width) / static_cast<float>(height);
#elif defined(__linux__) && !defined(__ANDROID__)
            // Read once, on the main thread before the first window (installWidescreen runs before the launcher's and
            // the game's): GLFW is started on the platform the window will use (X11 for PCSX2's GS), asked for the
            // primary monitor's mode and stopped again (InitWindow starts it afresh). Later calls (the OPTIONS screen,
            // EE thread) reuse the value: no GLFW off the main thread. Without it "auto" was the PS2's 4:3 on Linux
            // (the Deck, Nov 23). A mode reported upright (a Wayland output before its rotation, the Deck's panel is
            // 800x1280) is turned to landscape.
            static float cached = -1.0f;
            if (cached < 0.0f)
            {
                cached = 0.0f;
                const auto landscape = [](int width, int height)
                { return width > 0 && height > 0 ? static_cast<float>(std::max(width, height)) / static_cast<float>(std::min(width, height)) : 0.0f; };
                if (IsWindowReady())
                {
                    const int monitor = GetCurrentMonitor();
                    cached = landscape(GetMonitorWidth(monitor), GetMonitorHeight(monitor));
                }
                else
                {
                    GSPcsx2Backend::BeforeHostWindow();
                    if (glfwInit() != 0)
                    {
                        if (GLFWmonitor *monitor = glfwGetPrimaryMonitor())
                            if (const Ps2xGlfwVidMode *mode = glfwGetVideoMode(monitor))
                                cached = landscape(mode->width, mode->height);
                        glfwTerminate();
                    }
                }
                if (cached <= 0.0f && steam_deck::detected())
                    cached = 1.6f; // the Deck's 1280x800 when the monitor could not be read
                KM_INFO(Game, "screen aspect " << cached << (cached > 0.0f ? "" : " (unknown: Match Screen uses 4:3)"));
            }
            return cached;
#elif defined(__ANDROID__)
            return android_platform::screenAspect(); // the display's real size (JNI)
#endif
            return 0.0f;
        }

        float parseAspect(const char *text)
        {
            if (!text || !*text)
                return kNative;
            const std::string value(text);
            if (value == "auto")
            {
                const float screen = screenAspect();
                return screen > 0.0f ? screen : kNative;
            }
            float w = 0.0f, h = 0.0f;
            if (std::sscanf(value.c_str(), "%f:%f", &w, &h) == 2 && w > 0.0f && h > 0.0f)
            {
                // A listed ratio within 3% of the screen's own shape takes the screen's (K, Nov 13: "21:9" screens are
                // 2.37 or 2.39, not 2.33, and the difference showed as bars); 4:3 stays the PS2's own.
                const float ratio = w / h, screen = screenAspect();
                if (screen > 0.0f && std::fabs(ratio - kNative) > 0.001f && std::fabs(screen / ratio - 1.0f) <= 0.03f)
                    return screen;
                return ratio;
            }
            const float ratio = static_cast<float>(std::atof(value.c_str()));
            return ratio > 0.0f ? ratio : kNative;
        }

        void setAt(R5900Context *ctx, uint32_t bits)
        {
            SET_GPR_U32(ctx, 1, bits);
        }

        // A menu shown 4:3 (hud::pictureForced4_3) gets the PS2's width: the wider one squeezed its 3D into the 4:3 picture
        // toward the middle (report #33, Dec 15: the shop's Gene off his box's centre). 0x30B870 runs every frame, so
        // the 3D follows the picture a frame or so late at the switch.
        void cameraWidth(uint8_t *, R5900Context *ctx, PS2Runtime *) { setAt(ctx, hud::pictureForced4_3() ? kCameraWidth : g_camera); }
        // classFADE's draw reads the camera's value (0x586B88) as its vertical scale: the PS2's own instead (the wider
        // camera's cut the fade short at 21:9, K Nov 16).
        void fadeScale(uint8_t *, R5900Context *ctx, PS2Runtime *) { ctx->f[4] = asFloat(kCameraWidth); }

        // The models' clip test (cCamera_update's matrix at camera +0xC0, which func_0014C7E8 hands every model: the
        // character programs drop a triangle with a corner outside it and never cut one; their positions come from
        // another matrix) reaches 1600 x 0x586B88 pixels above and below the centre: 1493 on the PS2, inside the GS's
        // 2048. Its height grows with the camera hook's wider value while the picture's does not: past 2048 from
        // 1.83:1 (2495 at a 20:9 phone), and the corners between wrapped round the GS's 16-bit range, so props near
        // the camera (curtains, posts, walls) were drawn as long vertical streaks across the screen (report r111111,
        // Dec 12). [1][1] (0x138B10 swc1 $f24,0xD4(s4)) gets the PS2's height; [0][0], the width, keeps the wider one.
        void modelClipHeight(uint8_t *rdram, R5900Context *ctx, PS2Runtime *)
        {
            uint32_t bits;
            std::memcpy(&bits, rdram + (0x586B88u & PS2_RAM_MASK), sizeof(bits));
            const float value = ctx->f[24] * asFloat(bits) / asFloat(kCameraWidth);
            std::memcpy(rdram + ((GPR_U32(ctx, 20) + 0xD4u) & PS2_RAM_MASK), &value, sizeof(value));
        }

        void fontWidth(uint8_t *, R5900Context *ctx, PS2Runtime *) { setAt(ctx, hud::narrowFont() ? g_font : kFontWidth); }
        void gaugeWidth(uint8_t *, R5900Context *ctx, PS2Runtime *) { setAt(ctx, hud::narrowGauge() ? g_gauge : 0x3F800000u); }

        // The aspect's values for the hooks; true when it is wider than 4:3.
        bool setValues(float aspect)
        {
            g_aspect = aspect;
            const float wider = aspect / kNative;
            g_camera = asBits(asFloat(kCameraWidth) * wider);
            g_font = asBits(asFloat(kFontWidth) / wider);
            g_gauge = asBits(1.0f / wider);
            return std::fabs(aspect - kNative) > 0.001f;
        }

        // PCSX2's custom aspect: ours unless the environment set it (then it is left alone; decided at the first call).
        bool ownPcsx2Aspect()
        {
            static const bool own = std::getenv("PS2X_PCSX2_ASPECT") == nullptr;
            return own;
        }

        void setPcsx2AspectVariable(bool wide, float aspect, char (&text)[32])
        {
            std::snprintf(text, sizeof(text), "%.6f", wide ? aspect : 0.0f);
#if defined(_WIN32)
            _putenv_s("PS2X_PCSX2_ASPECT", wide ? text : "");
#else
            setenv("PS2X_PCSX2_ASPECT", wide ? text : "", 1);
#endif
        }
    }

    float aspectRatio() { return g_aspect; }

    void installWidescreen()
    {
        float aspect = parseAspect(std::getenv("KAMITE_ASPECT"));
        aspect = std::fmin(std::fmax(aspect, 1.0f), 4.0f);
        const bool wide = setValues(aspect);
        const float wider = aspect / kNative;
        ps2xRegisterHostHook("km_ws_camera_width", &cameraWidth);
        ps2xRegisterHostHook("km_ws_fade_scale", &fadeScale);
        ps2xRegisterHostHook("km_ws_model_clip_height", &modelClipHeight);
        installCamera(aspect); // the field of view and framing (camera.cpp): the enemies' cones use the aspect
        ps2xRegisterHostHook("km_ws_font_width", &fontWidth);
        ps2xRegisterHostHook("km_ws_gauge_width", &gaugeWidth);
        ps2xSetPatchFlag("widescreen", wide);
        hud::install(wide, 1.0f / wider);
        ps2_host_display::setAspect(aspect);
        // PCSX2's custom aspect: ours unless the environment set it (then it is left alone). Called again after the
        // launcher, the value is replaced (4:3 included, so a launcher change back to 4:3 takes effect).
        if (ownPcsx2Aspect())
        {
            char text[32];
            setPcsx2AspectVariable(wide, aspect, text);
        }
        KM_INFO(Game, "aspect ratio " << aspect << (wide ? " (widescreen: camera, font and gauge widths adjusted)" : " (the PS2's 4:3)"));
    }

    float parseAspectSetting(const char *value)
    {
        return std::fmin(std::fmax(parseAspect(value), 1.0f), 4.0f);
    }

    void setWidescreenAspect(const char *value)
    {
        const float aspect = std::fmin(std::fmax(parseAspect(value), 1.0f), 4.0f);
        const bool wide = setValues(aspect);
        ps2xSetPatchFlag("widescreen", wide);
        setCameraAspect(aspect);
        hud::setAspect(wide, kNative / aspect);
        ps2_host_display::setAspect(aspect);
        if (ownPcsx2Aspect())
        {
            char text[32];
            setPcsx2AspectVariable(wide, aspect, text);
            GSPcsx2Backend::SetOption("aspect", wide ? text : "0"); // the DLL applies it at its next present
        }
        KM_INFO(Game, "aspect ratio " << aspect << " while playing" << (wide ? " (widescreen)" : " (the PS2's 4:3)"));
    }
}
