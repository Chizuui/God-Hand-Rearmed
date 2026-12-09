#!/bin/bash
# Builds and runs tools/fps60/rate_k_test.cpp with the include flags of a configured build's frame_patches.cpp.
# usage: tools/fps60/rate_k_test.sh <build dir with compile_commands.json>   (from the repo root)
set -e
B=${1:-build/port}
FLAGS=$(python3 -I - "$B" <<'PY'
import json, sys, shlex
cc = json.load(open(sys.argv[1] + '/compile_commands.json'))
e = next(x for x in cc if x['file'].endswith('src/kamite/frame_patches.cpp'))
cmd = shlex.split(e['command']); out = []; i = 0
while i < len(cmd):
    a = cmd[i]
    if a == '-isystem': out += [a, cmd[i + 1]]; i += 2; continue
    if a.startswith(('-I', '-D')): out.append(a)
    i += 1
print(' '.join(shlex.quote(a) for a in out))
PY
)
cd "$(dirname "$0")/../.."
eval g++ -std=c++20 -O1 -msse4.1 -w $FLAGS tools/fps60/rate_k_test.cpp -Wl,--unresolved-symbols=ignore-all -o /tmp/rate_k_test
/tmp/rate_k_test
