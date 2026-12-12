# protd

The protection process: sampled values in, trip out, on QNX or Linux from the same source.

```
mu / feeder  --R-SV, 4000/s (AES-128-GCM)-->  protd  --R-GOOSE trip-->  breaker
             <------------------------------- R-GOOSE breaker position ------
```

- **In:** R-SV with the four currents of a 9-2LE set (INT32, milliamperes, and a quality). A jump in `smpCnt` is a loss on the wire: up to `--conceal N` (default 2) lost samples are filled in on the straight line between their neighbours and the protection carries on; a longer loss is reported to the core, which blocks until one full cycle of good samples has come back. A sample from the past is dropped. Without the filling-in every lost packet blocked the protection for 20 ms, so a short circuit that started in that time was not tripped until it had lasted a cycle ([`test/sv_loss_test.sh`](test/sv_loss_test.sh) shows it: one packet in 400 lost, 35 of 600 short circuits of 15 ms went untripped with `--conceal 0`, none with `--conceal 2`). The layout of all three messages is in [`wire.h`](wire.h).
- **Core:** [`relay/core`](../core), one `relay_core_step()` per sample.
- **Out:** a trip, breaker failure, close command or lockout is one R-GOOSE message with a new state number, sent from the same thread that decided it, then repeated after 2 ms, 4 ms, 8 ms and so on up to the 1 s heartbeat, so a lost first message costs milliseconds and not a cycle. The cause bits and a trip counter ride in the same data set.
- **Threads:** one real-time thread (`SCHED_FIFO`, optionally pinned to a CPU) receives, decrypts, protects and sends: no queue, no lock, no allocation on the sample path. The main thread only prints statistics and writes the event log; it does not touch protection state. The platform differences (scheduling, the cheap clock `ClockCycles()` on QNX) are in [`../platform`](../platform).
- **Network stack:** `protd` uses plain sockets, so the stack is chosen from outside: on the stand `SOCK=/pb protd ...` runs it on the process bus `io-sock`, without `SOCK` on the station bus.

## Build and run

On `ws`, after [`port/build.sh`](../../port/build.sh):

```bash
./relay/build.sh all        # native Linux (with the core tests) and QNX aarch64
```

```bash
protd --bind ADDR --trip-to HOST:PORT [--no-ar] [--conceal N] [--priority 50] [--cpu N] [--csv FILE [--csv-trips-only]] [--hist FILE] [--duration S]
mu_sim --bind ADDR --relay HOST[:PORT] [--faults N] [--interval-ms N] [--priority 50] [--cpu N] [--csv FILE]
```

`mu_sim` ([`../../sim`](../../sim)) is a first simulator: measuring unit, feeder and breaker in one process, a plain sine wave, short circuits every `--interval-ms`; it measures on its own clock from the first sample with the fault to the first trip message. It spins on the sample clock for the last 0.4 ms of each period (a stock QNX timer ticks at 1 ms), so it uses one CPU: run it at a real-time priority on a CPU of its own (`--priority`, `--cpu`). Result rows go to a ring and a second thread writes the file: a write inside the sample loop used to add 300 µs to the measured latency every 10 s, and a few milliseconds now and then. A fault that got no trip message is a row with `missed`. The relay keeps a trip latched until the line has been dead for one measuring window (20 ms), so `--reclose-ms` must be well above that, or the next fault finds the trip still asserted and gives no new message.

The demo key of the libiec61850 examples is used unless `--key-file` gives another one; `protd` warns.

## Measured (2026-12-10, c7g.xlarge Graviton3 for QNX, ws m7i.xlarge for Linux)

A first run, to see that the loop works (in the third row a seventh fault came after `protd` had been stopped by its `--duration`, which is why `mu_sim` counted it as missed); the numbers that go in the report come from the nightly run.

| Setup | Faults | Trips | Lost / late samples | Fault to first trip message |
|---|---|---|---|---|
| `mu_sim` and `protd` both on `relay-qnx`, process bus stack (`SOCK=/pb`), `protd` pinned to CPU 2 | 6 | 6 | 0 / 0 | 1081 to 1117 µs |
| `mu_sim` on Linux `ws`, `protd` on `relay-qnx`, station bus | 5 | 5 | 0 / 0 | 1267 to 1275 µs |
| `mu_sim` on `mu-qnx`, `protd` on `relay-qnx`, **process bus between two QNX machines** (`SOCK=/pb` on both) | 6 | 6 | 0 / 0 | 1066 to 1082 µs |

The fixed 1 ms (4 samples) is the detection window of the instantaneous element, so the rest is the chain: sample encrypted and sent, network, receive and decrypt, protection step, trip encrypted and sent, network, receive. Inside `protd` on QNX the per-sample time from picking up the packet to the end of the step is p50 11 µs, p99 21 µs, p99.99 95 µs, max 107 µs over 44 000 samples; the time to the trip message having left is 70 to 160 µs (encryption and `sendto` dominate). The core itself costs 48 to 240 ns per sample on this machine (`bench_step`).

## Event log

`--csv FILE` writes one row for every sample that did something: a trip or other event of the core, a sample filled in after a loss, a wait of more than 1 ms for a sample (the period is 250 µs) and a sample that took more than 200 µs from pick-up to done. With `--csv-trips-only` the ordinary core events are left out and only those rows remain that are trips or one of the three irregularities, which is what a long run needs. `gap_before_us` is the time since the previous sample was picked up. `--hist FILE` is the histogram of the per-sample time, 1 µs buckets up to 16 384 µs.

## Not done yet

- Settings other than the defaults and `--no-ar` (from a file, and over MMS from SCADA).
- The Linux comparison on the same hardware, and a new long run with the fixes (the first 1M run, 2026-12-11, was made before them; see `results/`).
- The cause of the rare stalls of 2.5 to 5.8 ms (5 in the first million faults, 126 million samples): they happen between picking a packet up and finishing it, not in the protection step. The log now names the sample and the wait before it.
- The breaker as its own process (`mu_sim` still has it built in).
- Supervision of the stream's absence (a stopped stream freezes the core's timers, as documented there).
- `mu_sim` is one process; the feeder model will be split from the measuring unit and the breaker.
