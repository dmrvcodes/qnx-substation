# Model field day

The [27 scenarios](scenarios.yaml) run a deterministic, closed-loop feeder and breaker model against the same `relay_core_step()` implementation used by `protd`. The model has a 20 kV three-phase source, lumped source/line impedance with configurable X/R and fault resistance, damped fault DC offset, motor starting current, transformer inrush with a second harmonic, fifth- and seventh-harmonic load, soft-knee CT saturation, a developing fault, and delayed breaker opening. It is a reduced-order test model, not a transient network solver or a hardware-in-the-loop system. Breaker opening is delay based; current-zero interruption is not modeled.

Build and run on a host with CMake:

```bash
cmake -S . -B build -DRELAY_WERROR=ON
cmake --build build --target field_day_runner
python3 bench/field_day/run.py
```

The scenario document is JSON syntax, which is valid YAML 1.2; the runner uses Python's standard library and needs no YAML package. It checks trip, breaker failure, harmonic restraint, SV blocking, breaker position, and per-scenario trip latency. The report is written to [`results/field-day/REPORT.md`](../../results/field-day/REPORT.md).

The existing [`mu_sim`](../../sim/mu_sim.c) remains the QNX network-loop simulator for the latency benchmarks. This field-day model runs locally around the protection core; its results do not include R-SV/R-GOOSE transport or AWS timing. It does not inject a lost GOOSE trip, reordered or duplicate SV packets, or a live settings-group change. No COMTRADE waveform export is implemented. The 50-ohm ground-fault scenario uses zero pre-fault load because the reduced-order model replaces the faulted phase's load current with fault current; its result does not establish pickup for a loaded feeder or the 100–200 ohm range.

For the accelerated continuous field day, build `field_day_day_runner` and run it with a new CSV path. It processes 345,600,000 samples (24 simulated hours at 4 kHz) and paces them at 12x wall time, targeting two hours. The fixed profile includes ten transient faults, five motor starts, five transformer inrush events, and four high-load windows. It uses the same reduced-order feeder and production relay core. Progress is printed every ten simulated minutes; the CSV records scheduled disturbances and relay trip edges. The runner refuses to overwrite its event log.

After copying the QNX and Linux event CSVs and JSON summaries into `results/field-day/`, generate the comparative report with `day_report.py`. It validates the event mix, sample count, missed-fault count, false trips, and breaker-failure count for both platforms. The report explicitly distinguishes model behavior from network latency and field validation.

The completed 2026-12-13 run is recorded in [`results/field-day/DAY-REPORT.md`](../../results/field-day/DAY-REPORT.md), with the matching event CSVs and JSON summaries alongside it.

```bash
RUNNER_SHA=$(shasum -a 256 bench/field_day/day_runner.c | awk '{print $1}')
python3 bench/field_day/day_report.py \
  --run-date 2026-12-13 \
  --source-sha256 "$RUNNER_SHA" \
  --qnx-events results/field-day/day-run-qnx.csv \
  --qnx-summary results/field-day/day-run-qnx.json \
  --linux-events results/field-day/day-run-linux.csv \
  --linux-summary results/field-day/day-run-linux.json \
  --output results/field-day/DAY-REPORT.md
```
