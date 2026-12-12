#!/usr/bin/env python3
"""From a code site to the rate lab's trials that run it (Dec 11, claude/rate-lab.md "Proving a site offline"; the halved-rate
chat): the offline proof for code no case reaches.

For each site (an address inside a function, or a function's start): the ways up to an object class (the jal callers, the
member-function tables a dispatch indexes with the mode +0x2F4, the phase +0x2F5 or the step +0x2F6, the vtable slots), the
state that runs the site (mode | phase << 8 | step << 16; a handler's own step dispatch walked by fallthrough_census.py's
walk with the step known), the class's live objects (a case's state: v<vtable>.<i>; a room of room_census_5.txt) and the
lab trial lines for both starts (the tick, half=1). No live object anywhere: a copy= / call= trial on a donor (some classes'
handlers hang on a foreign copy: then a room trial or nothing; list it).

    lab_reach.py <SLUS_215.03> recomp/kamite_functions.csv <site hex>... [--cases <dir>] [--rooms <room_census_5.txt>]
                 [--frames 60] [--depth 6] [--donor <case>:<address>] [--prefer <case name part>,...]
    lab_reach.py ... --live <dir>     the live-objects cache only (<dir>/*.case; cached in /tmp/lab_reach_live.json)

Prints, per site: its function, every way up (class, vtable, state), where a live object is, then the trials (a "# run:"
line names the case to run them with: tools/fps60/lab.py run, or the kit's lab1.py). Needs rabbitizer.
"""
import bisect
import collections
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fallthrough_census as ftc  # noqa: E402 (walk, Fn: the step dispatch with the step known)
from case_report import read_case  # noqa: E402
from object_timeline import class_of, load_elf  # noqa: E402

ENTRY = 0xFFFF0000  # a member-function table's first word per entry (8 bytes: this-adjust, function)
FIELDS = {0x2F4: 'mode', 0x2F5: 'phase', 0x2F6: 'step'}
LIVE_CACHE = '/tmp/lab_reach_live.json'
ROOM_CASE = 'LEVELDIE_FATTY.case'  # the room census's case: room=<id>.0 jumps from it
DONOR = ('LEVELDIE_FATTY.case', 0x13CD240)  # a chest: the suspicions chat's copy= donor
FREE = 0x1F40000


class Image:
    def __init__(self, slus, csv_path):
        self.elf = ftc.Elf(slus)
        self.rd = load_elf(slus)
        self.fns = ftc.functions(csv_path)
        self.starts = [f[0] for f in self.fns]
        self.calls = collections.defaultdict(list)  # callee -> [jal site]
        self.refs = collections.defaultdict(list)   # word -> [data address holding it]
        self.vts = []                                # vtable starts (stored to +0x214 by the constructors)
        code_lo, code_hi = self.fns[0][0], self.fns[-1][1]
        for va, off, fs in self.elf.segs:
            words = struct.unpack_from(f'<{fs // 4}I', self.elf.d, off)
            for i, w in enumerate(words):
                a = va + 4 * i
                if code_lo <= a < code_hi:
                    if w >> 26 == 3:
                        self.calls[(a & 0xF0000000) | (w & 0x3FFFFFF) << 2].append(a)
                    elif w >> 26 == 0x2B and w & 0xFFFF == 0x214:  # sw rX, 0x214(obj): a vtable built just before
                        v = self.built(a - 4, (w >> 16) & 31)
                        if v:
                            self.vts.append(v)
                else:
                    self.refs[w].append(a)
        self.vts = sorted(set(self.vts))

    def fn(self, a):
        k = bisect.bisect_right(self.starts, a) - 1
        return self.fns[k] if k >= 0 and self.fns[k][0] <= a < self.fns[k][1] else None

    def u32(self, a):
        return self.elf.u32(a)

    def built(self, a, reg, span=12):
        """the constant lui / addiu|ori made in `reg` in the `span` instructions up to a"""
        lo = None
        for b in range(a, a - 4 * span, -4):
            w = self.u32(b) or 0
            op, rs, rt = w >> 26, (w >> 21) & 31, (w >> 16) & 31
            if op in (9, 0xD) and rt == reg and lo is None:
                lo, reg_src = (w & 0xFFFF, op), rs
                reg = reg_src
            elif op == 0xF and rt == reg and lo is not None:
                hi = (w & 0xFFFF) << 16
                return (hi + ftc.sx16(lo[0])) & 0xFFFFFFFF if lo[1] == 9 else hi | lo[0]
        return None

    def vtable_of(self, slot):
        k = bisect.bisect_right(self.vts, slot) - 1
        return self.vts[k] if k >= 0 and slot - self.vts[k] < 0x400 else None

    def table_ways(self, f):
        """f in a member-function table: (table start, index, the dispatch's field, the function that loads the table)"""
        out = []
        for at in self.refs.get(f, []):
            if self.u32(at - 4) != ENTRY:
                continue
            for j in range(0, 256):
                start = at - 4 - 8 * j
                if self.u32(start) != ENTRY:
                    break
                users = self.builders(start)
                if users:
                    for b in users:
                        g = self.fn(b)
                        if g:
                            out.append((start, (at - 4 - start) // 8, self.field(g, b), g))
                    break
        return out

    def builders(self, value):
        """code addresses whose lui + addiu / ori make `value`"""
        if not hasattr(self, '_consts'):
            self._consts = collections.defaultdict(list)
            for f0, f1, _ in self.fns:
                for a in range(f0, f1, 4):
                    w = self.u32(a) or 0
                    if w >> 26 != 0xF:
                        continue
                    rt = (w >> 16) & 31
                    for b in range(a + 4, min(f1, a + 40), 4):
                        x = self.u32(b) or 0
                        if x >> 26 in (9, 0xD) and (x >> 21) & 31 == rt:
                            v = (((w & 0xFFFF) << 16) + ftc.sx16(x)) & 0xFFFFFFFF if x >> 26 == 9 else (w & 0xFFFF) << 16 | x & 0xFFFF
                            self._consts[v].append(a)
                            break
        return self._consts.get(value, [])

    def field(self, g, near):
        """the state byte a dispatch in g indexes its table with: the lbu +0x2F4 / 5 / 6 shifted by 3 nearest the table's build"""
        best = None
        for a in range(g[0], g[1], 4):
            w = self.u32(a) or 0
            if w >> 26 == 0x24 and w & 0xFFFF in FIELDS:
                rt = (w >> 16) & 31
                for b in range(a + 4, min(g[1], a + 48), 4):
                    x = self.u32(b) or 0
                    if x >> 26 == 0 and x & 63 == 0 and (x >> 16) & 31 == rt and (x >> 6) & 31 == 3:  # sll rd, rt, 3
                        if best is None or abs(a - near) < abs(best[0] - near):
                            best = (a, w & 0xFFFF)
                        break
        return FIELDS[best[1]] if best else None


def steps_reaching(img, g, site):
    """the steps (+0x2F6) of handler g whose walk runs `site` (None: every step does, or g has no step dispatch)"""
    fn = ftc.Fn(img.elf, g[0], g[1], g[2])
    got = []
    for t in range(ftc.MAXSTEP):
        seen = set()

        def block(a, st, decided, seen=seen):
            seen.add(a)
            return False
        ftc.walk(fn, g[0], ftc.fresh(t), block, lambda *e: None, 20000)
        if site in seen or (site - 4 in seen and fn.dis(site - 4).hasDelaySlot()):
            got.append(t)
    return None if len(got) in (0, ftc.MAXSTEP) else got


def ways(img, site, depth):
    """[(class, vtable, {'mode'|'phase'|'step': value}, path, root)] for every way up from site (root: the function in the
    class's vtable, its update: what a copy= trial calls, so the update's own work runs before the handler)"""
    out, todo = [], [(site, {}, [], 0)]
    seen = set()
    while todo:
        at, state, path, d = todo.pop()
        g = img.fn(at)
        if g is None or d > depth or (g[0], tuple(sorted(state.items()))) in seen:
            continue
        seen.add((g[0], tuple(sorted(state.items()))))
        st = dict(state)
        if at != g[0] and 'step' not in st:
            s = steps_reaching(img, g, at)
            if s:
                st['step'] = s[0]
        here = path + [f'{g[2]} @{at:06X}']
        for t, i, fld, user in img.table_ways(g[0]):
            st2 = dict(st)
            if fld and fld not in st2:
                st2[fld] = i
            todo.append((user[0], st2, here + [f'table {t:06X}[{i}] by {fld}'], d + 1))
        for slot in img.refs.get(g[0], []):
            if img.u32(slot - 4) == ENTRY:
                continue
            vt = img.vtable_of(slot)
            if vt:
                out.append((class_of(img.rd, vt) or '?', vt, st, here + [f'vtable {vt:06X} slot +{slot - vt:X}'], g[0]))
        for j in img.calls.get(g[0], []):
            todo.append((j, st, here, d + 1))
    return out


def live(cases_dir):
    """{vtable: [(case, index, address, state)]} from every case's state (cached)"""
    if os.path.exists(LIVE_CACHE) and cases_dir is None:
        with open(LIVE_CACHE) as f:
            return {int(k): v for k, v in json.load(f).items()}
    out = collections.defaultdict(list)
    for name in sorted(os.listdir(cases_dir)):
        if not name.endswith('.case'):
            continue
        s = read_case(os.path.join(cases_dir, name))
        st = s.get('state') or max(s.values(), key=len)
        i = st.find(b'EMEM')
        b = None
        for off in (4, 8, 12, 0, 16):
            b = st[i + off:i + off + 0x2000000]
            if len(b) == 0x2000000 and struct.unpack_from('<I', b, 0x100008)[0] == struct.unpack('<I', load_elf_word(0x100008))[0]:
                break
        arr = struct.unpack_from('<I', b, 0x754C58)[0] & 0x1FFFFFF
        beg, end = struct.unpack_from('<II', b, arr + 4)
        count = collections.Counter()
        for q in range(beg & 0x1FFFFFF, end & 0x1FFFFFF, 4):
            a = struct.unpack_from('<I', b, q)[0] & 0x1FFFFFF
            if not a:
                continue
            vt = struct.unpack_from('<I', b, a + 0x214)[0]
            out[vt].append((name, count[vt], a, struct.unpack_from('<I', b, a + 0x2F4)[0]))
            count[vt] += 1
    with open(LIVE_CACHE, 'w') as f:
        json.dump(out, f)
    return dict(out)


_RD = None


def load_elf_word(a):
    return _RD(a, 4)


def rooms(path):
    """{vtable: [room id]} from the room census (lab: room <id> objects <id:vtable@address> ...)"""
    out = collections.defaultdict(list)
    if not path or not os.path.exists(path):
        return out
    for line in open(path, errors='replace'):
        if 'lab: room ' not in line:
            continue
        rest = line.split('lab: room ', 1)[1].split()
        room = rest[0]
        for o in rest[2:]:
            if ':' in o and '@' in o:
                vt = int(o.split(':')[1].split('@')[0], 16)
                if room not in out[vt]:
                    out[vt].append(room)
    return out


def main(argv):
    global _RD
    opt = {argv[i]: argv[i + 1] for i in range(len(argv) - 1) if argv[i].startswith('--')}
    if len(argv) < 2:
        print(__doc__)
        return 2
    img = Image(argv[0], argv[1])
    _RD = img.rd
    if '--live' in opt:
        n = live(opt['--live'])
        print(f'{sum(len(v) for v in n.values())} objects of {len(n)} vtables cached in {LIVE_CACHE}')
        return 0
    sites = [int(x, 16) for x in argv[2:] if not x.startswith('--') and x not in opt.values()]
    frames = opt.get('--frames', '60')
    lv = live(opt.get('--cases'))
    rm = rooms(opt.get('--rooms'))
    donor = DONOR
    if '--donor' in opt:
        c, a = opt['--donor'].split(':')
        donor = (c, int(a, 16))
    for site in sites:
        g = img.fn(site)
        print(f'== {site:06X} in {g[2] if g else "?"}')
        found = ways(img, site, int(opt.get('--depth', '6')))
        if not found:
            print('   no way up to a class (a callback, a jump table, a task: read by hand)')
        trials = collections.defaultdict(list)
        for cls, vt, st, path, root in sorted(found, key=lambda x: (x[0], x[1], str(x[2]))):
            value = st.get('mode', 0) | st.get('phase', 0) << 8 | st.get('step', 0) << 16
            known = ', '.join(f'{k} {v}' for k, v in sorted(st.items())) or 'any state (its update)'
            print(f'   {cls} vt {vt:06X}: {known}; ' + ' <- '.join(path[::-1]))
            tag = f'{cls}_{site:06X}_{value:X}'.lower()
            poke = f' 2F4={value:X}' if st else ''
            objs = lv.get(vt, [])
            for part in [p for p in opt.get('--prefer', '').split(',') if p]:
                objs = sorted(objs, key=lambda o, part=part: part not in o[0])
                if objs and part in objs[0][0]:
                    break
            if objs:
                case, i, a, _ = objs[0]
                print('      live: ' + '; '.join(f'{c[:28]} #{k} @{x:X}' for c, k, x, _ in objs[:4]))
                trials[case] += [f'{tag} v{vt:X}.{i} {frames}{poke}', f'{tag}h v{vt:X}.{i} {frames}{poke} half=1']
            elif rm.get(vt):
                room = rm[vt][0]
                print(f'      rooms: {", ".join(rm[vt][:8])}')
                trials[ROOM_CASE] += [f'{tag} v{vt:X}.0 {frames}{poke} room={room}.0 wait=300',
                                      f'{tag}h v{vt:X}.0 {frames}{poke} room={room}.0 wait=300 half=1']
            else:
                update = img.fn(root)
                print(f'      no live object, no room: a copy of {donor[0]} @{donor[1]:X} calling {update[2]}, the class\'s update '
                      '(a foreign copy: its handlers may hang or misbehave: read the probe, list what it can\'t reach)')
                trials[donor[0]] += [f'{tag}c @{donor[1]:X} {frames}{poke} copy={FREE:X} call={root:X}',
                                     f'{tag}ch @{donor[1]:X} {frames}{poke} copy={FREE:X} call={root:X} half=1']
        for case, lines in trials.items():
            print(f'   # run: {case}')
            for line in dict.fromkeys(lines):
                print('   ' + line)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
