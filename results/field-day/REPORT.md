# Field day: reduced-order 20 kV feeder model

Generated: 2026-12-12T17:38:30.237661+00:00
Commit: `38c103353cdeb12460757a0a9fef8f09aa2f0a5d`
Scenario file: `bench/field_day/scenarios.yaml`
Result: **20/20 PASS**

The feeder and breaker close the loop around the real `relay_core_step()` implementation. Waveforms are deterministic model outputs; this is not COMTRADE replay, hardware-in-the-loop, or a field validation. Fault current uses a 20 kV source and lumped line impedance. DC offset, CT saturation, motor start and transformer inrush are reduced-order approximations.

| Scenario | Result | Trips | Trip latency (ms) | BF | Harmonic restraint | SV blocked | Breaker opened |
|---|---|---:|---:|---:|---:|---:|---|
| load_nominal | PASS | 0 | — | 0 | 0 | 0 | False |
| load_high | PASS | 0 | — | 0 | 0 | 0 | False |
| motor_start_light | PASS | 0 | — | 0 | 0 | 0 | False |
| motor_start_heavy | PASS | 0 | — | 0 | 0 | 0 | False |
| transformer_inrush_light | PASS | 0 | — | 0 | 1 | 0 | False |
| transformer_inrush_heavy | PASS | 0 | — | 0 | 1 | 0 | False |
| three_phase_near | PASS | 1 | 3.25 | 0 | 0 | 0 | True |
| three_phase_far | PASS | 1 | 4.0 | 0 | 0 | 0 | True |
| phase_a_ground | PASS | 1 | 1.25 | 0 | 0 | 0 | True |
| phase_b_ground | PASS | 1 | 5.25 | 0 | 0 | 0 | True |
| phase_c_ground | PASS | 1 | 1.5 | 0 | 0 | 0 | True |
| phase_ab | PASS | 1 | 1.5 | 0 | 0 | 0 | True |
| phase_bc | PASS | 1 | 1.25 | 0 | 0 | 0 | True |
| phase_ac | PASS | 1 | 3.25 | 0 | 0 | 0 | True |
| resistive_ground | PASS | 1 | 1.5 | 0 | 0 | 0 | True |
| resistive_phase | PASS | 1 | 2.0 | 0 | 0 | 0 | True |
| ct_saturation | PASS | 1 | 5.5 | 0 | 1 | 0 | True |
| breaker_stuck | PASS | 1 | 3.25 | 1 | 0 | 0 | False |
| sv_bad_then_recovers | PASS | 1 | 41.5 | 0 | 0 | 1 | True |
| sv_bad_short_fault | PASS | 0 | — | 0 | 0 | 1 | False |
