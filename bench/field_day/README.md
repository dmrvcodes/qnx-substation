# Model field day

The [23 committed scenarios](scenarios.yaml) run a deterministic, closed-loop feeder and breaker model against the same `relay_core_step()` implementation used by `protd`. The model has a 20 kV three-phase source, lumped source/line impedance with configurable X/R and fault resistance, damped fault DC offset, motor starting current, transformer inrush with a second harmonic, soft-knee CT saturation, and delayed breaker opening. It is a reduced-order test model, not a transient network solver or a hardware-in-the-loop system.

Build and run on a host with CMake:

```bash
cmake -S . -B build -DRELAY_WERROR=ON
cmake --build build --target field_day_runner
python3 bench/field_day/run.py
```

The scenario document is JSON syntax, which is valid YAML 1.2; the runner uses Python's standard library and needs no YAML package. It checks trip, breaker failure, harmonic restraint, SV blocking, breaker position, and per-scenario trip latency. The report is written to [`results/field-day/REPORT.md`](../../results/field-day/REPORT.md).

The existing [`mu_sim`](../../sim/mu_sim.c) remains the QNX network-loop simulator for the latency benchmarks. This field-day model runs locally around the protection core; its results do not include R-SV/R-GOOSE transport or AWS timing. No COMTRADE waveform export or external held-out waveform replay is implemented yet.
