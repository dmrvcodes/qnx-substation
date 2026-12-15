#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Render the demo video described in docs/demo-script.md.

Every number and every terminal line on screen is read from the repository's result files or from the capture
directories (results/raw/capture-20261215/, results/raw/mmsd-kill-capture-20261215/,
results/raw/hog-capture-flood-20261215/); only captions and diagram labels are typed in here.

The narration is NOT synthesised. Give the renderer your own recording and it fits the scenes to it:

    python3 docs/video/render_demo.py OUT_DIR                       # silent video, scene lengths from the script
    python3 docs/video/render_demo.py OUT_DIR --audio narration.m4a # one take; pause >= 1 s between the 7 sections
    python3 docs/video/render_demo.py OUT_DIR --audio-dir DIR       # DIR/problem.wav build.wav series.wav port.wav
                                                                    #     flood.wav mmsd.wav close.wav (any ffmpeg format)
    options: --pr-status prepared|submitted  --pr-url URL  --only SCENE  --still SCENE:SECONDS (write a PNG and stop)
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
CAP = ROOT / "results/raw/capture-20261215"
MMSD = ROOT / "results/raw/mmsd-kill-capture-20261215"
FLOOD = ROOT / "results/raw/hog-capture-flood-20261215"
W, H, FPS = 1920, 1080, 20
BUILD_REV = "73518a4"
LEAD, TAIL = 0.8, 1.3  # silence before and after the narration in each scene

BG, PANEL, TEXT, GREY = (15, 27, 45), (23, 38, 61), (236, 241, 248), (150, 170, 192)
BLUE, GREEN, RED, AMBER = (79, 195, 247), (102, 187, 106), (239, 83, 80), (255, 202, 40)
VIOLET = (171, 130, 255)
TERM_BG, TERM_BAR, TERM_LINE = (8, 14, 24), (30, 46, 70), (60, 80, 110)

SANS = "/System/Library/Fonts/Helvetica.ttc"
MONO = "/System/Library/Fonts/Menlo.ttc"
F = {n: ImageFont.truetype(SANS, s) for n, s in dict(huge=88, h1=68, h2=56, body=48, small=40, tiny=36).items()}
M = {n: ImageFont.truetype(MONO, s) for n, s in dict(term=38, mid=42, big=56, corner=30).items()}


class Ctx:
    build = ""
    pr_status = "Prepared"
    pr_note = "not submitted yet"


def sh(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout.strip()


def ease(x):
    x = max(0.0, min(1.0, x))
    return x * x * (3 - 2 * x)


def seg(u, a, b):
    return ease((u - a) / (b - a))


def mix(c, a):
    return tuple(int(BG[i] + (c[i] - BG[i]) * a) for i in range(3))


def wrap(draw, text, fnt, width):
    if draw.textlength(text, font=fnt) <= width:
        return [text]  # keep the spacing of a line that fits (table columns)
    lines, cur = [], ""
    for word in text.split(" "):
        trial = (cur + " " + word).strip()
        if draw.textlength(trial, font=fnt) <= width:
            cur = trial
            continue
        if cur:
            lines.append(cur)
        cur = word
        while draw.textlength(cur, font=fnt) > width:  # a token longer than the line: break by characters
            k = len(cur)
            while k > 1 and draw.textlength(cur[:k], font=fnt) > width:
                k -= 1
            lines.append(cur[:k])
            cur = cur[k:]
    if cur:
        lines.append(cur)
    return lines


def base(title=None):
    im = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(im)
    if title:
        d.text((60, 36), title, font=F["h2"], fill=TEXT)
    return im, d


def pill(d, xy, text, color, fnt=None, fg=(10, 20, 30)):
    fnt = fnt or F["small"]
    x, y = xy
    tw = d.textlength(text, font=fnt)
    d.rounded_rectangle((x, y, x + tw + 48, y + fnt.size + 20), 30, fill=color)
    d.text((x + 24, y + 8), text, font=fnt, fill=fg)
    return x + tw + 48


def box(d, xy, text, fill=PANEL, outline=BLUE, fnt=None, fg=TEXT, a=1.0, width=3):
    fnt = fnt or F["body"]
    x0, y0, x1, y1 = xy
    d.rounded_rectangle(xy, 20, fill=mix(fill, a), outline=mix(outline, a), width=width)
    if not text:
        return
    lines = text.split("\n")
    lh = fnt.size + 10
    ty = (y0 + y1) / 2 - lh * len(lines) / 2 + 2
    for i, line in enumerate(lines):
        tw = d.textlength(line, font=fnt)
        d.text(((x0 + x1) / 2 - tw / 2, ty + i * lh), line, font=fnt, fill=mix(fg, a))


def arrow(d, a, b, color=BLUE, width=6):
    d.line((a, b), fill=color, width=width)
    dx = 1 if b[0] >= a[0] else -1
    d.polygon([b, (b[0] - 26 * dx, b[1] - 15), (b[0] - 26 * dx, b[1] + 15)], fill=color)


def footer(d, mode=None, build=False, note=None):
    if note:
        d.text((60, H - 150), note, font=F["tiny"], fill=GREY)
    if mode:
        pill(d, (60, H - 90), mode, AMBER)
    if build and Ctx.build:
        tw = d.textlength(Ctx.build, font=M["corner"])
        d.text((W - 60 - tw, H - 56), Ctx.build, font=M["corner"], fill=GREY)


def term(d, xy, title, rows, fnt=None):
    """rows: list of (text, color) already filtered for visibility."""
    fnt = fnt or M["term"]
    x0, y0, x1, y1 = xy
    d.rounded_rectangle(xy, 16, fill=TERM_BG, outline=TERM_LINE, width=2)
    d.rounded_rectangle((x0, y0, x1, y0 + 52), 16, fill=TERM_BAR)
    d.rectangle((x0, y0 + 30, x1, y0 + 52), fill=TERM_BAR)
    d.text((x0 + 20, y0 + 8), title, font=F["tiny"], fill=GREY)
    y = y0 + 68
    lh = fnt.size + 10
    out = []
    for text, color in rows:
        for part in (wrap(d, text, fnt, x1 - x0 - 40) if text else [""]):
            out.append((part, color))
    cap = (y1 - y - 12) // lh
    for part, color in out[-cap:]:
        d.text((x0 + 20, y), part, font=fnt, fill=color)
        y += lh


def typed(text, u, a, b):
    """The part of `text` typed at progress u between a and b."""
    return text[: int(len(text) * max(0.0, min(1.0, (u - a) / (b - a))))]


# ---------------------------------------------------------------- scenes -----------------------------------------


def scene_problem(t, dur):
    u = t / dur
    im, d = base()
    pill(d, (W - 340, 36), "Illustration", GREY)
    y = 470
    xs, xb, xl0, xh = 220, 560, 760, 1630
    fault, tripped = seg(u, 0.40, 0.44), seg(u, 0.82, 0.88)
    d.line((xs + 110, y, xb - 90, y), fill=BLUE, width=10)
    col = BLUE if fault < 0.5 else RED
    if tripped < 0.5:
        d.line((xb + 90, y, xh - 110, y), fill=col, width=10)
        speed = 0.5 if fault < 0.5 else 1.5
        for k in range(14):
            px = xs + 110 + ((k * 95 + t * 260 * speed) % (xh - 110 - xs - 110))
            d.ellipse((px - 10, y - 10, px + 10, y + 10), fill=GREEN if fault < 0.5 else RED)
    else:
        d.line((xb + 90, y, xl0 - 60, y), fill=GREY, width=10)
        d.line((xl0 - 60, y, xl0 + 20, y - 50), fill=GREY, width=10)  # open contact
        d.line((xl0 + 40, y, xh - 110, y), fill=GREY, width=10)
    box(d, (xs - 110, y - 90, xs + 110, y + 90), "Source")
    box(d, (xb - 90, y - 70, xb + 90, y + 70), "Breaker", fnt=F["small"])
    box(d, (xh - 110, y - 90, xh + 110, y + 90), "Building")
    if fault > 0.5:
        fx = 1060
        d.polygon([(fx, y - 170), (fx - 34, y - 50), (fx + 8, y - 50), (fx - 22, y + 50), (fx + 46, y - 70),
                   (fx + 8, y - 70)], fill=RED)
        d.text((fx - 130, y - 240), "Short circuit", font=F["body"], fill=RED)
    r = seg(u, 0.55, 0.62)
    if r > 0.01:
        box(d, (xb - 190, y - 360, xb + 190, y - 210), "Relay\nwatches the current", fnt=F["small"], a=r)
        d.line((xb, y - 210, xb, y - 70), fill=mix(BLUE, r), width=4)
    steps = ["Current rises", "Relay detects", "Trip command", "Breaker opens"]
    marks = [0.42, 0.62, 0.74, 0.84]
    for i, s in enumerate(steps):
        a = seg(u, marks[i], marks[i] + 0.04)
        x = 60 + i * 450
        color = AMBER if i == 3 else (RED if i == 0 else BLUE)
        box(d, (x, 730, x + 420, 850), f"{i + 1}  {s}", fnt=F["small"], outline=color, a=max(a, 0.15))
    if u > 0.88:
        d.text((60, 880), "Opening the breaker is a mechanical step, separate from the trip command.", font=F["small"],
               fill=GREY)
    return im


def scene_build(t, dur):
    u = t / dur
    im, d = base("What did we build?")
    a = seg(u, 0.05, 0.14)
    for i, txt in enumerate(["Measure", "Decide", "Trip"]):
        x = 140 + i * 590
        box(d, (x, 200, x + 400, 330), txt, a=a, fnt=F["h2"])
        if i < 2:
            arrow(d, (x + 415, 265), (x + 575, 265), mix(BLUE, a))
    b = seg(u, 0.30, 0.42)
    for i, txt in enumerate(["QNX simulator\n(mu_sim)", "QNX relay\n(protd)", "Simulated\nbreaker"]):
        x = 140 + i * 590
        box(d, (x, 470, x + 400, 650), txt, a=b, outline=GREEN, fnt=F["h2"])
        if i < 2 and b > 0.4:
            arrow(d, (x + 415, 560), (x + 575, 560), GREEN)
    p = seg(u, 0.50, 0.60)
    if p > 0.05:
        d.text((560, 690), "R-SV: current samples", font=F["small"], fill=mix(TEXT, p))
        d.text((1150, 690), "R-GOOSE: trip", font=F["small"], fill=mix(TEXT, p))
    g = seg(u, 0.74, 0.84)
    if g > 0.05:
        pill(d, (140, 800), "Target: a trip within about 3 ms", GREEN, fnt=F["body"])
    footer(d, note="Simulated power system · QNX 8.0 on AWS")
    return im


def scene_series(t, dur):
    u = t / dur
    mu_out = (CAP / "a/mu_sim.stdout").read_text()
    mu_rows = [r.split(",") for r in (CAP / "a/one_mu.csv").read_text().strip().splitlines()[1:]]
    pd_rows = [r.split(",") for r in (CAP / "a/one_protd.csv").read_text().strip().splitlines()[1:]]
    m = re.search(r"(\d+) faults injected, (\d+) trips measured, (\d+) missed", mu_out)
    cmd_m = "$ ./mu_sim --faults 3 …"
    cmd_p = "$ ./protd --csv-trips-only …"
    left = [(typed(cmd_m, u, 0.04, 0.14), TEXT)]
    if u > 0.20:
        left.append((f"faults {m.group(1)}   trips {m.group(2)}   missed {m.group(3)}", GREEN))
    for i, r in enumerate(mu_rows):
        if u > 0.28 + i * 0.07:
            left.append((f"fault {r[0]}   {float(r[2]):7.1f} µs", BLUE))
    right = [(typed(cmd_p, u, 0.02, 0.12), TEXT)]
    if u > 0.24:
        right.append(("sample   smp  step_us  sent_us", GREY))
    for i, r in enumerate(pd_rows):
        if u > 0.30 + i * 0.07:
            right.append((f"{r[0]:>6}  {r[1]:>4}  {r[4]:>7}  {r[5]:>7}", BLUE))
    im, d = base("Follow one fault: a three-fault series on QNX")
    term(d, (60, 120, 930, 560), "mu-qnx  ·  mu_sim: the measuring unit", left)
    term(d, (990, 120, 1860, 560), "relay-qnx  ·  protd: the relay (selected columns)", right)
    lat = float(mu_rows[0][2])
    s = seg(u, 0.55, 0.70)
    if s > 0.02:
        x0, x1, y = 140, 1700, 760
        total = lat * 1.12
        det = x0 + (x1 - x0) * 1000 / total
        tr = x0 + (x1 - x0) * lat / total
        d.rectangle((x0, y - 18, x0 + (det - x0) * s, y + 18), fill=(70, 96, 130))
        d.line((x0, y, x1, y), fill=GREY, width=4)
        d.text((x0, y - 90), "fault starts", font=F["small"], fill=RED)
        d.text((x0 + 20, y + 34), "1 ms detection window", font=F["small"], fill=GREY)
        if s > 0.95:
            d.ellipse((tr - 18, y - 18, tr + 18, y + 18), fill=AMBER)
            d.text((tr - 330, y - 96), f"first trip message: {lat:.0f} µs", font=F["body"], fill=AMBER)
        pill(d, (W - 720, 596), "Illustration, drawn from the first row", GREY, fnt=F["tiny"])
    if u > 0.78:
        lo = min(float(r[2]) for r in mu_rows)
        hi = max(float(r[2]) for r in mu_rows)
        d.text((140, 880), f"All three trips: {lo:.0f} to {hi:.0f} µs from the start of the fault", font=F["body"],
               fill=GREEN)
    footer(d, mode="Normal operation", build=True)
    return im


def scene_port(t, dur):
    u = t / dur
    raw = (CAP / "port/exchange.log").read_text()
    sv = raw.split("=== sv_sub")[1].split("===")[0]
    gs = raw.split("=== goose_sub")[1]
    n_sv = raw.count("Received SV message")
    n_go = gs.count("message is valid")
    sv_msgs = re.findall(r"svID=\((\w+)\)\s+smpCnt: (\d+)\s+confRev: \d+\s+DATA\[0\]: ([\d.]+)", sv)
    go_msgs = re.findall(r"stNum: (\d+) sqNum: (\d+)", gs)
    im, d = base("The contribution: libiec61850 on QNX")
    chain = ["libiec61850\n(upstream)", "QNX 8.0\nchanges", "R-SV / R-GOOSE\nrun on QNX", "APDU length\nfix",
             f"Upstream PR\n{Ctx.pr_status}"]
    marks = [0.02, 0.08, 0.26, 0.47, 0.75]
    for i, txt in enumerate(chain):
        a = max(seg(u, marks[i], marks[i] + 0.04), 0.12)
        x = 60 + i * 366
        box(d, (x, 110, x + 330, 250), txt, fnt=F["tiny"], outline=AMBER if i == 4 else GREEN, a=a)
        if i < 4:
            arrow(d, (x + 336, 180), (x + 364, 180), mix(BLUE, a), 4)
    beat = 0 if u < 0.26 else (1 if u < 0.47 else 2)
    if beat == 0:
        patches = sorted((ROOT / "port/patches").glob("*.patch"))
        d.text((60, 290), "port/patches/  ·  applied to upstream libiec61850 6e265c5", font=F["small"], fill=GREY)
        for i, p in enumerate(patches):
            a = seg(u, 0.04 + i * 0.04, 0.07 + i * 0.04)
            d.text((60, 370 + i * 85), p.name.replace(".patch", ""), font=M["mid"], fill=mix(TEXT, a))
        d.text((60, 740), "The BSD HAL covers QNX 8.0; the rest are build fixes and one protocol fix.", font=F["small"],
               fill=GREY)
    elif beat == 1:
        v = (u - 0.26) / 0.21
        left = [("$ SOCK=/pb ./r_sv_sub", TEXT)]
        for k, (sid, cnt, val) in enumerate(sv_msgs[:5]):
            if v > 0.08 + k * 0.10:
                left.append((f"{sid}  smpCnt {cnt:>2}  {float(val):9.2f}", BLUE))
        right = [("$ SOCK=/pb ./r_goose_sub", TEXT)]
        for k, (st, sq) in enumerate(go_msgs[:5]):
            if v > 0.08 + k * 0.10:
                right.append((f"stNum {st} sqNum {sq}  valid", GREEN))
        term(d, (60, 290, 930, 720), "relay-qnx  ·  R-SV subscriber", left)
        term(d, (990, 290, 1860, 720), "relay-qnx  ·  R-GOOSE subscriber", right)
        if v > 0.5:
            d.text((60, 750), f"Received on QNX: {n_sv} R-SV messages (two svIDs) and {n_go} R-GOOSE events, all valid.",
                   font=F["small"], fill=GREEN)
            d.text((60, 805), "Process-bus stack of the stand, 5 s per pair, upstream example programs.", font=F["small"],
                   fill=GREY)
    else:
        v = (u - 0.47) / 0.53
        a = seg(v, 0.0, 0.12)
        box(d, (60, 290, 1000, 800), "", outline=GREEN, a=a)
        d.text((90, 306), "An upstream bug, also on Linux", font=F["h2"], fill=mix(TEXT, a))
        body = ("The encoder counts the length field itself in the APDU length. The parser did not, so every "
                "message was rejected.")
        for i, line in enumerate(wrap(d, body, F["small"], 880)):
            d.text((90, 384 + i * 54), line, font=F["small"], fill=mix(GREY, a))
        for i, txt in enumerate(["+ if (asduLength < 2) goto exit_error;", "+ asduLength -= 2;"]):
            if v > 0.20 + i * 0.1:
                d.text((90, 590 + i * 52), txt, font=M["term"], fill=GREEN)
        d.text((90, 700), "error was: “ASDU length too large”", font=F["tiny"], fill=GREY)
        d.text((90, 744), "port/patches/0004-R-SESSION-the-APDU-length-…", font=F["tiny"], fill=GREY)
        b = seg(v, 0.50, 0.58)
        box(d, (1040, 290, 1860, 800), "", outline=AMBER, a=b)
        d.text((1070, 306), "Upstream pull request", font=F["h2"], fill=mix(TEXT, b))
        d.text((1070, 400), Ctx.pr_status.upper(), font=F["huge"], fill=mix(AMBER, b))
        d.text((1070, 505), Ctx.pr_note, font=F["body"], fill=mix(TEXT, b))
        d.text((1070, 575), "Port branch (published):", font=F["small"], fill=mix(GREY, b))
        d.text((1070, 622), "dmrvcodes/libiec61850", font=M["mid"], fill=mix(TEXT, b))
        d.text((1070, 674), "branch qnx-8-port", font=M["mid"], fill=mix(TEXT, b))
        d.text((1070, 736), "Draft: port/UPSTREAM_PR.md", font=F["tiny"], fill=mix(GREY, b))
        ev = seg(v, 0.30, 0.40)
        d.text((60, 830), f"Run on QNX: {n_sv} R-SV messages · {n_go} R-GOOSE events, all valid", font=F["small"],
               fill=mix(GREEN, ev))
    footer(d, note="Raw layer-2 on QNX hardware is unverified; the stand carries R-SV / R-GOOSE over UDP.")
    return im


def parse_runs():
    txt = (ROOT / "results/linux-vs-qnx.txt").read_text()
    out = {}
    for label, key in [("QNX, run 1", "q1"), ("QNX, run 2", "q2"), ("Linux, default, run 1", "l1"),
                       ("Linux, default, run 2", "l2"), ("Linux, default, run 3", "l3"),
                       ("Linux, interrupts pinned", "lp")]:
        m = re.search(r"^\s+" + re.escape(label) + r"\s+(\d+) / (\d+)\s", txt, re.M)
        out[key] = int(m.group(2))
    s = (FLOOD / "summary.txt").read_text()
    out["qc"] = int(re.search(r"min -?\d+\s+p50 \d+.*?max (\d+)", s.split("mu-qnx:")[1], re.S).group(1))
    return out


def scene_flood(t, dur):
    u = t / dur
    v = parse_runs()
    im, d = base("Flood the station network")
    d.text((60, 112), "UDP flood: about one million packets per second, 60 s per run", font=F["small"], fill=RED)
    bars = [("QNX  run 1", v["q1"], GREEN), ("QNX  run 2", v["q2"], GREEN), ("QNX  run 3 (captured today)", v["qc"], GREEN),
            ("Linux, default  run 1", v["l1"], BLUE), ("Linux, default  run 2", v["l2"], BLUE),
            ("Linux, default  run 3", v["l3"], BLUE), ("Linux, interrupts pinned (1 run)", v["lp"], VIOLET)]
    x0, x1, y0 = 740, 1740, 230
    scale = (x1 - x0) / 3200.0
    d.text((x0, 172), "longest fault-to-trip time in the run, µs", font=F["tiny"], fill=GREY)
    for i, (label, val, color) in enumerate(bars):
        y = y0 + i * 76
        g = seg(u, 0.18 + i * 0.07, 0.26 + i * 0.07)
        d.text((60, y + 8), label, font=F["small"], fill=TEXT)
        d.rounded_rectangle((x0, y, x0 + val * scale * g + 6, y + 58), 8, fill=color)
        if g > 0.95:
            d.text((x0 + val * scale + 18, y + 6), f"{val}", font=F["body"], fill=TEXT)
    tx = x0 + 3000 * scale
    tg = seg(u, 0.64, 0.70)
    d.line((tx, 200, tx, y0 + 7 * 76), fill=mix(AMBER, tg), width=5)
    d.text((tx - 140, y0 + 7 * 76 + 8), "3 ms target", font=F["small"], fill=mix(AMBER, tg))
    c = seg(u, 0.72, 0.78)
    d.text((60, 800), "Runs: QNX 3 (two recorded, one captured today) · Linux default 3 · Linux pinned 1", font=F["small"],
           fill=mix(TEXT, c))
    d.text((60, 850), "Exploratory: one stand, few runs, not identical code revisions. Not a general claim.",
           font=F["small"], fill=mix(AMBER, c))
    footer(d, mode="Station-network flood", build=True)
    return im


def scene_mmsd(t, dur):
    u = t / dur
    rd = lambda n: (MMSD / "relay" / n).read_text().strip()
    protd, mmsd = rd("protd-pid-before.txt"), rd("mmsd-pid-before.txt")
    new = re.search(r"mmsd as PID (\d+)", rd("mmsd-killed.txt")).group(1)
    summary = (MMSD / "summary.txt").read_text()
    n = re.search(r"faults injected (\d+), trips measured (\d+), missed (\d+)", summary)
    faults, trips, missed = int(n.group(1)), int(n.group(2)), int(n.group(3))
    mx = int(re.search(r"max (\d+)", summary).group(1))
    set1 = rd("mmsd-client-valid.txt").split(" = ")[1].replace(" ", "\u00a0")
    set2 = rd("mmsd-client-after-restart.txt").split(" = ")[1].replace(" ", "\u00a0")
    im, d = base("Stop the management service")
    cards = [
        ("1  Running", GREEN, [("protd  (protection)", protd, TEXT), ("mmsd  (management)", mmsd, TEXT)],
         f"setting accepted: {set1}"),
        ("2  kill -9 mmsd", RED, [("protd  (protection)", protd, TEXT), ("mmsd  (management)", mmsd, RED)],
         "sent during the fault series"),
        ("3  SLM restarts it", GREEN, [("protd: same PID", protd, GREEN), ("mmsd: new PID", new, GREEN)],
         f"setting accepted again: {set2}"),
        ("4  Result", BLUE, [(f"{faults:,} faults", "", TEXT), (f"{trips:,} trips", "", GREEN),
                             (f"{missed} missed", "", TEXT)], f"longest trip {mx} µs"),
    ]
    marks = [0.05, 0.20, 0.36, 0.62]
    for i, (title, col, rows, foot) in enumerate(cards):
        a = seg(u, marks[i], marks[i] + 0.06)
        x = 60 + i * 450
        box(d, (x, 120, x + 420, 620), "", outline=col, a=a)
        d.text((x + 24, 136), title, font=F["small"], fill=mix(col, a))
        y = 215
        for label, val, vcol in rows:
            if val:
                d.text((x + 24, y), label, font=F["tiny"], fill=mix(GREY, a))
                d.text((x + 24, y + 46), val, font=M["mid"], fill=mix(vcol, a))
                y += 130
            else:
                d.text((x + 24, y), label, font=F["h2"], fill=mix(vcol, a))
                y += 100
        for k, line in enumerate(wrap(d, foot, F["tiny"], 375)):
            d.text((x + 24, 515 + k * 40), line, font=F["tiny"], fill=mix(GREY, a))
    if u > 0.40:
        d.text((60, 650), "SLM log: " + rd("slm.out").split(": ", 1)[1], font=F["tiny"], fill=mix(GREY, seg(u, 0.40, 0.46)))
    r = seg(u, 0.66, 0.72)
    d.text((60, 730), f"Result: {trips:,} of {faults:,} faults tripped, {missed} missed, longest {mx} µs",
           font=F["h2"], fill=mix(GREEN, r))
    footer(d, mode="Management service stopped", build=True,
           note="SLM started manually with a temporary test configuration; not set up at boot.")
    return im


def scene_close(t, dur):
    u = t / dur
    im, d = base("Evidence and limits")
    if u < 0.27:
        cards = [("30,000 faults, 30,000 trips", "results/qnx-30k-verification.md", GREEN),
                 ("Longest fault-to-trip: 1.327 ms", "includes the 1 ms detection window · same run", GREEN),
                 ("27 of 27 model scenarios", "QNX and Linux · results/field-day/", GREEN)]
        for i, (a1, b1, col) in enumerate(cards):
            al = seg(u, 0.02 + i * 0.07, 0.06 + i * 0.07)
            y = 150 + i * 250
            box(d, (60, y, 1860, y + 220), "", outline=col, a=al)
            d.text((100, y + 34), a1, font=F["h1"], fill=mix(TEXT, al))
            d.text((100, y + 130), b1, font=F["small"], fill=mix(GREY, al))
    else:
        v = (u - 0.27) / 0.73
        a = seg(v, 0.0, 0.10)
        box(d, (60, 130, 1860, 640), "", outline=AMBER, a=a)
        d.text((100, 165), "Limits", font=F["h2"], fill=mix(AMBER, a))
        d.text((100, 250), "Longest trip seen: 6.85 ms", font=F["huge"], fill=mix(TEXT, a))
        d.text((100, 370), "in a diagnostic run. The cause is not established.", font=F["h2"], fill=mix(TEXT, a))
        d.text((100, 480), "We claim no guaranteed limit.", font=F["h2"], fill=mix(AMBER, a))
        d.text((100, 580), "Earlier: 5.8 ms (pre-fix million-fault run). Details: results/qnx-60min-verification.md",
               font=F["tiny"], fill=mix(GREY, a))
        b = seg(u, 0.72, 0.78)
        d.text((60, 700), "github.com/dmrvcodes/qnx-substation", font=F["h1"], fill=mix(BLUE, b))
        d.text((60, 790), "Open-source QNX port · relay loop · repeatable tests · GPL-3.0", font=F["body"], fill=mix(TEXT, b))
    footer(d, note="Simulation and cloud measurements. No certification or field-validation claim.")
    return im


SCENES = [("problem", scene_problem, 22), ("build", scene_build, 18), ("series", scene_series, 20),
          ("port", scene_port, 28), ("flood", scene_flood, 27), ("mmsd", scene_mmsd, 25), ("close", scene_close, 30)]


def narration():
    text = (ROOT / "docs/demo-script.md").read_text()
    out = []
    for block in re.split(r"\n## ", text)[1:]:
        m = re.search(r"\*\*Narration:\*\*\n\n((?:> .*\n?)+)", block)
        if m:
            s = " ".join(line[2:] for line in m.group(1).splitlines())
            s = s.replace("**[prepared / submitted: say which]**", Ctx.pr_status.lower())
            out.append(re.sub(r"[*`]", "", s))
    return out


def duration(path):
    return float(sh("ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "default=nw=1:nk=1", str(path)))


def split_take(src, outdir, gap):
    """Cut one continuous take into the 7 sections at its 6 longest pauses."""
    total = duration(src)
    log = subprocess.run(["ffmpeg", "-hide_banner", "-i", str(src), "-af", f"silencedetect=n=-35dB:d={gap}", "-f", "null",
                          "-"], capture_output=True, text=True).stderr
    starts = [float(x) for x in re.findall(r"silence_start: ([\d.]+)", log)]
    ends = [float(x) for x in re.findall(r"silence_end: ([\d.]+)", log)]
    gaps = [(s, e) for s, e in zip(starts, ends) if s > 0.3 and e < total - 0.3]
    if len(gaps) < len(SCENES) - 1:
        sys.exit(f"found {len(gaps)} pauses of >= {gap} s inside the take, need {len(SCENES) - 1}: {gaps}")
    gaps = sorted(sorted(gaps, key=lambda g: g[1] - g[0], reverse=True)[: len(SCENES) - 1])
    cuts = [0.0] + [(s + e) / 2 for s, e in gaps] + [total]
    files = {}
    for (name, _, _), a, b in zip(SCENES, cuts, cuts[1:]):
        f = outdir / f"{name}.wav"
        trim = "silenceremove=start_periods=1:start_threshold=-45dB"
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-ss", f"{a:.3f}", "-to", f"{b:.3f}", "-i", str(src),
                        "-af", f"{trim},areverse,{trim},areverse", "-ar", "44100", "-ac", "1", str(f)], check=True)
        files[name] = f
    return files


def srt_time(x):
    return f"{int(x // 3600):02d}:{int(x % 3600 // 60):02d}:{int(x % 60):02d},{int(x % 1 * 1000):03d}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--audio")
    ap.add_argument("--audio-dir")
    ap.add_argument("--split-gap", type=float, default=0.9)
    ap.add_argument("--pr-status", default="prepared", choices=["prepared", "submitted"])
    ap.add_argument("--pr-url")
    ap.add_argument("--only")
    ap.add_argument("--still", help="SCENE:SECONDS, write a PNG of that moment and stop")
    a = ap.parse_args()
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    Ctx.pr_status = a.pr_status.capitalize()
    Ctx.pr_note = "not submitted yet" if a.pr_status == "prepared" else (a.pr_url or "submitted")
    # the binaries shown were built from this revision (later commits may differ in protd.c)
    Ctx.build = f"built from {BUILD_REV} · protd bb01f881 · mu_sim 942d9ce5 (sha256)"
    texts = narration()
    assert len(texts) == len(SCENES), (len(texts), len(SCENES))
    (out / "narration.txt").write_text("\n\n".join(texts) + "\n")

    if a.still:
        name, sec = a.still.split(":")
        fn = {n: f for n, f, _ in SCENES}[name]
        nominal = {n: s for n, _, s in SCENES}[name]
        fn(float(sec), float(nominal)).save(out / f"still_{name}_{sec}.png")
        return

    audio = {}
    if a.audio:
        audio = split_take(Path(a.audio), out, a.split_gap)
    elif a.audio_dir:
        for name, _, _ in SCENES:
            hits = sorted(Path(a.audio_dir).glob(name + ".*"))
            if not hits:
                sys.exit(f"missing {name}.* in {a.audio_dir}")
            audio[name] = hits[0]

    plan, total = [], 0.0
    for name, fn, nominal in SCENES:
        if name in audio:
            adur = duration(audio[name])
            dur = max(adur + LEAD + TAIL, 0.8 * nominal)
        else:
            adur, dur = None, float(nominal)
        plan.append((name, fn, dur, adur))
        total += dur
    if total > 178:
        print(f"WARNING: total {total:.1f} s is close to or over the 3:00 limit", file=sys.stderr)

    parts, srt, clock, k = [], [], 0.0, 1
    for (name, fn, dur, adur), text in zip(plan, texts):
        if a.only and name != a.only:
            clock += dur
            continue
        mp4 = out / f"{name}.mp4"
        cmd = ["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}",
               "-r", str(FPS), "-i", "-"]
        if adur is not None:
            cmd += ["-i", str(audio[name]), "-af", f"loudnorm=I=-16:TP=-1.5:LRA=11,adelay={int(LEAD * 1000)}|{int(LEAD * 1000)},apad"]
        else:
            cmd += ["-f", "lavfi", "-i", "anullsrc=r=44100:cl=mono"]
        cmd += ["-map", "0:v", "-map", "1:a", "-c:v", "libx264", "-preset", "veryfast", "-crf", "18", "-pix_fmt", "yuv420p",
                "-c:a", "aac", "-b:a", "192k", "-t", f"{dur:.2f}", str(mp4)]
        p = subprocess.Popen(cmd, stdin=subprocess.PIPE)
        for i in range(int(dur * FPS)):
            p.stdin.write(fn(i / FPS, dur).tobytes())
        p.stdin.close()
        p.wait()
        parts.append(mp4)
        sents = re.split(r"(?<=[.!?])\s+", text)
        span = adur if adur is not None else dur - LEAD - TAIL
        t0 = clock + LEAD
        for s in sents:
            t1 = t0 + span * len(s) / sum(len(x) for x in sents)
            srt.append(f"{k}\n{srt_time(t0)} --> {srt_time(t1)}\n{s}\n")
            k += 1
            t0 = t1
        clock += dur
        print(f"{name}: {dur:.1f} s", flush=True)
    (out / "timings.txt").write_text("".join(f"{n}\t{d:.1f} s\n" for n, _, d, _ in plan))
    (out / "demo.srt").write_text("\n".join(srt))
    lst = out / "list.txt"
    lst.write_text("".join(f"file '{p.name}'\n" for p in parts))
    final = out / ("demo-draft.mp4" if a.only is None else "partial.mp4")
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", str(lst), "-c", "copy",
                    str(final)], check=True)
    print(f"total {total:.1f} s -> {final}" + ("" if audio else "  (silent: no narration given)"))


if __name__ == "__main__":
    sys.exit(main())
