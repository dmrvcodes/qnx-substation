# QNX one-hour closed-loop run and the 5.8 ms investigation

Run date: 2026-12-15. `mu_sim` on `mu-qnx` (c8g.large, FIFO 50 on CPU 1), `protd` on `relay-qnx` (c7g.xlarge, FIFO 50 on CPU 2), process bus on the second `io-sock` instance at priority 55. Started with `bench/stress/hog_test.sh clean-60min-20261215 3600 0` (no hogs, no flood, no tracing). Fault inception to first trip message is measured on `mu_sim`'s monotonic clock and includes the 1 ms detection window.

## Result

| Metric | Result |
|---|---:|
| Faults injected / trips measured / missed | 68,400 / 68,400 / 0 |
| Fault-to-trip p50 / p99 | 1,044 / 1,051 µs |
| Fault-to-trip p99.9 / p99.99 | 1,057 / 1,098 µs |
| Fault-to-trip p99.9999 / maximum | 1,140 / 1,140 µs |
| Samples sent / late sender samples | 14,106,254 / 2 (maximum 471 µs) |
| `protd` packet pickup to trip send, p99.99 / maximum | 119 / 144 µs |
| `protd` packet pickup to end of protection step, maximum per trip | 99 µs |
| `protd` waits over 1 ms for a sample | 31 (maximum 1,393 µs) |
| `protd` samples over 200 µs from pickup to done | 15 (maximum 1,126 µs), none on a trip path |

There are no sender stalls of several milliseconds in the hour. The maximum is below the 3 ms total-trip target by a factor of about 2.6.

## What the earlier 5.8 ms outliers were not

The archived pre-fix million-fault run ([qnx-long-run-20261212.md](qnx-long-run-20261212.md)) had four trips above 3 ms (maximum 5.814 ms). A diagnostic run on 2026-12-15 reproduced millisecond pauses, and the checks below narrow the location:

- With `tracelogger` running on `mu-qnx` and `jitter` probes running, `mu_sim` stopped sending for 4–9 ms about every 60 s (the same sample offset every 240,007 samples). `protd` saw the same missing sample as a wait. One such pause coincided with a fault and gave a 6.85 ms trip; `protd` itself needed at most 251 µs from pickup to trip send, and the `GoosePublisher_publish()` call at most 244 µs. The relay and the GOOSE publication are not where the time goes.
- The kernel trace of that run shows `mu_sim` waiting for a reply (`THREPLY`) while system threads (the `random` server, `io-sock` and the process manager's pool thread) ran on its CPU for 3–28 ms. The trace does not show why those threads were busy.
- Without `tracelogger` and `jitter`, five-minute runs of the same binaries gave 0 late samples, and the one-hour run above gave 2. The pauses did not recur by themselves in 68,400 faults.
- Hypothesis tested and rejected: that re-seeding libiec61850's random generator for every message stalls the sender. A probe (`bench/stress/rngprobe.c`) that read `/dev/urandom` 4,000 times a second with and without keeping the descriptor open had a worst call of 81 µs in 300 s each. A build with a single process-wide generator gave 0 late samples in five minutes, as did the unmodified binaries, so it explains nothing. It was not kept.
- A run with `jitter` spinners at FIFO 40 on both machines starved the network stack and was discarded; real-time spinners above the stack priority (21 on `mu-qnx`) are not a valid test condition on that host.

## Limits

One hour on one AWS pair is not a proof that the pauses are gone: the 5.8 ms outliers of the million-fault run were never reproduced, and their cause is not established. The most that this run supports is that, in the configuration used for the verification runs and with no diagnostics attached, no trip exceeded 1.14 ms in 68,400 faults. Attaching a system tracer to the sender host can cause multi-millisecond sender pauses; a protection relay deployment would not run one.

`protd` in this run includes two uncommitted timestamp reads around `GoosePublisher_publish()` (the build on `relay-qnx` of 2026-12-15 07:53); `mu_sim` is the committed source built on 2026-12-14. The CSVs are in the ignored directory `results/raw/hog-clean-60min-20261215/`.
