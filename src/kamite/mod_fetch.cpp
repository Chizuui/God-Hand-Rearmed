// Mods fetched from their authors' own uploads (see mod_fetch.h).
#include "kamite/mod_fetch.h"
#include "kamite/launcher_platform.h"
#include "kamite/mod_list.h"
#include "kamite/mod_zip.h"

#include <cstring>
#include <fstream>
#include <vector>

namespace fs = std::filesystem;

namespace kamite::mod_fetch
{
    const Known &uncensorPatch()
    {
        // K, Nov 28: Gledson999 gave this link to his own upload; GHR credits him and hosts none of it.
        static const Known known{
            "UncensorPatch",
            "Uncensor Patch",
            "Uncensor Patch",
            "Gledson999",
            "Gledson999's uncensor patch, fetched from his romhacking.net upload: the magazines' Japanese art and Chihuahua "
            "Curry in the shop (Puppy Pizza's label). With it on, Dead Pan is on the roulette from the start.",
            "https://www.romhacking.net/download/hacks/8942/3fb529090abe83008fb3c758469ee704be164b967799797df1865c13a2b6a776",
        };
        return known;
    }

    namespace
    {
        bool writeFile(const fs::path &file, const std::vector<uint8_t> &bytes)
        {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            return out && out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size())) && out.flush();
        }

        // Where the download goes: false + error, nothing left behind.
        bool place(const Known &k, const fs::path &modsDir, const std::vector<uint8_t> &bytes, std::string &error)
        {
            std::error_code ec;
            const fs::path dir = modsDir / mod_list::fromUtf8(k.folder);
            fs::create_directories(modsDir, ec);
            if (bytes.size() >= 4 && std::memcmp(bytes.data(), "PK\x03\x04", 4) == 0)
            {
                // Unpacked as Install from zip does, from a zip named after the folder (its mod is named after the zip).
                const fs::path temp = modsDir / ".fetching";
                fs::remove_all(temp, ec);
                fs::create_directories(temp, ec);
                const fs::path zip = temp / mod_list::fromUtf8(std::string(k.folder) + ".zip");
                bool ok = writeFile(zip, bytes);
                if (!ok)
                    error = "couldn't be saved in the mods folder";
                if (ok)
                {
                    mod_zip::Plan plan = mod_zip::inspect(zip, modsDir);
                    if (!plan.error.empty())
                        ok = false, error = "the download " + plan.error;
                    else if (plan.mods.size() != 1)
                        ok = false, error = "the download holds " + std::to_string(plan.mods.size()) + " mods, not one";
                    else
                    {
                        plan.mods[0].folder = k.folder;
                        ok = mod_zip::install(plan, modsDir, error);
                    }
                }
                fs::remove_all(temp, ec);
                return ok;
            }
            if (bytes.size() >= 4 && bytes[0] == 0xD6 && bytes[1] == 0xC3 && bytes[2] == 0xC4)
            {
                if (!fs::create_directory(dir, ec) || ec)
                    return error = "couldn't make its folder in mods", false;
                if (!writeFile(dir / mod_list::fromUtf8(std::string(k.folder) + ".xdelta"), bytes))
                {
                    fs::remove_all(dir, ec);
                    return error = "couldn't be saved in the mods folder", false;
                }
                return true;
            }
            return error = "the download is neither a zip nor an .xdelta (the page may have changed)", false;
        }
    }

    void start(Fetch &fetch, const Known &known, const fs::path &modsDir)
    {
        if (fetch.worker.joinable())
            fetch.worker.join();
        fetch.error.clear();
        fetch.state.store(static_cast<int>(State::Working));
        fetch.worker = std::thread([&fetch, &known, modsDir] {
            std::error_code ec;
            const fs::path dir = modsDir / mod_list::fromUtf8(known.folder);
            if (fs::exists(dir, ec))
            {
                fetch.state.store(static_cast<int>(State::Done));
                return;
            }
            std::vector<uint8_t> bytes;
            std::string error;
            if (!launcher::platform::httpGet(known.url, bytes, 64u << 20) || bytes.empty())
                error = "it couldn't be downloaded (offline, or the upload isn't there anymore)";
            else if (place(known, modsDir, bytes, error))
            {
                std::ofstream ini(dir / "mod.ini", std::ios::binary | std::ios::trunc);
                ini << "[Mod]\r\nName=" << known.name << "\r\nAuthor=" << known.author << "\r\nDescription=" << known.description
                    << "\r\n# Fetched by the launcher from " << known.url << "\r\n";
                if (!ini.flush())
                    error = "its mod.ini couldn't be written";
            }
            if (error.empty())
                fetch.state.store(static_cast<int>(State::Done));
            else
            {
                fetch.error = error;
                fetch.state.store(static_cast<int>(State::Failed));
            }
        });
    }
}
