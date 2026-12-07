#!/usr/bin/env python3
"""Every collision record of a case at 30 and at 60, on one 30 FPS clock, with the object that owns it (Native 60 FPS,
claude/native-60-map.md "K's breakables case": the way the props were compared, made a tool).

    object_timeline.py <case> <SLUS_215.03> [--all]      (needs numpy; Claude runs it, not the testers)

Reads <case>.30/.60.shapes.csv (test_mode: the collision pool per replay frame), <case>.30/.60.snap.bin (the whole RAM
once a game second) and the ELF. Per record: its owner (record +0x18 = its damage unit, unit +0x30 = the object), the
object's class (its vtable +0x214, the RTTI name before it), group (odd 1..7 = gives damage, even = takes it), when it
appeared / went, and its live spans, all in 30 FPS frames (a 60 frame / 2). Lines where the rates differ come first:
  - a live span of another length (a hit window or flash counted per game update: half as long at 60)
  - a record gone at another time after it went dead (an object released early or late)
  - a record live / gone at one rate only (the replays took different paths: compare Gene's path first)
--all prints the records that agree too. Class -> mode table: the table the class's tick (vtable slot 10) loads
(native-60-map.md "Classes this case touched").
"""
import csv, struct, sys
import numpy as np

WORDS = 0x2000000 // 4


def load_elf(path):
    elf = open(path, "rb").read()
    ph = struct.unpack_from("<I", elf, 0x1C)[0]
    n = struct.unpack_from("<H", elf, 0x2C)[0]
    segs = [struct.unpack_from("<8I", elf, ph + i * 32) for i in range(n)]

    def rd(a, size):
        for s in segs:
            if s[0] == 1 and s[3] <= a < s[3] + s[4]:
                return elf[s[1] + a - s[3]:s[1] + a - s[3] + size]
        return None
    return rd


def class_of(rd, vt, cache={}):
    if vt in cache:
        return cache[vt]
    name = None
    for k in range(4, 0x200, 4):
        b = rd(vt + k, 16)  # the RTTI name follows the vtable
        if b and b[:1].isdigit() and b[1:2] == b"c":
            name = b.split(b"\0")[0].decode(errors="replace").lstrip("0123456789")
            break
    cache[vt] = name
    return name


def snapshots(path):
    d = np.fromfile(path, dtype=np.uint32)
    ram = np.zeros(WORDS, np.uint32)
    out, at = [], 1
    while at + 2 <= d.size:
        f, c = int(d[at]), int(d[at + 1])
        at += 2
        p = d[at:at + 2 * c].reshape(-1, 2)
        at += 2 * c
        ram[p[:, 0]] = p[:, 1]
        out.append((f, ram.copy()))
    return out


def timeline(path, div):
    recs = {}
    for r in csv.DictReader(open(path)):
        t = int(r["frame"]) / div
        e = recs.setdefault(int(r["rec"]), {"first": t, "last": t, "group": r["group"], "spans": [], "on": None,
                                            "pos": (r["x"], r["y"], r["z"])})
        e["last"] = t
        on = r["active"] == "1"
        if on and e["on"] is None:
            e["on"] = t
        if not on and e["on"] is not None:
            e["spans"].append((e["on"], t))
            e["on"] = None
    for e in recs.values():
        if e["on"] is not None:
            e["spans"].append((e["on"], e["last"] + 1.0 / div))
    return recs


def owners(snap_path, rd, records, rate):
    """record -> class name, from the snapshot nearest each record's middle of life."""
    snaps = snapshots(snap_path)
    out = {}
    for rec, e in records.items():
        mid = (e["first"] + e["last"]) / 2 * (2 if rate == 60 else 1)
        f, ram = min(snaps, key=lambda s: abs(s[0] - mid))
        w = lambda a: int(ram[(a & 0x1FFFFFF) >> 2])
        base, stride = w(0x5E8040), w(0x5E8048)
        rec_at = base + rec * stride
        unit = w(rec_at + 0x18)
        obj = w(unit + 0x30) if unit else 0
        vt = w(obj + 0x214) if obj else 0
        out[rec] = (class_of(rd, vt) if vt else None) or ("Gene/enemy?" if obj else "?")
    return out


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    case, elf = argv[1], argv[2]
    rd = load_elf(elf)
    a = timeline(case + ".30.shapes.csv", 1)
    b = timeline(case + ".60.shapes.csv", 2)
    ca = owners(case + ".30.snap.bin", rd, a, 30)
    cb = owners(case + ".60.snap.bin", rd, b, 60)
    end_a = max((e["last"] for e in a.values()), default=0)
    end_b = max((e["last"] for e in b.values()), default=0)
    lines = []
    for rec in sorted(set(a) | set(b)):
        ea, eb = a.get(rec), b.get(rec)
        cls = (ca.get(rec) or cb.get(rec) or "?")
        notes = []
        if not ea or not eb:
            notes.append("at one rate only")
        else:
            la = [round(e - s, 1) for s, e in ea["spans"] if e < end_a]
            lb = [round(e - s, 1) for s, e in eb["spans"] if e < end_b]
            if len(la) != len(lb):
                notes.append(f"live spans {len(la)} / {len(lb)} (different paths?)")
            else:
                for x, y in zip(la, lb):
                    if abs(x - y) >= 0.75:
                        notes.append(f"live {x} / {y} frames" + ("  <-- HALF at 60" if y and abs(x / y - 2) < 0.3 else ""))
            alive = ea["last"] >= end_a - 1 and eb["last"] >= end_b - 1  # still there when the case ends
            if ea["spans"] and eb["spans"] and not alive:
                ga = ea["last"] - ea["spans"][-1][1]
                gb = eb["last"] - eb["spans"][-1][1]
                if abs(ga - gb) >= 0.75:
                    notes.append(f"gone {ga:.1f} / {gb:.1f} frames after its last live span")
            if abs(ea["last"] - eb["last"]) >= 0.75 and not notes and not alive:
                notes.append(f"gone at {ea['last']:.1f} / {eb['last']:.1f}")
        if notes or "--all" in argv:
            e = ea or eb
            lines.append((0 if notes else 1, f"rec {rec:4} {cls:12} group {e['group']} at {','.join(e['pos'])}: "
                          f"30 {ea and (ea['first'], ea['last'], ea['spans'])} | 60 {eb and (eb['first'], eb['last'], eb['spans'])}"
                          + ("\n      " + "; ".join(notes) if notes else "")))
    for _, line in sorted(lines, key=lambda x: x[0]):
        print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
