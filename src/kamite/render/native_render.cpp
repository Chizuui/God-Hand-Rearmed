#include "kamite/render/native_render.h"

#include "runtime/gs/gs_pcsx2_backend.h"
#include "runtime/ps2_vu1_hooks.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace kamite::render::native_render
{
    namespace
    {
        bool g_shadow = false; // the diff (dev builds)
        bool g_live = false;   // the checked classes drawn natively (rung5-map.md "Live grilled" Q10)
#if !defined(KAMITE_RELEASE)
        std::string g_reportPath;
        std::string g_reportBase; // <case>.<rate>: build 1d's PNGs
#endif
    }

    void begin(bool devReplay)
    {
        // KAMITE_NATIVE_RENDER (the live grill's Q10): live or unset = live everywhere (K, Dec 5: play too, from the
        // characters milestone on); shadow = the diff (dev builds); 0 = GS-only. pcsx2gs draws natively only on Vulkan:
        // with Direct3D 11 (PS2X_PCSX2_API=dx11) the GS draws everything and no records are made.
        const char *value = std::getenv("KAMITE_NATIVE_RENDER");
        const std::string mode = value ? value : "";
        const char *api = std::getenv("PS2X_PCSX2_API");
        const bool dx11 = api && std::string(api) == "dx11";
        g_live = (mode == "live" || mode.empty()) && !dx11;
#if !defined(KAMITE_RELEASE)
        g_shadow = mode == "shadow";
#endif
        ps2x::vu1hooks::setNativeDrawTransport(g_shadow || g_live);
        if ((g_shadow || g_live) && GSPcsx2Backend::Requested())
            GSPcsx2Backend::SetOption("native_render", g_shadow ? "shadow" : "live");
        // Step 6a (rung5-map.md "6a map"): the record path (live records applied from the record, their packets dropped)
        // in dev replays until K's clean run, or in play with KAMITE_NATIVE_RENDER=live (remove this gate once it passes)
        // Step 6b: the side packets go alone (the GS side applies each record itself), behind the same gate
        if (g_live && (devReplay || mode == "live") && GSPcsx2Backend::Requested())
        {
            GSPcsx2Backend::SetOption("native_record_path", "1");
            ps2x::vu1hooks::setNativeDrawOmit(true);
        }
        if (!mode.empty() || g_live)
            std::fprintf(stderr, "[native] render: %s (KAMITE_NATIVE_RENDER=%s)\n",
                         g_shadow ? "shadow" : g_live ? "live" : "off", mode.empty() ? "unset" : mode.c_str());
#if !defined(KAMITE_RELEASE)
        // B's check (rung5-map.md "B grill" round 2, Q6; a GHR.ini [Runtime] line): the GS parses every live record's
        // packet as without B, B's take is built beside it and compared byte for byte (render.txt "B check")
        const char *check = std::getenv("KAMITE_NATIVE_VERTEX_CHECK");
        if (g_live && check && *check == '1' && GSPcsx2Backend::Requested())
        {
            GSPcsx2Backend::SetOption("native_vertex_check", "1");
            std::fprintf(stderr, "[native] vertex check: on (KAMITE_NATIVE_VERTEX_CHECK=1)\n"); // not "render:": gs_busy.py reads that word as the mode
        }
        // Step 6's check (rung5-map.md "6a map"; a GHR.ini [Runtime] line): each live record's dropped packet decoded as
        // the GS's loop decodes it and compared with the one rebuilt from the record, and the taken records' region in
        // the GS's buffers poisoned so a reader that skips materialising shows (render.txt "step 6")
        const char *packetCheck = std::getenv("KAMITE_NATIVE_PACKET_CHECK");
        if (g_live && packetCheck && *packetCheck == '1' && GSPcsx2Backend::Requested())
        {
            GSPcsx2Backend::SetOption("native_packet_check", "1");
            std::fprintf(stderr, "[native] packet check: on (KAMITE_NATIVE_PACKET_CHECK=1)\n");
        }
        // The characters' depth-only pass (rung5-map.md "Characters C2"; a GHR.ini [Runtime] line to bisect a picture):
        // KAMITE_NATIVE_NO_RT=0 hands every live draw with no colour target back to the GS
        const char *noRt = std::getenv("KAMITE_NATIVE_NO_RT");
        if (g_live && noRt && *noRt == '0' && GSPcsx2Backend::Requested())
        {
            GSPcsx2Backend::SetOption("native_no_rt", "0");
            std::fprintf(stderr, "[native] no colour target: to the GS (KAMITE_NATIVE_NO_RT=0)\n");
        }
#endif
    }

#if !defined(KAMITE_RELEASE)
    void report(const char *outputBase)
    {
        if (outputBase && *outputBase)
        {
            g_reportBase = outputBase;
            g_reportPath = g_reportBase + ".render.txt";
            // The live grill's picture digest (rung5-map.md "Live grilled" Q5 (c)): every frame's output hashed in a
            // replay, written as <case>.<rate>.pic.bin (end()); GS-only replays too (K, Dec 4: =0 is batching's picture
            // reference and its GS-thread baseline, paying the same digest)
            if (GSPcsx2Backend::Requested())
            {
                GSPcsx2Backend::SetOption("native_picture", "1");
                // live's per-draw dev checks: dev replays only (K, Dec 4); play never pays them. KAMITE_NATIVE_CHECKS=0:
                // off in a replay too, so a speed run measures play's code (Replay-Cases-AB.cmd)
                const char *checks = std::getenv("KAMITE_NATIVE_CHECKS");
                const bool checks_off = checks && *checks == '0';
                GSPcsx2Backend::SetOption("native_checks", g_live && !checks_off ? "1" : "0");
                // The picture dump (rung5-map.md "The picture dump"; Replay-Picture-Dump.cmd): KAMITE_PIC_DUMP names a
                // list file of "<case file>.<rate>: frames" lines; this replay's frames are saved as
                // <case>.<rate>.pic.<frame>.png
                const char *list = std::getenv("KAMITE_PIC_DUMP");
                std::FILE *file = list && *list ? std::fopen(list, "r") : nullptr;
                if (file)
                {
                    const std::string name = g_reportBase.substr(g_reportBase.find_last_of("/\\") + 1);
                    const auto lower = [](std::string s)
                    {
                        for (char &c : s)
                            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        return s;
                    };
                    char line[4096];
                    while (std::fgets(line, sizeof(line), file))
                    {
                        line[std::strcspn(line, "\r\n")] = '\0';
                        const char *colon = std::strchr(line, ':');
                        if (line[0] == '#' || !colon || lower(std::string(line, static_cast<size_t>(colon - line))) != lower(name))
                            continue;
                        GSPcsx2Backend::SetOption("native_picture_dump", colon + 1);
                        std::fprintf(stderr, "[native] picture dump: %s:%s\n", name.c_str(), colon + 1);
                        break;
                    }
                    std::fclose(file);
                }
            }
        }
    }

    void end()
    {
        if (g_reportPath.empty())
            return;
        std::FILE *file = std::fopen(g_reportPath.c_str(), "w");
        if (!file)
            return;
        using namespace ps2x::vu1hooks;
        std::fprintf(file, "sent %llu (scenery %llu, characters %llu, specular %llu, clip %llu), cut by the near-geometry filter %llu "
                           "(scenery %llu, characters %llu, specular %llu, clip %llu)\n",
                     static_cast<unsigned long long>(nativeDrawsSent()), static_cast<unsigned long long>(nativeDrawsSentBy(kNativeDrawScenery)),
                     static_cast<unsigned long long>(nativeDrawsSentBy(kNativeDrawCharacter)),
                     static_cast<unsigned long long>(nativeDrawsSentBy(kNativeDrawCharacterSpecular)),
                     static_cast<unsigned long long>(nativeDrawsSentBy(kNativeDrawClipScenery)),
                     static_cast<unsigned long long>(nativeDrawsCut()), static_cast<unsigned long long>(nativeDrawsCutBy(kNativeDrawScenery)),
                     static_cast<unsigned long long>(nativeDrawsCutBy(kNativeDrawCharacter)),
                     static_cast<unsigned long long>(nativeDrawsCutBy(kNativeDrawCharacterSpecular)),
                     static_cast<unsigned long long>(nativeDrawsCutBy(kNativeDrawClipScenery)));
        std::fprintf(file, "packets omitted (step 6b: the record alone) %llu\n", static_cast<unsigned long long>(nativeDrawsOmitted()));
        std::string text(size_t(1) << 20, '\0'); // the census can be long
        if (const uint32_t n = gsPcsx2NativeReport(text.data(), static_cast<uint32_t>(text.size())); n != 0u)
        {
            std::fwrite(text.data(), 1, n < text.size() ? n : text.size() - 1u, file);
            // the GS thread's CPU in the log too: an AB run's second replay rewrites render.txt (tools/perf/ab.py)
            const size_t at = text.find("GS thread CPU: ");
            if (at != std::string::npos)
                std::fprintf(stderr, "[native] %.*s\n", static_cast<int>(text.find('\n', at) - at), text.c_str() + at);
        }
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
