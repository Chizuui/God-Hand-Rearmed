package io.github.god_hand_rearmed.ghr;

import org.libsdl.app.SDLActivity;

// The APK's only activity: SDL3's (libSDL3.so and SDL's own Java, packed by tools/android/build_apk.py) owns the window,
// its comings and goings, the touch screen, the keys and the controllers. The game is libGHR.so, entered at GHR_main
// (src/kamite/android_platform.cpp) on SDL's thread.
public class GHRActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "GHR"};
    }

    @Override
    protected String getMainFunction() {
        return "GHR_main";
    }
}
