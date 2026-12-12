#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Seal a deterministic 30/70 split from event IDs and labels, before opening waveforms.

Input CSV must contain only `id,label` metadata. Each label is split separately so
both tuning and holdout sets include each event class. Commit the resulting JSON and
its SHA-256 before retrieving waveform data or adjusting relay settings.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
from collections import defaultdict
from pathlib import Path

SEED = "qnx-substation-gesl-2026-12-12-v1"


def split_rows(source: Path) -> dict[str, object]:
    raw = source.read_bytes()
    groups: dict[str, list[str]] = defaultdict(list)
    seen: set[str] = set()

    with source.open("r", encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        if reader.fieldnames != ["id", "label"]:
            raise ValueError("metadata CSV must have exactly two columns: id,label")
        for line, row in enumerate(reader, start=2):
            record_id = row["id"].strip()
            label = row["label"].strip()
            if not record_id or not label:
                raise ValueError(f"line {line}: id and label are required")
            if record_id in seen:
                raise ValueError(f"line {line}: duplicate id {record_id!r}")
            seen.add(record_id)
            groups[label].append(record_id)

    if not seen:
        raise ValueError("metadata CSV has no records")

    tuning: list[str] = []
    holdout: list[str] = []
    counts: dict[str, dict[str, int]] = {}
    for label, ids in sorted(groups.items()):
        if len(ids) < 2:
            raise ValueError(f"label {label!r} has fewer than two records")
        ordered = sorted(
            ids,
            key=lambda record_id: (
                hashlib.sha256(f"{SEED}\0{record_id}".encode()).hexdigest(),
                record_id,
            ),
        )
        cut = min(len(ids) - 1, max(1, math.floor(len(ids) * 0.3)))
        tuning.extend(ordered[:cut])
        holdout.extend(ordered[cut:])
        counts[label] = {"tuning": cut, "holdout": len(ids) - cut}

    return {
        "version": 1,
        "source_sha256": hashlib.sha256(raw).hexdigest(),
        "seed": SEED,
        "method": "stratified sha256 ordering by id; floor(0.3 * class size), minimum 1",
        "counts": counts,
        "tuning_ids": sorted(tuning),
        "holdout_ids": sorted(holdout),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata_csv", type=Path)
    parser.add_argument("--out", type=Path, default=Path("eval/split.json"))
    args = parser.parse_args()
    result = split_rows(args.metadata_csv)
    if args.out.exists():
        raise SystemExit(f"refusing to overwrite sealed split: {args.out}")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    digest = hashlib.sha256(args.out.read_bytes()).hexdigest()
    print(f"{digest}  {args.out}")


if __name__ == "__main__":
    main()
