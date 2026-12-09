#!/usr/bin/env python3
"""Live against GS-only from one AB run (Replay-Cases-AB.cmd: each case live, then GS-only, back to back).

    python3 -I tools/perf/ab.py <godhand.log> [--top 12] [--textures]

--textures: an AB of the port's own textures (Replay-Cases-AB-Textures.cmd: both runs live, run 1 with them, run 2 with
the GS cache's): the runs told apart by "[native] own textures: 2 / 0" in place of the render mode.

Takes the log's replay processes ("===== GHR.exe run" headers) from the last "[native] render:" lines, 100 of them
(25 cases x 2 rates x 2 modes; --last N for another count). Per process: its mode (the word after "[native] render:"),
its case and rate (the "gs digest" line), the GS thread's CPU ("[native] GS thread CPU:", cycles the thread ran:
the measure that leaves waits and other programs out) and the pc sampler's GSThread busy % with its top functions.
Prints, per rate: GS-only, live and the difference for the CPU per frame (summed over the cases both modes have) and
the busy %, the paired per-case difference (mean, standard deviation, how many cases live is lower), and the busy split
by module and the functions that moved most (the sampler's names; a driver / OS module is not our code).
"""
import collections
import math
import re
import sys

RENDER = re.compile(r"\[native\] render: (\w+)")
DIGEST = re.compile(r"\[native\] gs digest: .*[\\/](.*?\.case)\.(30|60)\.gs\.bin")
CPU = re.compile(r"\[native\] GS thread CPU: ([\d.]+) M cycles over (\d+) frames")
THREAD = re.compile(r'\s+thread \d+ "GSThread": busy ([\d.]+)% of (\d+) samples')
# every sampled thread's CPU (pc_sampler, rung 5 step 6): the game / VU side's share shows here, not on the GS thread
ANYTHREAD = re.compile(r'\s+thread \d+ "([^"]+)": busy [\d.]+% of \d+ samples, cpu ([\d.]+) M cycles')
FUNC = re.compile(r"\s{6}([\d.]+)%  (.*)")
TEX = re.compile(r"\[native\] own textures: (\d)")


def main():
    args = sys.argv[1:]
    top = int(args[args.index("--top") + 1]) if "--top" in args else 12
    textures = "--textures" in args
    labels = ("the GS cache's textures", "own textures") if textures else ("GS-only", "live")
    last = int(args[args.index("--last") + 1]) if "--last" in args else 100
    lines = open(args[0], encoding="utf-8", errors="replace").read().splitlines()
    starts = [i for i, l in enumerate(lines) if RENDER.match(l)]
    if len(starts) < last:
        sys.exit(f"only {len(starts)} replays with a [native] render line in {args[0]}")
    starts = starts[-last:] + [len(lines)]
    runs = {}  # (case, rate, mode) -> dict
    for a, b in zip(starts, starts[1:]):
        mode = RENDER.match(lines[a]).group(1)
        r = {"cpu": 0.0, "frames": 0, "s": 0, "busy": 0.0, "f": collections.Counter(), "t": collections.Counter()}
        key = None
        i = a
        while i < b:
            l = lines[i]
            m = TEX.search(l) if textures else None
            if m:
                mode = "live" if m.group(1) == "2" else "off"
            m = DIGEST.search(l)
            if m:
                key = (m.group(1), m.group(2))
            m = CPU.search(l)
            if m:
                r["cpu"] += float(m.group(1)) * 1e6
                r["frames"] += int(m.group(2))
            m = ANYTHREAD.match(l)
            if m:
                r["t"][m.group(1)] += float(m.group(2)) * 1e6
            m = THREAD.match(l)
            if m:
                s = int(m.group(2))
                r["s"] += s
                r["busy"] += float(m.group(1)) * s / 100
                j = i + 1
                while j < b and FUNC.match(lines[j]):
                    p, f = FUNC.match(lines[j]).groups()
                    r["f"][f] += float(p) * s / 100
                    j += 1
                i = j
                continue
            i += 1
        if key:
            runs[key + (mode,)] = r
    for rate in ("30", "60"):
        cases = sorted({k[0] for k in runs if k[1] == rate and (k[0], rate, "live") in runs and (k[0], rate, "off") in runs})
        if not cases:
            continue
        tot = {m: {"cpu": 0.0, "frames": 0, "s": 0, "busy": 0.0, "f": collections.Counter(), "t": collections.Counter()} for m in ("off", "live")}
        dcpu, dbusy = [], []
        for c in cases:
            o, l = runs[(c, rate, "off")], runs[(c, rate, "live")]
            for m, r in (("off", o), ("live", l)):
                t = tot[m]
                for k in ("cpu", "frames", "s", "busy"):
                    t[k] += r[k]
                t["f"].update(r["f"])
                t["t"].update(r["t"])
            if o["frames"] and l["frames"]:
                dcpu.append(l["cpu"] / l["frames"] / 1e3 - o["cpu"] / o["frames"] / 1e3)
            if o["s"] and l["s"]:
                dbusy.append(100 * l["busy"] / l["s"] - 100 * o["busy"] / o["s"])

        def stats(d):
            if len(d) < 2:
                return "n/a"
            mean = sum(d) / len(d)
            sd = math.sqrt(sum((x - mean) ** 2 for x in d) / (len(d) - 1))
            return f"mean {mean:+.2f}, sd {sd:.2f}, standard error {sd / math.sqrt(len(d)):.2f}, {labels[1]} lower in {sum(1 for x in d if x < 0)} of {len(d)}"

        o, l = tot["off"], tot["live"]
        print(f"== {rate} FPS: {len(cases)} cases, {labels[0]} / {labels[1]} / difference")
        if o["frames"] and l["frames"]:
            co, cl = o["cpu"] / o["frames"] / 1e3, l["cpu"] / l["frames"] / 1e3
            print(f"  GS thread CPU, k cycles a frame  {co:9.1f} {cl:9.1f} {cl - co:+9.1f} ({100 * (cl - co) / co:+.1f}%)")
            print(f"    per case: {stats(dcpu)}")
        else:
            print("  GS thread CPU: no '[native] GS thread CPU' lines (a build before the counter)")
        if o["frames"] and l["frames"] and (o["t"] or l["t"]):
            print(f"  every thread's CPU, k cycles a frame (pc sampler; {labels[0]} / {labels[1]} / difference):")
            names = sorted(set(o["t"]) | set(l["t"]), key=lambda n: -(o["t"][n] + l["t"][n]))
            so = sum(o["t"].values()) / o["frames"] / 1e3
            sl = sum(l["t"].values()) / l["frames"] / 1e3
            print(f"    {'all sampled threads':28s} {so:9.1f} {sl:9.1f} {sl - so:+9.1f} ({100 * (sl - so) / so if so else 0:+.1f}%)")
            for n in names[:8]:
                a, b = o["t"][n] / o["frames"] / 1e3, l["t"][n] / l["frames"] / 1e3
                print(f"    {n[:28]:28s} {a:9.1f} {b:9.1f} {b - a:+9.1f}")
        bo, bl = 100 * o["busy"] / o["s"], 100 * l["busy"] / l["s"]
        print(f"  GS thread busy % (sampled)        {bo:9.2f} {bl:9.2f} {bl - bo:+9.2f}")
        print(f"    per case: {stats(dbusy)}")
        mods = collections.Counter()
        for m in ("off", "live"):
            for f, w in tot[m]["f"].items():
                mods[f.split("!")[0].split("+")[0]] += w
        print("  busy by module (points):")
        for mod, _ in mods.most_common(8):
            a = 100 * sum(w for f, w in o["f"].items() if f.split("!")[0].split("+")[0] == mod) / o["s"]
            b = 100 * sum(w for f, w in l["f"].items() if f.split("!")[0].split("+")[0] == mod) / l["s"]
            print(f"    {mod[:28]:28s} {a:6.2f} {b:6.2f} {b - a:+6.2f}")
        diff = {f: 100 * l["f"][f] / l["s"] - 100 * o["f"][f] / o["s"] for f in set(o["f"]) | set(l["f"])}
        print("  functions that moved most (points):")
        for f in sorted(diff, key=lambda f: -abs(diff[f]))[:top]:
            print(f"    {100 * o['f'][f] / o['s']:6.3f} {100 * l['f'][f] / l['s']:6.3f} {diff[f]:+6.3f}  {f[:90]}")


if __name__ == "__main__":
    main()
