#!/usr/bin/env python3
"""Summarize or compare present intervals emitted by PS2X_FRAME_TIMES."""

import argparse
import csv
import math
from pathlib import Path
from statistics import median


def intervals(path, warmup, duration):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = csv.DictReader(stream)
        if not {"seconds", "interval_ms"}.issubset(rows.fieldnames or []):
            raise ValueError("expected PS2X_FRAME_TIMES columns seconds and interval_ms")
        first = previous = None
        samples = []
        for row in rows:
            try:
                seconds = float(row["seconds"])
                interval = float(row["interval_ms"])
                if not math.isfinite(seconds) or not math.isfinite(interval):
                    raise ValueError
                if seconds < 0 or interval < 0 or (previous is not None and seconds < previous):
                    raise ValueError
            except (TypeError, ValueError):
                raise ValueError(f"invalid timing at CSV line {rows.line_num}") from None
            if first is None:
                first = seconds
            elif previous >= first + warmup and (duration is None or seconds < first + warmup + duration):
                if interval > 0:
                    samples.append(interval)
            previous = seconds
        if not samples:
            raise ValueError("no positive intervals in the selected capture window")
        if duration is not None and previous < first + warmup + duration:
            raise ValueError("capture ends before the requested measurement window does")
        return samples


def metrics(samples, slow_limit):
    ordered = sorted(samples)
    return {
        "samples": len(ordered),
        "p50 (ms)": median(ordered),
        "p95 (ms)": ordered[math.ceil(len(ordered) * 0.95) - 1],
        "p99 (ms)": ordered[math.ceil(len(ordered) * 0.99) - 1],
        "max (ms)": ordered[-1],
        "100ms+ (%)": 100 * sum(value >= 100 for value in ordered) / len(ordered),
        "slow (%)": 100 * sum(value > slow_limit for value in ordered) / len(ordered),
    }


def finite_number(text):
    value = float(text)
    if not math.isfinite(value):
        raise argparse.ArgumentTypeError("expected a finite number")
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path, nargs="?")
    parser.add_argument("--fps", type=finite_number, default=60, help="target present rate (default: 60)")
    parser.add_argument("--warmup", type=finite_number, default=0, help="seconds to discard after first present")
    parser.add_argument("--duration", type=finite_number, help="seconds to analyze after warm-up")
    args = parser.parse_args()
    if args.fps <= 0 or args.warmup < 0 or (args.duration is not None and args.duration <= 0):
        parser.error("FPS and duration must be positive; warm-up must be nonnegative")
    slow_limit = 1500 / args.fps
    results = []
    for path in (args.baseline, args.candidate):
        if path is not None:
            try:
                results.append(metrics(intervals(path, args.warmup, args.duration), slow_limit))
            except (OSError, ValueError, csv.Error) as exc:
                parser.error(f"{path}: {exc}")

    print(f"Present intervals at target {args.fps:g} FPS; slow = over {slow_limit:.2f} ms")
    if len(results) == 1:
        print(f"{'metric':<14} {'capture':>12}")
    else:
        print(f"{'metric':<14} {'baseline':>12} {'candidate':>12} {'delta':>12}")
    for label, baseline in results[0].items():
        if label == "samples":
            rest = f" {results[1][label]:12d}" if len(results) == 2 else ""
            print(f"{label:<14} {baseline:12d}{rest}")
            continue
        rest = ""
        if len(results) == 2:
            candidate = results[1][label]
            rest = f" {candidate:12.2f} {candidate - baseline:+12.2f}"
        print(f"{label:<14} {baseline:12.2f}{rest}")


if __name__ == "__main__":
    main()
