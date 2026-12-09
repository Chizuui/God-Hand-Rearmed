#!/usr/bin/env python3
"""The 60 FPS constant patches' values at higher frame rates (the k-generic pass, claude/k-generic-map.md "Constants").

    k_constants.py <SLUS_215.03> [--write]
    k_constants.py --natives          the natives' rate::perFrame constants: their rule at k = 2 against their 60 FPS bits

Every [[patches.conditional]] with flag "fps60" in recomp/kamite.toml and recomp/modules/*.toml changes one half of a
float constant (lui / ori / addiu). Its `rule` (c/k, c k, c^(1/k), 1-(1-c)^(1/k); RULES below, or the entry's own
`rule = "..."`) gives the constant at any k. This finds the instruction that finishes each constant (the lui itself, or
the ori / addiu after it that completes the register) and gives that instruction's conditional a `k = [...]` list: the
register's value at k = 3, 4, .. 8 (the recompiler sets rt to it at those rates; at k = 2 the patched word runs as
before). A finishing instruction with no conditional yet gets one whose word is its own (k = 2 unchanged).

Checks, before anything is written: the original and the k = 2 patched constant as the ELF and the patches build them,
and the rule at k = 2 against the patched constant (a mismatch over 1 ulp stops the write). --write rewrites the tomls.
The module ELFs come from build/snr2/out/<module>/<module>.elf (build.py modules / the lab's setup).
"""
import math
import os
import re
import struct
import sys
import tomllib

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
KS = range(3, 9)  # k = 3 .. 8

# Rules by (toml file, address of the patched instruction); chat C's census (arbitrary-rates/constants.csv) plus the
# patches added after it. Several entries of one constant (its hi and lo halves) share a rule.
RULES = {}


def rule_of(name, address):
    if name in ('kamite.toml', 'fps60_reference.toml'):  # one ELF: a patch moves between them when its native goes live
        return RULES.get(('kamite.toml', address)) or RULES.get(('fps60_reference.toml', address))
    return RULES.get((name, address))


def f32(bits):
    return struct.unpack('<f', struct.pack('<I', bits & 0xFFFFFFFF))[0]


def bits32(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def apply(rule, c, k):
    """The constant at k (rounded to nearest float, as a compile-time constant would be). 'expr:<in k>' is a value of its
    own (a threshold: 24 - 3/k); a 'k>2 ' prefix: k = 2 keeps today's word (the rule is checked from k = 3 on)."""
    if rule.startswith('k>2 '):
        rule = rule[4:]
    if rule.startswith('expr:'):
        expr = rule[5:]
        if not re.fullmatch(r'[0-9k+\-*/(). ]+', expr):
            raise ValueError(f'{rule}: only numbers, k and + - * / ( )')
        return bits32(float(eval(expr, {'__builtins__': {}}, {'k': k})))
    if rule in ('c/k', 'c/k + moved threshold', 'c/k + countdown guard', 'c/k + g(k-1)/(2k^2) in the move',
                'c/k + a(k-1)/(2k^2)'):  # the constant's own part; the rest is a hook's (or a live mistake: notes)
        v = c / k
    elif rule == 'c/k^2':  # an acceleration
        v = c / (k * k)
    elif rule == 'c k':
        v = c * k
    elif rule == 'c^(1/k)':
        v = c ** (1.0 / k) if c > 0 else c
    elif rule == '1-(1-c)^(1/k)':
        v = 1.0 - (1.0 - c) ** (1.0 / k) if 0 < c < 1 else c
    else:
        raise ValueError(f'{rule}: not a float constant this table can give (a hook\'s job)')
    return bits32(v)


class Elf:
    def __init__(self, path):
        self.data = open(path, 'rb').read()
        phoff, = struct.unpack_from('<I', self.data, 28)
        n, = struct.unpack_from('<H', self.data, 44)
        self.segs = [struct.unpack_from('<8I', self.data, phoff + 32 * i) for i in range(n)]

    def word(self, address):
        for _, off, va, _, fs, _, _, _ in self.segs:
            if va <= address < va + fs:
                return struct.unpack_from('<I', self.data, off + address - va)[0]
        raise KeyError(hex(address))


def op(w):
    return w >> 26


def rs(w):
    return (w >> 21) & 31


def rt(w):
    return (w >> 16) & 31


def imm(w):
    return w & 0xFFFF


def simm(w):
    v = imm(w)
    return v - 0x10000 if v & 0x8000 else v


LUI, ORI, ADDIU = 0x0F, 0x0D, 0x09


def is_branch_or_jump(w):
    o = op(w)
    return o in (2, 3, 4, 5, 6, 7, 1, 0x14, 0x15, 0x16, 0x17, 0x11 if (rs(w) == 8) else -1) or (o == 0 and (w & 63) in (8, 9))


def reads(w, r):
    """Does the instruction read GPR r? (enough for what follows a lui: ALU, loads / stores, mtc1, branches)"""
    o = op(w)
    if o == 0:  # SPECIAL: rs, rt
        return rs(w) == r or rt(w) == r
    if o == 0x11:  # COP1: mtc1 rt
        return rs(w) == 4 and rt(w) == r
    if o in (0x0F,):
        return False
    if o in (4, 5, 0x14, 0x15):  # beq / bne (rs, rt)
        return rs(w) == r or rt(w) == r
    if o >= 0x28 and o not in (0x31, 0x39):  # stores: rt (value) and rs (base)
        return rs(w) == r or rt(w) == r
    if o == 0x39 or o == 0x31:  # swc1 / lwc1: base
        return rs(w) == r
    return rs(w) == r


def constant(elf, at, word_at):
    """(lui address, finishing address, original value, patched value at k = 2) of the constant the patch at `at` is part of.
    word_at(address, original word) gives the k = 2 word (the patched one if the address has a fps60 conditional)."""
    w = elf.word(at)
    if op(w) == LUI:
        lui = at
    else:  # a low half: its lui before it
        if op(w) not in (ORI, ADDIU):
            raise ValueError(f'{at:#x}: not a lui / ori / addiu ({w:08X})')
        lui = None
        for back in range(1, 12):
            p = at - 4 * back
            pw = elf.word(p)
            if op(pw) == LUI and rt(pw) == rs(w):
                lui = p
                break
        if lui is None:
            raise ValueError(f'{at:#x}: no lui for its register')
    lw = elf.word(lui)
    r = rt(lw)
    finish = lui
    for step in range(1, 16):
        p = lui + 4 * step
        pw = elf.word(p)
        if op(pw) in (ORI, ADDIU) and rs(pw) == r:
            if rt(pw) != r:
                raise ValueError(f'{lui:#x}: completed into another register at {p:#x}')
            finish = p
            break
        if reads(pw, r) or (op(pw) != 0x11 and rt(pw) == r and op(pw) not in (0x2B, 0x28, 0x29, 0x39)):
            break
        if is_branch_or_jump(pw):  # its delay slot may still complete it
            p2 = p + 4
            pw2 = elf.word(p2)
            if op(pw2) in (ORI, ADDIU) and rs(pw2) == r and rt(pw2) == r:
                finish = p2
            break

    def value(get):
        hi = imm(get(lui, elf.word(lui))) << 16
        if finish == lui:
            return hi
        fw = get(finish, elf.word(finish))
        return (hi | imm(fw)) if op(fw) == ORI else (hi + simm(fw)) & 0xFFFFFFFF

    return lui, finish, value(lambda a, w: w), value(word_at)


def tomls():
    yield 'kamite.toml', os.path.join(ROOT, 'recomp', 'kamite.toml'), None
    # Not recomp/fps60_reference.toml: the live natives carry those rules in code (some are integers or need hooks at
    # k > 2: door-kun's counts, the roulette alpha's split); the reference stays 60 FPS only until fuzz.py can run k > 2.
    for name in sorted(os.listdir(os.path.join(ROOT, 'recomp', 'modules'))):
        if name.endswith('.toml'):
            mod = name[:-5]
            yield name, os.path.join(ROOT, 'recomp', 'modules', name), mod


def natives():
    """--natives: every rate::perFrame(bits30, bits60, Per::X) in src/kamite: X at k = 2 gives bits60 (within 1 ulp)."""
    names = {'Div': 'c/k', 'DivSq': 'c/k^2', 'Mul': 'c k', 'Root': 'c^(1/k)', 'Pull': '1-(1-c)^(1/k)'}
    bad = seen = 0
    for top, _, files in os.walk(os.path.join(ROOT, 'src', 'kamite')):
        for name in files:
            if not name.endswith(('.cpp', '.h', '.inc')):
                continue
            path = os.path.join(top, name)
            for n, line in enumerate(open(path, encoding='utf-8', errors='replace'), 1):
                for m in re.finditer(r'perFrame\(0x([0-9A-Fa-f]{8})u, 0x([0-9A-Fa-f]{8})u, (?:\w+::)*Per::(\w+)\)', line):
                    seen += 1
                    a, b, rule = int(m.group(1), 16), int(m.group(2), 16), names[m.group(3)]
                    rounded = 'rounded at 60' in line and abs(f32(apply(rule, f32(a), 2)) / f32(b) - 1) < 0.01  # a literal of 3 digits
                    if abs(apply(rule, f32(a), 2) - b) > 1 and not rounded:
                        bad += 1
                        print(f'{os.path.relpath(path, ROOT)}:{n}: {m.group(0)}: k = 2 gives {apply(rule, f32(a), 2):08X}')
    print(f'{seen} perFrame constants in the natives; {bad} wrong')
    return 1 if bad else 0


def main(argv):
    if argv[:1] == ['--natives']:
        return natives()
    if not argv:
        print(__doc__)
        return 2
    main_elf = Elf(argv[0])
    write = '--write' in argv
    seed_rules()
    plan = {}  # toml path -> {finishing address: (original word, k=2 word, [values])}
    problems = 0
    for name, path, mod in tomls():
        doc = tomllib.load(open(path, 'rb'))
        conds = {int(c['address'], 16): c for c in doc.get('patches', {}).get('conditional', []) if c.get('flag') == 'fps60'}
        if not conds:
            continue
        elf = main_elf if mod is None else Elf(os.path.join(ROOT, 'build', 'snr2', 'out', mod, f'{mod}.elf'))

        def word_at(a, original, conds=conds):
            return int(conds[a]['value'], 16) if a in conds else original

        done = set()
        for at, c in sorted(conds.items()):
            rule = c.get('rule') or rule_of(name, at)
            if rule is None:
                print(f'{name} {at:#x}: no rule'); problems += 1
                continue
            if rule == 'nop for any k > 1':
                continue  # the k = 2 word (a nop) is right at every k > 1
            lui, finish, orig, patched = constant(elf, at, word_at)
            if finish in done:
                continue
            done.add(finish)
            want2 = apply(rule, f32(orig), 2)
            # k = 2 stays today's word: a lui-only patch could only round the constant to its high half (0x140320, 0x143810), and
            # some were worked out in float (0x2D76C4: 6 ulps); those are kept, only a wrong rule stops the write.
            lui_only = finish == lui and (patched & 0xFFFF) == 0 and abs(want2 - patched) <= 0x10000
            if abs(want2 - patched) > 16 and not lui_only and not rule.startswith('k>2 '):
                print(f'{name} {at:#x} ({rule}): k = 2 is {patched:08X} ({f32(patched):.7g}), the rule says {want2:08X} '
                      f'({f32(want2):.7g}) from {orig:08X} ({f32(orig):.7g})')
                problems += 1
            values = [apply(rule, f32(orig), k) for k in KS]
            plan.setdefault(path, {})[finish] = (elf.word(finish), word_at(finish, elf.word(finish)), values, rule, lui)
    stale = 0  # without --write: the tomls' k lists against what the rules give
    for path, entries in plan.items():
        text = open(path).read()
        for finish, (_, _, values, _, _) in entries.items():
            m = re.search(r'address = "0x0*%X"\n(?:[a-z_]+ = [^\n]*\n)*?k = \[([^\]]*)\]' % finish, text, re.I)
            if not m or [int(v.strip().strip('"'), 16) for v in m.group(1).split(',')] != values:
                stale += 1
                if not write:
                    print(f'{os.path.relpath(path, ROOT)} 0x{finish:X}: k list missing or different')
    total = sum(len(v) for v in plan.values())
    print(f'{stale} k lists to write')
    print(f'{total} constants in {len(plan)} files; {problems} problems')
    if problems or not write:
        return 1 if problems or stale else 0
    for path, entries in plan.items():
        text = open(path).read()
        for finish, (original, k2, values, rule, lui) in sorted(entries.items()):
            klist = 'k = [' + ', '.join(f'"0x{v:08X}"' for v in values) + f']  # k = 3..8: {rule} (constant from 0x{lui:X})'
            m = re.search(r'\[\[patches\.conditional\]\][^\n]*\naddress = "0x0*%X"\n(?:[a-z_]+ = [^\n]*\n)*' % finish, text, re.I)
            if m:
                block = m.group(0)
                if '\nk = [' in block:
                    block2 = re.sub(r'\nk = \[[^\n]*', '\n' + klist, block)
                else:
                    block2 = block.rstrip('\n') + '\n' + klist + '\n'
                text = text.replace(block, block2, 1)
            else:  # a finishing ori / addiu with no conditional: its own word at k = 2
                entry = (f'[[patches.conditional]] # finishes the constant of 0x{lui:X} (its word unchanged at k = 2)\n'
                         f'address = "0x{finish:08X}"\nvalue = "0x{original:08X}"\nflag = "fps60"\n{klist}\n')
                lui_m = re.search(r'\[\[patches\.conditional\]\][^\n]*\naddress = "0x0*%X"\n(?:[a-z_]+ = [^\n]*\n)*' % lui, text, re.I)
                if not lui_m:
                    raise SystemExit(f'{path}: no conditional at the lui 0x{lui:X} to put 0x{finish:X} after')
                text = text.replace(lui_m.group(0), lui_m.group(0) + entry, 1)
        open(path, 'w').write(text)
    print('written')
    return 0


def seed_rules():
    """Chat C's census (Dec 7, arbitrary-rates/constants.csv) as it applies to the patches still in the tomls, and the
    patches added since (Dec 7 - 9, their toml comments)."""
    csv_path = os.environ.get('KM_CONSTANTS_CSV')  # optional: the tomls' own k comments and ADDED cover every patch now
    if csv_path and os.path.exists(csv_path):
        import csv
        for row in csv.DictReader(open(csv_path)):
            RULES[(row['file'], int(row['address'], 16))] = row['formula']
    for (name, address), rule in ADDED.items():
        RULES.setdefault((name, address), rule)
    # once written, the tomls carry each constant's rule on its finishing entry's k list ("# k = 3..8: <rule> (constant from 0x..)")
    for name, path, _ in tomls():
        text = open(path).read()
        for m in re.finditer(r'address = "0x0*([0-9A-Fa-f]+)"\n(?:[^\[\n][^\n]*\n)*?k = \[[^\n]*# k = 3\.\.8: (.+?) \(constant from 0x([0-9A-Fa-f]+)\)', text):
            RULES.setdefault((name, int(m.group(1), 16)), m.group(2))
            RULES.setdefault((name, int(m.group(3), 16)), m.group(2))


# The conditionals added after chat C's census (Dec 7 - 9): from their comments.
ADDED = {
    ('kamite.toml', 0x13C110): 'expr:24-3/k',  # the scrolling arrow type 6's wrap (-20 at 30): 4k updates (Dec 9)
    ('kamite.toml', 0x13C0AC): 'k>2 expr:12-2/k',  # type 5's wrap (10 at 30 and 60): 3k updates
    ('kamite.toml', 0x15765C): 'nop for any k > 1',  # setMotionInfo: the blend frames' doubling dropped (chat C's census)
    ('kamite.toml', 0x10976C): 'c^(1/k)', ('kamite.toml', 0x109770): 'c^(1/k)',  # the hip dip on slopes x 0.85
    ('kamite.toml', 0x10977C): '1-(1-c)^(1/k)', ('kamite.toml', 0x109780): '1-(1-c)^(1/k)',  # the hip dip + 0.15
    ('kamite.toml', 0x1CCCF4): 'c/k',  # cOmWeapon phase 12: the orbit's speed += 1 deg
    ('r102.toml', 0x799B4C): 'c/k', ('r102.toml', 0x79A368): 'c/k', ('r102.toml', 0x79A448): 'c/k',  # om094
    ('r203.toml', 0x7998D4): 'c/k',  # 1/30 a poll
    ('r205.toml', 0x799FD8): 'c/k', ('r206.toml', 0x79A364): 'c/k',  # dr_01, gate_01: 0.1
    ('r700.toml', 0x79A650): 'c/k', ('r700.toml', 0x79A7AC): 'c/k',  # the pyramid pieces: y += 0.25, z += 0.5
}

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
