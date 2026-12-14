#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the committed field-day expectations against the closed-loop protection core."""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_SCENARIOS = Path(__file__).with_name("scenarios.yaml")


def run_case(binary: Path, case: dict[str, object]) -> dict[str, object]:
    args = [
        str(binary),
        str(case["kind"]),
        str(case.get("phases", 0)),
        str(case.get("distance", 0.1)),
        str(case.get("resistance_ohm", 0)),
        str(case.get("load_a", 200)),
        str(case.get("duration_ms", 150)),
        str(case.get("ct_knee_a", 0)),
        str(case.get("motor_a", 0)),
        str(case.get("inrush_a", 0)),
        "1" if case.get("breaker_stuck", False) else "0",
        str(case.get("bad_samples", 0)),
        "1" if case.get("autoreclose", False) else "0",
    ]
    completed = subprocess.run(args, capture_output=True, text=True, check=True)
    return json.loads(completed.stdout)


def check(expected: dict[str, bool], actual: dict[str, object]) -> list[str]:
    event_counts = {
        "trip": "trip_count",
        "bf": "bf_count",
        "harm": "harm_count",
        "blocked": "sv_block_count",
        "close": "close_count",
        "lockout": "lockout_count",
    }
    failures: list[str] = []
    for key, want in expected.items():
        if key in event_counts:
            observed = int(actual[event_counts[key]]) > 0
        elif key == "breaker_opened":
            observed = bool(actual[key])
        else:
            raise ValueError(f"unsupported expectation: {key}")
        if observed != want:
            failures.append(f"{key}: expected {want}, observed {observed}")
    return failures


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scenarios", type=Path, default=DEFAULT_SCENARIOS)
    parser.add_argument("--binary", type=Path, default=ROOT / "build/field_day_runner")
    parser.add_argument("--out", type=Path, default=ROOT / "results/field-day/REPORT.md")
    args = parser.parse_args()
    if not args.binary.is_file():
        parser.error(f"missing {args.binary}; build field_day_runner first")
    document = json.loads(args.scenarios.read_text(encoding="utf-8"))
    cases = document["scenarios"]
    if len(cases) < 20 or len({case["id"] for case in cases}) != len(cases):
        raise ValueError("at least 20 scenarios with unique IDs are required")
    revision = subprocess.run(
        ["git", "rev-parse", "HEAD"], cwd=ROOT, check=True, capture_output=True, text=True
    ).stdout.strip()
    rows = []
    passed = 0
    for case in cases:
        actual = run_case(args.binary.resolve(), case)
        failures = check(case["expect"], actual)
        first_sample = int(actual["first_trip_sample"])
        latency_ms = (first_sample - 200) / 4 if first_sample >= 0 else None
        if case["expect"].get("trip") and latency_ms is not None:
            limit = float(case.get("max_trip_ms", document["default_max_trip_ms"]))
            if latency_ms > limit:
                failures.append(f"trip latency {latency_ms:.2f} ms exceeds {limit:.2f} ms")
        passed += not failures
        rows.append((case["id"], "PASS" if not failures else "FAIL", actual, latency_ms, failures))

    lines = [
        "# Field day: reduced-order 20 kV feeder model",
        "",
        f"Generated: {dt.datetime.now(dt.timezone.utc).isoformat()}",
        f"Base commit: `{revision}`",
        "Model input SHA-256: " + ", ".join(
            f"`{path.name}` `{hashlib.sha256(path.read_bytes()).hexdigest()}`"
            for path in (ROOT / "relay/core/test/feeder.h", ROOT / "bench/field_day/runner.c", args.scenarios)
        ),
        f"Scenario file: `{args.scenarios.relative_to(ROOT)}`",
        f"Result: **{passed}/{len(cases)} PASS**",
        "",
        "The feeder and breaker close the loop around the real `relay_core_step()` implementation. "
        "Waveforms are deterministic model outputs; this is not COMTRADE replay, hardware-in-the-loop, "
        "or a field validation. Fault current uses a 20 kV source and lumped line impedance. "
        "DC offset, CT saturation, motor start and transformer inrush are reduced-order approximations. "
        "Reported trip latency is the sample-index difference from the modeled event start at 4 kHz; "
        "it includes sample phase and relay confirmation/window behavior but excludes network, output "
        "transport and breaker travel. The target is 3 ms, so values above 3 ms are over target even "
        "when the scenario expectation passes. This model run does not prove the 3 ms requirement.",
        "",
        "| Scenario | Result | Trips | Trip latency (ms) | BF | Harmonic restraint | SV blocked | AR close | Lockout | Breaker opened |",
        "|---|---|---:|---:|---:|---:|---:|---:|---:|---|",
    ]
    for name, status, actual, latency_ms, failures in rows:
        lines.append(
            f"| {name} | {status} | {actual['trip_count']} | {latency_ms if latency_ms is not None else '—'} | "
            f"{actual['bf_count']} | {actual['harm_count']} | {actual['sv_block_count']} | "
            f"{actual['close_count']} | {actual['lockout_count']} | "
            f"{actual['breaker_opened']} |"
        )
        if failures:
            lines.append(f"\n**{name} failures:** {'; '.join(failures)}\n")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{passed}/{len(cases)} PASS; {args.out}")
    if passed != len(cases):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
