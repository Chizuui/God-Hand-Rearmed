#!/usr/bin/env python3
"""SetMotion sites that set their object's motion again on every update (Dec 11, claude/f1-map.md "The halved rate"): the
sites any first-frame rule of SetMotion has to be checked on (frame_patches.cpp motionFirstRate).

A motion set again every update starts over every update: at 30 frame 1 for ever. The rule's x k alone made the re-set's
quarter a half that the second half's snap truncates to 0; x k x (sub + 1) gives 1 at every frame end as at 30, so no site
is excluded any more (the whip ladies' 0x1CB0C0 / 0x1CB67C, proven in the Conchita case's S / M lines). The code shows one kind of candidate: "stays"
(the handler's path from the SetMotion (func_002A8578) to its return stores no new step / phase, so every update its object
stays in that state runs the SetMotion again, unless a test guards it). The other kind, a holder or owner that puts the state
back every frame from outside (cOmWeapon's: its own small setters Obj1D00_ClearState_6 / _7 ... 0x1D04D0 - 0x1D07C8, called by
the whip ladies' code), and whether either happens every update, only the data shows: the rate lab's SetMotion probe (kit
lab/setmotion_probe.patch, S lines) on consecutive updates (--data; the lab's smcmp.py per trial).

    motion_reset_census.py <SLUS_215.03> recomp/kamite_functions.csv <vtable hex>...   the classes' SetMotion sites: the
                                                                                    state (lab_reach.py), "advances" / "stays"
    motion_reset_census.py <SLUS_215.03> recomp/kamite_functions.csv --halved          the classes of halved_rate_census.py's
                                                                                    stores (the rule's reach)
    motion_reset_census.py --data <probe log dir>                                      the S lines: per class and site, the
                                                                                    updates an object set it again the
                                                                                    update after (30 / 60)
Needs rabbitizer.
"""
import collections
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fallthrough_census as ftc  # noqa: E402
import halved_rate_census as hrc  # noqa: E402
import lab_reach  # noqa: E402

SET_MOTION = 0x2A8578


def site_path(img, g, site):
    """for the walk of handler g with each step: 'advances' if every path through the jal at `site` stores a new step / phase
    (or the whole state) before the return, 'stays' if some path returns without; None if no step's walk reaches it"""
    fn = ftc.Fn(img.elf, g[0], g[1], g[2])
    seen_kinds = set()
    orig = ftc.copy

    def copy(st):
        c = orig(st)
        c['passed'], c['adv'] = st.get('passed'), st.get('adv')
        return c
    ftc.copy = copy
    try:
        for t in range(ftc.MAXSTEP):
            def block(a, st, decided):
                if a == site:
                    st['passed'], st['adv'] = True, False
                return False

            def ev(st, kind, *x):
                if st.get('passed') and kind in ('store', 'whole', 'phase'):
                    st['adv'] = True
                if st.get('passed') and kind == 'ret':
                    seen_kinds.add('advances' if st['adv'] else 'stays')
            ftc.walk(fn, g[0], ftc.fresh(t), block, ev, 20000)
    finally:
        ftc.copy = orig
    if not seen_kinds:
        return None
    return 'stays' if 'stays' in seen_kinds else 'advances'


def code(argv):
    img = lab_reach.Image(argv[0], argv[1])
    if '--halved' in argv:
        elf, fns = hrc.Elf(argv[0]), hrc.functions(argv[1])
        vts = set()
        for a, (start, end, name) in hrc.sites(elf, fns):
            fn = hrc.Fn(elf, start, end, name)
            kind = hrc.classify(fn, a)[0]
            if kind in ('gsr', 'copy', 'copy0'):
                vts |= {w[1] for w in lab_reach.ways(img, a, 6)}
    else:
        vts = {int(x, 16) for x in argv[2:]}
    rows = []
    for site in sorted(img.calls.get(SET_MOTION, [])):
        found = [w for w in lab_reach.ways(img, site, 6) if w[1] in vts]
        if not found:
            continue
        g = img.fn(site)
        kind = site_path(img, g, site)
        for cls, vt, st, _, _ in found:
            rows.append((site, g[2], cls, vt, st, kind or 'not reached by the step walk'))
    for site, name, cls, vt, st, kind in sorted(set((r[0], r[1], r[2], r[3], tuple(sorted(r[4].items())), r[5]) for r in rows)):
        state = ', '.join(f'{k} {v}' for k, v in st) or 'its update'
        print(f'{site:06X} {name} {cls} vt {vt:06X} ({state}): {kind}')
    return 0


def data(path):
    S = re.compile(r'S (\d+) sub=(\d+) (\w+) vt=(\w+) site=(\w+) f12=(\S+)')
    out = collections.defaultdict(lambda: {30: [0, 0, set()], 60: [0, 0, set()]})
    for f in sorted(glob.glob(os.path.join(path, '*.txt'))):
        rate = int(os.path.basename(f).rsplit('.', 2)[1])
        case = os.path.basename(f).rsplit('.case.', 1)[0][:28]
        last = {}
        for line in open(f, errors='replace'):
            m = S.match(line)
            if not m:
                continue
            n, _, obj, vt, site, _ = m.groups()
            n = int(n)
            rec = out[(vt, site)][rate]
            rec[0] += 1
            if last.get((obj, site)) == n - 1:
                rec[1] += 1
                rec[2].add(case)
            last[(obj, site)] = n
    print('vt site: S lines, of them the update after the same object\'s (30 | 60), cases with such pairs')
    for (vt, site), r in sorted(out.items()):
        print(f'{vt} {site}: 30 {r[30][0]} / {r[30][1]} | 60 {r[60][0]} / {r[60][1]}' +
              (f'  <- again on the next update: {"; ".join(sorted(r[30][2] | r[60][2]))}' if r[30][1] or r[60][1] else ''))
    return 0


if __name__ == '__main__':
    if len(sys.argv) > 2 and sys.argv[1] == '--data':
        sys.exit(data(sys.argv[2]))
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(2)
    sys.exit(code(sys.argv[1:]))
