# bench

Long runs and measurements on the stand. Everything here runs from the Mac against the stand scripts in [`../stand`](../stand); the programs it drives are built on `ws` by [`../relay/build.sh`](../relay/build.sh).

## The long run

```bash
./bench/nightly.sh deploy 1000000    # programs and settings to relay-qnx and mu-qnx, arm the run
./bench/nightly.sh start             # start or continue now (it also starts by itself at every boot while armed)
./bench/nightly.sh status
./bench/nightly.sh stop              # pause, the data stays
./bench/nightly.sh collect           # copy to results/raw/nightly-<date>/ and summarise (bench/analyze.py)
./bench/nightly.sh disarm            # when it is over: otherwise protd starts at every boot
```

`mu_sim` on `mu-qnx` injects short circuits, `protd` on `relay-qnx` trips them, both on the process bus (`SOCK=/pb`). The power schedule switches the machines off in the evening, so the run goes in chunks (`/var/nightly/chunks/<n>/` on each machine): every boot continues with the faults that are still missing. A cycle takes about 50 ms, so a million faults take about 14 hours.

What is measured, and where it is written:

| File | Content |
|---|---|
| `mu.csv` (mu-qnx) | per fault: time of the first faulted sample, and the time to the first trip message, or `missed` |
| `mu.csv.late` | every sample that `mu_sim` sent more than a period late: sample number, time, lateness |
| `protd.csv` (relay-qnx) | per trip, and per irregular sample (a wait over 1 ms for a sample, a sample over 200 µs from pick-up to done, a sample filled in after a loss) |
| `protd_hist.csv` | histogram of the per-sample time, 1 µs buckets, all samples |

`analyze.py` merges the chunks and prints the percentiles. The fault-to-trip time includes the 1 ms (4 samples) detection window of the instantaneous element, and it is measured on the clock of `mu-qnx` alone.

Two things in the cycle are there for a reason. The relay keeps a trip latched until the line has been dead for one measuring window (20 ms), so the breaker model recloses 40 ms after it opened; a shorter reclose lets the next fault find the trip still asserted and give no new message. And a lost sampled-value packet is filled in by `protd` (`--conceal`), because blocking the protection for a cycle on every loss costs trips on short faults; see [`../relay/protd/README.md`](../relay/protd/README.md).

## Stress and jitter

[`stress/`](stress) has two small programs for finding out where the rare millisecond delays come from:

- `jitter`: a spinning real-time thread that reports every gap in its own clock above a threshold. No network involved; whatever takes the CPU away (an interrupt, the kernel, the hypervisor) shows up.
- `cpuhog`: busy threads at a chosen priority on every CPU, and `hog_test.sh` runs the closed loop with and without them. The stack's own threads run at priority 21 by default, `protd` at 50: a hog in between (priority 30) starves the stack and not a single packet reaches `protd`. With the process-bus stack at 55 (`stand/qnx/pb-io-sock.conf`, installed by `./stand/stand.sh qnx-install`, read by `stand/qnx/start_script.sh` at boot) hogs at 30 and 45 on all four CPUs change nothing: 1140 of 1140 trips, worst case 1064 us. Numbers in [`../results/hog-test.txt`](../results/hog-test.txt).

The same closed loop runs against `relay-linux` (`TARGET=linux bench/stress/hog_test.sh NAME SECONDS HOG`; HOG is `0`, a priority, `other` or `flood[:threads]`, a UDP flood from `ws` onto the relay's station-bus address). QNX and Linux side by side, quiet and under load: [`../results/linux-vs-qnx.txt`](../results/linux-vs-qnx.txt).

`hog_test.sh` refuses to start if either QNX machine already runs `protd`, `mu_sim`, or `cpuhog`; complete the other run first.

## MMS settings and process recovery

`stress/mmsd_kill_test.sh NAME` uses the IEC 61850 client from `ws` to write a valid pickup over the QNX station bus, verifies that an out-of-range write is rejected, kills `mmsd` while a QNX fault series is active, and checks that SLM restarts the MMS process while `protd` remains the same live process. It collects the trip series and verifies every outcome. The script starts SLM with a temporary test configuration; it does not install boot-time SLM configuration. Results are recorded in [`../results/mmsd-kill-REPORT.md`](../results/mmsd-kill-REPORT.md).
