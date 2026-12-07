#!/usr/bin/env python3
"""The rate lab (src/kamite/rate_lab.h, claude/rate-lab.md): one state a trial, played at 30 and at 60 FPS from the same place.

    lab.py gene|em<i> [--modes 0,1] [--phases 0-70] [--frames 60] > trials.txt      trials (every phase of a mode, step 0)
    lab.py run <GHR> <case> <trials.txt> <out stem>                                 both rates (a crash: on with the next trial)
    lab.py report <trials.txt> <out stem> [--all]                                   what doesn't follow the frame rate

The report compares the 30 FPS run's frame n with the 60 FPS run's update 2n until the states part, and looks for fields that
run double: the 60 FPS run's update m = the 30 FPS run's frame m.
"""
import os
import struct
import subprocess
import sys

OBJECT, RECORD = 0x1A00, 12 + 0x1A00 + 48


def trials(argv):
    who = argv[0]
    opt = dict(zip(argv[1::2], argv[2::2]))
    frames = opt.get('--frames', '60')
    limits = {0: 71, 1: 40, 2: 5} if who == 'gene' else {0: 174, 1: 40, 2: 5}
    other = 'em0' if who == 'gene' else 'gene'
    for mode in map(int, opt.get('--modes', '0,1').split(',')):
        a, b = map(int, opt['--phases'].split('-')) if '--phases' in opt else (0, limits[mode] - 1)
        for phase in range(a, b + 1):
            extra = f' 640={other} 648:1=1E 694={other}' if who == 'gene' else ''
            print(f'{who}_{mode}_{phase} {who} {frames} 2F4={mode | phase << 8:X}{extra}')


def run(ghr, case, path, stem):
    total = sum(1 for line in open(path) if len(line.split()) >= 3)
    for fps60 in (0, 1):
        out = f'{stem}.{60 if fps60 else 30}.lab'
        open(out, 'wb').close()
        at = 0
        while at < total:
            env = dict(os.environ, KAMITE_LAB=os.path.abspath(path), KAMITE_LAB_OUT=os.path.abspath(out), KAMITE_LAB_FROM=str(at))
            size = os.path.getsize(out)
            try:
                code = subprocess.run([ghr, '--headless', '--replay-case', case, '--fps60', str(fps60)], env=env, stdout=subprocess.DEVNULL,
                                      stderr=subprocess.DEVNULL, timeout=120 + 12 * (total - at)).returncode
            except subprocess.TimeoutExpired:
                code = 'hang'
            last = at
            if os.path.getsize(out) // RECORD > size // RECORD:
                with open(out, 'r+b') as f:
                    n = os.path.getsize(out) // RECORD
                    f.truncate(n * RECORD)
                    f.seek((n - 1) * RECORD)
                    last = struct.unpack('<I', f.read(4))[0]
            if code == 0 and last >= total - 1:
                break
            print(f'{60 if fps60 else 30} FPS: trial {last} ended the run ({code})', flush=True)
            at = last + 1


def report(path, stem, everything):
    import numpy as np
    names = [line.split() for line in open(path) if len(line.split()) >= 3]
    data = {}
    for rate in (30, 60):
        raw = np.fromfile(f'{stem}.{rate}.lab', dtype=np.uint8)
        raw = raw[:len(raw) // RECORD * RECORD].reshape(-1, RECORD)
        ids = np.frombuffer(raw[:, :4].tobytes(), '<u4')
        data[rate] = {int(t): raw[ids == t] for t in np.unique(ids)}
    for t, words in enumerate(names):
        a, b = data[30].get(t), data[60].get(t)
        if a is None or b is None or len(a) < 3 or len(b) < 5:
            print(f'{words[0]:16} no run')
            continue
        n = min(len(a), (len(b) + 1) // 2)
        obj30, obj60 = a[:, 12:12 + OBJECT].copy(), b[:, 12:12 + OBJECT].copy()
        s30, s60 = (np.frombuffer(o[:, 0x2F4:0x2F8].tobytes(), '<u4') for o in (obj30, obj60))
        pos30, pos60 = (np.frombuffer(o[:, 12 + OBJECT:].tobytes(), '<f4').reshape(-1, 12) for o in (a, b))
        same = s30[:n] == s60[:2 * n:2]
        part = int(np.argmin(same)) if not same.all() else n     # the first frame with another state
        # moveMotion poses the frame before its advance, so frame n of the 30 FPS run lies between the 60 FPS run's updates
        # 2n - 2 and 2n: the distance to that path
        gap, turn = np.zeros(1), np.zeros(1)
        if part > 1:
            path = pos60[:2 * part, :3] - (pos60[0, :3] - pos30[0, :3])  # the four frames before the poke parted them a little
            spots = np.stack([path[np.clip(2 * np.arange(part) + o, 0, len(path) - 1)] for o in (-2, -1, 0)], 0)
            ends = [(spots[i], spots[i + 1]) for i in range(2)]
            best = []
            for p0, p1 in ends:
                d = p1 - p0
                u = np.clip(((pos30[:part, :3] - p0) * d).sum(1) / np.maximum((d * d).sum(1), 1e-12), 0, 1)
                best.append(np.linalg.norm(pos30[:part, :3] - p0 - u[:, None] * d, axis=1))
            gap = np.minimum(*best)
            ry30, ry60 = (np.frombuffer(o[:, 0x104:0x108].tobytes(), '<f4') for o in (obj30, obj60))
            ry60 = ry60 - (ry60[0] - ry30[0])
            near = np.stack([ry60[np.clip(2 * np.arange(part) + o, 0, len(ry60) - 1)] for o in (-2, -1, 0)], 0)
            lo, hi = near.min(0), near.max(0)
            turn = np.where(hi - lo > 3.0, 0.0, np.maximum(0.0, np.maximum(lo - ry30[:part], ry30[:part] - hi)))
            turn = np.where(turn > 3.0, 0.0, turn)
        flags = []
        if part > 3:
            p, q = (np.frombuffer(o.tobytes(), '<f4').reshape(len(o), -1) for o in (obj30, obj60))
            m = min(part, len(q) // 2)
            with np.errstate(all='ignore'):
                close = (np.abs(p[:m] - q[:2 * m:2]).max(axis=0) < 0.02) & (np.abs(p[:m]).max(axis=0) > 1e-5)
            for kind in ('<f4', '<i4', '<i2', 'i1'):
                w = np.dtype(kind).itemsize
                x, y = (np.frombuffer(o.tobytes(), kind).reshape(len(o), -1).astype(np.float64) for o in (obj30, obj60))
                with np.errstate(all='ignore'):
                    m = min(part, len(y) // 2)
                    tol = 1e-3 if kind == '<f4' else 0
                    moves = np.abs(np.diff(x[:m], axis=0)).max(axis=0) > 0
                    right = np.abs(x[:m] - y[:2 * m:2]).max(axis=0)
                    k = max(4, m // 2)
                    double = np.abs(x[1:k] - y[1:k]).max(axis=0)
                    if len(y) > k:  # the update after a state's start held
                        double = np.minimum(double, np.abs(x[1:k] - y[2:k + 1]).max(axis=0))
                    real = (np.abs(x[:m]).max(axis=0) < 1e6) & ((kind != '<f4') | (np.abs(x[:m]).max(axis=0) > 1e-5))
                    steps = np.count_nonzero(np.diff(x[:k], axis=0), axis=0)
                hit = np.nonzero(moves & real & (right > max(tol, 0.5 * (w != 4 or kind != '<f4'))) & (double <= tol) & (steps >= 3))[0]
                for f in hit:
                    if kind != '<f4' and close[f * w // 4]:  # a float's own bits
                        continue
                    if not any(abs(f * w - o) < 4 for o, *_ in flags):
                        flags.append((int(f * w), kind[-2:], x[0, f], x[min(3, m - 1), f], y[min(6, len(y) - 1), f]))
        ends = [f'{v & 255}/{v >> 8 & 255}/{v >> 16 & 255}' for v in (s30[min(part, len(s30) - 1)], s60[min(2 * part, len(s60) - 1)])]
        late = ''
        if part < n:
            hits = np.nonzero(s60 == s30[part])[0]
            hits = hits[hits > 2 * part - 60]
            late = f'  states part at frame {part}: {ends[0]} at 30, {ends[1]} at 60' + (f' (60 gets there at {hits[0] / 2:.1f})' if len(hits) else '')
        mf = np.frombuffer(obj30[:, 0x41C:0x420].tobytes(), '<f4')
        still = np.nonzero((np.diff(mf[:12]) == 0) & (np.diff((s30[:12] >> 16 & 0xFF).astype(int)) != 0))[0]  # steps race past a motion that stands still
        if len(still) >= 2:
            late += '  (no motion for this kind?)'
        if everything or flags or late or gap.max() > 0.03 or turn.max() > 0.05:
            first = f' from frame {int(np.argmax(gap > 0.04))}' if gap.max() > 0.04 else ''
            print(f'{words[0]:16} {part:3} frames  apart {gap.max():.3f} m{first}, {np.degrees(turn.max()):.1f} deg' + late)
            for o, kind, v0, v3, w6 in flags:
                print(f'      DOUBLE +0x{o:X} {kind}: {v0:.4g} -> {v3:.4g} after 3 frames at 30, {w6:.4g} at 60')


if __name__ == '__main__':
    if sys.argv[1] == 'run':
        run(*sys.argv[2:6])
    elif sys.argv[1] == 'report':
        report(sys.argv[2], sys.argv[3], '--all' in sys.argv)
    else:
        trials(sys.argv[1:])
