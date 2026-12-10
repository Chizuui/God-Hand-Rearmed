// Android platform glue (android_platform.h). Only in the Android build (src/CMakeLists.txt).
#include "kamite/android_platform.h"
#include "kamite/ini_file.h"
#include "kamite/mod_zip.h"
#include "kamite/settings_table.h"
#include "kamite/steam_deck.h"
#include "runtime/gs/gs_pcsx2_backend.h"

#include <android/asset_manager.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <pthread.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <thread>
#include <vector>

#include "raylib.h"
#include "runtime/ps2_time_control.h"

// raylib's (platforms/rcore_android.c); its header leaves it out.
extern "C" struct android_app *GetAndroidApp(void);

// Every thread gets GHR.exe's 16 MB stack (/STACK:16777216; the Linux build's pthread_setattr_default_np, which bionic
// lacks): guest code runs deep call chains on the runtime's threads, and bionic's default is about 1 MB. The link wraps
// pthread_create (-Wl,--wrap, src/CMakeLists.txt), so the runtime's many std::threads and raylib's glue thread, which
// main() itself runs on, are all covered without touching them. A thread given its own, larger stack keeps it.
extern "C" int __real_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
extern "C" int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *(*start)(void *), void *arg)
{
    constexpr size_t kStack = 16u << 20;
    size_t size = 0;
    void *base = nullptr;
    if (attr && ((pthread_attr_getstack(attr, &base, &size) == 0 && base) || (pthread_attr_getstacksize(attr, &size) == 0 && size >= kStack)))
        return __real_pthread_create(thread, attr, start, arg);
    pthread_attr_t own;
    if (attr)
        own = *attr; // bionic's pthread_attr_t is plain data
    else
        pthread_attr_init(&own);
    pthread_attr_setstacksize(&own, kStack);
    const int result = __real_pthread_create(thread, &own, start, arg);
    if (!attr)
        pthread_attr_destroy(&own);
    return result;
}

namespace kamite::android_platform
{
    namespace fs = std::filesystem;

    namespace
    {
        void log(const std::string &text) { __android_log_write(ANDROID_LOG_INFO, "GHR", text.c_str()); }

        std::string readAsset(AAssetManager *assets, const std::string &name, bool &found)
        {
            AAsset *asset = AAssetManager_open(assets, name.c_str(), AASSET_MODE_STREAMING);
            found = asset != nullptr;
            if (!asset)
                return {};
            std::string out(static_cast<size_t>(AAsset_getLength64(asset)), '\0');
            const int read = AAsset_read(asset, out.data(), out.size());
            AAsset_close(asset);
            if (read < 0 || static_cast<size_t>(read) != out.size())
                found = false;
            return out;
        }

        bool writeFile(const fs::path &path, const std::string &bytes)
        {
            std::error_code error;
            fs::create_directories(path.parent_path(), error);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            return static_cast<bool>(out);
        }

        // The APK's assets/resources/ (the desktop builds' resources/ folder, listed in assets/resources.list because
        // AAssetDir lists no subfolders) into <home>/resources, the stamp written last so a cut-short unpack is redone.
        void unpackResources(AAssetManager *assets, const fs::path &home)
        {
            bool found = false;
            const std::string packaged = readAsset(assets, "resources.stamp", found);
            if (!found)
            {
                log("the APK carries no resources.stamp: resources not unpacked");
                return;
            }
            const fs::path resources = home / "resources";
            const fs::path stampFile = resources / ".stamp";
            std::string installed;
            if (std::ifstream in{stampFile, std::ios::binary}; in)
                installed.assign(std::istreambuf_iterator<char>(in), {});
            if (!needsUnpack(installed, packaged, resources))
                return;
            const std::string list = readAsset(assets, "resources.list", found);
            std::istringstream lines(list);
            size_t count = 0;
            std::error_code error;
            fs::remove(stampFile, error);
            for (std::string line; std::getline(lines, line);)
            {
                if (line.empty())
                    continue;
                const std::string bytes = readAsset(assets, "resources/" + line, found);
                if (!found || !writeFile(resources / fs::path(line), bytes))
                {
                    log("could not unpack resources/" + line);
                    return; // no stamp: the next start tries again
                }
                ++count;
            }
            writeFile(stampFile, packaged);
            log("unpacked " + std::to_string(count) + " resource files into " + resources.string());
        }

        // raylib's own fopen on Android (utils.c android_fopen) reads APK assets and puts every other name under the
        // app's internal folder, absolute names included, so LoadImage / LoadWave / ExportImage on a path under the
        // play folder would fail. Its file callbacks take over every such load and save; here they are plain stdio.
        unsigned char *loadFileData(const char *name, int *size)
        {
            *size = 0;
            FILE *file = std::fopen(name, "rb");
            if (!file)
                return nullptr;
            std::fseek(file, 0, SEEK_END);
            const long length = std::ftell(file);
            std::fseek(file, 0, SEEK_SET);
            auto *data = static_cast<unsigned char *>(std::malloc(length > 0 ? static_cast<size_t>(length) : 1u)); // freed by raylib (RL_FREE)
            if (data && length > 0 && std::fread(data, 1, static_cast<size_t>(length), file) == static_cast<size_t>(length))
                *size = static_cast<int>(length);
            std::fclose(file);
            return data;
        }

        bool saveFileData(const char *name, void *data, int size)
        {
            FILE *file = std::fopen(name, "wb");
            if (!file)
                return false;
            const bool ok = std::fwrite(data, 1, static_cast<size_t>(size), file) == static_cast<size_t>(size);
            return std::fclose(file) == 0 && ok;
        }

        char *loadFileText(const char *name)
        {
            int size = 0;
            unsigned char *data = loadFileData(name, &size);
            if (!data)
                return nullptr;
            auto *text = static_cast<char *>(std::realloc(data, static_cast<size_t>(size) + 1u));
            if (!text)
            {
                std::free(data);
                return nullptr;
            }
            text[size] = '\0';
            return text;
        }

        bool saveFileText(const char *name, char *text) { return saveFileData(name, text, static_cast<int>(std::strlen(text))); }

        // Immersive fullscreen: the status bar and the navigation bar (or gesture handle) hidden; a swipe in from the
        // edge shows them for a moment. A view's calls belong to the UI thread, and the only native code that runs
        // there is the activity's callbacks (the APK has no Java), so it goes in each time the window gains focus,
        // which is when Android wants it set again anyway (after a dialog, a notification shade, coming back).
        void (*g_glueFocusChanged)(ANativeActivity *, int) = nullptr;

        void onWindowFocusChanged(ANativeActivity *activity, int focused)
        {
            if (g_glueFocusChanged)
                g_glueFocusChanged(activity, focused);
            ps2x::timecontrol::setBackground(!focused);
            if (!focused)
                return;
            JNIEnv *env = activity->env;
            constexpr jint kImmersive = 0x1000 /* IMMERSIVE_STICKY */ | 0x4 /* FULLSCREEN */ | 0x2 /* HIDE_NAVIGATION */ |
                                        0x400 /* LAYOUT_FULLSCREEN */ | 0x200 /* LAYOUT_HIDE_NAVIGATION */ | 0x100 /* LAYOUT_STABLE */;
            jclass activityClass = env->GetObjectClass(activity->clazz);
            jobject window = env->CallObjectMethod(activity->clazz, env->GetMethodID(activityClass, "getWindow", "()Landroid/view/Window;"));
            jclass windowClass = window ? env->GetObjectClass(window) : nullptr;
            jobject decor = windowClass ? env->CallObjectMethod(window, env->GetMethodID(windowClass, "getDecorView", "()Landroid/view/View;"))
                                        : nullptr;
            jclass viewClass = decor ? env->GetObjectClass(decor) : nullptr;
            if (viewClass)
                env->CallVoidMethod(decor, env->GetMethodID(viewClass, "setSystemUiVisibility", "(I)V"), kImmersive);
            if (env->ExceptionCheck())
            {
                env->ExceptionClear();
                log("immersive mode could not be set");
            }
            for (jobject ref : {static_cast<jobject>(activityClass), window, static_cast<jobject>(windowClass), decor,
                                static_cast<jobject>(viewClass)})
                if (ref)
                    env->DeleteLocalRef(ref);
        }
    }

    void prepare()
    {
        android_app *app = GetAndroidApp();
        // Before the window's first focus (it comes after the window is shown, well after main() starts).
        if (app && app->activity && !g_glueFocusChanged)
        {
            g_glueFocusChanged = app->activity->callbacks->onWindowFocusChanged;
            app->activity->callbacks->onWindowFocusChanged = onWindowFocusChanged;
        }
        const char *external = app && app->activity ? app->activity->externalDataPath : nullptr;
        const char *internal = app && app->activity ? app->activity->internalDataPath : nullptr;
        const fs::path home = external && *external ? fs::path(external) : fs::path(internal ? internal : ".");
        std::error_code error;
        fs::create_directories(home / "game", error); // where the disc image goes (main.cpp looks in <home>/game)
        setenv("KAMITE_HOME", home.c_str(), 1);
        log("play folder: " + home.string() + " (put the disc image in its game/ folder)");
        if (app && app->activity && app->activity->assetManager)
            unpackResources(app->activity->assetManager, home);
        SetLoadFileDataCallback(loadFileData);
        SetSaveFileDataCallback(saveFileData);
        SetLoadFileTextCallback(loadFileText);
        SetSaveFileTextCallback(saveFileText);
    }

    float screenAspect()
    {
        static float cached = -1.0f;
        if (cached >= 0.0f)
            return cached;
        cached = 0.0f;
        android_app *app = GetAndroidApp();
        if (!app || !app->activity || !app->activity->vm)
            return cached;
        // activity.getWindowManager().getDefaultDisplay().getRealMetrics(metrics), from this thread attached to the VM.
        JavaVM *vm = app->activity->vm;
        JNIEnv *env = nullptr;
        const bool attach = vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) == JNI_EDETACHED;
        if (attach && vm->AttachCurrentThread(&env, nullptr) != JNI_OK)
            return cached;
        const auto ok = [&] { return !env->ExceptionCheck(); };
        jobject activity = app->activity->clazz;
        jclass activityClass = env->GetObjectClass(activity);
        jobject manager = env->CallObjectMethod(activity, env->GetMethodID(activityClass, "getWindowManager", "()Landroid/view/WindowManager;"));
        jclass managerClass = ok() && manager ? env->GetObjectClass(manager) : nullptr;
        jobject display = managerClass ? env->CallObjectMethod(manager, env->GetMethodID(managerClass, "getDefaultDisplay", "()Landroid/view/Display;"))
                                       : nullptr;
        jclass displayClass = ok() && display ? env->GetObjectClass(display) : nullptr;
        jclass metricsClass = displayClass ? env->FindClass("android/util/DisplayMetrics") : nullptr;
        jobject metrics = ok() && metricsClass ? env->NewObject(metricsClass, env->GetMethodID(metricsClass, "<init>", "()V")) : nullptr;
        if (ok() && metrics)
        {
            env->CallVoidMethod(display, env->GetMethodID(displayClass, "getRealMetrics", "(Landroid/util/DisplayMetrics;)V"), metrics);
            if (ok())
            {
                const jint width = env->GetIntField(metrics, env->GetFieldID(metricsClass, "widthPixels", "I"));
                const jint height = env->GetIntField(metrics, env->GetFieldID(metricsClass, "heightPixels", "I"));
                if (ok() && width > 0 && height > 0)
                    cached = static_cast<float>(std::max(width, height)) / static_cast<float>(std::min(width, height));
            }
        }
        if (env->ExceptionCheck())
            env->ExceptionClear();
        for (jobject ref : {static_cast<jobject>(activityClass), manager, static_cast<jobject>(managerClass), display,
                            static_cast<jobject>(displayClass), static_cast<jobject>(metricsClass), metrics})
            if (ref)
                env->DeleteLocalRef(ref);
        if (attach)
            vm->DetachCurrentThread();
        log("screen aspect " + std::to_string(cached));
        return cached;
    }

    const char *graphicsPreset()
    {
        static const char *const preset = []
        {
            // The fastest core's top clock (cpufreq of every core: big.LITTLE phones differ per cluster; readable
            // without permissions) and the memory the kernel sees.
            int mhz = 0;
            for (int cpu = 0; cpu < 32; ++cpu)
            {
                long khz = 0;
                if (std::ifstream in("/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/cpufreq/cpuinfo_max_freq"); in >> khz)
                    mhz = std::max(mhz, static_cast<int>(khz / 1000));
            }
            const long pages = sysconf(_SC_PHYS_PAGES), pageSize = sysconf(_SC_PAGESIZE);
            const int mb = pages > 0 && pageSize > 0 ? static_cast<int>((static_cast<long long>(pages) * pageSize) >> 20) : 0;
            const char *picked = steam_deck::graphicsPresetFor(mhz, mb);
            log(std::string("graphics preset ") + picked + " (fastest core " + std::to_string(mhz) + " MHz, " +
                std::to_string(mb) + " MB)");
            return picked;
        }();
        return preset;
    }

    std::vector<std::string> prepareGpuDriver(const fs::path &iniPath)
    {
        std::vector<std::string> notes;
        android_app *app = GetAndroidApp();
        const char *internal = app && app->activity ? app->activity->internalDataPath : nullptr;
        if (!internal || !*internal)
            return notes;
        const fs::path root = fs::path(internal) / "gpu_driver";
        const fs::path marker = root / "starting"; // written before a start with the driver, removed after 300 frames
        std::error_code ec;
        const char *wanted = std::getenv("KAMITE_GPU_DRIVER");
        const bool on = wanted && *wanted == '1';
        if (fs::remove(marker, ec) && on)
        {
            IniFile ini;
            if (const settings::Setting *row = settings::find("GpuDriver"); row && ini.load(iniPath))
            {
                settings::write(ini, *row, "0");
                ini.save();
            }
            setenv("KAMITE_GPU_DRIVER", "0", 1);
            notes.push_back("the custom GPU driver did not get through the last start (a crash?): Custom GPU Driver turned off");
            return notes;
        }
        if (!on)
            return notes;

        const char *home = std::getenv("KAMITE_HOME");
        const fs::path drivers = fs::path(home && *home ? home : ".") / "drivers";
        fs::create_directories(drivers, ec);
        fs::path zip;
        fs::file_time_type newest{};
        for (const fs::directory_entry &entry : fs::directory_iterator(drivers, ec))
        {
            std::string extension = entry.path().extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return std::tolower(c); });
            const fs::file_time_type time = entry.last_write_time(ec);
            if (extension == ".zip" && entry.is_regular_file(ec) && (zip.empty() || time > newest))
                zip = entry.path(), newest = time;
        }
        if (zip.empty())
        {
            notes.push_back("Custom GPU Driver is on but " + drivers.string() + " holds no driver zip: the phone's own driver is used");
            return notes;
        }
        const std::string name = zip.filename().string();
        const fs::path dir = root / "driver";
        const std::string stamp = name + " " + std::to_string(fs::file_size(zip, ec)) + " " +
                                  std::to_string(static_cast<long long>(newest.time_since_epoch().count())); // libc++: __int128
        std::string unpacked;
        if (std::ifstream in(root / "unpacked"); in)
            std::getline(in, unpacked);
        if (unpacked != stamp || !fs::is_directory(dir, ec))
        {
            fs::remove(root / "unpacked", ec);
            fs::remove_all(dir, ec);
            std::string error;
            if (!mod_zip::unpackAll(zip, dir, error))
            {
                fs::remove_all(dir, ec);
                notes.push_back("GPU driver " + name + " could not be unpacked (" + error + "): the phone's own driver is used");
                return notes;
            }
            std::ofstream(root / "unpacked") << stamp;
        }
        std::ifstream meta(dir / "meta.json");
        const std::string library = mod_zip::driverLibrary(std::string(std::istreambuf_iterator<char>(meta), {}));
        if (library.empty() || !fs::is_regular_file(dir / library, ec))
        {
            notes.push_back("GPU driver " + name + ": its meta.json names no library in the zip (not a driver pack?): the "
                            "phone's own driver is used");
            return notes;
        }
        setenv("PS2X_VULKAN_DRIVER_DIR", (dir.string() + "/").c_str(), 1); // libadrenotools joins it to the name as is
        setenv("PS2X_VULKAN_DRIVER_LIB", library.c_str(), 1);
        std::ofstream(marker) << name;
        std::thread([marker]
                    {
                        while (GSPcsx2Backend::Presents() < 300u)
                            std::this_thread::sleep_for(std::chrono::seconds(1));
                        std::error_code ignored;
                        fs::remove(marker, ignored); })
            .detach();
        notes.push_back("GPU driver: " + name + " (" + library + "; the renderer's log says whether it took)");
        return notes;
    }

    bool needsUnpack(const std::string &installed, const std::string &packaged, const fs::path &resources)
    {
        // A stamp that differs (or none: an unpack cut short leaves none) or a folder someone deleted.
        return installed != packaged || !fs::is_directory(resources);
    }
}
