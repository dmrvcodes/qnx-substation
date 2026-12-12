#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build a standalone, reproducible dashboard from two completed fault runs."""

from __future__ import annotations

import argparse
import html
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "bench"))
from compare import percentile, read_run  # noqa: E402


def histogram(values: list[float], color: str) -> str:
    bins = [0] * 40
    for value in values:
        bins[min(39, max(0, int((value - 1000) // 10)))] += 1
    maximum = max(bins) or 1
    bars = []
    for index, count in enumerate(bins):
        height = 130 * count / maximum
        bars.append(
            f'<rect x="{index * 18 + 28}" y="{150 - height:.1f}" width="14" '
            f'height="{height:.1f}" fill="{color}"><title>{1000 + index * 10}–'
            f'{1009 + index * 10} µs: {count} trips</title></rect>'
        )
    return "".join(bars)


def card(name: str, values: list[float], missed: int, color: str) -> str:
    total = len(values) + missed
    metrics = (
        ("Trips", f"{len(values):,} / {total:,}"),
        ("p50", f"{percentile(values, 50):.0f} µs"),
        ("p99.99", f"{percentile(values, 99.99):.0f} µs"),
        ("Maximum", f"{values[-1]:.0f} µs"),
    )
    kpis = "".join(
        f'<div><span>{html.escape(label)}</span><strong>{html.escape(value)}</strong></div>'
        for label, value in metrics
    )
    return (
        f'<section class="card"><h2 style="color:{color}">{html.escape(name)}</h2>'
        f'<div class="kpis">{kpis}</div><svg viewBox="0 0 760 185" role="img" '
        f'aria-label="Trip latency histogram for {html.escape(name)}">'
        f'<line x1="20" y1="150" x2="756" y2="150" stroke="#6b7885"/>'
        f'{histogram(values, color)}<text x="20" y="175">1000 µs</text>'
        f'<text x="680" y="175">1400+ µs</text></svg></section>'
    )


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("qnx", type=Path)
    parser.add_argument("linux", type=Path)
    parser.add_argument("--out", type=Path, default=Path("dashboard/index.html"))
    args = parser.parse_args()
    qnx, qnx_missed = read_run(args.qnx)
    linux, linux_missed = read_run(args.linux)
    source = html.escape(f"QNX: {args.qnx} · Linux: {args.linux}")
    counts = f"{len(qnx) + qnx_missed:,} QNX / {len(linux) + linux_missed:,} Linux injected faults"
    page = f"""<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>QNX Substation · fault-to-trip benchmark</title>
<style>
body {{ margin:0; padding:48px; color:#e8f0f3; background:#081b22; font:16px system-ui,sans-serif }}
h1 {{ margin:0 0 8px; font-size:42px }} p {{ color:#acc0c8 }}
.grid {{ display:grid; grid-template-columns:repeat(auto-fit,minmax(460px,1fr)); gap:20px; margin-top:32px }}
.card {{ background:#102b34; border:1px solid #31515a; border-radius:12px; padding:24px }}
.card h2 {{ margin:0 0 20px; font-size:28px }}
.kpis {{ display:grid; grid-template-columns:repeat(4,1fr); gap:12px }}
.kpis div {{ display:flex; flex-direction:column; gap:6px }}
.kpis span {{ color:#a0b6be; font-size:13px }} .kpis strong {{ font-size:23px }}
svg {{ width:100%; margin-top:28px }} svg text {{ fill:#a0b6be; font-size:13px }}
footer {{ margin-top:24px; font-size:13px; color:#a0b6be }}
</style>
<main><h1>Fault-to-trip latency</h1>
<p>Same c7g.xlarge hardware · same protection source · {counts} · process bus R-SV / R-GOOSE</p>
<div class="grid">{card('QNX OS 8.0', qnx, qnx_missed, '#59d4ca')}
{card('Linux ARM64', linux, linux_missed, '#f5b85c')}</div>
<footer>Measured on mu-qnx's monotonic clock from first faulted sample to first trip message. Includes the
nominal 1 ms detection window. Nearest-rank percentiles. AWS cloud measurements; no PTP or hardware timestamps.<br>
Sources: {source}</footer></main></html>"""
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(page, encoding="utf-8")
    print(args.out)


if __name__ == "__main__":
    main()
