"""Names the offsets in a logs/profile.txt (src/kamite/sampling_profiler.cpp) and adds the samples up by function.

    python -I tools/android/symbolize_profile.py <profile.txt> <folder of the build's unstripped .so files>
        [--symbolizer <llvm-symbolizer>] [--top N]

The libraries must be the ones the APK was packed from (build/android/bin before build_apk.py strips them). Prints, per
thread, the functions with their share of the thread's samples (the program counters' and, below them, the callers'
of the leaf functions, from the link register).
"""
import argparse
import collections
import os
import re
import shutil
import subprocess
import sys

LINE = re.compile(r"^\s+(pc|lr)\s+(\d+)\s+[\d.]+%\s+(\S+)\+0x([0-9a-f]+)(?:\s+\[(\S+?)\+0x[0-9a-f]+\])?$")
THREAD = re.compile(r"^thread (.+?): (\d+) samples")


def symbolizer(given):
    if given:
        return given
    found = shutil.which("llvm-symbolizer")
    if found:
        return found
    ndk = os.environ.get("ANDROID_NDK_HOME")
    if ndk:
        for host in ("windows-x86_64", "linux-x86_64", "darwin-x86_64"):
            for name in ("llvm-symbolizer.exe", "llvm-symbolizer"):
                path = os.path.join(ndk, "toolchains", "llvm", "prebuilt", host, "bin", name)
                if os.path.exists(path):
                    return path
    sys.exit("llvm-symbolizer not found: pass --symbolizer or set ANDROID_NDK_HOME")


def names(tool, library, addresses):
    """address -> function name, one llvm-symbolizer run per library."""
    if not addresses:
        return {}
    text = "\n".join(f"0x{a:x}" for a in addresses) + "\n"
    out = subprocess.run([tool, f"--obj={library}", "--functions=linkage", "--demangle", "--no-inlines", "--output-style=LLVM"],
                         input=text, capture_output=True, text=True).stdout
    result = {}
    blocks = [b for b in out.split("\n\n") if b.strip()]
    for address, block in zip(addresses, blocks):
        first = block.strip().splitlines()[0]
        result[address] = first if first and first != "??" else f"0x{address:x}"
    return result


def main():
    p = argparse.ArgumentParser()
    p.add_argument("profile")
    p.add_argument("libs")
    p.add_argument("--symbolizer")
    p.add_argument("--top", type=int, default=25)
    a = p.parse_args()
    tool = symbolizer(a.symbolizer)

    threads = []  # (name, samples, [(kind, count, module, address)])
    system_names = {}
    for raw in open(a.profile, encoding="utf-8", errors="replace"):
        line = raw.rstrip("\n")
        m = THREAD.match(line)
        if m:
            threads.append((m.group(1), int(m.group(2)), []))
            continue
        m = LINE.match(line)
        if m and threads:
            threads[-1][2].append((m.group(1), int(m.group(2)), m.group(3), int(m.group(4), 16)))
            if m.group(5):  # a phone library's exported symbol, named on the phone (dladdr)
                system_names[(m.group(3), int(m.group(4), 16))] = m.group(5)

    wanted = collections.defaultdict(set)
    for _, _, entries in threads:
        for _, _, module, address in entries:
            if os.path.exists(os.path.join(a.libs, module)):
                wanted[module].add(address)
    named = dict(system_names)
    for module, addresses in wanted.items():
        for address, name in names(tool, os.path.join(a.libs, module), sorted(addresses)).items():
            named[(module, address)] = name

    for thread, samples, entries in threads:
        print(f"\n== {thread}: {samples} samples")
        for kind in ("pc", "lr"):
            by = collections.Counter()
            for k, count, module, address in entries:
                if k == kind:
                    by[f"{module}: {named.get((module, address), hex(address))}"] += count
            if not by:
                continue
            print("  where the time went:" if kind == "pc" else "  callers of the leaf functions:")
            for name, count in by.most_common(a.top):
                print(f"    {100.0 * count / samples:5.1f}%  {name}")


if __name__ == "__main__":
    main()
