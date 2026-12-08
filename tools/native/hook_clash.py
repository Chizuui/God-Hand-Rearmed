#!/usr/bin/env python3
"""Natives at addresses a feature replaces from C++ (FunctionHooks::replace): the native takes the slot and the feature is dead.

    hook_clash.py <GHR log>      a boot's log ("[native] <name> 0x<address>: native") (and the fuzz specs' functions) against every
                                 hexadecimal address in src/kamite's other files: the function itself (replace: the native
                                 goes under it, native.cpp kUnderHooks; observeEntry: fine) or one inside it (a return address:
                                 the feature must read it through guest::siteOf)
"""
import bisect
import glob
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))


def main():
    natives = {}
    for name in sorted(glob.glob(os.path.join(ROOT, 'tools', 'native', 'fuzz', '*.txt'))):
        with open(name) as f:
            for m in re.finditer(r'^fn (\S+) (0x\w+)', f.read(), re.M):
                natives[int(m[2], 16)] = m[1]
    if len(sys.argv) > 1:
        with open(sys.argv[1], errors='replace') as f:
            for m in re.finditer(r'\[native\] (\S+) 0x([0-9A-F]+): native', f.read()):
                natives[int(m[2], 16)] = m[1]
    ranges = []  # [start, end) of each native's original: a feature that names an address inside compares return addresses or patches it
    with open(os.path.join(ROOT, 'recomp', 'kamite_functions.csv')) as f:
        for line in f:
            w = line.strip().split(',')
            if len(w) > 2 and w[1].startswith('0x') and int(w[1], 16) in natives:
                ranges.append((int(w[1], 16), int(w[2], 16)))
    ranges.sort()
    starts = [a for a, _ in ranges]
    found = 0
    for path in sorted(glob.glob(os.path.join(ROOT, 'src', 'kamite', '**', '*.cpp'), recursive=True)):
        if '/native/' in path or '/game/' in path and not path.endswith('enemy_steps.cpp'):
            continue
        with open(path, errors='replace') as f:
            text = f.read()
        for n, line in enumerate(text.split('\n'), 1):
            for m in re.finditer(r'0x0*([1-3][0-9A-Fa-f]{5})u?\b', line.split('//')[0]):
                i = bisect.bisect_right(starts, int(m[1], 16)) - 1
                if i >= 0 and int(m[1], 16) < ranges[i][1]:
                    found += 1
                    print(f'{natives[starts[i]]}: {os.path.relpath(path, ROOT)}:{n}: {line.strip()[:150]}')
    print(f'{found} places name a native\'s address ({len(natives)} natives): read each one')


if __name__ == '__main__':
    main()
