# Field day: reduced-order 20 kV feeder model

Generated: 2026-12-14T18:29:04.031455+00:00
Base commit: `38d027b6da36f079541f85cd320b138fb3d806c1`
Platform: QNX OS 8.0 on `relay-qnx` (`c7g.xlarge`). Runner built on `ws` from the base commit after restoring the local QNX SDP license. Runner SHA-256 on `ws` and on `relay-qnx`: `fff19ad07a6e7febd6bbf6b41281530ac62989e71d6230ba546f6e2216a3b783`.
Model input SHA-256: `feeder.h` `6c981931c74a95bb3776cdadda012a2cb1f1f1537b5b16f2caad8771cd46a0d7`, `runner.c` `4ef755919774b9ecc8966aab4287b7a5c81f9979931c7b04011476a9029d91df`, `scenarios.yaml` `7de42edf0c73db44450c2f136e150261780103629d8a2318d65f0f291b3eae31`
Scenario file: `bench/field_day/scenarios.yaml`
Result: **27/27 PASS**

The feeder and breaker close the loop around the real `relay_core_step()` implementation. Waveforms are deterministic model outputs; this is not COMTRADE replay, hardware-in-the-loop, or a field validation. Fault current uses a 20 kV source and lumped line impedance. DC offset, CT saturation, motor start and transformer inrush are reduced-order approximations. Reported trip latency is the sample-index difference from the modeled event start at 4 kHz; it includes sample phase and relay confirmation/window behavior but excludes network, output transport and breaker travel. The target is 3 ms, so values above 3 ms are over target even when the scenario expectation passes. This model run does not prove the 3 ms requirement.

| Scenario | Result | Trips | Trip latency (ms) | BF | Harmonic restraint | SV blocked | AR close | Lockout | Breaker opened |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| load_nominal | PASS | 0 | — | 0 | 0 | 0 | 0 | 0 | False |
| load_high | PASS | 0 | — | 0 | 0 | 0 | 0 | 0 | False |
| load_harmonics_5_7 | PASS | 0 | — | 0 | 0 | 0 | 0 | 0 | False |
| motor_start_light | PASS | 0 | — | 0 | 0 | 0 | 0 | 0 | False |
| motor_start_heavy | PASS | 0 | — | 0 | 0 | 0 | 0 | 0 | False |
| transformer_inrush_light | PASS | 0 | — | 0 | 1 | 0 | 0 | 0 | False |
| transformer_inrush_heavy | PASS | 0 | — | 0 | 1 | 0 | 0 | 0 | False |
| three_phase_near | PASS | 1 | 3.25 | 0 | 0 | 0 | 0 | 0 | True |
| three_phase_far | PASS | 1 | 4.0 | 0 | 0 | 0 | 0 | 0 | True |
| phase_a_ground | PASS | 1 | 1.25 | 0 | 0 | 0 | 0 | 0 | True |
| phase_b_ground | PASS | 1 | 5.25 | 0 | 0 | 0 | 0 | 0 | True |
| phase_c_ground | PASS | 1 | 1.5 | 0 | 0 | 0 | 0 | 0 | True |
| phase_ab | PASS | 1 | 1.5 | 0 | 0 | 0 | 0 | 0 | True |
| phase_bc | PASS | 1 | 1.25 | 0 | 0 | 0 | 0 | 0 | True |
| phase_ac | PASS | 1 | 3.25 | 0 | 0 | 0 | 0 | 0 | True |
| resistive_ground | PASS | 1 | 1.5 | 0 | 0 | 0 | 0 | 0 | True |
| resistive_phase | PASS | 1 | 2.0 | 0 | 0 | 0 | 0 | 0 | True |
| high_resistance_ground_50ohm | PASS | 1 | 1983.0 | 0 | 0 | 0 | 0 | 0 | True |
| developing_ground_to_three_phase | PASS | 1 | 1.25 | 0 | 0 | 0 | 0 | 0 | True |
| ct_saturation | PASS | 1 | 5.5 | 0 | 1 | 0 | 0 | 0 | True |
| breaker_stuck | PASS | 1 | 3.25 | 1 | 0 | 0 | 0 | 0 | False |
| sv_bad_then_recovers | PASS | 1 | 41.5 | 0 | 0 | 1 | 0 | 0 | True |
| sv_bad_short_fault | PASS | 0 | — | 0 | 0 | 1 | 0 | 0 | False |
| self_clearing_ground_reclose | PASS | 1 | 1.25 | 0 | 0 | 0 | 1 | 0 | True |
| persistent_ground_lockout | PASS | 2 | 1.25 | 0 | 0 | 0 | 1 | 1 | True |
| persistent_phase_lockout | PASS | 2 | 1.5 | 0 | 0 | 0 | 1 | 1 | True |
| invalid_sv_no_fault | PASS | 0 | — | 0 | 0 | 1 | 0 | 0 | False |
