#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Replay a sealed PROTECT-90 partition through relay_core_step at 4 kHz.

Run this inside an OS sandbox with network disabled. The dataset contains pandas
pickles; the RestrictedUnpickler rejects globals outside pandas/numpy and a tiny
set of builtins. The archive checksum must match the published Zenodo file.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import io
import json
import pickle
import subprocess
import zipfile
from collections import Counter
from pathlib import Path

import numpy as np
import pandas as pd

from remote_zip import RemoteRangeFile

ROOT = Path(__file__).resolve().parents[1]
ARCHIVE_MD5 = "7cf176f169299b825ba6a6be102edca8"
ARCHIVE_URL = "https://zenodo.org/records/21109169/files/hv_double_line_90kv_preprocessed_data.zip?download=1"
COLUMNS = [f"Bus_1_Line_01_02A_cur_L{i}_A" for i in range(1, 4)]
ZIP_PREFIX = "hv_double_line_90kv_preprocessed_data/"


class RestrictedUnpickler(pickle.Unpickler):
    def find_class(self, module: str, name: str) -> object:
        if module in {"numpy", "pandas"} or module.startswith(("numpy.", "pandas.")):
            return super().find_class(module, name)
        if module == "builtins" and name in {"slice", "range", "set"}:
            return super().find_class(module, name)
        raise pickle.UnpicklingError(f"disallowed global: {module}.{name}")


def md5_file(path: Path) -> str:
    digest = hashlib.md5()  # noqa: S324 - match the publisher's integrity checksum
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(8 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def load_metadata(path: Path) -> dict[str, dict[str, str]]:
    with path.open(newline="", encoding="utf-8") as stream:
        rows = {row["sample_id"]: row for row in csv.DictReader(stream)}
    return rows


def replay(archive: zipfile.ZipFile, record_id: str, binary: Path) -> tuple[int, int, int]:
    name = f"{ZIP_PREFIX}{record_id}_sample_hv_double_line_90kv.pkl"
    frame = RestrictedUnpickler(io.BytesIO(archive.read(name))).load()
    if not isinstance(frame, pd.DataFrame) or len(frame) != 6400:
        raise ValueError(f"unexpected waveform shape for {record_id}")
    source_t = frame["time_s"].to_numpy(dtype=np.float64)
    if not np.all(np.diff(source_t) > 0):
        raise ValueError(f"non-monotonic timestamps for {record_id}")
    target_t = np.arange(1, 4001, dtype=np.float64) / 4000.0
    currents = np.column_stack(
        [np.interp(target_t, source_t, frame[column].to_numpy(dtype=np.float64)) for column in COLUMNS]
    ).astype("<f8", copy=False)
    if not np.isfinite(currents).all():
        raise ValueError(f"non-finite currents for {record_id}")
    result = subprocess.run([str(binary)], input=currents.tobytes(), capture_output=True, check=True)
    count, first, trips = map(int, result.stdout.decode("ascii").strip().split(","))
    if count != 4000:
        raise ValueError(f"relay consumed {count} samples for {record_id}")
    return count, first, trips


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--partition", choices=("tuning", "holdout"), required=True)
    parser.add_argument("--archive", type=Path, default=ROOT / "eval/data/protect90_waveforms.zip")
    parser.add_argument("--labels", type=Path, default=ROOT / "eval/data/protect90_labels.csv")
    parser.add_argument("--binary", type=Path, default=ROOT / "build/replay_core")
    parser.add_argument("--limit", type=int, help="smoke test only; forbidden for holdout")
    parser.add_argument("--remote", action="store_true", help="read tuning episodes by HTTP range")
    parser.add_argument("--out", type=Path, help="override the result path (for tuning smoke tests)")
    args = parser.parse_args()
    if args.partition == "holdout" and args.limit is not None:
        parser.error("holdout partition must run in full")
    if args.partition == "holdout" and args.remote:
        parser.error("holdout partition requires a verified local archive")
    if not args.binary.is_file():
        parser.error(f"missing replay binary: {args.binary}")
    if not args.remote and md5_file(args.archive) != ARCHIVE_MD5:
        raise ValueError("waveform archive does not match the Zenodo MD5")
    split = json.loads((ROOT / "eval/split.json").read_text())
    ids = split[f"{args.partition}_ids"]
    if args.limit is not None:
        ids = ids[: args.limit]
    metadata = load_metadata(args.labels)
    results = []
    counts: Counter[str] = Counter()
    out = args.out or ROOT / f"results/protect90-{args.partition}.json"
    if out.exists():
        raise FileExistsError(f"refusing to overwrite evaluation: {out}")
    archive_source = RemoteRangeFile(ARCHIVE_URL) if args.remote else args.archive
    with zipfile.ZipFile(archive_source) as archive:
        for index, record_id in enumerate(ids, 1):
            _, first, trips = replay(archive, record_id, args.binary.resolve())
            label = metadata[record_id]
            onset = float(label["t_evnt_start"])
            first_time = (first + 1) / 4000.0 if first >= 0 else None
            status = (
                "missed" if first_time is None else "pre_event" if first_time < onset else
                "detected" if first_time <= float(label["t_evnt_end"]) else "late"
            )
            counts[status] += 1
            results.append({
                "id": record_id,
                "fault_type": label["sc_type"],
                "status": status,
                "latency_ms": round((first_time - onset) * 1000.0, 3) if first_time is not None else None,
                "trips": trips,
            })
            if index % 500 == 0:
                print(f"{index}/{len(ids)} episodes", flush=True)
    output = {
        "dataset": "PROTECT-90 Zenodo 21109169",
        "partition": args.partition,
        "split_sha256": hashlib.sha256((ROOT / "eval/split.json").read_bytes()).hexdigest(),
        "archive_md5": ARCHIVE_MD5,
        "channels": COLUMNS,
        "sample_rate_hz": 4000,
        "resampling": "linear interpolation of 6.4 kHz currents",
        "setting": "relay_config_default; AR and breaker failure disabled; breaker held closed",
        "counts": dict(counts),
        "episodes": results,
    }
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(output, indent=2) + "\n")
    print(f"{dict(counts)}; {out}")


if __name__ == "__main__":
    main()
