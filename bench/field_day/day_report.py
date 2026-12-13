#!/usr/bin/env python3
"""Generate the comparative report for the accelerated 24-hour feeder profile."""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
from dataclasses import dataclass
from pathlib import Path
from typing import Any

DAY_SAMPLES = 24 * 60 * 60 * 4_000
EXPECTED_EVENTS = {
    "fault": 10,
    "motor_start": 5,
    "transformer_inrush": 5,
    "high_load": 4,
}


@dataclass(frozen=True)
class Run:
    platform: str
    summary: dict[str, Any]
    event_counts: dict[str, int]
    fault_count: int
    detected_faults: int
    false_trip_rows: int
    events_sha256: str
    summary_sha256: str

    @property
    def missed_faults(self) -> int:
        return max(0, self.fault_count - self.detected_faults)

    @property
    def passes(self) -> bool:
        return (
            int(self.summary["simulated_hours"]) == 24
            and int(self.summary["samples"]) == DAY_SAMPLES
            and int(self.summary["scheduled_events"]) == sum(EXPECTED_EVENTS.values())
            and self.event_counts == EXPECTED_EVENTS
            and self.missed_faults == 0
            and self.false_trip_rows == 0
            and int(self.summary["trips"]) == self.detected_faults + self.false_trip_rows
            and int(self.summary["false_trip_edges"]) == 0
            and int(self.summary["breaker_failure"]) == 0
        )


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def load_run(platform: str, events_path: Path, summary_path: Path) -> Run:
    summary = json.loads(summary_path.read_text(encoding="utf-8"))
    event_counts = {name: 0 for name in EXPECTED_EVENTS}
    fault_count = detected_faults = false_trip_rows = 0

    with events_path.open(newline="", encoding="utf-8") as source:
        for row in csv.DictReader(source):
            event = row["event"]
            detail = row["detail"]
            if event == "fault" and detail == "start":
                event_counts[event] += 1
                fault_count += 1
            elif event in event_counts and detail == "start":
                event_counts[event] += 1
            elif event == "trip":
                if detail == "scheduled_fault":
                    detected_faults += 1
                else:
                    false_trip_rows += 1

    return Run(
        platform=platform,
        summary=summary,
        event_counts=event_counts,
        fault_count=fault_count,
        detected_faults=detected_faults,
        false_trip_rows=false_trip_rows,
        events_sha256=sha256(events_path),
        summary_sha256=sha256(summary_path),
    )


def md_status(run: Run) -> str:
    return "PASS" if run.passes else "FAIL / inspect data"


def render_report(run_date: str, source_sha256: str, qnx: Run, linux: Run) -> str:
    target_seconds = 24 * 60 * 60 / 12
    rows = []
    for run in (qnx, linux):
        rows.append(
            "| {platform} | {status} | {hours}/24 | {samples} | {faults}/{expected} | "
            "{false} | {bf} | {autoreclose} | {duration:.1f} |".format(
                platform=run.platform,
                status=md_status(run),
                hours=run.summary["simulated_hours"],
                samples=int(run.summary["samples"]),
                faults=run.detected_faults,
                expected=run.fault_count,
                false=run.false_trip_rows,
                bf=run.summary["breaker_failure"],
                autoreclose=run.summary["autoreclose"],
                duration=float(run.summary["duration_s"]) / 60,
            )
        )

    qnx_types = ", ".join(f"{name}: {qnx.event_counts[name]}" for name in EXPECTED_EVENTS)
    linux_types = ", ".join(f"{name}: {linux.event_counts[name]}" for name in EXPECTED_EVENTS)
    return f"""# Accelerated 24-hour feeder profile

- Run date: {run_date}
- Source SHA-256 (`bench/field_day/day_runner.c`): `{source_sha256}`
- Pace target: 12x, or {target_seconds / 3600:.1f} wall hours for 24 simulated hours
- Instances: QNX 8.0 on `relay-qnx` and Ubuntu 24.04 on `relay-linux`, both `c7g.xlarge`
- Sample rate and count: 4 kHz; {DAY_SAMPLES:,} samples per platform
- Scheduled disturbance mix: {sum(EXPECTED_EVENTS.values())} events per platform ({qnx_types})

| Platform | Result | Simulated time | Samples | Faults tripped | False trip edges | Breaker failure | Autoreclose edges | Wall time (min) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
{chr(10).join(rows)}

Event mix on Linux: {linux_types}.

## Interpretation

This is a paced, reduced-order feeder-model run on AWS instances, using the same `relay_core_step()` code. It is not a hardware-in-the-loop test, COMTRADE replay, field-recording evaluation, or network latency measurement. The CSV records scheduled event starts and relay trip edges at simulated-second resolution. Fault-to-trip microsecond latency is measured in the separate closed-loop `mu_sim` runs. No ordinary operational telemetry or false-alarm population is represented here.

The run passes only if both platforms process all {DAY_SAMPLES:,} samples, see the full 24-event schedule, trip for all scheduled faults, record no trip outside a scheduled fault, and report zero breaker-failure events.

## Reproduction and provenance

The runner is [`bench/field_day/day_runner.c`](../../bench/field_day/day_runner.c). The event and summary files are stored alongside this report:

- QNX event CSV SHA-256: `{qnx.events_sha256}`
- QNX summary JSON SHA-256: `{qnx.summary_sha256}`
- Linux event CSV SHA-256: `{linux.events_sha256}`
- Linux summary JSON SHA-256: `{linux.summary_sha256}`

The JSON `duration_s` value is measured with the platform's monotonic clock. For comparison, the pacing target is {target_seconds:.0f} seconds on each platform.
"""


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run-date", required=True, help="Local run date, YYYY-MM-DD")
    parser.add_argument("--source-sha256", required=True, help="SHA-256 of day_runner.c used for both builds")
    parser.add_argument("--qnx-events", type=Path, required=True)
    parser.add_argument("--qnx-summary", type=Path, required=True)
    parser.add_argument("--linux-events", type=Path, required=True)
    parser.add_argument("--linux-summary", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    qnx = load_run("QNX", args.qnx_events, args.qnx_summary)
    linux = load_run("Linux", args.linux_events, args.linux_summary)
    report = render_report(args.run_date, args.source_sha256, qnx, linux)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(report, encoding="utf-8")
    print(f"Wrote {args.output}")
    print(f"QNX: {md_status(qnx)}; Linux: {md_status(linux)}")
    return 0 if qnx.passes and linux.passes else 1


if __name__ == "__main__":
    raise SystemExit(main())
