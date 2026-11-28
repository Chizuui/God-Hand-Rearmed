#pragma once

#include <atomic>
#include <filesystem>
#include <string>
#include <thread>

// Mods the launcher fetches from their authors' own uploads (claude/uncensor-patch.md): GHR ships no game data, so a
// mod made of the game's art is downloaded from where its author put it, credited, and goes into mods/ as any mod
// does (new: on, at the bottom). Launcher only (platform::httpGet).
namespace kamite::mod_fetch
{
    struct Known
    {
        const char *key;         // GHR.ini [Mods] <key>=1 once fetched (deleting the folder then sticks)
        const char *folder;      // mods/<folder>
        const char *name, *author, *description; // its mod.ini
        const char *url;         // the author's own upload: a zip holding the .xdelta, or the .xdelta itself
    };
    // Gledson999's Uncensor Patch for God Hand (USA): the Japanese release's magazine art, the shop's Chihuahua Curry
    // label; its code changes are GHR's own (mods.h uncensorPatch). K, Nov 28: fetched once, on by default, credited.
    const Known &uncensorPatch();

    enum class State : int
    {
        Idle,
        Working,
        Done,   // in mods/<folder> (or a folder of that name was there already: left as it is)
        Failed, // nothing written; error says why
    };
    struct Fetch
    {
        std::atomic<int> state{static_cast<int>(State::Idle)};
        std::string error; // valid once Failed
        std::thread worker;
    };

    // Downloads `known` into modsDir on a thread: a zip (unpacked as Install from zip would: mod_zip.h) or a bare
    // .xdelta; then its mod.ini (name, author, description) written over whatever the zip had.
    void start(Fetch &fetch, const Known &known, const std::filesystem::path &modsDir);
}
