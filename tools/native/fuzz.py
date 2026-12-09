#!/usr/bin/env python3
"""The natives' fuzzer (src/kamite/native_fuzz.h): a native source against the recompiled originals, in the rate-lab build.

    fuzz.py <source.cpp> <register function> <spec.txt> [--case <file.case>] [--calls 4000] [--only <name>]
    fuzz.py <source.cpp> <register function> <spec.txt> --plants 60        as many planted bugs, one a plugin: each must be caught

    fuzz.py all [--calls n]                                                every spec in tools/native/fuzz (its first line names the source and the
                                                                           register function): after every rebase and every toml change

    FUZZ_GCC=1 fuzz.py ...                                                 the plugin built by GCC: for a new family, and before a push

The build has to be a rate-lab one generated with --lab (build.py): the originals then carry their 60 FPS patches
(recomp/fps60_reference.toml), which the game build leaves out once their native is live.

register function: with its namespace, e.g. kamite::game::gene::registerMashNatives. The source becomes a plugin (its compile line from
build/port), so GHR itself needs no rebuild. Planted bugs: one random change of a line of code (a number, an operator, a comparison, a
statement left out); one that can't be seen by the game (the report's MISSED) has to be read: an equivalent change, or a hole in the spec.
"""
import argparse
import os
import random
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
BUILD = os.path.join(ROOT, 'build', 'port')
WORK = f'/tmp/fuzz/{os.getpid()}'  # several runs at once
SHIM = '''
#include <vector>
namespace { std::vector<kamite::native::NativeFunction> *g_pluginInto; }
namespace kamite::native { void registerFunction(const NativeFunction &f) { g_pluginInto->push_back(f); } }
extern "C" __attribute__((visibility("default"))) void km_plugin(std::vector<kamite::native::NativeFunction> *into) { g_pluginInto = into; %s(); }
'''


def flags():
    """The compile flags of the game natives, from the build's own line for one of them."""
    out = subprocess.run(['ninja', '-C', BUILD, '-t', 'commands', 'kamite'], capture_output=True, text=True).stdout
    line = next(x for x in out.splitlines() if 'game/enemies/cEmManage.cpp.o -c' in x)
    words = line.split(' && ')[-1].split()
    words = words[next(i for i, w in enumerate(words) if 'clang++' in w):]
    keep, skip = [], False
    for w in words:
        if skip:
            skip = False
        elif w in ('-o', '-c', '-MF', '-MT', '-MQ'):
            skip = True
        elif w not in ('-MD', '-MMD'):
            keep.append(w.replace('\\"', '"'))
    return keep


def build(path, out, register, base):
    shim = out + '.cpp'
    with open(shim, 'w') as f:
        f.write(f'#include "{os.path.abspath(path)}"\n' + SHIM % register)
    if os.environ.get('FUZZ_GCC'):  # arguments evaluated the other way round, as MSVC may: a call and a field read in one expression show
        keep = [w for i, w in enumerate(base[1:], 1) if w not in ('-Xclang', '-fno-pch-timestamp', '-Winvalid-pch', '-fcolor-diagnostics', '-include-pch') and not w.endswith('.pch')]
        base = ['g++', '-msse4.1', '-fno-gnu-unique', *keep]
    r = subprocess.run(base + ['-fPIC', '-shared', '-Wl,-Bsymbolic', '-fuse-ld=lld', '-w', '-I', os.path.dirname(os.path.abspath(path)), shim, '-o', out],
                       capture_output=True, text=True, cwd=BUILD)
    return '' if r.returncode == 0 else r.stderr


SWAPS = [(' + ', ' - '), (' - ', ' + '), ('==', '!='), ('!=', '=='), (' < ', ' <= '), (' <= ', ' < '), (' >= ', ' > '), (' > ', ' >= '), (' && ', ' || '),
         (' || ', ' && '), (' | ', ' & '), ('countDown', 'countUp'), ('nextStepInto', 'nextStep'), ('fadd', 'fsub'), ('fmul', 'fadd'), ('flt(', 'fle('), ('fle(', 'flt(')]


def plants(text, count, seed):
    """`count` changed copies of the source: (what, text)."""
    rnd = random.Random(seed)
    lines = text.split('\n')
    start = next((i for i, x in enumerate(lines) if 'PLANTS FROM HERE' in x), next(i for i, x in enumerate(lines) if x.startswith('    namespace')))
    end = next((i for i, x in enumerate(lines) if 'registerFunction' in x or 'handlerNative(' in x), len(lines))
    found = []
    for i in range(start, end):
        code = lines[i].split('//')[0]
        s = code.strip()
        if not s or s.startswith(('#', 'using', 'template', 'struct', 'namespace', 'static constexpr', 'case', 'default', '/', 'const Move', 'enum')):
            continue
        for a, b in SWAPS:
            for m in re.finditer(re.escape(a), code):
                found.append((i, f'{a.strip()} -> {b.strip()}', code[:m.start()] + b + code[m.end():]))
        for m in re.finditer(r'(?<![\w.])(0x[0-9A-Fa-f]+|\d+)(?=u\b|\b(?!\.|f))', code):
            v = int(m[1], 0)
            if 'constexpr' in code and '{' not in code and v > 0x3FFF:
                continue
            found.append((i, f'{m[1]} -> {v + 1}', code[:m.start()] + str(v + 1) + code[m.end():]))
        for m in re.finditer(r'(?<![\w.])\d+\.\d+(?=f)', code):
            found.append((i, f'{m[0]} -> +0.25', code[:m.start()] + repr(float(m[0]) + 0.25) + code[m.end():]))
        if re.fullmatch(r'(?!return|const|auto|uint|int|float|bool|break|for|if|else|case)[^{}]*;', s):
            found.append((i, 'left out', re.match(r'\s*', code)[0] + ';'))
    rnd.shuffle(found)
    for i, what, line in found[:count]:
        copy = list(lines)
        copy[i] = line
        yield f'{i + 1}: {what} | {lines[i].strip()[:110]}', '\n'.join(copy)


def run(args, sos, rate, only=None, plant=False, options=True):
    with open(WORK + '/so.txt', 'w') as f:
        f.write('\n'.join(sos) + '\n')
    env = dict(os.environ, DISPLAY=':7', PS2X_GS_DISCARD_DRAWS='1', KAMITE_LAB_NO_DRAW='1', KAMITE_NATIVE_OFF='all', KAMITE_NATIVE_SHADOW='none',
               KAMITE_FUZZ=os.path.abspath(args.spec), KAMITE_FUZZ_SO=WORK + '/so.txt', KAMITE_FUZZ_CALLS=str(args.calls), KAMITE_FUZZ_SEED=str(args.seed), KAMITE_FUZZ_OUT=WORK + '/report.txt')
    if options:  # Mash Assistic and the other options with hooks in converted functions
        env['KAMITE_FUZZ_OPTIONS'] = '1'
    if only:
        env['KAMITE_FUZZ_ONLY'] = only
    if plant:
        env['KAMITE_FUZZ_PLANTS'] = '1'
    if subprocess.run(['pgrep', 'Xvfb'], capture_output=True).returncode:
        subprocess.Popen(['Xvfb', ':7', '-screen', '0', '1280x720x24'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        subprocess.run(['sleep', '2'])
    case = os.path.join(WORK, 'run.case')  # its own name: GHR writes beside the case
    if not os.path.exists(case):
        os.symlink(os.path.realpath(args.case), case)
    for _ in range(4):
        open(WORK + '/report.txt', 'w').close()
        r = subprocess.run([os.environ.get('GHR', os.path.join(BUILD, 'bin', 'GHR')), '--headless', '--replay-case', case, '--fps60', '1' if rate == 60 else '0'], env=env,
                           capture_output=True, text=True, errors='replace', timeout=1200)
        report = open(WORK + '/report.txt', errors='replace').read()
        if 'fuzz: ' in report.splitlines()[-1:][0] if report.strip() else False:
            return r.returncode, report
        if r.returncode not in (0, 7):  # a crash or a hang inside a native; 0 / 7: the game never got to the fuzzer, again
            return r.returncode, report
    sys.exit(f'no report from GHR (exit {r.returncode}), four times')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('source')
    p.add_argument('register')
    p.add_argument('spec')
    p.add_argument('--case', default='/home/claude/play/cases/enemyfade60.case')
    p.add_argument('--calls', type=int, default=4000)
    p.add_argument('--seed', type=int, default=1)
    p.add_argument('--only')
    p.add_argument('--plants', type=int, default=0)
    if sys.argv[1:2] == ['all']:
        bad = []
        folder = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fuzz')
        for name in sorted(os.listdir(folder)):
            _, source, register = open(os.path.join(folder, name)).readline().split()
            r = subprocess.run([sys.executable, '-I', os.path.abspath(__file__), source, register, os.path.join(folder, name), *sys.argv[2:]], capture_output=True, text=True, cwd=ROOT)
            print(f'{name}: {"ok" if r.returncode == 0 else "FAILED"}, {len(re.findall(": ok, ", r.stdout))} function runs', flush=True)
            if r.returncode:
                bad.append(name)
                print('\n'.join(x for x in (r.stdout + r.stderr).splitlines() if ': ok, ' not in x)[:3000], flush=True)
        sys.exit(1 if bad else 0)
    args = p.parse_args()
    if not os.path.exists(os.path.join(ROOT, 'generated', 'FPS60_REFERENCE')):  # the originals' 60 FPS patches (fps60_reference.py)
        sys.exit('generated/ has no 60 FPS reference: python3 -I build.py generate --lab, then build again')
    os.makedirs(WORK, exist_ok=True)
    base = flags()
    stem = f'{WORK}/{os.path.splitext(os.path.basename(args.source))[0]}'
    failed = False
    if not args.plants:
        error = build(args.source, stem + '.so', args.register, base)
        if error:
            sys.exit(error[:6000])
        for rate, options in ((30, True), (60, True), (30, False), (60, False)):
            code, out = run(args, [stem + '.so'], rate, args.only, options=options)
            out = out.replace(': ok, ', ': ok, options, ') if options else out
            lines = [x for x in out.splitlines() if re.match(r'func_|fuzz:|\w+ +(30|60): |\w+ call \d|.*not loaded', x)]
            print('\n'.join(lines) if lines else f'{rate} FPS: no report (exit {code})\n' + out[-1500:])
            failed |= code != 0
        sys.exit(1 if failed else 0)
    text = open(args.source).read()
    made = []
    with ThreadPoolExecutor(2) as pool:
        def one(item):
            n, (what, changed) = item
            path = f'{stem}.plant{n}.src.cpp'
            with open(path, 'w') as f:
                f.write(changed)
            so = f'{stem}.plant{n}.so'
            return (so, what) if not build(path, so, args.register, base) else None
        made = [x for x in pool.map(one, enumerate(plants(text, args.plants, args.seed))) if x]
    caught = set()
    left = [so for so, _ in made]
    for rate in (60, 30):
        code, out = run(args, left, rate, args.only, plant=True)
        caught |= {m[1] for m in re.finditer(r'^CAUGHT (\S+)', out, re.M)}
        if code not in (0, 1):  # a plant crashed or hung the run: it counts as caught, the rest goes on one by one
            for so in [x for x in left if x not in caught]:
                c, o = run(args, [so], rate, args.only, plant=True)
                if 'CAUGHT' in o or c not in (0, 1):
                    caught.add(so)
        left = [so for so in left if so not in caught]
    for so, what in made:
        if so not in caught:
            print('MISSED', what)
    print(f'{len(caught)} of {len(made)} planted bugs caught')


if __name__ == '__main__':
    try:
        main()
    finally:
        shutil.rmtree(WORK, ignore_errors=True)
