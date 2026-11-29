#!/usr/bin/env python3
"""The state changes that fall straight into the new step (claude/fps60-notes.md family 10, Nov 29).

A handler with a step jump table on +0x2F6 often sets things up in one step, stores step + 1 and runs on into the
next step's code in the same frame (setup step 2k, run step 2k + 1). At 30 that frame is the new step's first; at 60
the enemy step hold (frame_patches.cpp enemyStepHold) held the next vblank, so the new step lost half a 30 FPS frame
of its own work (a float timer by the rate, a move by the rate: the demon's blink in LEVELDIE_DEMON_ORB lasted 3
frames for 2, Elvis's dash lost a half step). Lists every `sb rX,0x2F6(sN)` whose stored step t (a constant, or the
case's own + 1) is followed, with no conditional branch or call, by case t's entry (unconditional branches followed,
at most 10 instructions). Stores in a branch delay slot are left out (a hook there is refused): they keep the hold.

    fallthrough_census.py <SLUS_215.03> recomp/kamite_functions.csv [--toml]

--toml prints the [[patches.hooks]] block (an observer before each store: frame_patches.cpp stepFallThrough).
Needs rabbitizer (pip install rabbitizer).
"""
import bisect, csv, struct, sys
import rabbitizer

RANGES = ((0x10A000, 0x128000, "Gene's states"), (0x208000, 0x290000, "the common enemy code"))
REG = {16: 's0', 17: 's1', 18: 's2', 19: 's3', 2: 'v0', 3: 'v1', 4: 'a0', 5: 'a1'}


def load(elf, functions):
    d = open(elf, 'rb').read()
    phoff, phnum = struct.unpack_from('<I', d, 0x1C)[0], struct.unpack_from('<H', d, 0x2C)[0]
    segs = []
    for i in range(phnum):
        t, off, va, pa, fs, ms, fl, al = struct.unpack_from('<8I', d, phoff + 32 * i)
        if t == 1:
            segs.append((va, off, fs))

    def u32(a):
        for va, off, fs in segs:
            if va <= a < va + fs:
                return struct.unpack_from('<I', d, off + a - va)[0]
        return 0
    starts = []
    with open(functions, newline='') as f:
        for row in csv.reader(f):
            try:
                starts.append(int(row[1], 16))
            except (ValueError, IndexError):
                pass
    return u32, sorted(set(starts))


def census(u32, starts, lo, hi):
    def ins(a):
        return rabbitizer.Instruction(u32(a), vram=a, category=rabbitizer.InstrCategory.R5900)

    def table(f, e):
        a = f
        while a < min(e, f + 0x200):
            i = ins(a)
            if i.getOpcodeName() == 'lbu' and (i.getProcessedImmediate() & 0xFFFF) == 0x2F6:
                n = hi16 = lo16 = None
                for b in range(a + 4, a + 64, 4):
                    j = ins(b)
                    op = j.getOpcodeName()
                    if op == 'sltiu' and n is None:
                        n = j.getProcessedImmediate()
                    if op == 'lui':
                        hi16 = j.getProcessedImmediate() & 0xFFFF
                    if op == 'addiu' and hi16 is not None and lo16 is None and j.getProcessedImmediate() != 1:
                        lo16 = j.getProcessedImmediate()
                    if op == 'jr':
                        if n and n <= 40 and hi16 is not None and lo16 is not None:
                            base = ((hi16 << 16) + lo16) & 0xFFFFFFFF
                            ents = {s: u32(base + 4 * s) for s in range(n)}
                            if all(f <= v < e for v in ents.values()):
                                return ents
                        break
            a += 4
        return None

    def reaches(a, e, target, budget=10):
        while budget > 0:
            if a == target:
                return True
            if not (lo <= a < e):
                return False
            i = ins(a)
            if i.isBranch() or i.isJump():
                if not (i.isUnconditionalBranch() or i.getOpcodeName() == 'j'):
                    return False
                return a + 4 == target or reaches(i.getBranchVramGeneric(), e, target, budget - 2)
            if i.isFunctionCall():
                return False
            a += 4
            budget -= 1
        return False

    def stored(a, f):
        rx = ins(a).rt.value
        if rx == 0:
            return ('c', 0)
        for b in range(a - 4, max(f, a - 40) - 4, -4):
            j = ins(b)
            dst = j.getDestinationGpr()
            if dst is None or dst.value != rx:
                continue
            op = j.getOpcodeName()
            if op in ('addiu', 'ori') and j.rs.value == 0:
                return ('c', j.getProcessedImmediate())
            if op == 'addiu' and j.getProcessedImmediate() == 1:
                src = j.rs.value
                for c in range(b - 4, max(f, b - 32) - 4, -4):
                    k = ins(c)
                    if k.getOpcodeName() == 'lbu' and (k.getProcessedImmediate() & 0xFFFF) == 0x2F6 and k.rt.value == src:
                        return ('inc',)
                    kd = k.getDestinationGpr()
                    if kd is not None and kd.value == src:
                        return None
            return None
        return None

    sites = []
    for idx, f in enumerate(starts):
        if not (lo <= f < hi):
            continue
        e = starts[idx + 1] if idx + 1 < len(starts) else f + 0x4000
        ents = table(f, e)
        if not ents:
            continue
        order = sorted(ents.items(), key=lambda kv: kv[1])
        for a in range(f, e, 4):
            i = ins(a)
            if i.getOpcodeName() != 'sb' or (i.getProcessedImmediate() & 0xFFFF) != 0x2F6:
                continue
            prev = ins(a - 4)
            if prev.isBranch() or prev.isJump():
                continue  # in a delay slot: no hook there, the hold stays
            v = stored(a, f)
            if v is None:
                continue
            case = max((s for s, at in order if at <= a), default=None, key=lambda s: ents[s])
            t = v[1] if v[0] == 'c' else (case + 1 if case is not None else None)
            if t not in ents or (v[0] == 'inc' and not (ents.get(t - 1, -1) <= a < ents[t])):
                continue
            if reaches(a + 4, e, ents[t]):
                sites.append((a, f, t, i.rs.value, i.rt.value))
    return sites


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 1
    u32, starts = load(argv[0], argv[1])
    toml = '--toml' in argv
    total = 0
    for lo, hi, label in RANGES:
        sites = census(u32, starts, lo, hi)
        total += len(sites)
        if toml:
            print(f"# {label}: {len(sites)} stores")
            for a, f, t, base, val in sites:
                print(f"[[patches.hooks]] # func_{f:08X} -> step {t}")
                print(f'address = "0x{a:08X}"')
                print(f'hook = "km_fps60_step_ft_{REG[base]}_{REG[val]}"')
                print('flag = "fps60"')
        else:
            print(f"{label}: {len(sites)} fall-through stores in {len(set(s[1] for s in sites))} functions")
    if not toml:
        print(f"total {total}")
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
