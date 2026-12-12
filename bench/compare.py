#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare completed QNX and Linux fault-to-trip CSVs with nearest-rank percentiles."""

from __future__ import annotations

import argparse
import csv
import math
from pathlib import Path


def read_run(root: Path) -> tuple[list[float], int]:
    paths = sorted(root.rglob("mu.csv"))
    if not paths:
        raise ValueError(f"no mu.csv under {root}")
    values: list[float] = []
    missed = 0
    for path in paths:
        with path.open(newline="") as stream:
            for row in csv.DictReader(stream):
                latency = row.get("latency_us")
                if latency == "missed":
                    missed += 1
                elif latency:
                    value = float(latency)
                    if not math.isfinite(value) or value < 0:
                        raise ValueError(f"invalid latency in {path}: {latency!r}")
                    values.append(value)
    if not values and not missed:
        raise ValueError(f"empty run: {root}")
    values.sort()
    return values, missed


def percentile(values: list[float], percent: float) -> float:
    if not values:
        return float("nan")
    rank = max(1, math.ceil(percent / 100.0 * len(values)))
    return values[rank - 1]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("qnx", type=Path, help="completed QNX result directory")
    parser.add_argument("linux", type=Path, help="completed Linux result directory")
    args = parser.parse_args()
    runs = {"QNX": read_run(args.qnx), "Linux": read_run(args.linux)}

    print("Fault inception to first trip message, measured on mu-qnx (microseconds)")
    print("The figures include the relay's nominal 1 ms detection window.")
    print("Nearest-rank percentiles; missed faults are counted separately, never excluded silently.\n")
    print("OS       trips / faults      p50      p99    p99.99  p99.9999      max")
    for name, (values, missed) in runs.items():
        total = len(values) + missed
        metrics = [percentile(values, p) for p in (50, 99, 99.99, 99.9999)]
        maximum = values[-1] if values else float("nan")
        print(f"{name:<6} {len(values):>7} / {total:<7} " + " ".join(f"{v:>8.0f}" for v in (*metrics, maximum)))
    print(f"\nQNX source: {args.qnx}")
    print(f"Linux source: {args.linux}")


if __name__ == "__main__":
    main()
