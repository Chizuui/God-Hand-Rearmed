#!/usr/bin/env python3
"""Which steps of the enemies' handlers begin by starting a motion (src/kamite/fps60_setup_steps.inc, step_hold.cpp).

From each step's first blocks (fallthrough_census.py) every path is followed, both ways at each branch and through the
jump tables by kind, to its first motion call: func_002A8578 (starts a motion) or moveMotion (runs on). A step counts when
every path starts one.

    setup_census.py <SLUS_215.03> recomp/kamite_functions.csv > src/kamite/fps60_setup_steps.inc
    setup_census.py <SLUS_215.03> recomp/kamite_functions.csv --list     each phase: set / move / mixed steps
"""
import sys
from fallthrough_census import Elf, Fn, MAXSTEP, analyse, functions, sx16
START, MOVE = 0x2A8578, 0x157C18
TABLES = ((0, 0x3BF1C8, 174), (1, 0x3BF738, 40), (2, 0x3BF878, 5))


def table(fn, a):
    """the targets of the jump table `jr` at a (sltiu rX, rY, n ... lui / addiu base ... lw, jr), or None"""
    n = base = None; hi = {}
    for b in range(max(fn.start, a - 64), a, 4):
        w = fn.w(b); op = w >> 26; rs, rt = w >> 21 & 31, w >> 16 & 31
        if op == 0xB: n = w & 0xFFFF
        elif op == 0xF: hi[rt] = (w & 0xFFFF) << 16
        elif op == 9 and rs in hi and rs == rt: base = (hi[rs] + sx16(w)) & 0xFFFFFFFF
        elif op == 9 and rs in hi: base = (hi[rs] + sx16(w)) & 0xFFFFFFFF
    if n is None or base is None or n > 256: return None
    t = [fn.elf.u32(base + 4 * i) for i in range(n)]
    return t if all(x is not None and fn.start <= x < fn.end for x in t) else None


def first(fn, blocks):
    """what the paths from these blocks come to first: 'set', 'move', 'ret' (neither), '?' (a jump not followed)"""
    out, seen, todo = set(), set(), list(blocks)
    while todo:
        a = todo.pop()
        while a not in seen:
            seen.add(a)
            if not fn.start <= a < fn.end: out.add('?'); break
            w = fn.w(a); op = w >> 26; fnc = w & 63
            if op == 3:
                t = (w & 0x3FFFFFF) << 2
                if t in (START, MOVE): out.add('set' if t == START else 'move'); break
                a += 8; continue
            if op == 0 and fnc == 8:
                if w >> 21 & 31 == 31: out.add('ret'); break
                t = table(fn, a)
                if t is None: out.add('?')
                else: todo += t
                break
            if op == 2: a = (w & 0x3FFFFFF) << 2; continue
            if op in (1, 4, 5, 6, 7, 20, 21, 22, 23) or op == 0x11 and w >> 21 & 31 == 8:
                t = a + 4 + 4 * sx16(w)
                if op == 4 and w >> 16 & 0x3FF == 0: a = t; continue  # b
                todo.append(t); a += 8; continue
            a += 4
    return out


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 1
    elf = Elf(argv[0]); ends = {a: (b, n) for a, b, n in functions(argv[1])}; cache = {}
    for mode, at, count in TABLES:
        rows = []
        for p in range(count):
            f = elf.u32(at + 8 * p + 4)
            if f not in cache:
                cache[f] = {}
                if f in ends:
                    fn = Fn(elf, f, *ends[f]); entry = analyse(fn)[0]
                    cache[f] = {t: first(fn, entry[t]) for t in range(MAXSTEP) if entry[t]}
            rows.append((p, f, cache[f]))
        if '--list' in argv:
            for p, f, c in rows:
                print(f'{mode}/{p} 0x{f:X} ' + ' '.join(f"{t}:{'+'.join(sorted(k))}" for t, k in c.items() if t < 16))
        else:
            print(f'// setup_census.py: mode {mode}, the steps of each phase that begin by starting a motion (bit = step)')
            print(f'constexpr uint32_t kSetupSteps{mode}[] = {{')
            m = [sum(1 << t for t, k in c.items() if k == {'set'} and t < 32) for _, _, c in rows]
            for i in range(0, count, 12): print('    ' + ' '.join(f'0x{x:X}u,' for x in m[i:i + 12]))
            print('};')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
