#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Render the narrated, evidence-based project demo on macOS.

Requirements: Pillow, ffmpeg, and the macOS `say` command. The generated narration is
synthetic speech. The output is a 1080p H.264 video under three minutes.
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
WIDTH, HEIGHT = 1920, 1080
BG = "#071a20"
PANEL = "#102b34"
PANEL_ALT = "#13343d"
TEXT = "#e7f0f2"
MUTED = "#a7bbc1"
TEAL = "#59d4ca"
AMBER = "#f5b85c"
RED = "#f08a78"
FONT_PATH = "/System/Library/Fonts/Supplemental/Arial.ttf"
FONT_BOLD_PATH = "/System/Library/Fonts/Supplemental/Arial Bold.ttf"


@dataclass(frozen=True)
class Metric:
    value: str
    label: str
    color: str = TEAL


@dataclass(frozen=True)
class Scene:
    kicker: str
    title: str
    subtitle: str
    narration: str
    metrics: tuple[Metric, ...] = ()
    bullets: tuple[str, ...] = ()
    layout: str = "metrics"


SCENES = (
    Scene(
        "THE PROBLEM",
        "Repeatable evidence after every relay update",
        "A fictional utility protection engineer needs to prove fast trips and correct restraint.",
        "After each relay update, a protection engineer must prove faults trip fast while disturbances remain restrained. CIGRE guidance calls for testing the whole chain. This persona is fictional; no utility study is claimed.",
        (Metric("FAULTS", "trip when required", TEAL), Metric("DISTURBANCES", "remain restrained", AMBER)),
        ("Full-chain testing is slow to repeat by hand.", "The prototype makes the checks scripted and auditable."),
        "problem",
    ),
    Scene(
        "THE SYSTEM",
        "A closed sampled-value protection loop",
        "QNX merging-unit simulator → process bus → protection relay → breaker simulator",
        "A QNX merging-unit simulator publishes sampled values over the process bus. The relay runs the protection core and sends a GOOSE trip to a breaker simulator. A second io-sock instance isolates the process bus from the station network.",
        (),
        ("R-SV · 4,000 samples/s", "R-GOOSE trip and breaker position", "Station and process buses use separate io-sock instances"),
        "architecture",
    ),
    Scene(
        "MATCHED BASELINE",
        "30,020 faults on each operating system",
        "Same c7g.xlarge hardware · same relay source · fault inception to first trip",
        "On matched c7g.xlarge hosts, QNX and Linux each recorded 30,020 trips from 30,020 faults. QNX measured 1,042 microseconds at p50, 1,096 at p99.99, and 1,319 maximum. Linux maximum was 1,164. AWS timings include the one-millisecond detection window.",
        (Metric("30,020 / 30,020", "QNX trips", TEAL), Metric("1,042 µs", "QNX p50", TEAL), Metric("1,096 µs", "QNX p99.99", TEAL), Metric("1,319 µs", "QNX maximum", TEAL)),
        ("Linux: 30,020 / 30,020 trips · p50 1,043 µs · p99.99 1,100 µs · max 1,164 µs",),
        "comparison",
    ),
    Scene(
        "CLOSED-LOOP VERIFICATION",
        "30,000 trips · zero missed faults",
        "Collected QNX run · monotonic clock · 6.20 million sampled-value packets",
        "A verification run after the SV-loss fix completed 30,000 faults, 30,000 trips, and zero misses. Maximum fault-to-trip was 1,327 microseconds. Four packet waits exceeded one millisecond; relay processing peaked at 149 microseconds.",
        (Metric("30,000", "faults", TEAL), Metric("30,000", "trips", TEAL), Metric("0", "missed", TEAL), Metric("1,327 µs", "maximum trip", TEAL)),
        ("Four receive gaps reached 4.0–7.1 ms; none caused a missed trip in this run.", "The long gaps remain unexplained and need further investigation."),
        "verification",
    ),
    Scene(
        "SAMPLED-VALUE LOSS",
        "Bounded interpolation recovered short faults",
        "Periodic loss regression: one missing SV packet every 400 samples · 600 fault events",
        "In 600 events with one lost SV packet every 400 samples, bounded interpolation missed zero faults. With concealment disabled, it missed 35. This covers one deterministic pattern, not arbitrary bursts.",
        (Metric("0 / 600", "missed with concealment", TEAL), Metric("35 / 600", "missed with concealment off", RED)),
        ("Recovery is bounded to the configured concealment window.", "The regression is a deterministic loss pattern, not a network certification."),
        "loss",
    ),
    Scene(
        "LOAD AND ISOLATION",
        "Separate stacks limit station-side interference",
        "CPU-hog and station-interface UDP-flood experiments · AWS, limited run counts",
        "Under CPU load, QNX delivered 1,140 of 1,140 trips with the process-bus stack above the busy threads. During station-bus flooding, QNX's tail stayed near 1.1 milliseconds. Linux tails grew in two default runs; IRQ pinning reduced one run to 1.056 milliseconds. Samples were limited.",
        (Metric("1,140 / 1,140", "QNX trips under CPU load", TEAL), Metric("1,089–1,097 µs", "QNX flood maximum", TEAL), Metric("1,296–1,552 µs", "Linux default flood max", AMBER), Metric("1,056 µs", "Linux IRQ-pinned max", AMBER)),
        ("Linux also reached a 1,056 µs maximum after interrupt pinning.", "Runs per flood condition: QNX 2 · Linux default 3 · Linux tuned 1."),
        "load",
    ),
    Scene(
        "FIELD DAY AND DATA",
        "23 model scenarios pass; held-out replay is pending",
        "Closed-loop feeder and breaker model · PROTECT-90 simulated fault dataset",
        "All 23 model expectations pass; this is not hardware-in-the-loop. On the 30% tuning split, default 20 kV settings detected 1,385 of 2,704 simulated 90 kV faults; 984 were missed and 335 were late. Since the dataset has no normal events and a different voltage domain, settings stay frozen; the holdout remains sealed for one run.",
        (Metric("23 / 23", "model expectations pass", TEAL), Metric("1,385 / 2,704", "tuning faults detected", AMBER), Metric("984 · 36.4%", "tuning faults missed", RED)),
        ("335 late; 0 pre-event. All episodes are faults, so the dataset cannot measure false-trip selectivity.", "Modelled trip latency reaches 5.5 ms; passing logic checks does not prove the 3 ms target.", "Default 20 kV settings are frozen. The 70% holdout remains untouched for the scheduled single replay."),
        "field",
    ),
    Scene(
        "OPEN SOURCE",
        "A reproducible QNX protection experiment",
        "Source, port patches, scenarios, results, and reproduction steps are public.",
        "The public GPL-3.0 repository contains the QNX port, protection core, scenarios, measurements, and reproduction steps. The upstream patch is prepared on a public branch. No certification or live-substation validation is claimed.",
        (Metric("GPL-3.0", "open source", TEAL), Metric("QNX 8.0", "tested platform", TEAL)),
        ("github.com/dmrvcodes/qnx-substation", "Measurements are cloud experiments; the field-day waveforms are modeled.", "The libiec61850 upstream PR still needs to be created from the prepared branch."),
        "close",
    ),
)


def load_font(size: int, bold: bool = False) -> ImageFont.FreeTypeFont:
    path = FONT_BOLD_PATH if bold else FONT_PATH
    return ImageFont.truetype(path, size=size)


def wrap(draw: ImageDraw.ImageDraw, text: str, font: ImageFont.FreeTypeFont, max_width: int) -> list[str]:
    words = text.split()
    lines: list[str] = []
    current = ""
    for word in words:
        candidate = f"{current} {word}".strip()
        if current and draw.textlength(candidate, font=font) > max_width:
            lines.append(current)
            current = word
        else:
            current = candidate
    if current:
        lines.append(current)
    return lines


def draw_wrapped(draw: ImageDraw.ImageDraw, text: str, xy: tuple[int, int], font: ImageFont.FreeTypeFont,
                 fill: str, max_width: int, line_gap: int = 12) -> int:
    x, y = xy
    for line in wrap(draw, text, font, max_width):
        draw.text((x, y), line, font=font, fill=fill)
        y += font.size + line_gap
    return y


def draw_card(draw: ImageDraw.ImageDraw, box: tuple[int, int, int, int], title: str,
              body: str, accent: str = TEAL, value: bool = False) -> None:
    x1, y1, x2, y2 = box
    draw.rounded_rectangle(box, radius=22, fill=PANEL, outline="#31515a", width=2)
    draw.rounded_rectangle((x1, y1, x1 + 9, y2), radius=5, fill=accent)
    if value:
        draw_wrapped(draw, title, (x1 + 32, y1 + 28), load_font(37, True), accent, x2 - x1 - 64, 4)
        draw_wrapped(draw, body, (x1 + 32, y1 + 82), load_font(23), MUTED, x2 - x1 - 64, 6)
    else:
        draw_wrapped(draw, title, (x1 + 32, y1 + 25), load_font(26, True), TEXT, x2 - x1 - 64, 5)
        draw_wrapped(draw, body, (x1 + 32, y1 + 68), load_font(22), MUTED, x2 - x1 - 64, 8)


def render_scene(scene: Scene, index: int, path: Path) -> None:
    image = Image.new("RGB", (WIDTH, HEIGHT), BG)
    draw = ImageDraw.Draw(image)
    draw.rectangle((0, 0, WIDTH, 12), fill=TEAL)
    draw.text((82, 52), "QNX SUBSTATION   /   FIELD TESTS FOR SOFTWARE-DEFINED PROTECTION",
              font=load_font(20, True), fill=MUTED)
    draw.text((1770, 52), f"{index:02d} / {len(SCENES):02d}", font=load_font(20, True), fill=MUTED, anchor="ra")
    draw.text((82, 132), scene.kicker.upper(), font=load_font(21, True), fill=TEAL)
    draw_wrapped(draw, scene.title, (82, 176), load_font(55, True), TEXT, 1720, 8)
    draw_wrapped(draw, scene.subtitle, (84, 260), load_font(25), MUTED, 1700, 8)

    if scene.layout == "architecture":
        nodes = [
            ("MERGING UNIT", "QNX · R-SV publisher", TEAL),
            ("PROTECTION RELAY", "QNX · relay core · R-GOOSE", TEAL),
            ("BREAKER", "QNX · trip subscriber", AMBER),
        ]
        xs = [82, 704, 1326]
        for x, (title, body, accent) in zip(xs, nodes):
            draw_card(draw, (x, 405, x + 510, 570), title, body, accent)
        for x, text in [(610, "R-SV"), (1232, "R-GOOSE")]:
            draw.line((x, 488, x + 76, 488), fill=MUTED, width=5)
            draw.polygon([(x + 76, 478), (x + 96, 488), (x + 76, 498)], fill=MUTED)
            draw.text((x + 4, 450), text, font=load_font(18, True), fill=MUTED)
        draw_card(draw, (82, 635, 1836, 820), "STATION BUS  /  SEPARATE IO-SOCK INSTANCE",
                  "The station interface and process interface use distinct QNX network-stack instances. "
                  "The process-bus stack is configured at priority 55; protd runs at priority 50.", TEAL)
        draw.text((82, 890), "Test evidence: QNX process-bus traffic continued during the station-interface UDP flood.",
                  font=load_font(24), fill=TEXT)

    elif scene.layout == "problem":
        draw_card(draw, (82, 410, 920, 660), "THE PERSONA", "A fictional utility protection engineer preparing evidence after a relay software update.", TEAL)
        draw_card(draw, (1000, 410, 1836, 660), "THE REPEATED CHECK", "Do faults trip quickly? Do load changes, motor starts, and inrush stay restrained?", AMBER)
        for i, metric in enumerate(scene.metrics):
            x = 82 + i * 878
            draw_card(draw, (x, 715, x + 836, 865), metric.value, metric.label, metric.color, True)
        draw.text((82, 930), "Persona is illustrative. No operator interviews or measured utility workflow are claimed.",
                  font=load_font(21), fill=MUTED)

    elif scene.layout == "comparison":
        screenshot = Image.open(ROOT / "dashboard/dashboard.png").convert("RGB")
        screenshot.thumbnail((1770, 760), Image.Resampling.LANCZOS)
        image.paste(screenshot, ((WIDTH - screenshot.width) // 2, 320))
        draw = ImageDraw.Draw(image)
        draw.rounded_rectangle((82, 876, 1838, 1005), radius=18, fill="#0c252c", outline="#31515a", width=2)
        draw_wrapped(draw, scene.bullets[0], (112, 908), load_font(24, True), TEXT, 1690, 8)

    elif scene.layout == "loss":
        draw.text((110, 380), "MISSED FAULTS IN 600 EVENTS", font=load_font(23, True), fill=MUTED)
        chart_x, chart_y, chart_w, chart_h = 180, 470, 1250, 240
        draw.line((chart_x, chart_y + chart_h, chart_x + chart_w, chart_y + chart_h), fill="#4d6970", width=3)
        max_v = 40
        for value, label, color, x in [(0, "Conceal up to 2 samples", TEAL, 420), (35, "Concealment off", RED, 930)]:
            bar_h = max(8, int(chart_h * value / max_v))
            draw.rounded_rectangle((x, chart_y + chart_h - bar_h, x + 180, chart_y + chart_h), radius=12, fill=color)
            draw.text((x + 90, chart_y + chart_h - bar_h - 55), str(value), font=load_font(39, True), fill=color, anchor="mm")
            draw.text((x + 90, chart_y + chart_h + 32), label, font=load_font(21, True), fill=TEXT, anchor="ma")
        draw_card(draw, (82, 850, 1838, 980), "LIMIT", "This deterministic test covers one loss every 400 samples; it does not establish behavior for every burst-loss pattern.", AMBER)

    elif scene.layout == "load":
        boxes = [(82, 390, 930, 530), (990, 390, 1838, 530), (82, 570, 930, 710), (990, 570, 1838, 710)]
        for box, metric in zip(boxes, scene.metrics):
            draw_card(draw, box, metric.value, metric.label, metric.color, True)
        draw_card(draw, (82, 780, 1838, 960), "INTERPRETATION",
                  "QNX isolates the process-bus stack by design. Linux reached a comparable tail after explicit IRQ pinning. "
                  "Run counts were small, so these measurements are evidence for this setup, not a universal OS ranking.", AMBER)

    elif scene.layout == "field":
        draw_card(draw, (82, 390, 890, 560), scene.metrics[0].value, scene.metrics[0].label, TEAL, True)
        draw_card(draw, (950, 390, 1838, 560), scene.metrics[1].value, scene.metrics[1].label, AMBER, True)
        draw_card(draw, (82, 610, 890, 780), scene.metrics[2].value, scene.metrics[2].label, RED, True)
        draw_card(draw, (950, 610, 1838, 780), "TUNING LIMIT", scene.bullets[0], AMBER)
        draw_card(draw, (82, 830, 1838, 980), "HELD-OUT EVALUATION", scene.bullets[2], AMBER)

    elif scene.layout == "verification":
        boxes = [(82, 410, 510, 590), (540, 410, 968, 590), (998, 410, 1406, 590), (1436, 410, 1838, 590)]
        for box, metric in zip(boxes, scene.metrics):
            draw_card(draw, box, metric.value, metric.label, metric.color, True)
        draw_card(draw, (82, 660, 1838, 850), "PACKET ARRIVAL IS THE REMAINING TAIL RISK",
                  scene.bullets[0], AMBER)
        draw.text((82, 900), scene.bullets[1], font=load_font(23), fill=MUTED)

    elif scene.layout == "close":
        draw_card(draw, (82, 390, 920, 620), scene.metrics[0].value, scene.metrics[0].label, TEAL, True)
        draw_card(draw, (1000, 390, 1838, 620), scene.metrics[1].value, scene.metrics[1].label, TEAL, True)
        draw_card(draw, (82, 690, 1838, 905), "SOURCE AND LIMITS", "\n".join(scene.bullets), MUTED)
        draw.text((84, 970), scene.bullets[0], font=load_font(25, True), fill=TEAL)

    image.save(path, format="PNG", optimize=True)


def probe_duration(path: Path) -> float:
    result = subprocess.run(
        ["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "default=noprint_wrappers=1:nokey=1", str(path)],
        check=True, capture_output=True, text=True,
    )
    return float(result.stdout.strip())


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "dashboard/final-demo.mp4")
    parser.add_argument("--voice", default="Eddy", help="macOS `say` voice name (default: Eddy)")
    parser.add_argument("--rate", type=int, default=190, help="macOS `say` words per minute")
    args = parser.parse_args()
    for executable in ("say", "ffmpeg", "ffprobe"):
        if shutil.which(executable) is None:
            raise SystemExit(f"missing required executable: {executable}")
    args.out.parent.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="qnx-substation-demo-") as temp_dir:
        temp = Path(temp_dir)
        scenes: list[Path] = []
        for index, scene in enumerate(SCENES, 1):
            png = temp / f"slide-{index:02d}.png"
            voice = temp / f"voice-{index:02d}.aiff"
            clip = temp / f"clip-{index:02d}.mp4"
            script = temp / f"voice-{index:02d}.txt"
            render_scene(scene, index, png)
            script.write_text(scene.narration + "\n", encoding="utf-8")
            subprocess.run(["say", "-v", args.voice, "-r", str(args.rate), "-f", str(script), "-o", str(voice)], check=True)
            duration = probe_duration(voice) + 1.2
            subprocess.run(
                ["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-loop", "1", "-framerate", "30",
                 "-i", str(png), "-i", str(voice), "-filter_complex", "[1:a]apad=pad_dur=1.2[a]",
                 "-map", "0:v:0", "-map", "[a]", "-t", f"{duration:.3f}", "-r", "30",
                 "-c:v", "libx264", "-preset", "medium", "-crf", "25", "-pix_fmt", "yuv420p",
                 "-tune", "stillimage", "-c:a", "aac", "-b:a", "112k", "-ar", "48000", "-ac", "2",
                 str(clip)],
                check=True,
            )
            scenes.append(clip)

        concat = temp / "concat.txt"
        concat.write_text("".join(f"file '{path.as_posix()}'\n" for path in scenes), encoding="utf-8")
        subprocess.run(
            ["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-f", "concat", "-safe", "0", "-i", str(concat),
             "-c", "copy", "-movflags", "+faststart", str(args.out)],
            check=True,
        )

    duration = probe_duration(args.out)
    if duration >= 180:
        args.out.unlink(missing_ok=True)
        raise SystemExit(f"generated video is {duration:.1f}s; it must be under 180s")
    print(f"{args.out} ({duration:.1f}s)")


if __name__ == "__main__":
    main()
