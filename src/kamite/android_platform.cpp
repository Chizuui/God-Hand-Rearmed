// Android platform glue (android_platform.h). Only in the Android build (src/CMakeLists.txt).
#include "kamite/android_platform.h"

#include <android/asset_manager.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <pthread.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <vector>

#include "raylib.h"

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
    }

    void prepare()
    {
        android_app *app = GetAndroidApp();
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

    bool needsUnpack(const std::string &installed, const std::string &packaged, const fs::path &resources)
    {
        // A stamp that differs (or none: an unpack cut short leaves none) or a folder someone deleted.
        return installed != packaged || !fs::is_directory(resources);
    }
}
