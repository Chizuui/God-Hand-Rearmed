#pragma once

// Rung 5, the native renderer (claude/native-next.md item 5, claude/rung5-map.md in the tech deck). Build 1: the native
// VU1 programs' draws travel to pcsx2gs beside their packets (runtime/ps2_native_draw.h); the GS still draws everything.
// KAMITE_NATIVE_RENDER (hidden, GHR.ini [Runtime]): unset = the checked classes live (none yet); shadow = every native
// draw sent beside its packet to be compared (dev builds; ignored in releases); 0 = none.
namespace kamite::render::native_render
{
    // native.cpp installFromEnvironment, every build: reads KAMITE_NATIVE_RENDER.
    void begin();
#if !defined(KAMITE_RELEASE)
    // Dev replays: <outputBase>.render.txt is written at exit (end()).
    void report(const char *outputBase);
    void end();
#else
    inline void report(const char *) {}
    inline void end() {}
#endif
}
