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
        std::string g_reportBase; // <case>.<rate>: build 1d's PNGs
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
        {
            g_reportBase = outputBase;
            g_reportPath = g_reportBase + ".render.txt";
            // The live grill's picture digest (rung5-map.md "Live grilled" Q5 (c)): every frame's output hashed in a
            // replay that sends native draws, written as <case>.<rate>.pic.bin (end())
            if (g_shadow && GSPcsx2Backend::Requested())
                GSPcsx2Backend::SetOption("native_picture", "1");
        }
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
        std::string text(size_t(1) << 20, '\0'); // the census can be long
        if (const uint32_t n = gsPcsx2NativeReport(text.data(), static_cast<uint32_t>(text.size())); n != 0u)
            std::fwrite(text.data(), 1, n < text.size() ? n : text.size() - 1u, file);
        else
            std::fputs("pcsx2gs: no native draw report\n", file);
        // build 1d: the first native draws that differ from the GS's, as <case>.<rate>.render.<k>.{gs,native,diff}.png
        if (const uint32_t pngs = gsPcsx2NativeEvidence(g_reportBase.c_str()); pngs != 0u)
            std::fprintf(file, "evidence PNGs: %u (%s.render.<k>.gs / native / diff.png)\n", pngs, g_reportBase.c_str());
        std::fprintf(file, "picture digest: %u frames (%s.pic.bin)\n", gsPcsx2NativePictures(g_reportBase.c_str()),
                     g_reportBase.c_str());
        std::fclose(file);
    }
#endif
}
