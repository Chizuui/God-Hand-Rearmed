// Android platform glue (android_platform.h). Only in the Android build (src/CMakeLists.txt).
#include "kamite/android_platform.h"
#include "kamite/ini_file.h"
#include "kamite/mod_zip.h"
#include "kamite/settings_table.h"
#include "kamite/steam_deck.h"
#include "runtime/gs/gs_pcsx2_backend.h"
#include "runtime/ps2_pnach.h"

#include <SDL3/SDL.h>
#include <android/log.h>
#include <dirent.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <sys/syscall.h>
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

#include "runtime/ps2_time_control.h"

// Every thread gets GHR.exe's 16 MB stack (/STACK:16777216; the Linux build's pthread_setattr_default_np, which bionic
// lacks): guest code runs deep call chains on the runtime's threads, and bionic's default is about 1 MB. The link wraps
// pthread_create (-Wl,--wrap, src/CMakeLists.txt), so the runtime's many std::threads and the thread GHR_main runs
// main() on are all covered without touching them. A thread given its own, larger stack keeps it.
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

// SDLActivity's entry (GHRActivity.getMainFunction, tools/android/java), on SDL's SDLThread. Java made that thread, so
// its stack is ART's 1 MB and out of the wrap's reach: main() runs on a thread of this library's instead, with the
// 16 MB every other thread has. SDL takes the thread that starts its video (raylib's InitWindow, inside main) as its
// main thread, so the window, its events and its comings and goings all belong to that one.
// The profile runtime's writer: only an instrumented build (KAMITE_PGO=generate, CMakeLists.txt) has it.
extern "C" int __llvm_profile_write_file(void) __attribute__((weak));
extern "C" void __llvm_profile_set_filename(const char *) __attribute__((weak));
extern "C" void __llvm_profile_reset_counters(void) __attribute__((weak));

extern "C" __attribute__((visibility("default"))) int GHR_main(int argc, char *argv[])
{
    int result = 0;
    std::thread([&] { result = kamite_main(argc, argv); }).join();
    return result;
}

namespace kamite::android_platform
{
    namespace fs = std::filesystem;

    namespace
    {
        void log(const std::string &text) { __android_log_write(ANDROID_LOG_INFO, "GHR", text.c_str()); }

        // On Android SDL reads a relative name from the app's internal folder or, missing there, the APK's assets.
        std::string readAsset(const std::string &name, bool &found)
        {
            size_t size = 0;
            void *data = SDL_LoadFile(name.c_str(), &size);
            found = data != nullptr;
            if (!data)
                return {};
            std::string out(static_cast<const char *>(data), size);
            SDL_free(data);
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
        void unpackResources(const fs::path &home)
        {
            bool found = false;
            const std::string packaged = readAsset("resources.stamp", found);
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
            const std::string list = readAsset("resources.list", found);
            std::istringstream lines(list);
            size_t count = 0;
            std::error_code error;
            fs::remove(stampFile, error);
            for (std::string line; std::getline(lines, line);)
            {
                if (line.empty())
                    continue;
                const std::string bytes = readAsset("resources/" + line, found);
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

        fs::path driversFolder()
        {
            const char *home = std::getenv("KAMITE_HOME");
            return fs::path(home && *home ? home : ".") / "drivers";
        }

        // The driver zip a start uses: the newest in <play folder>/drivers (GHRActivity's picker copies the one picked
        // there, which makes it the newest). Empty when there is none.
        fs::path newestDriverZip(fs::file_time_type &newest)
        {
            std::error_code ec;
            fs::path zip;
            for (const fs::directory_entry &entry : fs::directory_iterator(driversFolder(), ec))
            {
                std::string extension = entry.path().extension().string();
                std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return std::tolower(c); });
                const fs::file_time_type time = entry.last_write_time(ec);
                if (extension == ".zip" && entry.is_regular_file(ec) && (zip.empty() || time > newest))
                    zip = entry.path(), newest = time;
            }
            return zip;
        }

        // The window's focus, on Android's UI thread as SDL hears of it: the sound stops at once when the app goes out
        // of sight (Home, the recent apps), not seconds later when the game's threads stall on the stopped drawing.
        bool onFocusEvent(void *, SDL_Event *event)
        {
            if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST || event->type == SDL_EVENT_WINDOW_FOCUS_GAINED)
                ps2x::timecontrol::setBackground(event->type == SDL_EVENT_WINDOW_FOCUS_LOST);
            return true;
        }
    }

    void prepare()
    {
        // Before raylib makes SDL's window (InitWindow), which reads both: landscape either way round, as the manifest
        // says (SDL would otherwise let a resizable window turn upright), and Back kept from closing the activity, as
        // under NativeActivity, where raylib took it.
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
        SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
        // SDL keeps a watch added before SDL_Init (it only makes the list's lock then).
        SDL_AddEventWatch(onFocusEvent, nullptr);
        // GHRActivity names the play folder (/sdcard/GodHand with All files access); else the app's external folder.
        const char *named = std::getenv("KAMITE_HOME");
        const char *external = SDL_GetAndroidExternalStoragePath();
        const char *internal = SDL_GetAndroidInternalStoragePath();
        const fs::path home = named && *named         ? fs::path(named)
                              : external && *external ? fs::path(external)
                                                      : fs::path(internal ? internal : ".");
        std::error_code error;
        fs::create_directories(home / "game", error); // where the disc image goes (main.cpp looks in <home>/game)
        setenv("KAMITE_HOME", home.c_str(), 1);
        log("play folder: " + home.string() + " (put the disc image in its game/ folder)");
        unpackResources(home);
        // An instrumented build: Android ends an app without exit(), so the counts so far are written every 10 s into
        // one <play folder>/pgo/ghr<build's signature>_0.profraw that every session adds to (LLVM's online merge, %m;
        // the runtime copies the name). The counters are reset after each write, so a write adds only the counts since
        // the last one (a few counted between the two calls are lost). One file per build, its size fixed (~200 MB):
        // a file per session filled testers' phones (Dec 11).
        if (__llvm_profile_write_file && __llvm_profile_set_filename && __llvm_profile_reset_counters)
        {
            fs::create_directories(home / "pgo", error);
            const fs::path profile = home / "pgo" / "ghr%m.profraw";
            __llvm_profile_set_filename(profile.c_str());
            std::thread([] {
                for (;;)
                {
                    std::this_thread::sleep_for(std::chrono::seconds(10));
                    if (__llvm_profile_write_file() == 0)
                        __llvm_profile_reset_counters();
                }
            }).detach();
            log("instrumented build: profile counts go to " + profile.string());
        }
    }

    float screenAspect()
    {
        static float cached = -1.0f;
        if (cached >= 0.0f)
            return cached;
        cached = 0.0f;
        // activity.getWindowManager().getDefaultDisplay().getRealMetrics(metrics). SDL attaches this thread to the VM
        // if it is not yet (and lets it go when the thread ends).
        auto *env = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity()); // a local reference
        if (!env || !activity)
            return cached;
        const auto ok = [&] { return !env->ExceptionCheck(); };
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
        for (jobject ref : {activity, static_cast<jobject>(activityClass), manager, static_cast<jobject>(managerClass), display,
                            static_cast<jobject>(displayClass), static_cast<jobject>(metricsClass), metrics})
            if (ref)
                env->DeleteLocalRef(ref);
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
        const char *internal = SDL_GetAndroidInternalStoragePath();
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

        const fs::path drivers = driversFolder();
        fs::create_directories(drivers, ec);
        fs::file_time_type newest{};
        const fs::path zip = newestDriverZip(newest);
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

    void pickGpuDriver()
    {
        auto *env = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity()); // a local reference
        if (!env || !activity)
            return;
        jclass activityClass = env->GetObjectClass(activity);
        if (jmethodID pick = env->GetMethodID(activityClass, "pickGpuDriver", "()V"))
            env->CallVoidMethod(activity, pick);
        if (env->ExceptionCheck())
            env->ExceptionClear();
        env->DeleteLocalRef(activityClass);
        env->DeleteLocalRef(activity);
    }

    std::string gpuDriverName()
    {
        // The page is built every frame: the folder is read once a second at most (a pick shows within that).
        static std::string name;
        static std::chrono::steady_clock::time_point readAt{};
        const auto now = std::chrono::steady_clock::now();
        if (readAt != std::chrono::steady_clock::time_point{} && now - readAt < std::chrono::seconds(1))
            return name;
        readAt = now;
        fs::file_time_type newest{};
        name = newestDriverZip(newest).stem().string();
        if (name.size() > 18)
            name = name.substr(0, 16) + "..";
        return name;
    }

    bool needsUnpack(const std::string &installed, const std::string &packaged, const fs::path &resources)
    {
        // A stamp that differs (or none: an unpack cut short leaves none) or a folder someone deleted.
        return installed != packaged || !fs::is_directory(resources);
    }

    void openUrl(const char *url)
    {
        if (!SDL_OpenURL(url))
            std::fprintf(stderr, "[android] could not open %s: %s\n", url, SDL_GetError());
    }

    void showStartError(const std::string &text)
    {
        if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "God Hand: Rearmed", text.c_str(), nullptr))
            std::fprintf(stderr, "[android] could not show the start error: %s\n", SDL_GetError());
    }

    namespace
    {
        struct APerformanceHintManager;
        struct APerformanceHintSession;

        using FnGetManager = APerformanceHintManager *(*)();
        using FnCreateSession = APerformanceHintSession *(*)(APerformanceHintManager *, const int32_t *, size_t, int64_t);
        using FnReportActual = int (*)(APerformanceHintSession *, int64_t);
        using FnSetThreads = int (*)(APerformanceHintSession *, const int32_t *, size_t);
        using FnCloseSession = void (*)(APerformanceHintSession *);

        struct AdpfState
        {
            bool tried = false;
            bool available = false;
            FnGetManager getManager = nullptr;
            FnCreateSession createSession = nullptr;
            FnReportActual reportActual = nullptr;
            FnSetThreads setThreads = nullptr;
            FnCloseSession closeSession = nullptr;
            APerformanceHintManager *manager = nullptr;
            APerformanceHintSession *session = nullptr;
            std::vector<int32_t> tids;
            std::chrono::steady_clock::time_point lastTick{};
            uint32_t ticks = 0u;
        };
        AdpfState g_adpf;

        constexpr int64_t kAdpfTargetNs = 16666667LL; // 60 Hz vblank target

        std::vector<int32_t> collectHotThreadIds()
        {
            std::vector<int32_t> out;
            const int32_t selfTid = static_cast<int32_t>(syscall(SYS_gettid));
            if (selfTid > 0)
                out.push_back(selfTid);
            DIR *dir = opendir("/proc/self/task");
            if (!dir)
                return out;
            while (const dirent *entry = readdir(dir))
            {
                const int32_t tid = static_cast<int32_t>(std::atoi(entry->d_name));
                if (tid <= 0)
                    continue;
                std::string comm;
                if (std::ifstream in("/proc/self/task/" + std::string(entry->d_name) + "/comm"); in)
                    std::getline(in, comm);
                if (comm == "GameThread" || comm == "VUThread" || comm == "GSThread")
                {
                    if (std::find(out.begin(), out.end(), tid) == out.end())
                        out.push_back(tid);
                }
            }
            closedir(dir);
            std::sort(out.begin(), out.end());
            return out;
        }

        void adpfVblankTick()
        {
            const auto now = std::chrono::steady_clock::now();
            if (!g_adpf.tried)
            {
                g_adpf.tried = true;
                if (const char *v = std::getenv("KAMITE_ADPF"); v && *v == '0')
                {
                    log("adpf: disabled (KAMITE_ADPF=0)");
                    return;
                }
                void *lib = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
                if (lib)
                {
                    g_adpf.getManager = reinterpret_cast<FnGetManager>(dlsym(lib, "APerformanceHint_getManager"));
                    g_adpf.createSession = reinterpret_cast<FnCreateSession>(dlsym(lib, "APerformanceHint_createSession"));
                    g_adpf.reportActual = reinterpret_cast<FnReportActual>(dlsym(lib, "APerformanceHint_reportActualWorkDuration"));
                    g_adpf.setThreads = reinterpret_cast<FnSetThreads>(dlsym(lib, "APerformanceHint_setThreads"));
                    g_adpf.closeSession = reinterpret_cast<FnCloseSession>(dlsym(lib, "APerformanceHint_closeSession"));
                }
                if (g_adpf.getManager && g_adpf.createSession && g_adpf.reportActual && g_adpf.closeSession)
                    g_adpf.manager = g_adpf.getManager();
                g_adpf.available = g_adpf.manager != nullptr;
                if (!g_adpf.available)
                {
                    log("adpf: APerformanceHintManager unavailable on this device");
                    return;
                }
                g_adpf.lastTick = now;
            }
            if (!g_adpf.available)
                return;

            // Refresh thread list every 60 frames until all 3 hot threads (EE, VU, GS) are bound, then every 600 frames.
            const uint32_t refreshPeriod = g_adpf.tids.size() < 3u ? 60u : 600u;
            if (!g_adpf.session || (g_adpf.ticks % refreshPeriod) == 0u)
            {
                std::vector<int32_t> found = collectHotThreadIds();
                if (!found.empty() && found != g_adpf.tids)
                {
                    if (g_adpf.session && g_adpf.setThreads)
                    {
                        if (g_adpf.setThreads(g_adpf.session, found.data(), found.size()) == 0)
                        {
                            g_adpf.tids = std::move(found);
                            log("adpf: updated session (" + std::to_string(g_adpf.tids.size()) + " threads, target 16.67 ms)");
                        }
                    }
                    else
                    {
                        if (g_adpf.session)
                        {
                            g_adpf.closeSession(g_adpf.session);
                            g_adpf.session = nullptr;
                        }
                        g_adpf.session = g_adpf.createSession(g_adpf.manager, found.data(), found.size(), kAdpfTargetNs);
                        if (g_adpf.session)
                        {
                            g_adpf.tids = std::move(found);
                            log("adpf: session active (" + std::to_string(g_adpf.tids.size()) + " threads, target 16.67 ms)");
                        }
                        else
                        {
                            // Power HAL rejected PowerHintSession (e.g. MediaTek MT6768): disable permanently so we
                            // never repeat /proc scans or Binder IPC on subsequent vblanks.
                            g_adpf.available = false;
                            log("adpf: PowerHintSession unsupported by device Power HAL; disabled");
                            return;
                        }
                    }
                }
            }
            ++g_adpf.ticks;

            if (g_adpf.session && g_adpf.lastTick != std::chrono::steady_clock::time_point{})
            {
                const int64_t dtNs = std::chrono::duration_cast<std::chrono::nanoseconds>(now - g_adpf.lastTick).count();
                // Skip huge gaps from backgrounding/pausing so the governor is not fed bogus durations.
                if (dtNs >= 1000000LL && dtNs <= 200000000LL)
                    g_adpf.reportActual(g_adpf.session, std::min<int64_t>(dtNs, 100000000LL));
            }
            g_adpf.lastTick = now;
        }
    }

    void installPerformanceHints()
    {
        ps2x::pnach::addFrameHook(&adpfVblankTick);
    }
}
