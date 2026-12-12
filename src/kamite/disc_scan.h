#pragma once

// Background file I/O only. This reader never holds PS2CdImage's lock, changes the disc or applies mods.
#include "kamite/crc32.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace kamite
{
    struct DiscScan
    {
        uint64_t size = 0;
        uint64_t bytesRead = 0;
        std::optional<uint32_t> crc;
        bool cached = false;
    };

    // Full prefetch warms the OS cache on every boot. Otherwise read only a new or changed .iso, in small bursts
    // with a gap for the game's synchronous reads. The CRC always covers the entire file, never just a prefix.
    inline DiscScan scanDiscImage(const std::filesystem::path &image, const std::filesystem::path &cacheDir, bool fullPrefetch)
    {
        namespace fs = std::filesystem;
        DiscScan scan;
        std::string extension = image.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const bool iso = extension == ".iso"; // a .chd's own bytes say nothing about the disc's
        if (!iso && !fullPrefetch)
            return scan;

        std::error_code error;
        scan.size = fs::file_size(image, error);
        if (error)
            return {};
        const auto modified = fs::last_write_time(image, error);
        const bool check = iso && !error;
        const auto stamp = static_cast<long long>(modified.time_since_epoch().count());
        const fs::path stampPath = cacheDir / "disc_check.txt";
        if (check)
        {
            std::ifstream in(stampPath);
            uint64_t oldSize = 0;
            long long oldStamp = 0;
            std::string hex;
            if (in >> oldSize >> oldStamp >> hex && oldSize == scan.size && oldStamp == stamp && hex.size() == 8)
            {
                uint32_t crc = 0;
                const auto parsed = std::from_chars(hex.data(), hex.data() + hex.size(), crc, 16);
                if (parsed.ec == std::errc{} && parsed.ptr == hex.data() + hex.size())
                {
                    scan.crc = crc;
                    scan.cached = true;
                }
            }
        }
        const bool compute = check && !scan.cached;
        if (!compute && !fullPrefetch)
            return scan;

        std::ifstream file(image, std::ios::binary);
        if (!file)
            return scan;
        // On phones, at most 512 KiB per burst and at least 4 ms between bursts (~125 MiB/s upper bound).
        std::vector<uint8_t> chunk(fullPrefetch ? 8u << 20 : 512u << 10);
        uint32_t crc = 0;
        while (file && scan.bytesRead < scan.size)
        {
            const auto count = std::min<uint64_t>(chunk.size(), scan.size - scan.bytesRead);
            file.read(reinterpret_cast<char *>(chunk.data()), static_cast<std::streamsize>(count));
            const auto got = static_cast<size_t>(file.gcount());
            if (compute)
                crc = crc32(crc, chunk.data(), got);
            scan.bytesRead += got;
            if (!fullPrefetch && file && scan.bytesRead < scan.size)
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        if (compute)
        {
            // A short read, or an image replaced while scanning, must not leave a valid-looking stamp.
            if (!file || scan.bytesRead != scan.size || fs::file_size(image, error) != scan.size || error ||
                fs::last_write_time(image, error) != modified || error)
                return scan;
            scan.crc = crc;
            if (std::ofstream out(stampPath, std::ios::trunc); out)
            {
                char hex[16];
                std::snprintf(hex, sizeof(hex), "%08x", crc);
                out << scan.size << ' ' << stamp << ' ' << hex << '\n';
            }
        }
        return scan;
    }
}
