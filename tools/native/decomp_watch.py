#!/usr/bin/env python3
"""The decomp feed for the native road (rung 3+, claude/native-next.md; K's answer 1 on the method, Nov 21).

Every native records where it came from in tools/native/sources.csv: the decomp's matched C (its file, the decomp
commit it was written from, and a hash of the function's C), or "asm" (written from the disassembly because the decomp
had no C for it yet). This script compares that record with a decomp checkout and lists what the decomp's progress
offers the port:

  1. natives written from asm whose function is now matched C (rewrite from the C; the harness proves it equal),
  2. natives written from the decomp whose C changed since (a rename or a fix to read; the native stays bit-exact
     either way: the C matches the same machine code), and those whose function the decomp no longer counts as
     matched (DROPPED: back to INCLUDE_ASM; the native stays as checked, only its sources.csv line is out of date),
  3. functions newly matched in the rung-4 subsystems (motion, collision, cloth, effects; tools/perf/subsystems.py
     classifies them) against the baseline in tools/native/decomp_rung4.txt,
  4. the manifest's own health: natives registered in src/kamite/native without a sources.csv line, or lines whose
     native is gone.

A function counts as matched as the decomp counts it (progress/report.json matched_functions): a compile_config.json
carved_funcs entry whose tu is under src/ (.c, .cc or a matching .s) and whose name no INCLUDE_ASM("...", name) line
under src/ names. Matched is keyed by address (carved_funcs vaddr), so a rename upstream doesn't unmatch a native.
The C itself (for the CHANGED hash and --show) comes from a scan of the definitions in src/ (.c / .cpp / .cc): the one
in the function's own tu first, else one of that name elsewhere; a function the scan can't find (a .s tu, a
definition the scan doesn't parse) is hashed as its whole tu file instead, and the output says so ("tu file").

Usage (the weekly upstream watch, claude/upstream-watch.md; a decomp checkout is input data: its own empty directory,
nothing run inside it, python3 -I):
    git clone --depth 1 --filter=blob:none --sparse https://github.com/LucasPicoli/god-hand-decomp /tmp/decomp
    git -C /tmp/decomp sparse-checkout set config include src progress   # cone mode keeps the root's compile_config.json
    python3 tools/native/decomp_watch.py /tmp/decomp                  # the report
    python3 tools/native/decomp_watch.py /tmp/decomp --update         # also move the rung-4 baseline to this commit
    python3 tools/native/decomp_watch.py /tmp/decomp --show 0x151398  # one function: its file, hash and C
    python3 tools/native/decomp_watch.py /tmp/decomp --record 0x151398 [--note "..."]
                                                                       # the sources.csv line for a native written
                                                                       # from the decomp's C (prints it)
Exit status: 0 = nothing to act on, 1 = something listed, 2 = usage / input error.
"""

import argparse
import csv
import hashlib
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SOURCES = os.path.join(HERE, "sources.csv")
BASELINE = os.path.join(HERE, "decomp_rung4.txt")
NATIVE_DIR = os.path.join(ROOT, "src", "kamite", "native")
GAME_DIR = os.path.join(ROOT, "src", "kamite", "game")
FUNCTIONS_CSV = os.path.join(ROOT, "recomp", "kamite_functions.csv")
RUNG4 = ("motion", "collision", "cloth", "effects")


# ---- the decomp side --------------------------------------------------------------------------------------------

def decomp_commit(decomp):
    try:
        return subprocess.run(["git", "-C", decomp, "rev-parse", "--short=7", "HEAD"], capture_output=True, text=True,
                              check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return "unknown"


def load_symbols(decomp):
    """address -> decomp name, for every type:func line of config/symbol_addrs.txt."""
    path = os.path.join(decomp, "config", "symbol_addrs.txt")
    rx = re.compile(r"^\s*([A-Za-z_]\w*)\s*=\s*0x([0-9A-Fa-f]+)\s*;.*type:func")
    by_address = {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = rx.match(line)
            if m:
                by_address.setdefault(int(m.group(2), 16), m.group(1))
    return by_address


def decomp_name(symbols, address):
    """The decomp's name at an address; splat's auto-name for an address symbol_addrs.txt doesn't list yet."""
    return symbols.get(address, f"func_{address:08X}")


_COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
# A definition: an optional __attribute__((...)) prefix (the decomp's section-placed trampolines), the return type,
# the name, the parameters, the body's brace.
_DEF = re.compile(
    r"^(?![ \t#])(?:__attribute__[ \t]*\(\((?:[^()\n]|\([^()\n]*\))*\)\)[ \t]*)?"
    r"(?:[A-Za-z_][\w \t\*]*?[\s\*])?([A-Za-z_]\w*)[ \t]*\(((?:[^;{}()]|\([^()]*\))*)\)[ \t\r\n]*\{",
    re.M)
_ASM = re.compile(r'^\s*INCLUDE_ASM\(\s*"[^"]*"\s*,\s*([A-Za-z_]\w*)\s*\)', re.M)
_NOT_FUNCTIONS = {"if", "while", "for", "switch", "return", "sizeof", "do", "else"}


def _blank_comments(text):
    """Comments replaced by spaces of the same length (offsets stay valid)."""
    return _COMMENT.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)


def _body_end(text, brace):
    """The offset just past the brace matching text[brace] ('{'), skipping strings and character constants."""
    depth, i, n = 0, brace, len(text)
    while i < n:
        c = text[i]
        if c in "\"'":
            q, i = c, i + 1
            while i < n and text[i] != q:
                i += 2 if text[i] == "\\" else 1
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return n


def index_definitions(decomp):
    """{(relative file, name): the definition's text without comments} for every .c / .cpp / .cc under src/ (the first
    of a name in a file); plus every name an INCLUDE_ASM("...", name) line under src/ (any file) names."""
    defs, asm = {}, set()
    src = os.path.join(decomp, "src")
    for base, dirs, files in os.walk(src):
        dirs.sort()
        for name in sorted(files):
            path = os.path.join(base, name)
            with open(path, encoding="utf-8", errors="replace") as f:
                text = _blank_comments(f.read())
            for m in _ASM.finditer(text):
                asm.add(m.group(1))
            if not name.endswith((".c", ".cpp", ".cc")):
                continue
            rel = os.path.relpath(path, decomp).replace(os.sep, "/")
            for m in _DEF.finditer(text):
                fn = m.group(1)
                if fn in _NOT_FUNCTIONS:
                    continue
                end = _body_end(text, m.end() - 1)
                defs.setdefault((rel, fn), text[m.start():end])
    return defs, asm


def load_matched(decomp, asm):
    """address -> (decomp name, tu) of every function the decomp counts as matched: compile_config.json carved_funcs
    entries with a tu under src/ whose name no INCLUDE_ASM line names (= progress/report.json matched_functions)."""
    with open(os.path.join(decomp, "compile_config.json"), encoding="utf-8") as f:
        carved = json.load(f)["carved_funcs"]
    matched = {}
    for entry in carved:
        name, tu = entry.get("name"), entry.get("tu", "")
        if name and tu.startswith("src/") and name not in asm:
            matched[int(entry["vaddr"], 16)] = (name, tu)
    return matched


def report_matched(decomp):
    """progress/report.json measures.matched_functions, or None when the checkout has no progress/."""
    try:
        with open(os.path.join(decomp, "progress", "report.json"), encoding="utf-8") as f:
            return json.load(f)["measures"]["matched_functions"]
    except (OSError, KeyError, ValueError):
        return None


def matched_text(decomp, defs, name, tu):
    """(text, how) for a matched function: its definition in its tu, else one of that name elsewhere under src/
    ("in <file>"), else its whole tu file ("tu file": the scan can't find it)."""
    if (tu, name) in defs:
        return defs[(tu, name)], ""
    for (rel, fn), text in defs.items():
        if fn == name:
            return text, f"in {rel}"
    with open(os.path.join(decomp, tu), encoding="utf-8", errors="replace") as f:
        return f.read(), "tu file"


def definition_hash(text):
    """A short hash of a definition with comments gone and whitespace runs collapsed: formatting alone changes nothing."""
    norm = re.sub(r"\s+", " ", _blank_comments(text)).strip()
    return hashlib.sha1(norm.encode("utf-8")).hexdigest()[:12]


# ---- our side ----------------------------------------------------------------------------------------------------

def load_sources():
    rows = []
    with open(SOURCES, encoding="utf-8", newline="") as f:
        for row in csv.DictReader(line for line in f if not line.startswith("#")):
            row["address"] = int(row["address"], 16)
            rows.append(row)
    return rows


def registered_natives():
    """The recompiled names registered by src/kamite/native/*.cpp (registerFunction / the add lambdas) and by the
    readable game natives in src/kamite/game/ (Native 60 FPS: their registration tables name each function; every
    string literal there that is a recompiled function's name counts)."""
    names = set()
    rx = re.compile(r'(?:NativeFunction(?:\s+\w+)?\s*\{|\badd[\w<>&:, ]*\()\s*"([^"]+)"')
    for name in sorted(os.listdir(NATIVE_DIR)):
        if name.endswith(".cpp"):
            with open(os.path.join(NATIVE_DIR, name), encoding="utf-8") as f:
                names.update(rx.findall(f.read()))
    known = set(recompiled_names().values())
    for root, _, files in os.walk(GAME_DIR):
        for name in sorted(files):
            if name.endswith(".cpp"):
                with open(os.path.join(root, name), encoding="utf-8") as f:
                    names.update(n for n in re.findall(r'"(\w+)"', f.read()) if n in known)
    return names


def recompiled_names():
    """address -> our recompiled name (recomp/kamite_functions.csv)."""
    out = {}
    with open(FUNCTIONS_CSV, encoding="utf-8", newline="") as f:
        for row in csv.DictReader(f):
            out[int(row["Start"], 16)] = row["Name"]
    return out


def classifier():
    sys.path.insert(0, os.path.join(ROOT, "tools", "perf"))
    try:
        import subsystems  # noqa: E402 (rung 1's rules: tools/perf/subsystems.csv)
    finally:
        sys.path.pop(0)
    return subsystems.Classifier()


def load_baseline():
    """(commit, {address: (name, subsystem)}) of the rung-4 functions unmatched at the baseline's commit."""
    if not os.path.exists(BASELINE):
        return None, None
    commit, rows = None, {}
    with open(BASELINE, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line.startswith("# commit "):
                commit = line.split()[2]
            elif line and not line.startswith("#"):
                address, name, subsystem = line.split()
                rows[int(address, 16)] = (name, subsystem)
    return commit, rows


def write_baseline(commit, unmatched):
    with open(BASELINE, "w", encoding="utf-8", newline="\n") as f:
        f.write("# The rung-4 functions (motion, collision, cloth, effects; tools/perf/subsystems.py) the decomp had not\n")
        f.write("# matched at this commit: tools/native/decomp_watch.py lists the ones matched since. --update rewrites it.\n")
        f.write(f"# commit {commit}\n")
        for address in sorted(unmatched):
            name, subsystem = unmatched[address]
            f.write(f"0x{address:08X} {name} {subsystem}\n")


# ---- the report --------------------------------------------------------------------------------------------------

def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("decomp", help="a god-hand-decomp checkout (config + src)")
    ap.add_argument("--update", action="store_true", help="move the rung-4 baseline to this decomp commit")
    ap.add_argument("--show", help="one function by address: its decomp name, file, hash and C")
    ap.add_argument("--record", help="print the sources.csv line for a native written from this address's C")
    ap.add_argument("--note", default="", help="the note column for --record")
    args = ap.parse_args(argv[1:])

    if not os.path.isdir(os.path.join(args.decomp, "src")) or \
            not os.path.isfile(os.path.join(args.decomp, "compile_config.json")):
        print(f"decomp_watch: {args.decomp} has no src/ or compile_config.json (sparse-checkout set config include "
              f"src progress)", file=sys.stderr)
        return 2
    commit = decomp_commit(args.decomp)
    symbols = load_symbols(args.decomp)
    defs, asm = index_definitions(args.decomp)
    matched = load_matched(args.decomp, asm)

    if args.show or args.record:
        address = int(args.show or args.record, 16)
        if address not in matched:
            print(f"0x{address:08X} {decomp_name(symbols, address)}: not matched at {commit}", file=sys.stderr)
            return 2
        name, tu = matched[address]
        text, how = matched_text(args.decomp, defs, name, tu)
        if args.show:
            print(f"0x{address:08X} {name} {tu} {commit} {definition_hash(text)}{f' ({how})' if how else ''}\n{text}")
        else:
            if how:
                print(f"note: the hash is of {how} (the definition scan didn't find {name} in {tu})", file=sys.stderr)
            ours = recompiled_names().get(address, name)
            print(f"{ours},0x{address:08X},decomp,{name},{tu},{commit},{definition_hash(text)},{args.note}")
        return 0

    listed = 0
    report = report_matched(args.decomp)
    by_ext = {}
    for _, tu in matched.values():
        ext = os.path.splitext(tu)[1]
        by_ext[ext] = by_ext.get(ext, 0) + 1
    print(f"decomp {commit}: {len(matched)} functions matched ("
          + ", ".join(f"{n} {e}" for e, n in sorted(by_ext.items(), key=lambda kv: -kv[1]))
          + f"; {len(asm)} INCLUDE_ASM), {len(symbols)} named; progress/report.json "
          + (f"matched_functions {report}" + ("" if report == len(matched) else "  <-- DIFFERS")
             if report is not None else "not in this checkout"))

    # 4. The manifest's health first: a native without a source line can't be watched.
    sources = load_sources()
    registered = registered_natives()
    in_manifest = {row["name"] for row in sources}
    missing = sorted(registered - in_manifest)
    gone = sorted(in_manifest - registered)
    for name in missing:
        print(f"  MANIFEST  {name}: registered in src/kamite/native without a line in tools/native/sources.csv")
    for name in gone:
        print(f"  MANIFEST  {name}: in tools/native/sources.csv but no longer registered")
    listed += len(missing) + len(gone)

    # 1 + 2. Natives against the decomp.
    rewrite, changed, dropped = [], [], []
    for row in sources:
        address, source = row["address"], row["source"]
        if source == "asm":
            if address in matched:
                rewrite.append((row,) + matched[address])
        elif source == "decomp":
            if address not in matched:
                name = decomp_name(symbols, address)
                why = "INCLUDE_ASM'd" if name in asm else "no carved_funcs entry with a tu under src/"
                dropped.append((row, name, why))
            else:
                name, tu = matched[address]
                text, how = matched_text(args.decomp, defs, name, tu)
                h = definition_hash(text)
                if h != row["decomp_hash"]:
                    was = f" (was {row['decomp_name']})" if row["decomp_name"] != name else ""
                    hashed = f", hashed as its {how}" if how == "tu file" else (f", {how}" if how else "")
                    changed.append((row, name, f"{tu}{was}{hashed}: C changed since {row['decomp_commit']} "
                                               f"({row['decomp_hash']} -> {h})"))
    print(f"natives: {len(sources)} ({sum(r['source'] == 'decomp' for r in sources)} from the decomp's C, "
          f"{sum(r['source'] == 'asm' for r in sources)} from asm)")
    for row, name, tu in rewrite:
        print(f"  REWRITE   {row['name']} 0x{row['address']:08X}: written from asm, now matched as {name} in {tu}")
    for row, name, why in changed:
        print(f"  CHANGED   {row['name']} 0x{row['address']:08X}: {why}")
    for row, name, why in dropped:
        print(f"  DROPPED   {row['name']} 0x{row['address']:08X}: written from the decomp's C ({row['decomp_file']}, "
              f"{row['decomp_commit']}); not matched at {commit} ({name} {why}). The native is unchanged; its "
              f"sources.csv line says decomp")
    listed += len(changed) + len(dropped)
    # Asm natives with matched C are a standing list until each is rewritten: print them, but only new ones count.
    base_commit, baseline = load_baseline()

    # 3. Rung-4 subsystems.
    classify = classifier()
    ours = recompiled_names()
    unmatched, matched_count = {}, {s: 0 for s in RUNG4}
    total = {s: 0 for s in RUNG4}
    for address, name in symbols.items():
        subsystem = classify(address, ours.get(address, name))
        if subsystem not in RUNG4:
            continue
        total[subsystem] += 1
        if address in matched:
            matched_count[subsystem] += 1
        else:
            unmatched[address] = (name, subsystem)
    print("rung 4 (matched / classified): " + ", ".join(f"{s} {matched_count[s]}/{total[s]}" for s in RUNG4))
    if baseline is None:
        print(f"  no baseline yet ({os.path.relpath(BASELINE, ROOT)}): run with --update to start one")
    else:
        newly = sorted(a for a in baseline if a not in unmatched)
        for address in newly:
            name, subsystem = baseline[address]
            now, where = matched.get(address, (decomp_name(symbols, address), "?"))
            print(f"  RUNG4     0x{address:08X} {now} ({subsystem}): matched since {base_commit}, {where}")
        listed += len(newly)
    if args.update:
        write_baseline(commit, unmatched)
        print(f"baseline -> {commit} ({len(unmatched)} rung-4 functions unmatched)")
    if rewrite:
        print(f"({len(rewrite)} REWRITE lines: asm natives with matched C, a standing list until each is rewritten)")
    return 1 if listed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
