#!/usr/bin/env python3
"""The 60 FPS patches of functions that are native and live: kept out of the game build, as the lab's 60 FPS reference.

A live native takes its recompiled function's place, so that function's fps60 patches never run in play: the native
carries the 60 FPS rules itself. They stay the recompiled original's 60 FPS reference for whatever runs the original
beside or instead of the native: tools/native/fuzz.py, the rate lab's trials with natives off, a family switched off
(KAMITE_NATIVE_<FAMILY>=0, KAMITE_NATIVE_OFF) and the sandbox's shadow_test. They live in recomp/fps60_reference.toml,
which only `build.py generate --lab` reads (claude/native-60-playbook.md "7").

    fps60_reference.py <GHR log>            what is in the wrong file: fps60 patches in kamite.toml inside live natives
                                            (they do nothing in play: move them, or change the native), reference
                                            entries whose native is not live (they must go back: the game needs them)
    fps60_reference.py <GHR log> --write    moves kamite.toml's into the reference (comments go with their entries; a
                                            comment over a group that splits stays in both files)

<GHR log>: a boot's log with no KAMITE_NATIVE_* switches (godhand.log, a replay's), whose "[native] <name> 0x<address>:
native (...)" lines name every live native. KEEP: natives that decline on game data in play, so their recompiled function runs then (with its patches).
"""
import bisect
import os
import re
import sys

import tomllib

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
GAME = os.path.join(ROOT, 'recomp', 'kamite.toml')
REFERENCE = os.path.join(ROOT, 'recomp', 'fps60_reference.toml')

# Natives whose recompiled function still runs in play on some calls: their fps60 patches stay in kamite.toml.
KEEP = {
    0x104010: 'the cloth step: its floor path declines live (K, Dec 2: the native there is slower)',
    0x2E7E10: "esp_steps: declines on an effect's odd record",
    0x2EA9F0: "esp_steps: declines on an effect's odd record",
    0x2EC310: "esp_steps: declines on an effect's odd record",
    0x2F5BF8: "esp_steps: declines on a chain of no points",
    0x3029C0: "espEmitter: declines on an emitter's odd record or owner",
    0x3041B8: "espEmitter: declines on an emitter's odd record or owner",
}

HEADER = '''# The 60 FPS patches of functions that are native and live (tools/native/fps60_reference.py): read only by
# `build.py generate --lab` (the rate lab, the fuzzer), never by the game build. In play the native runs in the
# function's place and carries these rules itself; the recompiled original with them is the 60 FPS reference for
# tools/native/fuzz.py, the lab's trials with natives off and the sandbox's shadow_test. Same format as kamite.toml's
# [patches] (appended to it by build.py); a function whose native stops being live gets its patches back there.
'''

ENTRY = re.compile(r'^\[\[patches\.(hooks|conditional)\]\]')


def live_natives(log):
    with open(log, errors='replace') as f:
        return {int(m[2], 16): m[1] for m in re.finditer(r'\[native\] (\S+) 0x([0-9A-Fa-f]+): native \(', f.read())}


def functions():
    out = []
    with open(os.path.join(ROOT, 'recomp', 'kamite_functions.csv')) as f:
        for line in f:
            w = line.strip().split(',')
            if len(w) > 2 and w[1].startswith('0x'):
                out.append((int(w[1], 16), int(w[2], 16)))
    out.sort()
    return out


def owner(fns, starts, address):
    i = bisect.bisect_right(starts, address) - 1
    return fns[i][0] if i >= 0 and address < fns[i][1] else None


def blocks(lines):
    """kamite.toml's [patches] body as groups: (comment lines, [(entry lines, address, flag)]); a group's comment is the
    comment / blank lines above its first entry, the entries run to the next comment."""
    groups, comment, entries = [], [], []
    i = 0
    while i < len(lines):
        if ENTRY.match(lines[i]):
            j = i + 1
            while j < len(lines):  # its keys, and comment lines between them (kamite.toml has a few)
                k = j
                while k < len(lines) and lines[k].startswith('#'):
                    k += 1
                if k == len(lines) or not re.match(r'^\w+\s*=', lines[k]):
                    break
                j = k + 1
            body = lines[i:j]
            text = ''.join(body)
            address = int(re.search(r'^address\s*=\s*"?(0x[0-9A-Fa-f]+|\d+)', text, re.MULTILINE)[1], 0)
            flag = re.search(r'^flag\s*=\s*"([^"]+)"', text, re.MULTILINE)[1]
            entries.append((body, address, flag))
            i = j
            continue
        if re.match(r'^\w+\s*=', lines[i]):
            raise SystemExit(f'a key line outside an entry: {lines[i]!r}')
        if entries:
            groups.append((comment, entries))
            comment, entries = [], []
        comment.append(lines[i])
        i += 1
    groups.append((comment, entries))
    return groups


def parse(path):
    with open(path, 'rb') as f:
        p = tomllib.load(f).get('patches', {})
    out = []
    for kind in ('hooks', 'conditional'):
        for e in p.get(kind, []):
            a = e['address']
            out.append((kind, int(a, 0) if isinstance(a, str) else a, tuple(sorted((k, str(v)) for k, v in e.items() if k != 'address'))))
    return sorted(out)


def main(argv):
    if not argv or argv[0].startswith('-'):
        print(__doc__)
        return 1
    live = live_natives(argv[0])
    if not live:
        sys.exit(f'{argv[0]}: no "[native] ... native (" lines')
    fns = functions()
    starts = [a for a, _ in fns]
    moving = {a for a in live if a not in KEEP}

    with open(GAME, newline='') as f:
        lines = f.readlines()
    top = next(i for i, x in enumerate(lines) if x.startswith('[patches]')) + 1
    groups = blocks(lines[top:])

    def moves(address, flag):
        return flag == 'fps60' and owner(fns, starts, address) in moving

    stray = [(a, owner(fns, starts, a)) for _, es in groups for _, a, f in es if moves(a, f)]
    back = []
    if os.path.exists(REFERENCE):
        for kind, a, _ in parse(REFERENCE):
            if owner(fns, starts, a) not in moving:
                back.append((a, owner(fns, starts, a)))
    for a, fn in stray:
        print(f'kamite.toml 0x{a:08X} in {live[fn]} (native, live): fps60 patch the game never runs')
    for a, fn in back:
        print(f'fps60_reference.toml 0x{a:08X} in {f"0x{fn:08X}" if fn else "no function"}: its native is not live: '
              f'move it back to kamite.toml')
    print(f'{len(live)} live natives ({len(live) - len(moving)} kept: KEEP); {len(stray)} fps60 patches of live natives in '
          f'kamite.toml; {len(back)} reference entries without a live native')
    if '--write' not in argv:
        return 1 if stray or back else 0
    if back:
        sys.exit('entries to move back first (by hand: they are few)')
    if not stray:
        return 0

    before = parse(GAME) + (parse(REFERENCE) if os.path.exists(REFERENCE) else [])
    game, ref = lines[:top], []
    for comment, entries in groups:
        stay = [e for e in entries if not moves(e[1], e[2])]
        go = [e for e in entries if moves(e[1], e[2])]
        if stay or not entries:
            game += comment + [x for e in stay for x in e[0]]
        if go:
            ref += comment + [x for e in go for x in e[0]]
    if os.path.exists(REFERENCE):
        with open(REFERENCE, newline='') as f:
            old = f.read()
        text = old.rstrip('\n') + '\n\n' + ''.join(ref).strip('\n') + '\n'
    else:
        text = HEADER + '\n' + ''.join(ref).strip('\n') + '\n'
    with open(GAME, 'w', newline='') as f:
        f.write(''.join(game).rstrip('\n') + '\n')
    with open(REFERENCE, 'w', newline='') as f:
        f.write(text)
    after = parse(GAME) + parse(REFERENCE)
    if sorted(before) != sorted(after):
        sys.exit('the two files no longer hold the same patches: not written correctly (git checkout recomp/ and look)')
    print(f'moved {len(stray)}: kamite.toml and fps60_reference.toml together hold the same {len(after)} patches')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
