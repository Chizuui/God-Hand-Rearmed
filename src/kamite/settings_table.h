#pragma once

// Every player setting, once: the launcher's Options tabs and the in-game OPTIONS screen are both drawn from this list
// (K, Nov 13: "one settings table"), so their names, order, categories and descriptions can't drift apart. Data only:
// the launcher (launcher.cpp) draws it with ImGui, the game (options_screen.cpp) with its overlay and applies the live
// ones. GHR.ini stays the one store; `fallback` is each setting's shipped default (GHR.ini in the repo).

#include <cstddef>
#include <cstdint>
#include <string>

namespace kamite
{
    class IniFile;
}

namespace kamite::settings
{
    enum class Tab : uint8_t
    {
        Controls,
        Display,
        Graphics, // K, Nov 15 (claude/graphics-options.md)
        Interface,
        Gameplay,
        Sound,
        Mods,  // launcher only
        Debug, // runtime & thread placement debug settings
    };
    inline constexpr Tab kTabs[] = {Tab::Controls, Tab::Display,  Tab::Graphics, Tab::Interface,
                                    Tab::Gameplay, Tab::Sound,    Tab::Mods,     Tab::Debug};
    const char *tabName(Tab tab); // "Controls"...

    enum class Kind : uint8_t
    {
        Toggle, // 0 / 1
        Choice, // one of `choices` (by value)
        Slider, // one of `values` (a number; the volumes)
        Custom, // drawn by hand (the launcher's Display Mode, Character, texture packs)
    };

    struct Choice
    {
        const char *value; // in GHR.ini
        const char *label; // the launcher's
        const char *game;  // the in-game screen's (caps, short); a number for a slider-like choice
        bool planned = false; // listed as coming (the launcher's "(planned)"), never picked: left out in game
    };

    struct Setting
    {
        const char *id = "";          // unique (GHR.ini's key where there is one)
        Tab tab = Tab::Gameplay;
        const char *category = "";    // the heading it sits under (upper case in game)
        const char *name = "";        // the launcher's name (upper case in game)
        const char *description = ""; // shared: the launcher's help, the in-game help line
        const char *note = nullptr;   // the launcher's "NOTE:" line
        const char *gameNote = nullptr; // in game only, after the description ("Applies in the next room.")
        const char *section = "";
        const char *key = "";
        const char *fallback = "";    // the shipped default
        Kind kind = Kind::Toggle;
        const Choice *choices = nullptr;
        int choiceCount = 0;
        const int *values = nullptr; // a Slider's stops
        int valueCount = 0;
        const char *unit = "";       // after a number ("%", degrees)
        const char *parent = nullptr;      // a sub-option of this id: listed while it is on (a Toggle) or set to
        const char *parentValue = nullptr; // this value (a Choice)
        bool live = false;       // on the in-game screen, applied at once
        bool greyed = false;     // the launcher shows it greyed (not hidden) while its parent is off
        bool wideOnly = false;   // greyed in the launcher / left out in game at 4:3
        bool gameSlider = false; // a Choice of numbers: a slider in game (its choices' values are the stops)
        bool applyOnLeave = false; // in game: saved at once, applied when the cursor leaves the row (a renderer rebuild)
        bool gameList = false;     // in game: < value > even with 3 or fewer choices (words too long for a row of three)
        // In game only while this device is the one in use (K, Nov 16: one Control Style that follows the device):
        // kPad / kKeyboard; -1 = always. The launcher lists both.
        int8_t device = -1;
        const char *gameName = nullptr; // the in-game name when it differs from the launcher's
        // Listed only while a Modern control style is picked (the free camera's own settings; K, Nov 21): in the launcher
        // either device's, in game the device in use's (modernStyle).
        bool freeCamera = false;
        // In game only: the launcher draws it elsewhere (Replacement Textures: the Mods tab's Texture Packs row).
        bool gameOnly = false;
        // Drawn nowhere: a GHR.ini key that other rows read and write ([Game] ControlStyle / HoldMode, under Control
        // Style and Switching; K, Nov 26). Still restored, applied and counted by the presets by its id.
        bool hidden = false;
    };
    inline constexpr int8_t kPad = 0, kKeyboard = 1;

    extern const Setting kSettings[];
    extern const size_t kSettingCount;

    const Setting *find(const char *id);
    // The stored value (the fallback when unset). [Sound] MusicVolume falls back to 0 for an old MuteMusic=1.
    std::string value(const IniFile &ini, const Setting &setting);
    bool on(const IniFile &ini, const Setting &setting); // a Toggle's value
    // Whether a sub-option's parent lets it show (and a freeCamera row: either device on Modern).
    bool parentAllows(const IniFile &ini, const Setting &setting);
    // A sub-option's parentValue against its parent's value: one value, or several split by '|' ("modern|tiger").
    bool parentValueIs(const std::string &value, const char *parentValue);
    // Whether the device's Control Style has the free camera: Modern Rambler or Strafing Tiger (kPad: ControlStyle
    // modern / hold; kKeyboard: KbmControlStyle modern / tiger; -1: either).
    bool modernStyle(const IniFile &ini, int8_t device);
    int choiceIndex(const Setting &setting, const std::string &value); // -1: none of them
    // Camera & FOV ([Video] CameraPreset): the preset four camera values match ("custom" for none), and a pick written
    // (a preset's four values; Custom starts from Action's).
    const char *cameraPresetId(float fov, float fight, float zoomOut, float tilt);
    void writeCameraPreset(IniFile &ini, const std::string &id);
    // Display Mode ([Video] StartFullscreen / StartMaximized): "fullscreen", "maximized" or "window", and a pick written.
    void writeDisplayMode(IniFile &ini, const std::string &mode);
    // A pick written as the launcher and the game write it: Camera & FOV and Display Mode their several keys, the
    // controller's Control Style and Switching [Game] ControlStyle / HoldMode / PadStrafingTiger, a planned choice
    // nothing; else its key.
    void write(IniFile &ini, const Setting &setting, const std::string &value);
}
