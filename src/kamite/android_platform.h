#pragma once

// Android (libGHR.so in the APK, started by SDLActivity at GHR_main). Built only there (src/CMakeLists.txt).
#include <filesystem>
#include <string>
#include <vector>

// main() of the desktop builds (src/main.cpp), under this name on Android: GHR_main runs it on a 16 MB thread.
int kamite_main(int argc, char *argv[]);

namespace kamite::android_platform
{
    // First thing in main(), before raylib makes SDL's window: the play folder is KAMITE_HOME as GHRActivity set it
    // (/storage/emulated/0/GodHand with All files access: SetupActivity) or else the app's external files folder
    // (/storage/emulated/0/Android/data/<package>/files: adb push reaches it, no permission needed),
    // its game/ folder made for the disc image, the APK's resources unpacked into it when they changed; SDL's window
    // hints set, and the sound muted while the window is out of focus.
    void prepare();

    // Whether the APK's resources must be unpacked again into `resources` (<play folder>/resources). `installed` is the
    // stamp the last complete unpack left ("" when there is none), `packaged` the one this APK carries
    // (tools/android/build_apk.py: a hash over every packaged file's path and bytes).
    bool needsUnpack(const std::string &installed, const std::string &packaged, const std::filesystem::path &resources);

    // The display's shape, long side over short (its real size: the system bars hidden by immersive mode included);
    // 0 when it could not be read. Any thread; read once.
    float screenAspect();

    // This phone's Graphics Preset (steam_deck::graphicsPresetFor over its CPU cores' top clock and its memory). Any
    // thread; read once.
    const char *graphicsPreset();

    // GRAPHICS > Custom GPU Driver ([Video] GpuDriver: KAMITE_GPU_DRIVER), before the renderer starts: the newest driver
    // pack in <play folder>/drivers/*.zip unpacked into the app's private folder (the only place the system loads a
    // library from) and named to the renderer (PS2X_VULKAN_DRIVER_DIR / _LIB: VKLoader.cpp). A start that showed fewer
    // than 300 frames with it (a driver that crashes) turns the setting off at the next one. What it did, for the log.
    std::vector<std::string> prepareGpuDriver(const std::filesystem::path &iniPath);

    // GRAPHICS > SELECT DRIVER FILE: the system's file picker for a driver zip (GHRActivity.pickGpuDriver), copied into
    // <play folder>/drivers (the newest there is the one used), then a dialog that offers to restart into it. Returns at
    // once; any thread.
    void pickGpuDriver();

    // The driver zip the next start uses, its name without .zip cut short for the row; "" for none. Game thread.
    std::string gpuDriverName();
    // A web address in the system's browser (OPTIONS > CREDITS). Returns at once; the game goes to the background.
    void openUrl(const char *url);

    // A start that cannot go on (no USA disc image, or one that fails the check): the desktop's launcher says why, but
    // Android has none, and the app closing by itself looked like a crash to testers (Dec 11 2026). A system dialog
    // with `text`, before the window exists; returns once the player dismisses it.
    void showStartError(const std::string &text);

    // Android Dynamic Performance Framework (ADPF, API 31+): registers GameThread, VUThread, and GSThread in an
    // APerformanceHintSession and reports per-vblank work durations so big.LITTLE governors boost clocks instead of
    // downclocking during heavy scenes. Loaded dynamically from libandroid.so; opt-out via KAMITE_ADPF=0.
    void installPerformanceHints();
}
