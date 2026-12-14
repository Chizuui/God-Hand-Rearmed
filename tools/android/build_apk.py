"""The Android build of GHR: libGHR.so for arm64-v8a phones, packed into an installable APK.

    python -I tools/android/build_apk.py [configure|build|package|all] [-DOPTION=... ...]

`all` (the default) runs the three in order. The game code is the desktop build's (python -I build.py generate,
modules and vu first; docs/BUILDING.md); a -DKAMITE_GENERATED_DIR=<folder> written by tools/linux/stub_game_code.py
builds without a disc, as CI does (the APK is then named -stub and cannot play).

Needs the Android SDK (ANDROID_HOME) with an NDK, build-tools and a platform, a JDK (JAVA_HOME, or one in the usual
Windows folders: javac, d8, apksigner and keytool run on it), CMake and Ninja. SDL3 is the platform layer: its Java
(SDLActivity, from the SDL3 checkout) and tools/android/java are compiled by javac and dexed by d8, no Gradle; aapt2
links the manifest and the assets, zipalign and apksigner finish the APK. The debug key the APK is signed with is made
once in build/android/ and never leaves it.

Output: build/android/GHR-v<version>-Android-arm64.apk. Install with `adb install -r <apk>`. At first start the app
asks for All files access and a disc image (SetupActivity), copied into /sdcard/GodHand/game/ (or `adb push <iso>`
there); an older install's /sdcard/Android/data/io.github.god_hand_rearmed.ghr/files is moved into /sdcard/GodHand.
"""
import hashlib
import json
import os
import re
import struct
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# KAMITE_ANDROID_BUILD=<folder>: another build folder, e.g. the instrumented build for testers' PGO runs
# (build/android-pgogen, configured with -DKAMITE_PGO=generate), apart from the release's (-DKAMITE_PGO=<.profdata>).
BUILD = Path(os.environ["KAMITE_ANDROID_BUILD"]).resolve() if os.environ.get("KAMITE_ANDROID_BUILD") else ROOT / "build" / "android"
BIN = BUILD / "bin"
KEYSTORE = ROOT / "build" / "android" / "debug.keystore" # one key for every build folder: each APK installs over the others
REPORT_SERVER = ROOT / "build" / "android" / "report-server.txt" # url= and key= of the report server (report_server())
ABI = "arm64-v8a"
MIN_SDK = 29     # Android 10: AAudio, Vulkan 1.1 and 64-bit everywhere
TARGET_SDK = 35
PACKAGE = "io.github.god_hand_rearmed.ghr"

MANIFEST = """<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="{package}">
    <uses-feature android:glEsVersion="0x00020000" android:required="true" />
    <uses-feature android:name="android.hardware.touchscreen" android:required="false" />
    <uses-feature android:name="android.hardware.gamepad" android:required="false" />
    <!-- controller rumble (SDL drives a controller's motors through its InputDevice vibrator) -->
    <uses-permission android:name="android.permission.VIBRATE" />
    <!-- the play folder /sdcard/GodHand (SetupActivity): All files access from Android 11, the old permission on 10 -->
    <uses-permission android:name="android.permission.MANAGE_EXTERNAL_STORAGE" />
    <uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE" android:maxSdkVersion="29" />
    <!-- the REPORT button sends its zip to the developers' report server (BugReport, tools/report-server) -->
    <uses-permission android:name="android.permission.INTERNET" />
    <application android:label="God Hand: Rearmed" android:icon="@mipmap/ic_launcher" android:hasCode="true" android:isGame="true"
                 android:appCategory="game" android:extractNativeLibs="true" android:allowBackup="false"
                 android:requestLegacyExternalStorage="true">
        <!-- simpleperf over adb on the release build (no root, no debuggable): where the EE thread's time goes -->
        <profileable android:shell="true" />
        <activity android:name=".SetupActivity" android:exported="true"
                  android:screenOrientation="sensorLandscape"
                  android:theme="@android:style/Theme.DeviceDefault.NoActionBar.Fullscreen"
                  android:configChanges="orientation|screenLayout|screenSize|smallestScreenSize|keyboard|keyboardHidden|navigation|uiMode|density">
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>
        <activity android:name=".GHRActivity" android:exported="false" android:launchMode="singleTask"
                  android:screenOrientation="sensorLandscape" android:resizeableActivity="false"
                  android:preferMinimalPostProcessing="true"
                  android:theme="@android:style/Theme.NoTitleBar.Fullscreen"
                  android:configChanges="layoutDirection|locale|fontScale|orientation|uiMode|screenLayout|screenSize|smallestScreenSize|keyboard|keyboardHidden|navigation|density">
        </activity>
        <!-- the bug report zips, shared from the REPORT button (BugReport, ReportProvider) -->
        <provider android:name=".ReportProvider" android:authorities="{package}.reports"
                  android:exported="false" android:grantUriPermissions="true" />
    </application>
</manifest>
"""


def fail(message):
    raise SystemExit(message)


def run(cmd, **kwargs):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    if subprocess.run([str(c) for c in cmd], **kwargs).returncode:
        fail(f"failed: {cmd[0]}")


def sdk():
    for name in ("ANDROID_HOME", "ANDROID_SDK_ROOT"):
        if os.environ.get(name) and Path(os.environ[name]).is_dir():
            return Path(os.environ[name])
    fail("Set ANDROID_HOME to the Android SDK.")


def newest(folder, what):
    entries = sorted((p for p in folder.iterdir() if p.is_dir()), key=lambda p: [int(x) if x.isdigit() else x for x in re.split(r"[.-]", p.name)]) if folder.is_dir() else []
    if not entries:
        fail(f"No {what} in {folder} (install it with the SDK Manager).")
    return entries[-1]


def ndk():
    if os.environ.get("ANDROID_NDK_HOME"):
        return Path(os.environ["ANDROID_NDK_HOME"])
    return newest(sdk() / "ndk", "NDK")


def build_tools():
    return newest(sdk() / "build-tools", "build-tools")


def java_home():
    candidates = [Path(os.environ["JAVA_HOME"])] if os.environ.get("JAVA_HOME") else []
    for base in (Path(r"C:\Program Files\Eclipse Adoptium"), Path(r"C:\Program Files\Java"), Path(r"C:\Program Files\Microsoft")):
        if base.is_dir():
            candidates += sorted(base.iterdir(), reverse=True)
    candidates.append(Path(r"C:\Program Files\Android\Android Studio\jbr"))
    for home in candidates:
        if (home / "bin" / ("java.exe" if os.name == "nt" else "java")).exists():
            return home
    fail("No JDK found: set JAVA_HOME.")


def tool(folder, name):
    for suffix in (".exe", ".bat", ""):
        path = folder / f"{name}{suffix}"
        if path.exists():
            return path
    fail(f"{name} not found in {folder}")


def version():
    text = (ROOT / "src" / "kamite" / "version.h").read_text(encoding="utf-8")
    name = re.search(r'#define KAMITE_VERSION "([^"]+)"', text).group(1)
    parts = [int(x) for x in name.split(".")] + [0, 0, 0, 0]
    return name, parts[0] * 1000000 + parts[1] * 10000 + parts[2] * 100 + parts[3]


def configure(extra):
    args = ["cmake", "-S", ROOT, "-B", BUILD, "-G", "Ninja",
            f"-DCMAKE_TOOLCHAIN_FILE={(ndk() / 'build' / 'cmake' / 'android.toolchain.cmake').as_posix()}",
            f"-DANDROID_ABI={ABI}", f"-DANDROID_PLATFORM=android-{MIN_SDK}", "-DANDROID_STL=c++_static",
            # Release at -O2 (the desktop's level; the NDK's Release is -O3): no -g over ~170 MB of generated C++, so
            # the build and its link stay within a laptop's memory. bin/libGHR.so keeps its symbol table: crash
            # addresses still read as function names (llvm-symbolizer, ndk-stack), without line numbers.
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS_RELEASE=-O2 -DNDEBUG", "-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG",
            # A player's build (no hidden-run defaults); no launcher (Dear ImGui is off on Android); SDL3 is always in
            # (libSDL3.so: the platform layer). PCSX2's GS draws through Vulkan (libpcsx2gs.so, libshaderc_shared.so).
            "-DKAMITE_RELEASE=ON", "-DKAMITE_DEBUG_UI=OFF", "-DKAMITE_PCSX2_GS=ON"]
    # The desktop build's checkouts (raylib, SDL3, shaderc and its three sources), when there are: no second download.
    deps = ROOT / "build" / "port" / "_deps"
    for name, folder in (("RAYLIB", "raylib"), ("SDL3", "sdl3"), ("KAMITE_SHADERC", "kamite_shaderc"), ("KAMITE_GLSLANG", "kamite_glslang"),
                         ("KAMITE_SPIRV_HEADERS", "kamite_spirv_headers"), ("KAMITE_SPIRV_TOOLS", "kamite_spirv_tools")):
        source = deps / f"{folder}-src"
        if (source / "CMakeLists.txt").exists() and not any(f"FETCHCONTENT_SOURCE_DIR_{name}=" in a for a in extra):
            args.append(f"-DFETCHCONTENT_SOURCE_DIR_{name}={source.as_posix()}")
    run(args + list(extra))


def build():
    if not (BUILD / "build.ninja").exists():
        configure([])
    run(["cmake", "--build", BUILD, "--target", "kamite", "--", "-j", os.environ.get("KAMITE_JOBS", str(os.cpu_count() or 8))])


def stage_assets(assets):
    """bin/resources (the kamite_resources target's copy: resources/ and the built-in characters) as
    assets/resources, with the list the unpacker reads (AAssetDir lists no subfolders) and a stamp over everything."""
    source = BIN / "resources"
    if not source.is_dir():
        fail(f"{source} is missing: build first.")
    shutil.rmtree(assets, ignore_errors=True)
    shutil.copytree(source, assets / "resources")
    files = sorted(p.relative_to(source).as_posix() for p in source.rglob("*") if p.is_file())
    digest = hashlib.sha256()
    for name in files:
        digest.update(name.encode() + b"\0" + (source / name).read_bytes())
    (assets / "resources.list").write_text("\n".join(files) + "\n", encoding="utf-8", newline="\n")
    (assets / "resources.stamp").write_text(digest.hexdigest(), encoding="utf-8", newline="\n")
    return len(files)


def sdl_source():
    """The SDL3 checkout the build used: the desktop build's when configure pointed at it, else the build's own."""
    cache = (BUILD / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
    found = re.search(r"^FETCHCONTENT_SOURCE_DIR_SDL3:\w+=(.+)$", cache, re.M)
    return Path(found.group(1).strip()) if found else BUILD / "_deps" / "sdl3-src"


def report_server(work):
    """ReportServer.java: where the REPORT button sends its zip (BugReport; the server is tools/report-server), from
    REPORT_SERVER's url= and key= lines. The key lets anyone post reports, so it stays out of git (build/ is ignored);
    without the file the APK has no upload and offers the share sheet only."""
    found = {}
    if REPORT_SERVER.exists():
        found = dict(re.findall(r"^(url|key)=(\S*)", REPORT_SERVER.read_text(encoding="utf-8"), re.M))
    source = work / "gen" / "ReportServer.java"
    source.parent.mkdir(parents=True, exist_ok=True)
    source.write_text("package io.github.god_hand_rearmed.ghr;\n\n"
                      "// Written by tools/android/build_apk.py from build/android/report-server.txt.\n"
                      "final class ReportServer {\n"
                      f"    static final String URL = {json.dumps(found.get('url', '').rstrip('/'))};\n"
                      f"    static final String KEY = {json.dumps(found.get('key', ''))};\n"
                      "}\n", encoding="utf-8")
    print(f"Report server: {found.get('url') or f'none ({REPORT_SERVER} is missing): share sheet only'}")
    return source


def dex(work, platform, tools, env):
    """classes.dex: SDL's Java (SDLActivity and its helpers) and GHR's activity (tools/android/java)."""
    sources = sorted((sdl_source() / "android-project" / "app" / "src" / "main" / "java").rglob("*.java"))
    if not sources:
        fail(f"No SDL Java sources under {sdl_source()}: build first.")
    sources += sorted((ROOT / "tools" / "android" / "java").rglob("*.java")) + [report_server(work)]
    classes = work / "classes"
    run([java_home() / "bin" / "javac", "--release", "8", "-Xlint:-options", "-encoding", "UTF-8",
         "-classpath", platform, "-d", classes] + sources, env=env)
    run([tool(tools, "d8"), "--release", "--min-api", MIN_SDK, "--lib", platform, "--output", work]
        + sorted(classes.rglob("*.class")), env=env)
    return work / "classes.dex"


def launcher_icon(work, tools):
    """The PC build's icon (src/kamite/ghr.ico, its largest PNG) as the launcher's, compiled for aapt2 link -R."""
    ico = (ROOT / "src" / "kamite" / "ghr.ico").read_bytes()
    entries = [struct.unpack_from("<BBxxxxxxII", ico, 6 + 16 * i) for i in range(struct.unpack_from("<H", ico, 4)[0])]
    w, h, size, offset = max(entries, key=lambda e: e[0] or 256)
    icon = work / "res" / "mipmap-xxxhdpi" / "ic_launcher.png"
    icon.parent.mkdir(parents=True)
    icon.write_bytes(ico[offset:offset + size])
    compiled = work / "res.zip"
    run([tool(tools, "aapt2"), "compile", "--dir", work / "res", "-o", compiled])
    return compiled


def package():
    library = BIN / "libGHR.so"
    if not library.exists():
        fail(f"{library} is missing: build first.")
    name, code = version()
    stub = (BIN / "STUB-GAME-CODE.txt").exists()
    # The instrumented build says so in its file name and its version name (Settings > Apps, the bug reports' device.txt).
    cache = BUILD / "CMakeCache.txt"
    if cache.exists() and "KAMITE_PGO:STRING=generate" in cache.read_text(encoding="utf-8", errors="replace"):
        name += "-pgogen"
    tools = build_tools()
    jdk = java_home()
    env = dict(os.environ, JAVA_HOME=str(jdk), PATH=str(jdk / "bin") + os.pathsep + os.environ.get("PATH", ""))
    platform = sdk() / "platforms" / f"android-{TARGET_SDK}" / "android.jar"
    if not platform.exists():
        fail(f"{platform} is missing (SDK Manager: Android {TARGET_SDK} platform).")

    work = BUILD / "apk"
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    count = stage_assets(work / "assets")
    (work / "AndroidManifest.xml").write_text(MANIFEST.format(package=PACKAGE), encoding="utf-8")
    unaligned = work / "unaligned.apk"
    run([tool(tools, "aapt2"), "link", "-o", unaligned, "--manifest", work / "AndroidManifest.xml", "-I", platform,
         "-A", work / "assets", "-R", launcher_icon(work, tools), "--min-sdk-version", MIN_SDK, "--target-sdk-version", TARGET_SDK,
         "--version-code", code, "--version-name", name])

    classes = dex(work, platform, tools, env)

    # The shipped libraries without their debug info (the unstripped ones stay in bin/ for reading crash addresses):
    # the game and SDL3, and PCSX2's GS with its shader compiler and libadrenotools' hooks (GRAPHICS > GPU Driver) when
    # the build has them (KAMITE_PCSX2_GS).
    strip = tool(ndk() / "toolchains" / "llvm" / "prebuilt" / ("windows-x86_64" if os.name == "nt" else "linux-x86_64") / "bin", "llvm-strip")
    with zipfile.ZipFile(unaligned, "a", zipfile.ZIP_DEFLATED) as apk:
        apk.write(classes, "classes.dex")
        if not (BIN / "libSDL3.so").exists():
            fail(f"{BIN / 'libSDL3.so'} is missing: build first.")
        for lib in ("libGHR.so", "libSDL3.so", "libpcsx2gs.so", "libshaderc_shared.so", "libhook_impl.so", "libmain_hook.so"):
            if not (BIN / lib).exists():
                continue
            run([strip, "--strip-unneeded", "-o", work / lib, BIN / lib])
            apk.write(work / lib, f"lib/{ABI}/{lib}")

    aligned = work / "aligned.apk"
    run([tool(tools, "zipalign"), "-P", "16", "-f", "4", unaligned, aligned]) # 16 KB pages (Android 15+ devices)
    keystore = KEYSTORE
    keystore.parent.mkdir(parents=True, exist_ok=True)
    if not keystore.exists():
        run([jdk / "bin" / "keytool", "-genkeypair", "-keystore", keystore, "-storepass", "android", "-keypass", "android",
             "-alias", "ghr", "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000", "-dname", "CN=GHR debug"], env=env)
    apk = BUILD / f"GHR-v{name}-Android-arm64{'-stub' if stub else ''}.apk"
    run([tool(tools, "apksigner"), "sign", "--ks", keystore, "--ks-pass", "pass:android", "--ks-key-alias", "ghr",
         "--out", apk, aligned], env=env)
    run([tool(tools, "apksigner"), "verify", apk], env=env)
    print(f"{apk} ({apk.stat().st_size // (1 << 20)} MB, {count} resource files{', STAND-IN game code' if stub else ''})")


def main(argv):
    steps = [a for a in argv if not a.startswith("-D")]
    extra = [a for a in argv if a.startswith("-D")]
    step = steps[0] if steps else "all"
    if step not in ("configure", "build", "package", "all"):
        fail(__doc__)
    if step in ("configure", "all"):
        configure(extra)
    if step in ("build", "all"):
        build()
    if step in ("package", "all"):
        package()


if __name__ == "__main__":
    main(sys.argv[1:])
