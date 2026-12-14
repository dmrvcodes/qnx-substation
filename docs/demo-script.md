# Demo scenario and voiceover script

This is the planned scene list and narration, not a rendered video. The persona is fictional; all numbers below point to tracked result documents. The narration distinguishes simulation and cloud evidence from certification or field validation.

## Scenes

| Time | Scene | On screen |
|---|---|---|
| 0:00–0:15 | Problem | Fictional utility protection engineer; repeatable checks after relay updates |
| 0:15–0:35 | Closed loop | QNX merging-unit simulator, process-bus R-SV, protection core, R-GOOSE breaker simulator; separate station and process `io-sock` instances |
| 0:35–0:55 | Matched baseline | 30,020 QNX and Linux faults on matching AWS instance types; dashboard and latency statistics |
| 0:55–1:10 | Verification run | 30,000 trips from 30,000 faults, no misses; maximum 1,327 µs; receive-gap anomalies disclosed |
| 1:10–1:25 | SV loss regression | 0 misses with bounded concealment versus 35 without it, across 600 deterministic events |
| 1:25–1:45 | Load and isolation | QNX CPU and station-bus flood results, Linux default and IRQ-pinned flood results, with small sample counts stated |
| 1:45–2:00 | MMS recovery | Valid and invalid settings, `mmsd` `SIGKILL`, SLM restart, unchanged `protd` PID, and fault-series result |
| 2:00–2:45 | Field day and data | 27/27 model expectations pass on Mac, QNX and Linux; both accelerated 24-hour profiles trip 10/10 faults with no false trip or breaker-failure events; tuning and single holdout results disclosed with domain limits |
| 2:45–3:00 | Close | GPL-3.0 repository and prepared upstream patch branch; no certification claim |

The voiceover is 420 words. At 140 words per minute it runs approximately 3:00; rehearse to these scene boundaries and trim or slow the field-day section to fit. The timings are an edit plan, not a recorded duration.

## Voiceover

1. After each relay update, a protection engineer must prove faults trip fast while disturbances remain restrained. CIGRE guidance calls for testing the whole chain. This persona is fictional; no utility study is claimed.
2. A QNX merging-unit simulator publishes sampled values over the process bus. The relay runs the protection core and sends a GOOSE trip to a breaker simulator. A second io-sock instance isolates the process bus from the station network.
3. On matched c7g.xlarge hosts, QNX and Linux each recorded 30,020 trips from 30,020 faults. QNX measured 1,042 microseconds at p50, 1,096 at p99.99, and 1,319 maximum. Linux maximum was 1,164. AWS timings include the one-millisecond detection window.
4. A verification run after the SV-loss fix completed 30,000 faults, 30,000 trips, and zero misses. Maximum fault-to-trip was 1,327 microseconds. Four packet waits exceeded one millisecond; relay processing peaked at 149 microseconds.
5. In 600 events with one lost SV packet every 400 samples, bounded interpolation missed zero faults. With concealment disabled, it missed 35. This covers one deterministic pattern, not arbitrary bursts.
6. Under CPU load, QNX delivered 1,140 of 1,140 trips with the process-bus stack above the busy threads. During station-bus flooding, QNX's tail stayed near 1.1 milliseconds. Linux tails grew in two default runs; IRQ pinning reduced one run to 1.056 milliseconds. Samples were limited.
7. All 27 model expectations pass on Mac, QNX and Linux; this is not hardware-in-the-loop. On the 30% tuning split, default 20 kV settings detected 1,385 of 2,704 simulated 90 kV faults; 984 were missed and 335 were late. The single holdout replay detected 3,186/6,318 simulated 90 kV faults (50.43%), with 824 late (13.04%), 2,308 missed (36.53%), and zero pre-event trips. Since the dataset has no normal events and differs from the 20 kV setting domain, these are cross-domain diagnostics, not compliance evidence; settings stayed frozen. Full results are in [`results/protect90-holdout-REPORT.md`](../results/protect90-holdout-REPORT.md).
8. The accelerated 24-hour reduced-order model processed 345.6 million samples on each platform. QNX and Linux each tripped all 10 scheduled faults with no false trip edges or breaker failures. This is not a hardware-in-the-loop run; see [`results/field-day/DAY-REPORT.md`](../results/field-day/DAY-REPORT.md).
9. SLM restarted `mmsd` after `SIGKILL` while `protd` kept its PID; 1,140/1,140 faults tripped with no misses. A valid setting worked before and after restart, and an out-of-range setting was rejected. The settings worker recovered from two observed `MsgReceive` errors by re-registering. See [`results/mmsd-kill-REPORT.md`](../results/mmsd-kill-REPORT.md).
10. The public GPL-3.0 repository contains the QNX port, protection core, scenarios, measurements, and reproduction steps. The upstream patch is prepared on a public branch. No certification or live-substation validation is claimed.

## Source results

- [Matched QNX/Linux benchmark](../results/linux-vs-qnx.txt)
- [30,000-fault QNX verification and provenance notes](../results/qnx-30k-verification.md)
- [Sampled-value-loss regression](../relay/protd/test/sv_loss_test.sh)
- [27-scenario model field day on QNX](../results/field-day/REPORT-qnx-27.md)
- [Accelerated 24-hour QNX/Linux model profile](../results/field-day/DAY-REPORT.md)
- [QNX MMS settings and SLM recovery](../results/mmsd-kill-REPORT.md)
- [PROTECT-90 tuning partition](../results/protect90-tuning-REPORT.md)
- [PROTECT-90 evaluation protocol and sealed split](../eval/README.md)
