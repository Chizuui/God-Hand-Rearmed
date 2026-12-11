#!/usr/bin/env python3
"""The flying pieces' position steps (F2, Dec 11; claude/native-60-map.md "Fix candidates", claude/f1-map.md "The debris fall").

A broken prop's pieces (the debris records: pos +0x00, rot +0x10, vel +0x20, spin +0x30, scale +0x40, matrix +0x50, gravity
+0x58) fly every update: pos += vel x rate, rot += spin x rate, then vel.y += gravity x rate, with rate = cEmManage_GetSpeedRate
(1 / k of the 30 FPS step). k steps of that order fall g (k - 1) / (2 k) further than one 30 FPS frame's (k = 2: g / 4).
The fix (frame_patches.cpp debrisArc, the natives' rate::rateArcTerm) adds the arc's height term to the position's y before it
is stored, so every update lies on the 30 FPS frame's arc.

This finds, in every function that calls cEmManage_GetSpeedRate (0x292F50), the step's shape and its registers:

    lwc1 fG, G(b); lwc1 fV, V(b); mul.s fT, fG, fR; add.s fV, fV, fT; swc1 fV, V(b)     G = V + 0x34 (gravity, vel.y)
    vadd.xyz vfN, vfN, vfM; sqc2 vfN, P(b)                                               P = V - 0x24 (the position)

where fR holds GetSpeedRate's return (mov.s fR, f0 after the call) and the sqc2 is the last store to P(b) before the
gravity. The hook goes on that sqc2 (before it).

    debris_census.py <SLUS_215.03> recomp/kamite_functions.csv            the list, with the evidence
    debris_census.py <SLUS_215.03> recomp/kamite_functions.csv --toml     the [[patches.hooks]] block (kamite.toml;
                                                                         tools/native/fps60_reference.py moves the live
                                                                         natives' entries)
    debris_census.py <SLUS_215.03> recomp/kamite_functions.csv --inc      src/kamite/fps60_debris_sites.inc

A function with the gravity step it can't read fails the run (exit 1): read it by hand and teach it. Needs rabbitizer.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import halved_rate_census as hrc
import rabbitizer

GET_SPEED_RATE = 0x292F50
GPR = {n: i for i, n in enumerate(['zero', 'at', 'v0', 'v1', 'a0', 'a1', 'a2', 'a3', 't0', 't1', 't2', 't3', 't4', 't5', 't6',
                                   't7', 's0', 's1', 's2', 's3', 's4', 's5', 's6', 's7', 't8', 't9', 'k0', 'k1', 'gp', 'sp',
                                   'fp', 'ra'])}


def disasm(elf, a):
    rabbitizer.config.regNames_gprAbiNames = rabbitizer.Abi.O32
    return rabbitizer.Instruction(elf.u32(a), vram=a, category=rabbitizer.InstrCategory.R5900).disassemble()


def mem(op):  # "0x14($s0)" -> (0x14, 's0')
    m = re.fullmatch(r'(-?0x[0-9A-Fa-f]+|\d+)\(\$(\w+)\)', op)
    return (int(m.group(1), 0), m.group(2)) if m else None


def parse(d):
    parts = d.replace(',', ' ').split()
    return parts[0], [p.lstrip('$') if not p.startswith(('-', '0x')) and '(' not in p else p for p in parts[1:]]


def scan(elf, start, end, name):
    """[(site, base, pos, rate fpr, vf)] for one function; raises on a gravity step it can't read."""
    ins = [(a, *parse(disasm(elf, a))) for a in range(start, end, 4)]
    found = []
    for i, (_, op, regs) in enumerate(ins):
        if op != 'mul.s':
            continue
        loads = {x[2][0]: mem(x[2][1]) for x in ins[max(0, i - 3):i] if x[1] == 'lwc1'}
        fg = next((r for r in regs[1:] if r in loads), None)
        if fg is None:
            continue
        fr, ft, g = regs[2] if regs[1] == fg else regs[1], regs[0], loads[fg]
        add = next((x for x in ins[i + 1:i + 4] if x[1] == 'add.s' and ft in x[2][1:]), None)
        if add is None or not g:
            continue
        fv = add[2][0]
        v = loads.get(fv)
        store = next((x for x in ins[i + 1:i + 9] if x[1] == 'swc1' and x[2][0] == fv), None)  # (a c.lt.s / bc1f between)
        if not (v and store and g[1] == v[1] and mem(store[2][1]) == v and g[0] == v[0] + 0x34):
            continue
        if add[2] != [fv, fv, ft]:
            raise ValueError(f'{name}: the gravity step at {ins[i][0]:06X} is not the known shape')
        base, pos = v[1], v[0] - 0x24
        # the record's base may be another register + an offset (daddu base, rX, zero after addiu rX, rY, c: func_001A6558)
        wanted = {(pos, base)}
        for j in range(i - 1, -1, -1):
            a, o, r = ins[j]
            if r and r[0] == base and o != 'sqc2' and o != 'swc1' and o != 'sw' and o != 'sq':
                if o == 'daddu' and r[2] == 'zero':
                    for k2 in range(j, max(-1, j - 4), -1):  # the delay slot may hold it: look at the jal's own line too
                        if ins[k2][1] == 'addiu' and ins[k2][2][0] == r[1]:
                            wanted.add((pos + int(ins[k2][2][2], 0), ins[k2][2][1]))
                            break
                break
        # the last sqc2 to the position before it, after a vadd.xyz into the same VF
        site = vf = None
        for j in range(i - 1, -1, -1):
            a, o, r = ins[j]
            if o == 'sqc2' and mem(r[1]) in wanted:
                pos, base = mem(r[1])
                _, prev_o, prev_r = ins[j - 1]
                if prev_o != 'vadd.xyz' or prev_r[0] != r[0]:
                    raise ValueError(f'{name}: the position store at {a:06X} does not follow a vadd.xyz into {r[0]}')
                site, vf = a, r[0]
                break
        if site is None:
            raise ValueError(f'{name}: no position store before the gravity step at {ins[i][0]:06X}')
        # the hook changes vfN's y before the store: vfN must be written again before anything reads it
        k2 = next(n for n, x in enumerate(ins) if x[0] == site) + 1
        while k2 < len(ins) and vf not in ins[k2][2]:
            k2 += 1
        if k2 == len(ins) or ins[k2][1] != 'lqc2' or ins[k2][2][0] != vf:
            raise ValueError(f'{name}: {vf} is read after the position store at {site:06X}')
        # fR holds GetSpeedRate's return: a mov.s fR, f0 after a jal GetSpeedRate, and no other write to fR up to the step
        rate_at = None
        for j in range(i - 1, -1, -1):
            a, o, r = ins[j]
            if r and r[0] == fr and o not in ('swc1', 'sqc2', 'c.lt.s', 'c.le.s', 'c.eq.s'):
                if o == 'mov.s' and r[1] == 'f0' and any(x[1] == 'jal' and int(x[2][0].replace('func_', '0x'), 16) ==
                                                           GET_SPEED_RATE for x in ins[max(0, j - 3):j]):
                    rate_at = a
                break
        if rate_at is None:
            raise ValueError(f'{name}: {fr} at {ins[i][0]:06X} is not GetSpeedRate\'s return')
        if base not in GPR or not fr.startswith('f') or not vf.startswith('vf'):
            raise ValueError(f'{name}: registers {base} / {fr} / {vf}')
        found.append((site, base, pos, int(fr[1:]), int(vf[2:]), name, ins[i][0], rate_at))
    return found


def sites(elf, fns):
    callers = set()
    for start, end, name in fns:
        for a in range(start, end, 4):
            w = elf.u32(a)
            if w >> 26 == 3 and (w & 0x3FFFFFF) << 2 == GET_SPEED_RATE:
                callers.add((start, end, name))
                break
    out = []
    for start, end, name in sorted(callers):
        out += scan(elf, start, end, name)
    return sorted(out)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    elf, fns = hrc.Elf(argv[0]), hrc.functions(argv[1])
    try:
        found = sites(elf, fns)
    except ValueError as e:
        print(f'cannot read: {e}', file=sys.stderr)
        return 1
    if '--toml' in argv:
        print('# 60 FPS, the flying pieces (F2, Dec 11; frame_patches.cpp debrisArc): before the position\'s sqc2, its y on the')
        print('# 30 FPS frame\'s arc. Generated: tools/fps60/debris_census.py <SLUS_215.03> recomp/kamite_functions.csv --toml')
        print('# (and --inc)')
        for site, *_rest in found:
            print(f'[[patches.hooks]] # {_rest[4]}')
            print(f'address = "0x{site:08X}"')
            print('hook = "km_fps60_debris_arc"')
            print('flag = "fps60"')
    elif '--inc' in argv:
        print('// debris_census.py --inc: the flying pieces\' position stores (frame_patches.cpp debrisArc), sorted by address:')
        print('// {site (the sqc2), the record\'s base register, the position\'s offset from it, the rate\'s FPR, the position\'s VF}')
        print('constexpr DebrisSite kDebrisSites[] = {')
        for site, base, pos, fr, vf, name, *_ in found:
            print(f'    {{0x{site:06X}u, {GPR[base]}, {pos}, {fr}, {vf}}}, // {name}')
        print('};')
    else:
        for site, base, pos, fr, vf, name, grav, rate_at in found:
            print(f'{site:06X} {name}: sqc2 vf{vf}, {pos:#x}({base}); gravity step {grav:06X}; rate f{fr} from {rate_at:06X}')
        print(f'{len(found)} sites in {len({f[5] for f in found})} functions')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
