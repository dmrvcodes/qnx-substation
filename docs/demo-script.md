# Demo script: the protection must keep working

Target duration: **2:50**, leaving 10 seconds below three minutes. This is a proposed storyboard and English narration, not an existing recording. [Russian version](demo-script-ru.md). The capture checklist is at the end.

Introduce the power line and the relay's job before explaining protocols and QNX. Reuse one diagram and reveal technical labels gradually. Every capture carries a mode caption (**Normal operation**, **Station-network flood**, **Management service stopped**) and the build ID in a corner.

## 0:00–0:22 — What needs protecting?

**Picture:** Source → breaker → line → building. Label this **Illustration**. Show normal current, then a red short circuit downstream of the breaker. Highlight the trip command and mechanical opening as separate steps.

**Narration:**

> After every software update, a protection engineer must confirm that the relay still disconnects a faulted line in time. A short circuit sends too much current down the line. The relay watches the current, detects the fault, and tells the breaker to open. That is the part we built and tested.

## 0:22–0:40 — What did we build?

**Picture:** Add the current sensor and relay: **Measure → Decide → Trip**. Transition to the actual bench: **QNX simulator → QNX relay → simulated breaker**. Keep **Simulated power system · QNX 8.0 on AWS** visible.

**Narration:**

> Our bench creates the current measurements in software. A relay on QNX reads them and sends a trip to a simulated breaker, closing the loop. We can repeat a fault and time the trip. Our target is about three milliseconds.

## 0:40–1:00 — Follow one fault

**Picture:** Actual QNX target output (**Normal operation**) from a short series of three faults (`mu_sim --faults 3`, one every 1.5 s): `mu_sim`'s per-fault latency rows and `protd`'s trip rows. The animation of one event (fault starts, trip sent, breaker opens) is drawn from those rows and labelled **Illustration**; it is not a live single-event display. Keep the simple diagram beside it. If slowed, label it **Slowed for explanation**. The measurement arrow ends at **Trip received**, before mechanical opening.

**Narration:**

> Here is the relay on QNX. The fault starts, the relay sends a trip, the simulated breaker opens. The timer runs from fault inception to receipt of the trip. A typical trip takes about 1.04 milliseconds, one of which is the relay's detection window.

## 1:00–1:28 — The contribution: QNX port

**Picture:** A chain, one step at a time: **libiec61850 → QNX 8.0 changes → R-SV / R-GOOSE running → APDU length fix → upstream pull request**. Show `port/patches/` and one real R-SV/R-GOOSE exchange on QNX. The last step carries the literal status at recording time: **Prepared** or **Submitted**.

**Narration:**

> The relay builds on libiec61850, an open-source IEC 61850 library with no QNX support. We ported it to QNX 8.0, including R-SV and R-GOOSE. We also found an upstream bug that affects Linux too: the length field was counted twice, so every message was rejected. The port and fix are published; the upstream pull request is **[prepared / submitted: say which]**.

## 1:28–1:55 — Flood the station network

**Picture:** Two panels, each captioned **Station-network flood**: QNX run and Linux run from the same stand. Show the flood source (about one million packets per second), then the fault-to-trip maxima and the run counts: **QNX 3 runs (2 recorded, 1 captured on the clean HEAD build) · Linux, default interrupt placement 3 runs · Linux, interrupts pinned 1 run**. Add the caption **Exploratory: one stand, not identical code revisions** (the original QNX and Linux runs used different source revisions).

**Narration:**

> Now we flood the station network with about a million packets a second. On our QNX configuration the maximum trip time stayed near 1.1 milliseconds. On Linux, as we tested it, it rose to 1.55, and pinning interrupts to other cores removed the rise. Both are under three milliseconds. This is one stand, a few runs and not identical code revisions, so not a strict comparison.

## 1:55–2:20 — Stop the management service

**Picture:** Add a branch labelled **Management: read status / change settings**. Reveal `mmsd` and `protd` with their PIDs (**Management service stopped**). Add the caption **SLM started manually with a temporary test configuration; not set up at boot**. Show the actual termination of `mmsd`, SLM restarting it with a new PID, `protd` keeping its PID, and the fault outcomes from the same run. If reviewing saved artifacts, label them **Recorded test results**. Settings reach `protd` by `MsgSend`; name it in one phrase at most, or leave it out.

**Narration:**

> A separate management service handles settings. We kill it during a fault series. The service manager restarts it with a new process ID, the protection process keeps its ID, and all 1,140 faults still produce a trip.

## 2:20–2:50 — Evidence and limits

**Picture:** Three result cards, each with its report path, then a limits card, then the public repository.

- **30,000 faults → 30,000 trips** — `results/qnx-30k-verification.md`
- **Longest fault-to-trip in that run: 1.327 ms, including the 1 ms detection window** — same report
- **27/27 model scenarios on QNX and Linux** — expanded field-day reports
- **Limits card:** earlier outliers of 5.8 ms (pre-fix million-fault run) and 6.85 ms (diagnostic run with a system tracer attached); cause not established — `results/qnx-60min-verification.md`

End on the repository, the QNX port, build and run instructions, and tests. Keep **Simulation and cloud measurements** visible.

**Narration:**

> In a separate QNX run, all 30,000 faults produced a trip, the longest in 1.327 milliseconds. Earlier runs showed outliers up to 6.8 milliseconds, once with a tracer attached; we have not established the cause, so we claim no guaranteed limit. This is a simulation on cloud hardware. We contribute an open-source QNX port, a working relay loop, and tests you can repeat.

## Production notes

- Use actual target output for the working demonstration. Result cards alone do not demonstrate execution on QNX.
- Every on-screen number must come from the run shown, and the card must say which run. The 1,140-fault recovery result, the 30,000-fault timing result and the flood results are different runs.
- The 68,400-fault one-hour result ([report](../results/qnx-60min-verification.md)) may replace the 30,000-fault card only when its provenance is complete: the source and build parameters that match the executed binary, the binary's SHA-256, the exact command, and the raw data. Until then it stays out of the video; the last card names only the report in the limits line.
- A short successful run does not cancel the earlier outliers (5.814 ms in the pre-fix million-fault run, 6.85 ms in the diagnostic run with a tracer attached). Keep the limits card, with both numbers and their context.
- Say "our QNX configuration" and "in the configuration we tested". The stand uses pinned CPUs, real-time priorities, and a separate `io-sock` instance for the process bus at priority 55.
- The recovery report supports the `mmsd` crash. SLM was started by hand with a temporary test configuration for it; boot-time SLM is not configured on the current image. Termination of station `io-sock` has not been tested.
- State the upstream pull request status literally at recording time, as prepared or submitted.
- The simplified diagram and sequence highlights are proposed visuals, not existing dashboard features.
- Reveal protocol names after showing what travels along each arrow. Highlight one terminal event at a time.
- The scene durations are a plan. Rehearse against the capture and trim before recording; the narration is about 350 words (roughly 2:30 at a calm pace).
- Do not imply that the model suite establishes field validation or that QNX always outperforms Linux.

## Capture checklist (appendix)

Do the preparation before starting any machine, then record in one session. Do not plan on a fixed session length until the commands have been rehearsed once.

**Before starting the stand**

1. Decide the build to show. The working tree currently has uncommitted changes (`relay/protd/protd.c`, this script and its Russian version); commit or discard them first, so that `git rev-parse HEAD` and the binaries on screen match. Write the ID on a card for the corner.
2. Record, for the binaries used: source revision, build command, and SHA-256 of `protd` and `mu_sim` (computed on `ws`, where they are built). The capture is only citable with these.
3. Prepare the terminal layout: three panes (mu-qnx, relay-qnx, ws) and a clean prompt; large font; no secrets or account IDs on screen (check the prompt, the SSH config and the AWS CLI output).
4. Check the state of the upstream PR and write the literal status for the port scene.

**Start and prepare** (`ws` first: it is the jump host)

- `./stand/stand.sh start`, then `allow-my-ip` and `ssh-config`, then `sync-time relay-qnx` and `sync-time mu-qnx` (without an argument it handles only `relay-qnx`).
- The binaries and the process-bus stack (priority 55) are already installed on the QNX machines. Check with `./stand/stand.sh qnx-check relay-qnx`, `./stand/stand.sh qnx-check mu-qnx` and `./bench/nightly.sh status`. Do not run `./bench/nightly.sh deploy`: it arms a million-fault run that continues at every boot.

**Shots**

| Caption | What to capture | Command |
|---|---|---|
| Normal operation | Three-fault series: `mu_sim` per-fault latencies and `protd` trip rows. `hog_test.sh` runs about 1,140 faults and does not show single events, so it is not the shot for this scene | On `relay-qnx`: `SOCK=/pb ./protd --bind RELAY_PB --trip-to MU_PB:10102 --no-ar --priority 50 --cpu 2 --csv /tmp/one_protd.csv --csv-trips-only --duration 30`; on `mu-qnx`: `SOCK=/pb ./mu_sim --bind MU_PB --relay RELAY_PB --trip-port 10102 --faults 3 --start-ms 3000 --interval-ms 1500 --fault-ms 15 --open-ms 10 --reclose-ms 40 --priority 50 --cpu 1 --csv /tmp/one_mu.csv`, then `cat` both CSVs. Rehearse once; take the addresses from the commands in `hog_test.sh` |
| Station-network flood | Flood source, QNX maxima; Linux comparison from the recorded result unless relay-linux is started | `bench/stress/hog_test.sh NAME 60 flood:4` (add `TARGET=linux` if relay-linux is up) |
| Management service stopped | PIDs before and after, SLM restart, trip count | `bench/stress/mmsd_kill_test.sh NAME` |
| Port | `port/patches/`, R-SV/R-GOOSE example exchange on QNX, PR status | `port/tests/build-rsv-test.sh` output or the recorded run |

**After**

- Copy raw results to `results/raw/`, write each shot's build ID and command next to it.
- Stop the stand: `./stand/stand.sh stop all`. Release the QNX SDP license on `ws` when no more QNX builds are needed.

## Evidence and reproduction

- [QNX recovery test: artifacts and reproduction command](../results/mmsd-kill-REPORT.md)
- [30,000-fault QNX verification and provenance](../results/qnx-30k-verification.md)
- [One-hour QNX run and the 5.8 ms investigation](../results/qnx-60min-verification.md)
- [Expanded QNX scenarios](../results/field-day/REPORT-qnx-27.md)
- [Expanded Linux scenarios](../results/field-day/REPORT-linux-27.md)
- [QNX/Linux timing experiments and limitations](../results/linux-vs-qnx.txt)
- [Accelerated feeder profile](../results/field-day/DAY-REPORT.md)
- [External simulated-fault evaluation](../results/protect90-holdout-REPORT.md)
- [QNX port](../port/README.md)
