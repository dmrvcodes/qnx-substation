# Accelerated 24-hour feeder profile

- Run date: 2026-12-13
- Source SHA-256 (`bench/field_day/day_runner.c`): `f53e54598ae9ae7b43f896aff0b2a29c81cb87900e38f46a2624aba8396a6563`
- Pace target: 12x, or 2.0 wall hours for 24 simulated hours
- Instances: QNX 8.0 on `relay-qnx` and Ubuntu 24.04 on `relay-linux`, both `c7g.xlarge`
- Sample rate and count: 4 kHz; 345,600,000 samples per platform
- Scheduled disturbance mix: 24 events per platform (fault: 10, motor_start: 5, transformer_inrush: 5, high_load: 4)

| Platform | Result | Simulated time | Samples | Faults tripped | False trip edges | Breaker failure | Autoreclose edges | Wall time (min) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| QNX | PASS | 24/24 | 345600000 | 10/10 | 0 | 0 | 10 | 120.0 |
| Linux | PASS | 24/24 | 345600000 | 10/10 | 0 | 0 | 10 | 120.0 |

Event mix on Linux: fault: 10, motor_start: 5, transformer_inrush: 5, high_load: 4.

## Interpretation

This is a paced, reduced-order feeder-model run on AWS instances, using the same `relay_core_step()` code. It is not a hardware-in-the-loop test, COMTRADE replay, field-recording evaluation, or network latency measurement. The CSV records scheduled event starts and relay trip edges at simulated-second resolution. Fault-to-trip microsecond latency is measured in the separate closed-loop `mu_sim` runs. No ordinary operational telemetry or false-alarm population is represented here.

The run passes only if both platforms process all 345,600,000 samples, see the full 24-event schedule, trip for all scheduled faults, record no trip outside a scheduled fault, and report zero breaker-failure events.

## Reproduction and provenance

The runner is [`bench/field_day/day_runner.c`](../../bench/field_day/day_runner.c). The event and summary files are stored alongside this report:

- QNX event CSV SHA-256: `f53c325af27422768245b6a8b586fba6b9d22fbdffbf61056dbe12d01d8c394c`
- QNX summary JSON SHA-256: `f8390f944054fc162f6bf3cd49f0102876458417f60f6d7d06bc89de8bce4f0c`
- Linux event CSV SHA-256: `f53c325af27422768245b6a8b586fba6b9d22fbdffbf61056dbe12d01d8c394c`
- Linux summary JSON SHA-256: `382996ba3525ef577956a6c5b23f645896dec68dca50c79278dac1a03049b0bc`

The JSON `duration_s` value is measured with the platform's monotonic clock. For comparison, the pacing target is 7200 seconds on each platform.
