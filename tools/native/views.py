"""The view generator (claude/native-60-plan.md decision 4, Dec 5): the decomp's struct headers -> C++ views the
readable natives (src/kamite/game/) read and write game memory through, under the decomp's names and offsets.

    python3 -I tools/native/views.py <decomp checkout> [--out src/kamite/game/view] [--records tools/native/views.txt]

Needs clang (any recent version) and the decomp's include/ (sparse checkout `config include src` as decomp_watch.py's).
The layouts come from clang itself (-fdump-record-layouts-complete, target mipsel-unknown-none-elf, the EE's 64-bit
`long` as `long long`), so every padding and alignment rule is the compiler's; each header is compiled alone, which also
evaluates the decomp's own `_chk_` layout checks (a failed check stops the run). The generated headers hold each
record's named fields (unkNNN spans are left out: a native reads those raw, with a comment), the record's size, and a
static_assert per decomp check on a generated record. Regenerate at each decomp name import; the output is committed
(K's builds need no clang). views.txt: one record name per line (# comments).
"""
import argparse, os, re, shutil, subprocess, sys, tempfile

SCALAR = {
    'unsigned char': 'uint8_t', 'char': 'int8_t', 'signed char': 'int8_t', '_Bool': 'uint8_t',
    'unsigned short': 'uint16_t', 'short': 'int16_t', 'unsigned int': 'uint32_t', 'int': 'int32_t',
    'unsigned long long': 'uint64_t', 'long long': 'int64_t', 'float': 'float', 'double': 'double',
}
CXX_RESERVED = {'new', 'delete', 'this', 'class', 'private', 'public', 'protected', 'template', 'typename', 'operator',
                'friend', 'virtual', 'namespace', 'using', 'bool', 'true', 'false', 'explicit', 'export', 'mutable',
                'base', 'raw', 'env', 'field', 'array', 'record'}


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def prepare_includes(decomp, tmp):
    """A copy of the decomp's include/ with the EE's 64-bit long spelled long long."""
    dst = os.path.join(tmp, 'inc')
    shutil.copytree(os.path.join(decomp, 'include'), dst)
    for root, _, files in os.walk(dst):
        for f in files:
            if f.endswith('.h'):
                p = os.path.join(root, f)
                s = open(p, encoding='latin1').read()
                s = re.sub(r'\blong long\b', '__KM_LL__', s)
                s = re.sub(r'\blong\b', 'long long', s)
                s = s.replace('__KM_LL__', 'long long')
                open(p, 'w', encoding='latin1').write(s)
    return dst


def header_for(inc, name):
    pat = re.compile(r'(typedef\s+struct\s+%s\b\s*\{|struct\s+%s\s*\{|\}\s*%s\s*;)' % ((re.escape(name),) * 3))
    for f in sorted(os.listdir(os.path.join(inc, 'godhand'))):
        if f.endswith('.h') and pat.search(open(os.path.join(inc, 'godhand', f), encoding='latin1').read()):
            return 'godhand/' + f
    sys.exit(f'views: no decomp header defines {name}')


def clang_args(inc):
    return ['clang', '-target', 'mipsel-unknown-none-elf', '-w', '-I' + inc, '-x', 'c']


def layouts(inc, header):
    src = '#include "%s"\n' % header
    r = run(clang_args(inc) + ['-fsyntax-only', '-Xclang', '-fdump-record-layouts-complete', '-'], input=src)
    if r.returncode != 0:
        sys.exit(f'views: {header} does not compile alone (or a decomp layout check failed):\n{r.stderr[:2000]}')
    recs = {}
    for block in r.stdout.split('*** Dumping AST Record Layout')[1:]:
        lines = block.strip('\n').split('\n')
        m = re.match(r'\s*0 \| (?:struct|union) (\w+)$', lines[0])
        if m and m.group(1) not in recs:
            recs[m.group(1)] = lines
    return recs, r


def checks(inc, header):
    """The decomp's layout checks, after the preprocessor: ((T *)0)->field == value, sizeof(T) == value."""
    r = run(clang_args(inc) + ['-E', '-P', '-'], input='#include "%s"\n' % header)
    text = r.stdout
    out = []
    for m in re.finditer(r'\(\(\s*(?:struct\s+)?(\w+)\s*\*\s*\)\s*0\s*\)\s*->\s*(\w+)\s*\)*\s*==\s*(0x[0-9A-Fa-f]+|\d+)', text):
        out.append((m.group(1), m.group(2), int(m.group(3), 0)))
    for m in re.finditer(r'sizeof\s*\(\s*(?:struct\s+)?(\w+)\s*\)\s*\)*\s*==\s*(0x[0-9A-Fa-f]+|\d+)', text):
        out.append((m.group(1), '__size__', int(m.group(2), 0)))
    return out


def fields(lines):
    size = int(re.search(r'sizeof=(\d+)', lines[-1]).group(1))
    out = []
    for ln in lines[1:]:
        m = re.match(r'\s*(\d+)(?::(\d+)-(\d+))? \|( +)(.*)$', ln)
        if not m:
            continue
        depth = (len(m.group(4)) - 1) // 2
        if depth != 1:
            continue
        decl = m.group(5).strip()
        if ' ' not in decl:
            continue
        ctype, name = decl.rsplit(' ', 1)
        out.append(dict(off=int(m.group(1)), bit=m.group(2) is not None, ctype=ctype, name=name))
    return size, out


def accessor(f, generated):
    """(C++ return type, body) for one field, or None (a comment only)."""
    t, off, name = f['ctype'], f['off'], f['name']
    if f['bit']:
        return None
    arr = re.match(r'(.*?)\[(\d+)\]$', t)
    if arr and '[' not in arr.group(1) and (arr.group(1) in SCALAR or arr.group(1).endswith('*')):
        el, n = SCALAR.get(arr.group(1), 'uint32_t'), int(arr.group(2))
        return f'Array<Env, {el}, {n}>', f'this->template array<{el}, {n}>(0x{off:X}u)'
    if '*' in t and '[' not in t:
        return 'Field<Env, uint32_t>', f'this->template field<uint32_t>(0x{off:X}u)'
    if t in SCALAR:
        return f'Field<Env, {SCALAR[t]}>', f'this->template field<{SCALAR[t]}>(0x{off:X}u)'
    st = re.match(r'(?:struct |union )?(\w+)$', t)
    if st and st.group(1) in generated:
        return f'{st.group(1)}<Env>', f'{{this->env(), this->base() + 0x{off:X}u}}'
    return None


def emit(name, header, commit, size, flds, chks, generated):
    out = [
        '#pragma once',
        f'// Generated by tools/native/views.py from the decomp (LucasPicoli/god-hand-decomp {commit}, include/{header}):',
        '// do not edit. The decomp\'s names and offsets; unkNNN spans are left out (a native reads them raw, with a comment).',
        '',
        '#include "kamite/game/view/view.h"',
    ]
    deps = sorted({re.match(r'(?:struct |union )?(\w+)$', f['ctype']).group(1) for f in flds
                   if re.match(r'(?:struct |union )?(\w+)$', f['ctype']) and
                   re.match(r'(?:struct |union )?(\w+)$', f['ctype']).group(1) in generated and
                   re.match(r'(?:struct |union )?(\w+)$', f['ctype']).group(1) != name})
    out += [f'#include "kamite/game/view/{d}.h"' for d in deps]
    out += ['', 'namespace kamite::game::view', '{']
    offs = [f'        static constexpr uint32_t size = 0x{size:X}u;']
    acc = []
    seen = set()
    for f in flds:
        n = f['name']
        if re.match(r'unk[0-9A-Fa-f]+$', n) or n in seen:
            continue
        seen.add(n)
        cn = n + '_' if n in CXX_RESERVED else n
        offs.append(f'        static constexpr uint32_t {cn} = 0x{f["off"]:X}u; // {f["ctype"]}')
        a = accessor(f, generated)
        if a:
            acc.append(f'        {a[0]} {cn}() const {{ return {a[1]}; }}')
        else:
            acc.append(f'        // {cn}: {f["ctype"]} at {name}Layout::{cn} ({"bitfield" if f["bit"] else "no view"})')
    out.append(f'    // {name}\'s offsets (sizes in the decomp\'s own types).')
    out.append(f'    struct {name}Layout')
    out.append('    {')
    out += offs
    out.append('    };')
    for (rec, fld, val) in chks:
        if rec != name:
            continue
        if fld == '__size__':
            out.append(f'    static_assert({name}Layout::size == 0x{val:X}u); // the decomp\'s size check')
        elif fld in seen:
            fn = fld + '_' if fld in CXX_RESERVED else fld
            out.append(f'    static_assert({name}Layout::{fn} == 0x{val:X}u); // the decomp\'s offset check')
    out += ['', f'    template <class Env>', f'    struct {name} : Record<Env>', '    {',
            '        using Record<Env>::Record;']
    out += acc
    out += ['    };', '}', '']
    return '\n'.join(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('decomp')
    ap.add_argument('--out', default='src/kamite/game/view')
    ap.add_argument('--records', default='tools/native/views.txt')
    a = ap.parse_args()
    if not shutil.which('clang'):
        sys.exit('views: clang not found')
    names = [l.split('#')[0].strip() for l in open(a.records)]
    names = [n for n in names if n]
    commit = run(['git', '-C', a.decomp, 'rev-parse', '--short', 'HEAD']).stdout.strip() or 'unknown'
    with tempfile.TemporaryDirectory() as tmp:
        inc = prepare_includes(a.decomp, tmp)
        # every header compiles alone: the decomp's layout checks hold under this layout
        bad = []
        for f in sorted(os.listdir(os.path.join(inc, 'godhand'))):
            if f.endswith('.h'):
                r = run(clang_args(inc) + ['-fsyntax-only', '-'], input='#include "godhand/%s"\n' % f)
                if r.returncode != 0:
                    bad.append((f, r.stderr.split('\n')[0]))
        if bad:
            sys.exit('views: headers that fail alone:\n' + '\n'.join(f'  {f}: {e}' for f, e in bad))
        os.makedirs(a.out, exist_ok=True)
        generated = set(names)
        for n in names:
            header = header_for(inc, n)
            recs, _ = layouts(inc, header)
            if n not in recs:
                sys.exit(f'views: {header} has no record layout for {n}')
            size, flds = fields(recs[n])
            text = emit(n, header, commit, size, flds, checks(inc, header), generated)
            open(os.path.join(a.out, n + '.h'), 'w').write(text)
            print(f'{n}: {header}, 0x{size:X} bytes, {sum(1 for f in flds if not re.match(r"unk[0-9A-Fa-f]+$", f["name"]))} named fields')


if __name__ == '__main__':
    main()
