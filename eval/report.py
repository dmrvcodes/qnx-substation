#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Render a PROTECT-90 replay JSON as an auditable Markdown report."""

from __future__ import annotations

import argparse
import json
import math
from collections import Counter, defaultdict
from pathlib import Path


def nearest(values: list[float], q: float) -> float:
    values = sorted(values)
    return values[max(0, math.ceil(q * len(values)) - 1)]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("--out", type=Path, default=Path("results/protect90-REPORT.md"))
    args = parser.parse_args()
    data = json.loads(args.input.read_text())
    partition = data["partition"]
    episodes = data["episodes"]
    counts = Counter(row["status"] for row in episodes)
    by_class: dict[str, Counter[str]] = defaultdict(Counter)
    for row in episodes:
        by_class[row["fault_type"]][row["status"]] += 1
    detected = [row["latency_ms"] for row in episodes if row["status"] == "detected"]
    partition_note = (
        "This tuning partition may be used to assess candidate settings; it is not an independent score."
        if partition == "tuning"
        else "The held-out partition is evaluated once with the settings frozen before the replay."
    )
    lines = [
        f"# PROTECT-90 {partition} partition replay",
        "",
        f"Dataset: {data['dataset']}  ",
        f"Partition: {data['partition']} ({len(episodes)} episodes)  ",
        f"Split SHA-256: `{data['split_sha256']}`  ",
        f"Archive MD5: `{data['archive_md5']}`  ",
        f"Settings and replay mode: `{data['setting']}`  ",
        "",
        "This is an **open-loop replay of simulated 90 kV faults** through the 20 kV relay core, "
        f"not a field recording or a QNX timing measurement. {partition_note} "
        "A `pre_event` trip occurs before the labeled fault onset; "
        "`late` means the first trip occurred after its labeled end.",
        "",
        "| Outcome | Episodes | Share |",
        "|---|---:|---:|",
    ]
    for status in ("detected", "pre_event", "late", "missed"):
        count = counts[status]
        lines.append(f"| {status} | {count} | {100 * count / len(episodes):.2f}% |")
    lines.extend(["", "| Fault type | Detected | Pre-event | Late | Missed |", "|---|---:|---:|---:|---:|"])
    for label, group in sorted(by_class.items()):
        lines.append(f"| {label} | {group['detected']} | {group['pre_event']} | {group['late']} | {group['missed']} |")
    if detected:
        lines.extend([
            "",
            f"Detected trip latency, event onset to first trip: p50 {nearest(detected, .5):.3f} ms, "
            f"p99 {nearest(detected, .99):.3f} ms, max {max(detected):.3f} ms.",
        ])
    lines.extend([
        "",
        "Input: three phase currents at `Bus_1_Line_01_02A`, linearly resampled from 6.4 to 4 kHz. "
        "No voltage, directionality, or breaker feedback was used. The dataset contains faults, so "
        "there is no false-trip rate for normal events. The source network and relay settings have "
        "different nominal voltages; this result measures cross-domain behavior, not protection compliance.",
    ])
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text("\n".join(lines) + "\n")
    print(args.out)


if __name__ == "__main__":
    main()
