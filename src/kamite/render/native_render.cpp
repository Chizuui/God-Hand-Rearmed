#include "kamite/render/native_render.h"

#include "runtime/gs/gs_pcsx2_backend.h"
#include "runtime/ps2_vu1_hooks.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace kamite::render::native_render
{
    namespace
    {
        bool g_shadow = false;
#if !defined(KAMITE_RELEASE)
        std::string g_reportPath;
#endif
    }

    void begin()
    {
        const char *value = std::getenv("KAMITE_NATIVE_RENDER");
        const std::string mode = value ? value : "";
#if !defined(KAMITE_RELEASE)
        g_shadow = mode == "shadow";
#endif
        ps2x::vu1hooks::setNativeDrawTransport(g_shadow);
        if (!mode.empty())
            std::fprintf(stderr, "[native] render: %s (KAMITE_NATIVE_RENDER=%s)\n", g_shadow ? "shadow" : "off", mode.c_str());
    }

#if !defined(KAMITE_RELEASE)
    void report(const char *outputBase)
    {
        if (outputBase && *outputBase)
            g_reportPath = std::string(outputBase) + ".render.txt";
    }

    void end()
    {
        if (g_reportPath.empty() || !g_shadow)
            return;
        std::FILE *file = std::fopen(g_reportPath.c_str(), "w");
        if (!file)
            return;
        std::fprintf(file, "sent %llu, cut by the near-geometry filter %llu\n",
                     static_cast<unsigned long long>(ps2x::vu1hooks::nativeDrawsSent()),
                     static_cast<unsigned long long>(ps2x::vu1hooks::nativeDrawsCut()));
        char text[1024];
        if (gsPcsx2NativeReport(text, sizeof(text)) != 0u)
            std::fputs(text, file);
        else
            std::fputs("pcsx2gs: no native draw report\n", file);
        std::fclose(file);
    }
#endif
}
