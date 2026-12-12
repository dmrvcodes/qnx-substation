#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarise a long run: python3 bench/analyze.py <directory from bench/nightly.sh collect>.

Reads mu.csv (fault, inception_monotonic_ns, latency_us or "missed"), protd.csv (one row per trip, with
rx_to_step_us and rx_to_sent_us) and protd_hist.csv (microseconds,count over every sample).
"""
import csv
import glob
import math
import os
import sys

PCTS = [(50, "p50"), (99, "p99"), (99.9, "p99.9"), (99.99, "p99.99"), (99.9999, "p99.9999")]


def percentile(sorted_values, q):
    """Nearest rank: the smallest value that at least q percent of the values do not exceed."""
    if not sorted_values:
        return float("nan")
    k = max(1, math.ceil(q / 100.0 * len(sorted_values)))
    return sorted_values[k - 1]


def describe(title, values, unit="us"):
    values = sorted(values)
    print(f"{title} ({len(values)} values, {unit})")
    if not values:
        print("  no data")
        return
    parts = [f"min {values[0]:.0f}"]
    parts += [f"{name} {percentile(values, q):.0f}" for q, name in PCTS]
    parts.append(f"max {values[-1]:.0f}")
    print("  " + "  ".join(parts))


def hist_percentiles(paths):
    counts = {}
    for path in paths:
        with open(path, newline="") as f:
            for r in csv.DictReader(f):
                counts[int(r["us"])] = counts.get(int(r["us"]), 0) + int(r["count"])
    rows = sorted(counts.items())
    total = sum(c for _, c in rows)
    print(f"protd, every sample: from picking up the packet to the end of its processing ({total} samples, us)")
    if total == 0:
        return
    parts = []
    for q, name in PCTS:
        want = max(1, math.ceil(q / 100.0 * total))
        seen = 0
        for us, c in rows:
            seen += c
            if seen >= want:
                parts.append(f"{name} {us}")
                break
    parts.append(f"max {rows[-1][0]}")
    print("  " + "  ".join(parts) + "   (1 us buckets; the last bucket counts everything of 4096 us and more)")


def rows_of(paths):
    """Rows of CSV files as dicts; a line cut short by a power-off is skipped."""
    for path in paths:
        with open(path, newline="") as f:
            reader = csv.DictReader(f)
            for r in reader:
                if None in r.values() or None in r:
                    continue
                yield r


def main():
    d = sys.argv[1]
    find = lambda name: sorted(glob.glob(os.path.join(d, "**", name), recursive=True))
    mu = find("mu.csv")
    if mu:
        lat, missed, faults = [], 0, 0
        for r in rows_of(mu):
            try:
                if r["latency_us"] == "missed":
                    missed += 1
                else:
                    lat.append(float(r["latency_us"]))
                faults += 1
            except (KeyError, ValueError):
                continue
        print(f"{len(mu)} chunk(s); faults injected {faults}, trips measured {len(lat)}, missed {missed}")
        describe("mu-qnx: fault inception to first trip message (includes the 1 ms detection window)", lat)
        describe("same, minus the 1000 us detection window", [v - 1000.0 for v in lat])
    late = find("mu.csv.late")
    if late:
        episodes = []  # runs of consecutive late samples: one stall of the sender
        for path in late:
            last_sample = None
            for r in rows_of([path]):
                try:
                    sample, ns, us = int(r["sample"]), int(r["monotonic_ns"]), float(r["late_us"])
                    sect = [float(r.get(k) or 0) for k in ("prev_sv_send_us", "prev_relay_msgs_us", "prev_pos_send_us")]
                except (KeyError, ValueError):
                    continue
                if last_sample is not None and sample - last_sample <= 2:
                    episodes[-1][1] = max(episodes[-1][1], us)
                    episodes[-1][2] += 1
                    episodes[-1][4] = [max(a, b) for a, b in zip(episodes[-1][4], sect)]
                else:
                    episodes.append([ns, us, 1, path, sect])
                last_sample = sample
        print(f"mu_sim late samples: {len(episodes)} stall(s) of the sender")
        worst = sorted(episodes, key=lambda e: -e[1])[:5]
        for ns, us, n, path, sect in worst:
            print(f"  {us:.0f} us late at its worst, {n} samples late, at {ns / 1e9:.1f} s of the machine's clock; "
                  f"longest part of a round before it: SV send {sect[0]:.0f} us, relay messages {sect[1]:.0f} us, position send {sect[2]:.0f} us")
        if len(episodes) > 2:
            gaps = [round((b[0] - a[0]) / 1e9, 1) for a, b in zip(episodes, episodes[1:])]
            print(f"  seconds between stalls: {gaps[:20]}")
    trips = find("protd.csv")
    if trips:
        sent, step, stalls, slows, concealed = [], [], [], [], 0
        for r in rows_of(trips):
            try:
                ev = int(r["events"], 16)
                gap = int(r.get("gap_before_us") or 0)
                if ev & 0x1:  # trip
                    if int(r["rx_to_sent_us"]) >= 0:
                        sent.append(float(r["rx_to_sent_us"]))
                    step.append(float(r["rx_to_step_us"]))
                if ev & (1 << 16):
                    stalls.append((gap, r["sample_index"]))
                if ev & (1 << 17):
                    slows.append((int(r["rx_to_sent_us"]) if int(r["rx_to_sent_us"]) >= 0 else int(r["rx_to_step_us"]), r["sample_index"]))
                if ev & (1 << 18):
                    concealed += 1
            except (KeyError, ValueError):
                continue
        describe("protd, per trip: packet picked up to trip message sent", sent)
        describe("protd, per trip: packet picked up to end of the protection step", step)
        if stalls or slows or concealed:
            print(f"protd events: {len(stalls)} waits over 1 ms for a sample, {len(slows)} samples over 200 us from "
                  f"pick-up to done, {concealed} samples filled in after a loss")
            for g, i in sorted(stalls, reverse=True)[:5]:
                print(f"  wait before sample {i}: {g} us")
            for t, i in sorted(slows, reverse=True)[:5]:
                print(f"  sample {i}: {t} us from pick-up to done")
    hist = find("protd_hist.csv")
    if hist:
        hist_percentiles(hist)
    for name in ("mu.out", "protd.out"):
        for p in find(name):
            text = open(p).read().rstrip()
            if text:
                print(f"--- {os.path.relpath(p, d)}")
                print(text)


if __name__ == "__main__":
    main()
