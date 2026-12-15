# QNX Substation

A protection relay for IEC 61850 digital substations, built for QNX OS 8.0. A feeder relay has about 3 ms from the fault to the trip command on the substation network (IEC 61850-5, type 1A, performance class P2/P3). The design runs the relay's protection in its own process at a fixed priority on its own core, apart from the MMS server that SCADA talks to; the microkernel keeps the two apart, so a flood of SCADA requests, or a crash of the MMS server, should not touch the trip path. Measuring that on real QNX hardware is the point of the project.

Work in progress for the QNX Global Hackathon (category: Open-Source Contribution & Ports; the upstream project is [libiec61850](https://github.com/mz-automation/libiec61850)).

Demo video (2:33): https://youtu.be/R1by59DNb74

The [problem and test rationale](docs/why-this-matters.md) cites CIGRE sources and distinguishes the simulated operator persona from field evidence.

The [QNX versus Linux comparison](results/linux-vs-qnx.txt) records matched 30,020-fault runs and the station-bus flood experiment. A [standalone dashboard](dashboard/index.html) is generated from the collected CSVs with `python3 dashboard/build.py results/raw/hog-qnx-30k results/raw/hog-lin-30k`.
The [archived pre-fix long run](results/qnx-long-run-20261212.md) has 999,999 complete outcomes, four trips above 3 ms, and a 5.814 ms maximum; the supported post-fix QNX verification covers 30,000 faults. A later [one-hour QNX run](results/qnx-60min-verification.md) (68,400 faults, no misses, maximum 1.140 ms) did not reproduce millisecond sender pauses, which appeared only while a system tracer was attached; the cause of the 5.8 ms outliers is not established.
The [demo scenario and script](docs/demo-script.md) lists the planned scenes, narration, and the measurements to show.

## Status

| Part | State |
|---|---|
| Protection core (50/51, 50N/51N, harmonic restraint, 79, 50BF, sampled-value supervision) | done, unit-tested on a host; see [relay/core](relay/core/README.md) |
| AWS stand: QNX OS 8.0 on Graviton | `ws`, `relay-qnx` and `mu-qnx` deployed; station and process buses run through separate `io-sock` instances, see [stand](stand/README.md) |
| Port of libiec61850 to QNX 8.0, R-SV and R-GOOSE | builds and exchanges messages on QNX; four commits are published in the [fork branch](https://github.com/dmrvcodes/libiec61850/tree/qnx-8-port), see [port](port/README.md) |
| `protd` and `mu_sim` on separate QNX hosts | working over the process bus; 30,000 trips from 30,000 faults with no misses, with the collected latency and provenance limits in [the QNX verification report](results/qnx-30k-verification.md) |
| Field-day model | Expanded 27/27 scenarios pass on Mac, QNX ARM64 and Linux ARM64; see [QNX](results/field-day/REPORT-qnx-27.md), [Linux](results/field-day/REPORT-linux-27.md), and [method](bench/field_day/README.md) |
| Accelerated 24-hour profile | QNX and Linux processed 345.6 million samples each; 10/10 scheduled faults tripped on both, with no false trip edges or breaker failures; see [report and event data](results/field-day/DAY-REPORT.md) |
| PROTECT-90 tuning partition | Tuning replay (2,704) and one-time holdout replay (6,318) completed; see [tuning report](results/protect90-tuning-REPORT.md), [holdout report](results/protect90-holdout-REPORT.md), and [evaluation protocol](eval/README.md) |
| QNX MMS setting path | Valid and invalid writes were checked; SLM restarted `mmsd` after `SIGKILL`, `protd` retained its PID, and all 1,140 faults tripped; see [MMS/SLM report](results/mmsd-kill-REPORT.md) |
| Real fault recordings | not available; PROTECT-90 is simulated 90 kV data, not field data; see [holdout report](results/protect90-holdout-REPORT.md) |

## Layout

```
relay/core/   protection logic, portable C11, tests (CMake / CTest)
relay/protd/  protection service and sampled-value loss regression
relay/mmsd/   QNX MMS setting server, MsgSend client, and limitations
sim/          merging-unit and breaker simulator
port/         QNX build and patches for libiec61850
bench/        long runs, analysis and stress probes
bench/field_day/  deterministic model scenarios and report generator
eval/         deterministic split for held-out waveform evaluation
stand/        AWS test stand: create, schedule, measure, delete
aws.sh        runs the AWS CLI with this project's credentials only
```

## Build and test on a host

Needs a C11 compiler and CMake 3.16 or newer.

```bash
cmake -S . -B build -DRELAY_WERROR=ON
cmake --build build
ctest --test-dir build --output-on-failure
./build/relay/core/bench_step          # cost of one relay step on this machine
```

With AddressSanitizer and UBSan: add `-DRELAY_SANITIZE=ON` (GCC or Clang). Continuous integration builds with GCC and Clang, Debug and Release, with sanitizers, and lints the shell scripts.

## AWS isolation

The project uses its own AWS CLI config, credentials, and expected account ID under `.aws/`. The local profile is named `qnx-substation` and targets `us-east-1`. Run AWS commands only through `./aws.sh`; it pins the config and credentials paths to this directory and refuses to run unless STS matches `.aws/account-id`. The stand scripts in `stand/` go through it for every call.

Credentials and account identifiers are intentionally not stored in Git. Configure `.aws/credentials` or SSO in `.aws/config`, then put the expected 12-digit account ID in `.aws/account-id`. Do not use a global profile for project commands.

```bash
./aws.sh sts get-caller-identity
./stand/stand.sh preflight
```

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). The relay links libiec61850, which is GPL-3.0.
