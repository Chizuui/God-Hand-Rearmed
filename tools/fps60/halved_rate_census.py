#!/usr/bin/env python3
"""The halved-rate record's store sites (claude/f1-map.md "The F1 follow-up batch" A5, claude/halved-rate-handoff.md; Dec 11).

Off cEmManage's list, some objects take the per-update (halved) speed rate into +0x5A8 every update: cEmManage_GetSpeedRate,
or a holder's / owner's +0x5A8. The frame-rate module records each such store (src/kamite/game/halved_rate.h), so the rules
that turn the rate back into the 30 FPS value (SetMotion's first frame, the voices' slow owner) know the object's rate is the
per-update one. This finds every store to +0x5A8 outside Gene's states, the common enemy code (cEm00: on the list) and
cEmManage_Main (the list itself), and where the stored value comes from, by walking the function's paths back from the store:

    gsr       cEmManage_GetSpeedRate's return (times anything: GameWork +0x7A14): per update
    copy      another object's +0x5A8 (the register still holds that object at the store): per update when that object's
              rate is (halvedRate)
    copy0     the same, or GetSpeedRate when the register is 0 (the branches test it: checked here)
    plain     anything else (a constant: the constructor's 1.0): not per update (the record is dropped)

    halved_rate_census.py <SLUS_215.03> recomp/kamite_functions.csv            the list, with the evidence
    halved_rate_census.py <SLUS_215.03> recomp/kamite_functions.csv --toml     the [[patches.hooks]] block (kamite.toml;
                                                                              tools/native/fps60_reference.py moves the
                                                                              live natives' entries)
    halved_rate_census.py <SLUS_215.03> recomp/kamite_functions.csv --inc      src/kamite/fps60_halved_rate_sites.inc

A site it can't read fails the run (exit 1): read it by hand and teach the walk. Needs rabbitizer (pip install rabbitizer).
"""
import bisect
import csv
import struct
import sys

import rabbitizer

CAT = rabbitizer.InstrCategory.R5900
RATE = 0x5A8
GET_SPEED_RATE = 0x292F50  # cEmManage_GetSpeedRate(manager): its rate for this update
GET_PLAYER = 0x2DB6B0      # Gene (for the report only)
SKIP = ((0x108000, 0x128000, "Gene's states"), (0x208000, 0x277000, 'the common enemy code (cEm00: on the list)'),
        (0x290250, 0x290A00, 'cEmManage_Main (the list)'))
KINDS = {'gsr': 0, 'copy': 1, 'copy0': 2, 'plain': 3}  # 'int': an integer store at +0x5A8 (another layout), skipped
ZERO_TESTS = {'beq', 'bne', 'beql', 'bnel', 'beqz', 'bnez', 'beqzl', 'bnezl'}


class Elf:
    def __init__(self, path):
        with open(path, 'rb') as f:
            d = self.d = f.read()
        ph, n = struct.unpack_from('<I', d, 0x1C)[0], struct.unpack_from('<H', d, 0x2C)[0]
        self.segs = [(v[2], v[1], v[4]) for v in (struct.unpack_from('<8I', d, ph + 32 * i) for i in range(n)) if v[0] == 1]

    def u32(self, a):
        for va, off, fs in self.segs:
            if va <= a < va + fs - 3:
                return struct.unpack_from('<I', self.d, off + a - va)[0]
        return None


def functions(path):
    out = []
    with open(path, newline='') as f:
        for row in csv.reader(f):
            try:
                out.append((int(row[1], 16), int(row[2], 16), row[0]))
            except (ValueError, IndexError):
                continue
    out.sort()
    return out


class Fn:
    """One function's instructions and execution points: an address, or ('ret', jal) for the callee's return."""

    def __init__(self, elf, start, end, name):
        self.start, self.end, self.name = start, end, name
        self.ins = {a: rabbitizer.Instruction(elf.u32(a) or 0, vram=a, category=CAT) for a in range(start, end, 4)}
        self.preds = {}
        for a, i in self.ins.items():
            for s, edge in self.succs(a, i):
                self.preds.setdefault(s, []).append((a, edge))

    def succs(self, a, i):
        """(successor point, edge) pairs; edge = (branch address, taken) for a conditional branch's two ways."""
        prev = self.ins.get(a - 4)
        if prev is not None and prev.hasDelaySlot():  # a delay slot: on to where the branch goes
            name = prev.getOpcodeName()
            if prev.isFunctionCall():
                return [(('ret', a - 4), None)]
            if prev.isJrRa() or (prev.isJump() and not prev.isJumpWithAddress() and not prev.isFunctionCall()):
                return []  # jr: leaves (or a jump table: not followed)
            if prev.isUnconditionalBranch() or name in ('j', 'b'):
                return [(self.target(prev), None)]
            return [(self.target(prev), (a - 4, True))] + ([] if prev.isBranchLikely() else [(a + 4, (a - 4, False))])
        if i.hasDelaySlot():
            if i.isBranchLikely():  # the slot runs only when taken
                return [(a + 4, (a, True)), (a + 8, (a, False))]
            return [(a + 4, None)]
        return [(a + 4, None)]

    @staticmethod
    def target(i):
        return i.getInstrIndexAsVram() if i.isJumpWithAddress() else i.getBranchVramGeneric()

    def preds_of(self, p):
        if isinstance(p, tuple):  # a callee's return: after the jal's delay slot
            return [(p[1] + 4, None)]
        out = list(self.preds.get(p, []))
        if p - 8 in self.ins and self.ins[p - 8].isFunctionCall():
            out = [(q, e) for q, e in out if q != p - 4] + [(('ret', p - 8), None)]
        return out


def gpr(r):
    return int(r.value)


def fpr_written(i):
    if i.modifiesFd():
        return int(i.fd.value)
    if i.modifiesFs():
        return int(i.fs.value)
    if i.modifiesFt():
        return int(i.ft.value)
    return None


def gpr_written(i):
    if i.modifiesRd():
        return gpr(i.rd)
    if i.modifiesRt():
        return gpr(i.rt)
    if i.isFunctionCall():
        return 31
    return None


def fdefs(fn, start, reg, seen=None):
    """The definitions of FPR `reg` that reach point `start` (before it runs): [(point, kind, detail)]."""
    out, todo, seen = [], [q for q, _ in fn.preds_of(start)], set() if seen is None else seen
    while todo:
        p = todo.pop()
        if p in seen or (not isinstance(p, tuple) and p not in fn.ins):
            if not isinstance(p, tuple) and p not in fn.ins and p != fn.start:
                out.append((p, 'outside', None))
            continue
        seen.add(p)
        if isinstance(p, tuple):  # a call returns: f0 (and every caller-saved FPR) is the callee's
            jal = fn.ins[p[1]]
            tgt = jal.getInstrIndexAsVram() if jal.isJumpWithAddress() else None
            if reg == 0:
                out.append((p, 'call', tgt))
                continue
            if reg < 20:  # caller-saved: undefined after a call
                out.append((p, 'clobbered', tgt))
                continue
        else:
            i = fn.ins[p]
            if fpr_written(i) == reg:
                out.append((p, 'ins', i))
                continue
        preds = [q for q, _ in fn.preds_of(p)]
        if not preds:
            out.append((p, 'entry', None))
        todo.extend(preds)
    return out


def gdefs(fn, start, reg):
    """The points that define GPR `reg` and reach `start` (calls count for v0 / v1 and the caller-saved ones)."""
    out, todo, seen = set(), [q for q, _ in fn.preds_of(start)], set()
    while todo:
        p = todo.pop()
        if p in seen or (not isinstance(p, tuple) and p not in fn.ins):
            continue
        seen.add(p)
        if isinstance(p, tuple):
            if reg in (2, 3) or 8 <= reg <= 15 or reg in (24, 25, 31) or 4 <= reg <= 7:
                out.add(p)
                continue
        elif gpr_written(fn.ins[p]) == reg:
            out.add(p)
            continue
        preds = [q for q, _ in fn.preds_of(p)]
        if not preds:
            out.add('entry')
        todo.extend(preds)
    return out


def guards(fn, start, reg):
    """For every path from the function's entry to `start` on which GPR `reg` isn't written after the test: whether a branch
    on `reg` against zero said 'zero' or 'not zero' (None: no test). A set of the outcomes over all paths."""
    out, todo, seen = set(), [(q, e) for q, e in fn.preds_of(start)], set()
    while todo:
        p, edge = todo.pop()
        key = (p, edge)
        if key in seen:
            continue
        seen.add(key)
        if edge is not None:
            b = fn.ins[edge[0]]
            name = b.getOpcodeName()
            if name in ZERO_TESTS and b.readsRs() and gpr(b.rs) == reg and (name.endswith(('z', 'zl')) or gpr(b.rt) == 0):
                zero_if_taken = name.startswith('beq')
                out.add('zero' if edge[1] == zero_if_taken else 'not zero')
                continue
        if isinstance(p, tuple) or p not in fn.ins:
            if isinstance(p, tuple) and not (reg in (2, 3) or 4 <= reg <= 15 or reg in (24, 25, 31)):
                todo.extend(fn.preds_of(p))
                continue
            out.add(None)
            continue
        if gpr_written(fn.ins[p]) == reg:
            out.add(None)
            continue
        preds = fn.preds_of(p)
        if not preds:
            out.add(None)
        todo.extend(preds)
    return out


def source(fn, point, reg, depth=0):
    """What FPR `reg` holds at `point`: ('gsr', why) | ('copy', base register, load address) | ('plain', why) | ('?', why)."""
    found = []
    for p, kind, d in fdefs(fn, point, reg):
        if kind == 'call':
            found.append(('gsr', f'GetSpeedRate {p[1]:06X}') if d == GET_SPEED_RATE else ('?', f'call {d or 0:06X} at {p[1]:06X}'))
        elif kind == 'ins':
            name = d.getOpcodeName()
            if name == 'lwc1' and d.getProcessedImmediate() == RATE:
                found.append(('copy', gpr(d.rs), p))
            elif name == 'lwc1' or name == 'mtc1':
                found.append(('plain', f'{name} {p:06X}'))
            elif name == 'mov.s' and depth < 8:
                found.extend(source(fn, p, int(d.fs.value), depth + 1))
            elif name == 'mul.s' and depth < 8:
                a = source(fn, p, int(d.fs.value), depth + 1)
                b = source(fn, p, int(d.ft.value), depth + 1)
                gs = [x for x in a + b if x[0] == 'gsr']
                found.extend([('gsr', f'{gs[0][1]} x (mul.s {p:06X})')] if gs and all(x[0] in ('gsr', 'plain') for x in a + b)
                             else [('?', f'mul.s {p:06X}')])
            else:
                found.append(('?', f'{name} {p:06X}'))
        else:
            found.append(('?', f'{kind} {p}'))
    return found


def classify(fn, a):
    """(kind, value FPR, source GPR, evidence) for the store at a."""
    st = fn.ins[a]
    if st.getOpcodeName() == 'sw':  # an integer store: not the rate unless the word came from an FPR
        defs = gdefs(fn, a, gpr(st.rt))
        floats = [p for p in defs if isinstance(p, int) and fn.ins[p].getOpcodeName() == 'mfc1']
        return ('?', 0, 0, f'sw of an FPR (mfc1 {floats[0]:06X})') if floats else ('int', 0, 0, 'sw of an integer: not a rate')
    if st.getOpcodeName() != 'swc1':
        return '?', 0, 0, f'{st.getOpcodeName()}: not a swc1'
    reg = int(st.ft.value)
    srcs = sorted(set(source(fn, a, reg)), key=str)
    kinds = {s[0] for s in srcs}
    ev = '; '.join(f'{s[0]} {s[1] if s[0] != "copy" else f"+0x5A8(r{s[1]}) at {s[2]:06X}"}' for s in srcs)
    if '?' in kinds or not kinds:
        return '?', reg, 0, ev
    if kinds == {'gsr'}:
        return 'gsr', reg, 0, ev
    if kinds == {'plain'}:
        return 'plain', reg, 0, ev
    copies = [s for s in srcs if s[0] == 'copy']
    bases = {s[1] for s in copies}
    if len(bases) != 1 or kinds - {'copy', 'gsr'}:
        return '?', reg, 0, ev + ' (mixed)'
    base = bases.pop()
    for s in copies:  # the register still holds the copied object at the store
        if gdefs(fn, s[2], base) != gdefs(fn, a, base):
            return '?', reg, base, ev + f' (r{base} written between {s[2]:06X} and the store)'
    if kinds == {'copy'}:
        return 'copy', reg, base, ev
    # copy0: the copy only where the register tested not zero, GetSpeedRate only where it tested zero
    for s in copies:
        g = guards(fn, s[2], base)
        if g != {'not zero'}:
            return '?', reg, base, ev + f' (the copy at {s[2]:06X}: r{base} tests {g})'
    for p, kind, _ in fdefs(fn, a, reg):
        if kind == 'call':
            g = outcomes(fn, p, a, base, reg)
            if g != {'zero'}:
                return '?', reg, base, ev + f' (GetSpeedRate at {p[1]:06X} reaches the store with r{base} {g})'
    return 'copy0', reg, base, ev


def outcomes(fn, frm, to, reg, freg):
    """The zero tests of GPR `reg` that hold at point `to` on the paths through point `frm` (a definition of FPR `freg`) that
    keep that definition: the last test after the last write of `reg` ('zero' / 'not zero'; None: untested)."""
    succ = {}
    for p, ps in fn.preds.items():
        for q, e in ps:
            succ.setdefault(q, []).append((p, e))
    for a, i in fn.ins.items():
        if i.isFunctionCall():
            succ.setdefault(('ret', a), []).append((a + 8, None))
    before = guards(fn, frm, reg) if not (isinstance(frm, tuple) and (reg in (2, 3) or 4 <= reg <= 15)) else {None}
    out, todo, seen = set(), [(frm, 'before')], set()
    while todo:
        p, last = todo.pop()
        if (p, last) in seen:
            continue
        seen.add((p, last))
        if p == to:
            out |= before if last == 'before' else {last}
            continue
        if p != frm and not isinstance(p, tuple) and p in fn.ins:
            if fpr_written(fn.ins[p]) == freg:
                continue  # the definition is gone on this way
            if gpr_written(fn.ins[p]) == reg:
                last = None
        if p != frm and isinstance(p, tuple):
            if freg < 20:
                continue
            if reg in (2, 3) or 4 <= reg <= 15:
                last = None
        for q, e in succ.get(p, []):
            lq = last
            if e is not None:
                b = fn.ins[e[0]]
                name = b.getOpcodeName()
                if name in ZERO_TESTS and b.readsRs() and gpr(b.rs) == reg and (name.endswith(('z', 'zl')) or gpr(b.rt) == 0):
                    lq = 'zero' if e[1] == name.startswith('beq') else 'not zero'
            todo.append((q, lq))
    return out


def sites(elf, fns):
    starts = [f[0] for f in fns]
    out = []
    for va, off, fs in elf.segs:
        for i in range(0, fs - 3, 4):
            w = struct.unpack_from('<I', elf.d, off + i)[0]
            if w >> 26 in (0x39, 0x2B) and w & 0xFFFF == RATE:  # swc1 / sw +0x5A8
                a = va + i
                if any(lo <= a < hi for lo, hi, _ in SKIP):
                    continue
                k = bisect.bisect_right(starts, a) - 1
                if k < 0 or not fns[k][0] <= a < fns[k][1]:
                    continue
                out.append((a, fns[k]))
    return out


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    elf, fns = Elf(argv[0]), functions(argv[1])
    rows, bad = [], 0
    for a, (start, end, name) in sites(elf, fns):
        fn = Fn(elf, start, end, name)
        if a not in fn.ins:
            continue
        kind, reg, base, ev = classify(fn, a)
        obj = int(fn.ins[a].rs.value)
        if kind == 'int' and ('--toml' in argv or '--inc' in argv):
            continue
        rows.append((a, name, start, kind, obj, reg, base, ev))
        bad += kind == '?'
    if '--toml' in argv:
        print('# 60 FPS, the halved-rate record (Dec 11, claude/f1-map.md "The halved rate"): every store to +0x5A8 outside')
        print("# Gene's states, cEm00 and cEmManage_Main, noted with where the value came from (frame_patches.cpp halvedStore,")
        print('# the sites in src/kamite/fps60_halved_rate_sites.inc). Generated: python3 tools/fps60/halved_rate_census.py')
        print('# <SLUS_215.03> recomp/kamite_functions.csv --toml (and --inc)')
        for a, name, _, kind, _, _, _, _ in rows:
            print(f'[[patches.hooks]] # {name} ({kind})\naddress = "0x{a:08X}"\nhook = "km_fps60_halved_store"\nflag = "fps60"')
    elif '--inc' in argv:
        print('// halved_rate_census.py --inc: the stores to +0x5A8 the halved-rate record notes (game/halved_rate.h), sorted by')
        print('// address: {site, the object\'s register, the value\'s FPR, kind (0 GetSpeedRate, 1 a copy of the source register\'s')
        print('// object, 2 the same or GetSpeedRate when it is 0, 3 anything else), the source register}')
        print('constexpr HalvedStoreSite kHalvedStoreSites[] = {')
        for a, name, _, kind, obj, reg, base, _ in rows:
            print(f'    {{0x{a:06X}u, {obj}, {reg}, {KINDS[kind]}, {base}}}, // {name}')
        print('};')
    else:
        for a, name, start, kind, obj, reg, base, ev in rows:
            src = f' src r{base}' if kind.startswith('copy') else ''
            print(f'{a:06X} {name} ({start:06X}) {kind:5} obj r{obj} f{reg}{src}: {ev}')
        print(f'{len(rows)} stores, {bad} unread')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
