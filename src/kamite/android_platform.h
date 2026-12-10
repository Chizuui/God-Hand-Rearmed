#pragma once

// Android (libGHR.so in the APK, started by raylib's NativeActivity glue). Built only there (src/CMakeLists.txt).
#include <filesystem>
#include <string>

namespace kamite::android_platform
{
    // First thing in main(): the play folder is the app's external files folder
    // (/storage/emulated/0/Android/data/<package>/files: adb push reaches it, no permission needed) through KAMITE_HOME,
    // its game/ folder made for the disc image, the APK's resources unpacked into it when they changed, and raylib's
    // file loading pointed at the real file system.
    void prepare();

    // Whether the APK's resources must be unpacked again into `resources` (<play folder>/resources). `installed` is the
    // stamp the last complete unpack left ("" when there is none), `packaged` the one this APK carries
    // (tools/android/build_apk.py: a hash over every packaged file's path and bytes).
    bool needsUnpack(const std::string &installed, const std::string &packaged, const std::filesystem::path &resources);
}
