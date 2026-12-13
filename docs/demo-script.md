# Narrated demo script

The rendered demo is `dashboard/final-demo.mp4`. It uses a built-in macOS English text-to-speech voice. The persona is fictional; all numbers below point to the tracked result documents. The voiceover distinguishes simulation and cloud evidence from certification or field validation.

## Scenes

| Scene | On screen |
|---|---|
| Problem | Fictional utility protection engineer; repeatable checks after relay updates |
| Closed loop | QNX merging-unit simulator, process-bus R-SV, protection core, R-GOOSE breaker simulator; separate station and process `io-sock` instances |
| Matched baseline | 30,020 QNX and Linux faults on matching AWS instance types; dashboard and latency statistics |
| Verification run | 30,000 trips from 30,000 faults, no misses; maximum 1,327 µs; receive-gap anomalies disclosed |
| SV loss regression | 0 misses with bounded concealment versus 35 without it, across 600 deterministic events |
| Load and isolation | QNX CPU and station-bus flood results, Linux default and IRQ-pinned flood results, with small sample counts stated |
| Field day and data | 23/23 model expectations pass; tuning partition's misses disclosed; default 20 kV settings frozen; sealed 70% holdout pending |
| Close | GPL-3.0 repository and prepared upstream patch branch; no certification claim |

## Voiceover

1. After each relay update, a protection engineer must prove faults trip fast while disturbances remain restrained. CIGRE guidance calls for testing the whole chain. This persona is fictional; no utility study is claimed.
2. A QNX merging-unit simulator publishes sampled values over the process bus. The relay runs the protection core and sends a GOOSE trip to a breaker simulator. A second io-sock instance isolates the process bus from the station network.
3. On matched c7g.xlarge hosts, QNX and Linux each recorded 30,020 trips from 30,020 faults. QNX measured 1,042 microseconds at p50, 1,096 at p99.99, and 1,319 maximum. Linux maximum was 1,164. AWS timings include the one-millisecond detection window.
4. A verification run after the SV-loss fix completed 30,000 faults, 30,000 trips, and zero misses. Maximum fault-to-trip was 1,327 microseconds. Four packet waits exceeded one millisecond; relay processing peaked at 149 microseconds.
5. In 600 events with one lost SV packet every 400 samples, bounded interpolation missed zero faults. With concealment disabled, it missed 35. This covers one deterministic pattern, not arbitrary bursts.
6. Under CPU load, QNX delivered 1,140 of 1,140 trips with the process-bus stack above the busy threads. During station-bus flooding, QNX's tail stayed near 1.1 milliseconds. Linux tails grew in two default runs; IRQ pinning reduced one run to 1.056 milliseconds. Samples were limited.
7. All 23 model expectations pass; this is not hardware-in-the-loop. On the 30% tuning split, default 20 kV settings detected 1,385 of 2,704 simulated 90 kV faults; 984 were missed and 335 were late. Since the dataset has no normal events and a different voltage domain, settings stay frozen; the holdout remains sealed for one run.
8. The public GPL-3.0 repository contains the QNX port, protection core, scenarios, measurements, and reproduction steps. The upstream patch is prepared on a public branch. No certification or live-substation validation is claimed.

## Source results

- [Matched QNX/Linux benchmark](../results/linux-vs-qnx.txt)
- [30,000-fault QNX verification and provenance notes](../results/qnx-30k-verification.md)
- [Sampled-value-loss regression](../relay/protd/test/sv_loss_test.sh)
- [23-scenario model field day](../results/field-day/REPORT.md)
- [PROTECT-90 tuning partition](../results/protect90-tuning-REPORT.md)
- [PROTECT-90 evaluation protocol and sealed split](../eval/README.md)
