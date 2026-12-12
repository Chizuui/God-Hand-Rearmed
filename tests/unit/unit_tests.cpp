// GHR's unit tests: the pure logic of the operating-system layer (paths, the Steam Deck, update downloads and the
// tar.gz, Steam's shortcut list). One plain program, no framework: each CHECK prints the failures, the exit code is
// the number of them. Needs neither the game code nor a display. Run: ctest (or the ghr_unit_tests program itself).
#include "kamite/crc32.h"
#include "kamite/disc_scan.h"
#include "kamite/mod_zip.h"
#include "kamite/paths.h"
#include "kamite/portal_file_chooser.h"
#include "kamite/steam_deck.h"
#include "kamite/steam_shortcuts.h"
#include "kamite/update_archive.h"
#include "ipu/ps2_ipu_idct.h"
#include "ps2_host_input.h"
#include "ps2_touch_pad.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "fixtures.inc"

namespace fs = std::filesystem;
namespace archive = kamite::launcher::update::archive;
namespace vdf = kamite::launcher::steam::vdf;

namespace
{
    int g_failures = 0;
    int g_checks = 0;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        ++g_checks;                                                                                                    \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            ++g_failures;                                                                                              \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                  \
        }                                                                                                              \
    } while (0)

#define CHECK_EQ(a, b)                                                                                                 \
    do                                                                                                                 \
    {                                                                                                                  \
        ++g_checks;                                                                                                    \
        const auto &va_ = (a);                                                                                         \
        const auto &vb_ = (b);                                                                                         \
        if (!(va_ == vb_))                                                                                             \
        {                                                                                                              \
            ++g_failures;                                                                                              \
            std::ostringstream text_;                                                                                  \
            text_ << va_ << " != " << vb_;                                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s (%s)\n", __FILE__, __LINE__, #a, #b, text_.str().c_str());      \
        }                                                                                                              \
    } while (0)

    // A fresh, empty folder under the system's temporary folder, removed when the test ends.
    struct TempDir
    {
        fs::path path;
        TempDir()
        {
            static int counter = 0;
            const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
            path = fs::temp_directory_path() / ("ghr_unit_" + std::to_string(stamp) + "_" + std::to_string(counter++));
            fs::remove_all(path);
            fs::create_directories(path);
        }
        ~TempDir()
        {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
    };

    void writeText(const fs::path &path, const std::string &text)
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }

    std::vector<uint8_t> bytes(const unsigned char *data, size_t size) { return std::vector<uint8_t>(data, data + size); }

    // ---- paths ------------------------------------------------------------------------------------------------------
    void testPaths()
    {
        TempDir tmp;
        const fs::path program = tmp.path / "program";
        fs::create_directories(program);
        std::string note;

        CHECK(kamite::paths::resolveHome(nullptr, program, tmp.path, note) == program);
        CHECK(note.empty());
        CHECK(kamite::paths::resolveHome("", program, tmp.path, note) == program);

        const fs::path absolute = tmp.path / "data" / "GodHandRearmed";
        CHECK(kamite::paths::resolveHome(absolute.string().c_str(), program, tmp.path, note) == absolute);
        CHECK(fs::is_directory(absolute));
        CHECK(note.empty());

        // A trailing slash is dropped, so <home>/GHR.ini reads cleanly.
        const std::string slashed = (tmp.path / "slashed").string() + "/";
        CHECK(kamite::paths::resolveHome(slashed.c_str(), program, tmp.path, note) == tmp.path / "slashed");

        // Relative: against the given current folder.
        CHECK(kamite::paths::resolveHome("rel/home", program, tmp.path, note) == tmp.path / "rel" / "home");
        CHECK(fs::is_directory(tmp.path / "rel" / "home"));

        // Not creatable (a file is in the way): the program folder, and a note for the log.
        writeText(tmp.path / "blocker", "a file");
        const fs::path blocked = tmp.path / "blocker" / "home";
        CHECK(kamite::paths::resolveHome(blocked.string().c_str(), program, tmp.path, note) == program);
        CHECK(!note.empty());

        // The real ones: the test program's own folder (/proc/self/exe), resources/ under it.
        CHECK(!kamite::paths::programDir().empty());
        CHECK(fs::is_directory(kamite::paths::programDir()));
        CHECK(kamite::paths::resources() == kamite::paths::programDir() / "resources");
        const char *home = std::getenv("KAMITE_HOME");
        if (home == nullptr || *home == '\0')
            CHECK(kamite::paths::home() == kamite::paths::programDir());
    }

    void testDiscSearchFolders()
    {
        TempDir tmp;
        const fs::path home = tmp.path / "home" / "deck", media = tmp.path / "run" / "media";
        fs::create_directories(home / "Games");
        fs::create_directories(media / "deck" / "SDCARD");
        fs::create_directories(media / "deck" / "ANOTHER");
        fs::create_directories(media / "mmcblk0p1");
        writeText(media / "not-a-folder", "x");
        std::vector<fs::path> got = kamite::paths::discSearchFolders(home.string().c_str(), "deck", media);
        // ~/Downloads does not exist: left out. <media>/deck itself is not a drive.
        std::vector<fs::path> want = {home / "Games", media / "deck" / "ANOTHER", media / "deck" / "SDCARD", media / "mmcblk0p1"};
        CHECK(got == want);
        CHECK(kamite::paths::discSearchFolders(nullptr, nullptr, tmp.path / "missing").empty());
        // Without a user name the user's folder under the media root reads as one more drive.
        got = kamite::paths::discSearchFolders(nullptr, nullptr, media);
        CHECK_EQ(got.size(), size_t{2});
    }

    // ---- the Steam Deck ---------------------------------------------------------------------------------------------
    void writeDmi(const fs::path &root, const std::string &vendor, const std::string &product)
    {
        const fs::path dmi = root / "sys" / "devices" / "virtual" / "dmi" / "id";
        writeText(dmi / "board_vendor", vendor);
        writeText(dmi / "product_name", product);
    }

    void testSteamDeck()
    {
        TempDir empty;
        CHECK(kamite::steam_deck::detect("1", empty.path));
        CHECK(!kamite::steam_deck::detect("0", empty.path));
        CHECK(!kamite::steam_deck::detect(nullptr, empty.path));
        CHECK(!kamite::steam_deck::detect("", empty.path));

        TempDir lcd, oled, other, notValve;
        writeDmi(lcd.path, "Valve\n", "Jupiter\n");
        writeDmi(oled.path, "Valve\n", "Galileo\n");
        writeDmi(other.path, "Valve\n", "Steam Machine\n");
        writeDmi(notValve.path, "LENOVO\n", "Jupiter\n");
        CHECK(kamite::steam_deck::detect(nullptr, lcd.path));
        CHECK(kamite::steam_deck::detect(nullptr, oled.path));
        CHECK(!kamite::steam_deck::detect(nullptr, other.path));
        CHECK(!kamite::steam_deck::detect(nullptr, notValve.path));

        const std::string ini = "[Game]\nAspectRatio=keep\n# StartFullscreen=0 in a comment\n[Video]\r\n"
                                "AspectRatio=16:9\r\nStartMaximized=1\r\n  StartFullscreen = 0\r\nWindowSize=auto\r\n"
                                "[Run]\nStartFullscreen=0";
        const std::string want = "[Game]\nAspectRatio=keep\n# StartFullscreen=0 in a comment\n[Video]\r\n"
                                 "AspectRatio=auto\r\nStartMaximized=0\r\n  StartFullscreen =1\r\nWindowSize=auto\r\n"
                                 "[Run]\nStartFullscreen=0";
        CHECK_EQ(kamite::steam_deck::withDeckDefaults(ini), want);

        // The shipped GHR.ini still has the four keys in [Video] (a rename would make the Deck defaults silently do
        // nothing).
        std::ifstream file(fs::path(KAMITE_SOURCE_DIR) / "GHR.ini", std::ios::binary);
        const std::string shipped((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        CHECK(!shipped.empty());
        const std::string deck = kamite::steam_deck::withDeckDefaults(shipped);
        CHECK(deck.find("\nAspectRatio=auto") != std::string::npos);
        CHECK(deck.find("\nStartFullscreen=1") != std::string::npos);
        CHECK(deck.find("\nStartMaximized=0") != std::string::npos);
        CHECK(deck.find("\nInternalResolution=2") != std::string::npos);
        CHECK_EQ(deck.size(), shipped.size() - std::string("16:9").size() + std::string("auto").size());

        // The Android build's starting values (main.cpp loadSettings) name keys the shipped file has.
        static constexpr kamite::steam_deck::VideoValue phone[] = {{"aspectratio", "auto"}};
        const std::string android = kamite::steam_deck::withVideoValues(shipped, phone);
        CHECK(android.find("\nAspectRatio=auto") != std::string::npos);
        // Its Graphics Preset (the rest of its starting values): the Redmi 13C Low, mid-range Medium, flagships High;
        // little memory or nothing read Low.
        CHECK_EQ(std::string(kamite::steam_deck::graphicsPresetFor(2000, 7856)), std::string("low"));
        CHECK_EQ(std::string(kamite::steam_deck::graphicsPresetFor(2400, 8000)), std::string("medium"));
        CHECK_EQ(std::string(kamite::steam_deck::graphicsPresetFor(3200, 12000)), std::string("high"));
        CHECK_EQ(std::string(kamite::steam_deck::graphicsPresetFor(3200, 3000)), std::string("low"));
        CHECK_EQ(std::string(kamite::steam_deck::graphicsPresetFor(0, 0)), std::string("low"));
    }

    // ---- update downloads -------------------------------------------------------------------------------------------
    // The file chooser portal's pure pieces (portal_file_chooser.h): the request path it answers on, the chosen file's
    // path from its URI, the parent window. The D-Bus side: tests/unit/portal_bus.py against a fake portal.
    void testPortalFileChooser()
    {
        namespace portal = kamite::launcher::portal;
        CHECK_EQ(portal::requestPath(":1.42", "ghr7_1"), std::string("/org/freedesktop/portal/desktop/request/1_42/ghr7_1"));
        CHECK_EQ(portal::requestPath(":1.2.3", "t"), std::string("/org/freedesktop/portal/desktop/request/1_2_3/t"));

        fs::path out;
        CHECK(portal::pathFromUri("file:///home/deck/Games/God%20Hand.iso", out));
        CHECK_EQ(out.string(), std::string("/home/deck/Games/God Hand.iso"));
        CHECK(portal::pathFromUri("file://localhost/srv/a.iso", out));
        CHECK_EQ(out.string(), std::string("/srv/a.iso"));
        // The document portal's path, as a Flatpak gets it.
        CHECK(portal::pathFromUri("file:///run/user/1000/doc/3f2a1b9c/God%20Hand%20%28USA%29.iso", out));
        CHECK_EQ(out.string(), std::string("/run/user/1000/doc/3f2a1b9c/God Hand (USA).iso"));
#if !defined(_WIN32) // a narrow fs::path is the ANSI code page on Windows; the portal is Linux's
        // UTF-8, escaped byte by byte; either case of hex digit.
        CHECK(portal::pathFromUri("file:///m%C3%BCsic/%e2%9c%93.zip", out));
        CHECK_EQ(out.string(), std::string("/m\xc3\xbcsic/\xe2\x9c\x93.zip"));
#endif
        out = "/unchanged";
        CHECK(!portal::pathFromUri("https://example.com/a.iso", out));
        CHECK(!portal::pathFromUri("file://otherhost/a.iso", out)); // another machine's file
        CHECK(!portal::pathFromUri("file:", out));
        CHECK(!portal::pathFromUri("file://", out));
        CHECK(!portal::pathFromUri("file:///a%2", out)); // an escape cut short
        CHECK(!portal::pathFromUri("file:///a%", out));
        CHECK(!portal::pathFromUri("file:///a%zz", out));
        CHECK(!portal::pathFromUri("file:///a%00b", out)); // a NUL would cut the path short
        CHECK(!portal::pathFromUri("file:///a.iso?x=1", out));
        CHECK(!portal::pathFromUri("FILE:///a.iso", out)); // the portal writes the scheme lowercase
        CHECK_EQ(out.string(), std::string("/unchanged")); // a refused URI leaves the path alone

        CHECK_EQ(portal::x11Parent(0x1a00004), std::string("x11:1a00004"));
        CHECK_EQ(portal::x11Parent(0), std::string());
    }

    void testPickAsset()
    {
        using archive::Package;
        const std::vector<std::string> all = {"GHR-v0.7.0-Linux-x64.AppImage.zsync", "GHR-v0.7.0-Linux-x64.tar.gz",
                                              "GHR-v0.7.0-Linux-x64.AppImage", "GHR-v0.7.0.zip", "SHA256SUMS.txt"};
        CHECK_EQ(archive::pickAsset(all, Package::WindowsZip), 3);
        CHECK_EQ(archive::pickAsset(all, Package::LinuxFolder), 1);
        CHECK_EQ(archive::pickAsset(all, Package::LinuxAppImage), 2);
        // Case does not matter.
        CHECK_EQ(archive::pickAsset({"ghr-V0.7.0-LINUX-X64.TAR.GZ"}, Package::LinuxFolder), 0);
        CHECK_EQ(archive::pickAsset({"GHR-V0.7.0.ZIP"}, Package::WindowsZip), 0);
        // Windows never takes a Linux download, whatever it is packed in.
        const std::vector<std::string> linuxOnly = {"GHR-v0.7.0-Linux-x64.tar.gz", "GHR-v0.7.0-Linux-x64.AppImage",
                                                    "GHR-v0.7.0-Linux-x64.zip", "GHR-v0.7.0-Linux-x64.AppImage.zip"};
        CHECK_EQ(archive::pickAsset(linuxOnly, Package::WindowsZip), -1);
        // Linux never takes the Windows zip; each Linux form only its own.
        CHECK_EQ(archive::pickAsset({"GHR-v0.7.0.zip"}, Package::LinuxFolder), -1);
        CHECK_EQ(archive::pickAsset({"GHR-v0.7.0.zip"}, Package::LinuxAppImage), -1);
        CHECK_EQ(archive::pickAsset({"GHR-v0.7.0-Linux-x64.AppImage"}, Package::LinuxFolder), -1);
        CHECK_EQ(archive::pickAsset({"GHR-v0.7.0-Linux-x64.tar.gz"}, Package::LinuxAppImage), -1);
        CHECK_EQ(archive::pickAsset({"GHR-v0.7.0-Linux-arm64.tar.gz", "GHR-v0.7.0-Linux-arm64.AppImage"}, Package::LinuxFolder), -1);
        CHECK_EQ(archive::pickAsset({}, Package::WindowsZip), -1);
        // The tester zips stay a zip (Windows' rule as it was).
        CHECK_EQ(archive::pickAsset({"GHR-tester-1a2b3c4-1795100000.zip"}, Package::WindowsZip), 0);
        // A Flatpak sees only the .flatpak (it is offered, never installed by GHR); no other form takes it.
        const std::vector<std::string> withFlatpak = {"GHR-v0.7.0-Linux-x64.tar.gz", "GHR-v0.7.0-Linux-x64.AppImage",
                                                      "GHR-v0.7.0-Linux-x64.flatpak", "GHR-v0.7.0.zip"};
        CHECK_EQ(archive::pickAsset(withFlatpak, Package::LinuxFlatpak), 2);
        CHECK_EQ(archive::pickAsset(all, Package::LinuxFlatpak), -1);
        CHECK_EQ(archive::pickAsset({"GHR-v0.7.0-Linux-x64.flatpak"}, Package::LinuxFolder), -1);
        CHECK_EQ(archive::pickAsset({"GHR-v0.7.0-Linux-x64.flatpak"}, Package::LinuxAppImage), -1);
        CHECK_EQ(archive::pickAsset({"GHR-v0.7.0-Linux-x64.flatpak"}, Package::WindowsZip), -1);
        // Which form is running: a sandbox running GHR from /app first, then the AppImage's variable.
        CHECK(archive::linuxPackage(nullptr, false, "/home/a/God Hand Rearmed/GHR") == Package::LinuxFolder);
        CHECK(archive::linuxPackage("", false, "/home/a/GHR") == Package::LinuxFolder);
        CHECK(archive::linuxPackage("/home/a/GHR.AppImage", false, "/tmp/.mount_GHRx/usr/lib/ghr/GHR") == Package::LinuxAppImage);
        CHECK(archive::linuxPackage(nullptr, true, "/app/lib/ghr/GHR") == Package::LinuxFlatpak);
        // An $APPIMAGE passed down from whatever started the Flatpak does not make it one.
        CHECK(archive::linuxPackage("/home/a/Other.AppImage", true, "/app/lib/ghr/GHR") == Package::LinuxFlatpak);
        // A tar.gz folder that Steam's Flatpak starts is in a sandbox, but not under /app: it still updates itself.
        CHECK(archive::linuxPackage(nullptr, true, "/home/a/Games/God Hand Rearmed/GHR") == Package::LinuxFolder);
        CHECK(archive::linuxPackage("/home/a/GHR.AppImage", true, "/tmp/.mount_GHRx/usr/lib/ghr/GHR") == Package::LinuxAppImage);
        // /app outside a sandbox is just a folder.
        CHECK(archive::linuxPackage(nullptr, false, "/app/lib/ghr/GHR") == Package::LinuxFolder);
        CHECK(archive::linuxPackage(nullptr, true, "/application/GHR") == Package::LinuxFolder);
#if defined(_WIN32)
        CHECK(archive::current() == Package::WindowsZip);
#else
        const char *appImage = std::getenv("APPIMAGE");
        if (!std::filesystem::exists("/.flatpak-info"))
            CHECK(archive::current() == (appImage && *appImage ? Package::LinuxAppImage : Package::LinuxFolder));
#endif
    }

    const archive::TarEntry *entry(const std::vector<archive::TarEntry> &entries, const std::string &name)
    {
        for (const archive::TarEntry &e : entries)
            if (e.name == name)
                return &e;
        return nullptr;
    }

    std::string contents(const std::vector<uint8_t> &tar, const archive::TarEntry *e)
    {
        return e ? std::string(reinterpret_cast<const char *>(tar.data()) + e->data, e->size) : std::string("(missing)");
    }

    void checkGoodArchive(const unsigned char *data, size_t size, const char *label)
    {
        std::fprintf(stderr, "  archive %s\n", label);
        std::vector<uint8_t> tar;
        std::string error;
        CHECK(archive::gunzip(bytes(data, size), tar, 64u << 20, error));
        CHECK(error.empty());
        CHECK_EQ(tar.size() % 512, size_t{0});
        std::vector<archive::TarEntry> entries;
        size_t skipped = 99;
        CHECK(archive::readTar(tar, entries, skipped, error));
        CHECK_EQ(skipped, size_t{1}); // the symbolic link
        CHECK(entry(entries, "libfake.so.0") == nullptr);
        // The top folder ("God Hand Rearmed/") is stripped; nothing keeps it.
        for (const archive::TarEntry &e : entries)
            CHECK(e.name.rfind("God Hand Rearmed", 0) != 0);
        const archive::TarEntry *ghr = entry(entries, "GHR");
        CHECK(ghr && ghr->executable && !ghr->folder);
        CHECK_EQ(contents(tar, ghr), std::string("\x7f" "ELF fake program\n"));
        const archive::TarEntry *ini = entry(entries, "GHR.ini");
        CHECK(ini && !ini->executable);
        CHECK_EQ(contents(tar, ini), std::string("[Video]\nAspectRatio=16:9\n"));
        CHECK_EQ(contents(tar, entry(entries, "resources/readme.txt")), std::string("hello from the resources\n"));
        CHECK_EQ(contents(tar, entry(entries, "memcards/mc0/save.bin")), std::string("must never be written by an update\n"));
        std::string longName = "resources/";
        for (int i = 0; i < 22; ++i)
            longName += "deep/";
        longName += "file.txt";
        CHECK_EQ(contents(tar, entry(entries, longName)), std::string("long name\n"));
        const archive::TarEntry *folder = entry(entries, "resources");
        CHECK(folder && folder->folder && folder->size == 0);
    }

    void testDiscScan()
    {
        TempDir tmp;
        const auto image = tmp.path / "sample.ISO";
        const auto stamp = tmp.path / "disc_check.txt";
        // More than one Android burst, with a partial final chunk. The CRC is for the whole image.
        std::string data((512u << 10) + 17u, 'a');
        data.back() = 'z';
        writeText(image, data);
        const auto crc = [&] { return kamite::crc32(0, reinterpret_cast<const uint8_t *>(data.data()), data.size()); };
        auto scan = kamite::scanDiscImage(image, tmp.path, false);
        CHECK(!scan.cached && scan.crc == crc());
        CHECK_EQ(scan.bytesRead, data.size());
        CHECK(fs::exists(stamp));

        // Cached on Android: no image I/O. The saved CRC is still available to warn about a bad dump.
        scan = kamite::scanDiscImage(image, tmp.path, false);
        CHECK(scan.cached && scan.crc == crc());
        CHECK_EQ(scan.bytesRead, 0u);
        scan = kamite::scanDiscImage(image, tmp.path, true); // desktop / explicit prefetch
        CHECK(scan.cached && scan.crc == crc());
        CHECK_EQ(scan.bytesRead, data.size());

        // Invalidate by timestamp alone, then by size alone.
        const auto modified = fs::last_write_time(image) - std::chrono::seconds(10);
        data.back() = 'b';
        writeText(image, data);
        fs::last_write_time(image, modified);
        scan = kamite::scanDiscImage(image, tmp.path, false);
        CHECK(!scan.cached && scan.crc == crc());
        data.push_back('c');
        writeText(image, data);
        fs::last_write_time(image, modified);
        scan = kamite::scanDiscImage(image, tmp.path, false);
        CHECK(!scan.cached && scan.crc == crc());
        fs::resize_file(stamp, fs::file_size(stamp) - 4); // interrupted stamp write
        scan = kamite::scanDiscImage(image, tmp.path, false);
        CHECK(!scan.cached && scan.crc == crc());

        const auto chd = tmp.path / "compressed.chd";
        writeText(chd, "compressed data");
        scan = kamite::scanDiscImage(chd, tmp.path, false);
        CHECK(!scan.crc && scan.bytesRead == 0u);
        scan = kamite::scanDiscImage(chd, tmp.path, true);
        CHECK(!scan.crc && scan.bytesRead == fs::file_size(chd));
        CHECK(!kamite::scanDiscImage(tmp.path / "missing.iso", tmp.path, false).crc);
        CHECK(kamite::scanDiscImage(image, tmp.path, false).cached);
    }

    void testTarGz()
    {
        CHECK_EQ(archive::crc32(reinterpret_cast<const uint8_t *>("123456789"), 9), 0xCBF43926u);
        // Carried over chunks, as the disc prefetch computes the image's CRC (game_disc.cpp).
        const auto *digits = reinterpret_cast<const uint8_t *>("123456789");
        CHECK_EQ(kamite::crc32(kamite::crc32(0, digits, 4), digits + 4, 5), 0xCBF43926u);
        checkGoodArchive(kGnuTarGz, sizeof(kGnuTarGz), "GNU tar --format=gnu");
        checkGoodArchive(kPaxTarGz, sizeof(kPaxTarGz), "GNU tar --format=pax");

        std::vector<uint8_t> tar;
        std::vector<archive::TarEntry> entries;
        size_t skipped = 0;
        std::string error;

        // Damaged downloads: a flipped byte in the deflate data, a cut-off file, a wrong trailer, not gzip at all.
        std::vector<uint8_t> flipped = bytes(kGnuTarGz, sizeof(kGnuTarGz));
        flipped[flipped.size() / 2] ^= 0x55u;
        CHECK(!archive::gunzip(flipped, tar, 64u << 20, error));
        CHECK(!error.empty());
        std::vector<uint8_t> cut = bytes(kGnuTarGz, sizeof(kGnuTarGz) / 2);
        CHECK(!archive::gunzip(cut, tar, 64u << 20, error));
        std::vector<uint8_t> badSize = bytes(kGnuTarGz, sizeof(kGnuTarGz));
        badSize[badSize.size() - 4] ^= 0x01u;
        CHECK(!archive::gunzip(badSize, tar, 64u << 20, error));
        std::vector<uint8_t> badCrc = bytes(kGnuTarGz, sizeof(kGnuTarGz));
        badCrc[badCrc.size() - 8] ^= 0x01u;
        CHECK(!archive::gunzip(badCrc, tar, 64u << 20, error));
        CHECK(error.find("checksum") != std::string::npos);
        CHECK(!archive::gunzip(std::vector<uint8_t>(64, 0x50u), tar, 64u << 20, error));
        CHECK(!archive::gunzip({}, tar, 64u << 20, error));
        // Bigger than allowed.
        CHECK(!archive::gunzip(bytes(kGnuTarGz, sizeof(kGnuTarGz)), tar, 1024, error));

        // Paths out of the folder: refused whole.
        CHECK(archive::gunzip(bytes(kDotDotTarGz, sizeof(kDotDotTarGz)), tar, 64u << 20, error));
        CHECK(!archive::readTar(tar, entries, skipped, error));
        CHECK(error.find("outside") != std::string::npos);
        CHECK(archive::gunzip(bytes(kAbsoluteTarGz, sizeof(kAbsoluteTarGz)), tar, 64u << 20, error));
        CHECK(!archive::readTar(tar, entries, skipped, error));
        CHECK(error.find("outside") != std::string::npos);

        // A header whose checksum is wrong, and one cut off.
        CHECK(archive::gunzip(bytes(kGnuTarGz, sizeof(kGnuTarGz)), tar, 64u << 20, error));
        std::vector<uint8_t> badHeader = tar;
        badHeader[0] ^= 0x20u;
        CHECK(!archive::readTar(badHeader, entries, skipped, error));
        std::vector<uint8_t> shortTar(tar.begin(), tar.begin() + 512 + 100);
        CHECK(!archive::readTar(shortTar, entries, skipped, error));
        // An empty tar (just the end blocks) is valid and empty.
        CHECK(archive::readTar(std::vector<uint8_t>(1024, 0), entries, skipped, error));
        CHECK(entries.empty());
    }

    // ---- Steam's shortcut list --------------------------------------------------------------------------------------
    const vdf::Node *kid(const vdf::Node &node, const char *key)
    {
        for (const vdf::Node &k : node.kids)
            if (k.key == key)
                return &k;
        return nullptr;
    }

    void testSteamShortcuts()
    {
        std::vector<vdf::Node> root;
        CHECK(vdf::readShortcuts({}, root));
        CHECK(root.size() == 1 && root[0].key == "shortcuts" && root[0].type == 0 && root[0].kids.empty());

        const fs::path exe = "/home/deck/Games/GHR.AppImage";
        uint32_t appid = 0;
        CHECK(!vdf::addEntry(root, exe, exe.parent_path(), "/grid", appid));
        CHECK_EQ(appid, 0xce8c6123u); // crc32("\"<exe>\"God Hand: Rearmed") | 0x80000000, as Steam names it
        const vdf::Node &entry0 = root[0].kids.at(0);
        CHECK_EQ(entry0.key, std::string("0"));
        CHECK_EQ(kid(entry0, "AppName")->text, std::string("God Hand: Rearmed"));
        CHECK_EQ(kid(entry0, "Exe")->text, std::string("\"/home/deck/Games/GHR.AppImage\""));
        CHECK_EQ(kid(entry0, "StartDir")->text, std::string("\"/home/deck/Games\""));
        // The icon path is the grid folder joined with the platform's separator ("\" on Windows, as Steam's own
        // Windows entries have it).
        CHECK_EQ(kid(entry0, "icon")->text, (fs::path("/grid") / (std::to_string(appid) + "_icon.png")).string());
        CHECK_EQ(vdf::numberOf(*kid(entry0, "appid")), appid);

        // The bytes Steam reads: map "shortcuts", map "0", the appid (type 2) first, the strings, three map ends.
        std::vector<uint8_t> written;
        vdf::writeMap(written, root);
        static const char kHead[] = "\x00shortcuts\x00\x00" "0\x00\x02" "appid\x00";
        const std::string head(kHead, sizeof(kHead) - 1);
        CHECK_EQ(head.size(), size_t{21});
        CHECK(written.size() > head.size() + 4);
        CHECK(std::equal(head.begin(), head.end(), written.begin()));
        CHECK(written[21] == 0x23 && written[22] == 0x61 && written[23] == 0x8c && written[24] == 0xce); // little-endian
        CHECK(written[25] == 0x01); // "AppName" string follows
        CHECK(written.size() >= 3 && written[written.size() - 1] == 0x08 && written[written.size() - 2] == 0x08 &&
              written[written.size() - 3] == 0x08);

        // Read back: the same tree, and our entry found by its program.
        std::vector<vdf::Node> again;
        CHECK(vdf::readShortcuts(written, again));
        std::vector<uint8_t> rewritten;
        vdf::writeMap(rewritten, again);
        CHECK(rewritten == written);
        CHECK(vdf::ourEntry(again[0].kids, exe.string()) == &again[0].kids[0]);

        // Adding again updates the one entry (same id); a moved program re-points the entry named God Hand: Rearmed.
        uint32_t second = 0;
        CHECK(vdf::addEntry(again, exe, exe.parent_path(), "/grid", second));
        CHECK_EQ(second, appid);
        CHECK_EQ(again[0].kids.size(), size_t{1});
        const fs::path moved = "/run/media/deck/SDCARD/GHR.AppImage";
        CHECK(vdf::addEntry(again, moved, moved.parent_path(), "/grid", second));
        CHECK_EQ(second, appid); // its art and play time stay with it
        CHECK_EQ(kid(again[0].kids[0], "Exe")->text, std::string("\"/run/media/deck/SDCARD/GHR.AppImage\""));
        CHECK_EQ(kid(again[0].kids[0], "StartDir")->text, std::string("\"/run/media/deck/SDCARD\""));

        // Other entries, and value types we do not write ourselves, round-trip untouched.
        vdf::Node other;
        other.key = "1";
        vdf::Node wide;
        wide.type = 7;
        wide.key = "LastPlayTime64";
        wide.raw = {1, 2, 3, 4, 5, 6, 7, 8};
        other.kids.push_back(wide);
        vdf::Node name;
        name.type = 1;
        name.key = "AppName";
        name.text = "Something else";
        other.kids.push_back(name);
        again[0].kids.push_back(other);
        std::vector<uint8_t> withOther;
        vdf::writeMap(withOther, again);
        std::vector<vdf::Node> third;
        CHECK(vdf::readShortcuts(withOther, third));
        CHECK_EQ(third[0].kids.size(), size_t{2});
        CHECK(third[0].kids[1].kids[0].raw == wide.raw);
        uint32_t ignored = 0;
        CHECK(vdf::addEntry(third, moved, moved.parent_path(), "/grid", ignored));
        CHECK_EQ(third[0].kids.size(), size_t{2}); // no third entry

        // Unknown types and cut-off data are refused (nothing would be written).
        static const char kUnknown[] = "\x00shortcuts\x00\x09odd\x00\x08\x08";
        const std::string unknown(kUnknown, sizeof(kUnknown) - 1);
        CHECK(!vdf::readShortcuts(std::vector<uint8_t>(unknown.begin(), unknown.end()), root));
        std::vector<uint8_t> cut(written.begin(), written.begin() + static_cast<std::ptrdiff_t>(written.size() / 2));
        CHECK(!vdf::readShortcuts(cut, root));

        // loginusers.vdf: MostRecent wins over a later Timestamp; the id is the SteamID64 minus the individual base.
        const std::string users = "\"users\"\n{\n"
                                  "\t\"76561198000000001\"\n\t{\n\t\t\"AccountName\"\t\t\"old\"\n\t\t\"MostRecent\"\t\t\"0\"\n"
                                  "\t\t\"Timestamp\"\t\t\"1800000000\"\n\t}\n"
                                  "\t\"76561198083722517\"\n\t{\n\t\t\"AccountName\"\t\t\"deck\"\n\t\t\"MostRecent\"\t\t\"1\"\n"
                                  "\t\t\"Timestamp\"\t\t\"1700000000\"\n\t}\n}\n";
        CHECK_EQ(vdf::recentAccount(std::vector<uint8_t>(users.begin(), users.end())), std::string("123456789"));
        CHECK(vdf::recentAccount({}).empty());

#if defined(_WIN32)
        CHECK(vdf::samePath("C:/Games/GHR.exe", "c:\\games\\ghr.EXE"));
#else
        CHECK(vdf::samePath("/home/deck/GHR", "/home/deck/GHR"));
        CHECK(!vdf::samePath("/home/deck/GHR", "/home/deck/ghr")); // Linux names are case-sensitive
#endif
    }

    // ---- touch controls ---------------------------------------------------------------------------------------------
    // Android's on-screen pad (ps2_touch_pad.h): the layout file, the editor's drag and sizing, a finger pressing a
    // button where the layout put it. In a 1600x720 view (the test phone's).
    void testTouchPad()
    {
        namespace tp = ps2_touch_pad;
        constexpr float w = 1600.0f, h = 720.0f;

        // The file: only what moved; bad lines skipped, sizes clamped.
        tp::Layout layout;
        layout[tp::GroupDpad] = {0.1f, -0.05f, 1.3f};
        const tp::Layout read = tp::parseLayout(tp::layoutText(layout) + "NOPE 1 2 3\nFACE x y z\nLSTICK 0 0 9\n");
        CHECK(std::fabs(read[tp::GroupDpad].dx - 0.1f) < 1e-3f && std::fabs(read[tp::GroupDpad].scale - 1.3f) < 1e-3f);
        CHECK_EQ(read[tp::GroupFace].scale, 1.0f);
        CHECK_EQ(read[tp::GroupLeftStick].scale, tp::kMaxScale);
        CHECK(tp::layoutText(tp::Layout{}).find("DPAD") == std::string::npos);

        // The editor: land on the d-pad and drag it 72 px (0.1 heights) right; + sizes it; DONE ends.
        tp::Editor editor;
        tp::Layout edited;
        float centre[2];
        tp::groupCentre(tp::GroupDpad, edited, w, h, centre);
        tp::Finger finger{7, centre[0], centre[1] - 0.6f * tp::stickRadius(tp::kDpad, edited, h)}; // on its up arrow
        CHECK(!editor.update(&finger, 1, w, h, edited));
        CHECK_EQ(editor.picked, static_cast<int>(tp::GroupDpad));
        finger.x += 72.0f;
        editor.update(&finger, 1, w, h, edited);
        CHECK(std::fabs(edited[tp::GroupDpad].dx - 0.1f) < 1e-4f);
        editor.update(nullptr, 0, w, h, edited);
        const tp::Finger bigger{8, 0.5f * w + tp::kTools[tp::ToolBigger].x * h, tp::kTools[tp::ToolBigger].y * h};
        editor.update(&bigger, 1, w, h, edited);
        CHECK(std::fabs(edited[tp::GroupDpad].scale - 1.1f) < 1e-4f);
        editor.update(nullptr, 0, w, h, edited);
        const tp::Finger done{9, 0.5f * w + tp::kTools[tp::ToolDone].x * h, tp::kTools[tp::ToolDone].y * h};
        CHECK(editor.update(&done, 1, w, h, edited));

        // The d-pad's eight ways: a diagonal presses two, the centre none.
        CHECK_EQ(static_cast<int>(tp::dpadDirections(0.7f, -0.7f)), 1 | 2); // up and right
        CHECK_EQ(static_cast<int>(tp::dpadDirections(1.0f, 0.2f)), 2);      // right only
        CHECK_EQ(static_cast<int>(tp::dpadDirections(0.1f, 0.0f)), 0);

        // The tracker: a finger on the moved d-pad's up presses up (GLFW button 11); sliding on, even past the disc,
        // it steers (right: 12).
        tp::Tracker tracker;
        tp::groupCentre(tp::GroupDpad, edited, w, h, centre);
        const float r = tp::stickRadius(tp::kDpad, edited, h);
        tp::Finger press{1, centre[0], centre[1] - 0.6f * r};
        tp::Pad pad = tracker.update(&press, 1, w, h, edited);
        CHECK(pad.buttons[11] == 1u && pad.buttons[12] == 0u && pad.buttons[14] == 0u);
        press.x = centre[0] + 2.0f * r;
        press.y = centre[1];
        pad = tracker.update(&press, 1, w, h, edited);
        CHECK(pad.buttons[11] == 0u && pad.buttons[12] == 1u);

        // The left stick stays at its place: a finger landing two radii out takes nothing; one at its edge is full tilt.
        float stick[2];
        tp::groupCentre(tp::GroupLeftStick, edited, w, h, stick);
        const float sr = tp::stickRadius(tp::kLeftStick, edited, h);
        tp::Tracker far, edge;
        const tp::Finger away{3, stick[0] + 2.0f * sr, stick[1]}, onEdge{4, stick[0] + sr, stick[1]};
        const tp::Pad open = far.update(&away, 1, w, h, edited);
        CHECK_EQ(open.axes[0], 0.0f);
        // ... it is the swipe finger (the touchpad Trackpad Tango turns the camera by), in view fractions.
        CHECK(open.look && std::fabs(open.lookX - away.x / w) < 1e-6f && std::fabs(open.lookY - away.y / h) < 1e-6f);
        // L3 sits above the stick, inwards, and moves with it (GLFW button 9).
        float l3[2], halfW, halfH;
        tp::buttonBox(tp::kButtons[10], edited, w, h, l3, halfW, halfH);
        tp::Tracker click;
        const tp::Finger onL3{5, l3[0], l3[1]};
        const tp::Pad clicked = click.update(&onL3, 1, w, h, edited);
        CHECK(clicked.buttons[9] == 1u && !clicked.look && clicked.axes[0] == 0.0f);
        CHECK(std::fabs(edge.update(&onEdge, 1, w, h, edited).axes[0] - 1.0f) < 1e-5f);

        // A stick pushed past its edge is full tilt in that direction.
        float x = 0.0f, y = 0.0f;
        tp::stickAxes(0.0f, -2.0f, x, y);
        CHECK(std::fabs(x) < 1e-6f && std::fabs(y + 1.0f) < 1e-6f);
        tp::stickAxes(0.1f, 0.0f, x, y);
        CHECK_EQ(x, 0.0f); // inside the dead zone

        // Each button shows what CONTROLS > BUTTON MAPPING puts on it (kButtons: 0 L2, 1 L1, 7 circle, 8 cross,
        // 9 square). Nothing published yet, or the default layout: its own.
        namespace pr = ps2_host_input::prompts;
        namespace gp = ps2_host_gamepads;
        pr::Snapshot mapping;
        CHECK_EQ(static_cast<int>(tp::shownInput(mapping, 8)), static_cast<int>(pr::Cross));
        CHECK_EQ(static_cast<int>(tp::shownInput(mapping, 11)), static_cast<int>(pr::R3));
        const auto bind = [&](pr::Input input, pr::Type type, int16_t code, int8_t sign) {
            mapping.controller[input].type = type;
            mapping.controller[input].code = code;
            mapping.controller[input].sign = sign;
        };
        mapping.generation = 1u;
        bind(pr::Cross, pr::Type::PadButton, gp::South, 0);
        bind(pr::Circle, pr::Type::PadButton, gp::East, 0);
        bind(pr::Square, pr::Type::PadButton, gp::West, 0);
        bind(pr::L1, pr::Type::PadButton, gp::LeftShoulder, 0);
        bind(pr::L2, pr::Type::PadAxis, gp::LeftTrigger, 1);
        CHECK_EQ(static_cast<int>(tp::shownInput(mapping, 8)), static_cast<int>(pr::Cross));
        CHECK_EQ(static_cast<int>(tp::shownInput(mapping, 0)), static_cast<int>(pr::L2));
        // Cross and circle swapped; L1 on the cross's button and cross on L1's; square's button left empty.
        bind(pr::Cross, pr::Type::PadButton, gp::East, 0);
        bind(pr::Circle, pr::Type::PadButton, gp::South, 0);
        CHECK_EQ(static_cast<int>(tp::shownInput(mapping, 8)), static_cast<int>(pr::Circle));
        CHECK_EQ(static_cast<int>(tp::shownInput(mapping, 7)), static_cast<int>(pr::Cross));
        bind(pr::Circle, pr::Type::PadButton, gp::LeftShoulder, 0);
        bind(pr::L1, pr::Type::PadButton, gp::South, 0);
        CHECK_EQ(static_cast<int>(tp::shownInput(mapping, 8)), static_cast<int>(pr::L1));
        CHECK_EQ(static_cast<int>(tp::shownInput(mapping, 1)), static_cast<int>(pr::Circle));
        bind(pr::Square, pr::Type::None, 0, 0);
        CHECK_EQ(static_cast<int>(tp::shownInput(mapping, 9)), static_cast<int>(pr::Square));
    }

    // ---- GPU driver packs (Android's GRAPHICS > Custom GPU Driver) -------------------------------------------------
    // A zip of stored (uncompressed) files.
    std::string storedZip(const std::vector<std::pair<std::string, std::string>> &files)
    {
        const auto u16 = [](std::string &s, size_t v) { s += static_cast<char>(v & 0xFFu), s += static_cast<char>((v >> 8) & 0xFFu); };
        const auto u32 = [&](std::string &s, size_t v) { u16(s, v & 0xFFFFu), u16(s, (v >> 16) & 0xFFFFu); };
        std::string local, central;
        for (const auto &[name, data] : files)
        {
            const uint32_t crc = archive::crc32(reinterpret_cast<const uint8_t *>(data.data()), data.size());
            const size_t offset = local.size();
            u32(local, 0x04034B50u), u16(local, 20), u16(local, 0), u16(local, 0), u32(local, 0);
            u32(local, crc), u32(local, data.size()), u32(local, data.size()), u16(local, name.size()), u16(local, 0);
            local += name + data;
            u32(central, 0x02014B50u), u16(central, 20), u16(central, 20), u16(central, 0), u16(central, 0), u32(central, 0);
            u32(central, crc), u32(central, data.size()), u32(central, data.size()), u16(central, name.size());
            u16(central, 0), u16(central, 0), u16(central, 0), u16(central, 0), u32(central, 0), u32(central, offset);
            central += name;
        }
        std::string end;
        u32(end, 0x06054B50u), u16(end, 0), u16(end, 0), u16(end, files.size()), u16(end, files.size());
        u32(end, central.size()), u32(end, local.size()), u16(end, 0);
        return local + central + end;
    }

    void testDriverPack()
    {
        namespace mz = kamite::mod_zip;
        CHECK_EQ(mz::driverLibrary("{\"name\": \"Turnip\",\n  \"libraryName\" : \"vulkan.ad07XX.so\", \"minApi\": 28}"),
                 std::string("vulkan.ad07XX.so"));
        CHECK_EQ(mz::driverLibrary("{\"name\": \"none\"}"), std::string());
        CHECK_EQ(mz::driverLibrary("{\"libraryName\": \"../outside.so\"}"), std::string());
        CHECK_EQ(mz::driverLibrary("{\"libraryName\": 5}"), std::string());

        TempDir temp;
        std::string error;
        writeText(temp.path / "pack.zip", storedZip({{"meta.json", "{\"libraryName\": \"vulkan.x.so\"}"}, {"lib/", ""},
                                                     {"vulkan.x.so", std::string("\x7F" "ELF\0\1", 6)}}));
        CHECK(mz::unpackAll(temp.path / "pack.zip", temp.path / "out", error));
        CHECK_EQ(error, std::string());
        CHECK_EQ(fs::file_size(temp.path / "out" / "vulkan.x.so"), static_cast<uintmax_t>(6));
        writeText(temp.path / "bad.zip", storedZip({{"../outside.so", "x"}}));
        CHECK(!mz::unpackAll(temp.path / "bad.zip", temp.path / "bad" / "out", error));
        CHECK(!fs::exists(temp.path / "bad" / "outside.so"));
        writeText(temp.path / "torn.zip", storedZip({{"a.so", "abc"}}).substr(5));
        CHECK(!mz::unpackAll(temp.path / "torn.zip", temp.path / "torn", error));
    }

    // ---- the IPU's integer IDCT (videos) ----------------------------------------------------------------------------
    // IEEE 1180's accuracy test against the double-precision formula ps2_ipu.c had: random pixel blocks, a forward DCT
    // rounded and clamped to [-2048, 2047], then both inverses; peak error 1, overall mean square error 0.02 and overall
    // mean error 0.0015 at most, for each pixel range and its negation.
    void testIpuIdct()
    {
        double c[8][8];
        for (int u = 0; u < 8; ++u)
            for (int x = 0; x < 8; ++x)
                c[u][x] = (u ? 1.0 : 0.70710678118654752440) * std::cos((2.0 * x + 1.0) * u * 3.14159265358979323846 / 16.0);
        const auto reference = [&](const int16_t *in, int16_t *out)
        {
            double tmp[64];
            for (int v = 0; v < 8; ++v)
                for (int x = 0; x < 8; ++x)
                {
                    double sum = 0.0;
                    for (int u = 0; u < 8; ++u)
                        sum += c[u][x] * in[v * 8 + u];
                    tmp[v * 8 + x] = sum * 0.5;
                }
            for (int x = 0; x < 8; ++x)
                for (int y = 0; y < 8; ++y)
                {
                    double sum = 0.0;
                    for (int v = 0; v < 8; ++v)
                        sum += c[v][y] * tmp[v * 8 + x];
                    sum *= 0.5;
                    const int r = static_cast<int>(sum < 0 ? sum - 0.5 : sum + 0.5);
                    out[y * 8 + x] = static_cast<int16_t>(std::clamp(r, -256, 255));
                }
        };
        uint32_t seed = 1u;
        const auto random = [&](int lo, int hi)
        {
            seed = seed * 1103515245u + 12345u;
            return lo + static_cast<int>((seed >> 8) % static_cast<uint32_t>(hi - lo + 1));
        };
        for (const int range : {256, 5, 300})
            for (const int sign : {1, -1})
            {
                int peak = 0;
                double squares = 0.0, errors = 0.0;
                constexpr int kBlocks = 10000;
                for (int block = 0; block < kBlocks; ++block)
                {
                    int pixels[64];
                    for (int &p : pixels)
                        p = sign * random(-range, range - 1);
                    int16_t coef[64], want[64], got[64];
                    for (int v = 0; v < 8; ++v)
                        for (int u = 0; u < 8; ++u)
                        {
                            double sum = 0.0;
                            for (int y = 0; y < 8; ++y)
                                for (int x = 0; x < 8; ++x)
                                    sum += c[v][y] * c[u][x] * pixels[y * 8 + x];
                            sum *= 0.25;
                            const int r = static_cast<int>(sum < 0 ? sum - 0.5 : sum + 0.5);
                            coef[v * 8 + u] = static_cast<int16_t>(std::clamp(r, -2048, 2047));
                        }
                    reference(coef, want);
                    ps2x_idct_8x8(coef, got, -256, 255);
                    for (int i = 0; i < 64; ++i)
                    {
                        const int e = got[i] - want[i];
                        peak = std::max(peak, std::abs(e));
                        squares += e * e;
                        errors += e;
                    }
                }
                CHECK(peak <= 1);
                CHECK(squares / (64.0 * kBlocks) <= 0.02);
                CHECK(std::abs(errors / (64.0 * kBlocks)) <= 0.0015);
            }
        int16_t zero[64] = {}, out[64];
        ps2x_idct_8x8(zero, out, 0, 255);
        CHECK(std::all_of(std::begin(out), std::end(out), [](int16_t v) { return v == 0; }));
        int16_t dc[64] = {800}; // a flat block: 800 / 8 = 100 everywhere
        ps2x_idct_8x8(dc, out, 0, 255);
        CHECK(std::all_of(std::begin(out), std::end(out), [](int16_t v) { return v == 100; }));
    }
}

int main()
{
    const struct
    {
        const char *name;
        void (*run)();
    } tests[] = {
        {"paths", testPaths},
        {"disc search folders", testDiscSearchFolders},
        {"background disc scan", testDiscScan},
        {"steam deck", testSteamDeck},
        {"update asset selection", testPickAsset},
        {"file chooser portal", testPortalFileChooser},
        {"tar.gz extraction", testTarGz},
        {"steam shortcuts.vdf", testSteamShortcuts},
        {"touch controls", testTouchPad},
        {"gpu driver packs", testDriverPack},
        {"ipu idct", testIpuIdct},
    };
    for (const auto &test : tests)
    {
        const int before = g_failures;
        std::fprintf(stderr, "[ RUN  ] %s\n", test.name);
        test.run();
        std::fprintf(stderr, "[ %s ] %s\n", g_failures == before ? " OK " : "FAIL", test.name);
    }
    std::fprintf(stderr, "%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
