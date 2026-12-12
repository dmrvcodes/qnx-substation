# Field day: reduced-order 20 kV feeder model

Generated: 2026-12-12T18:36:08.689673+00:00
Commit: `74e19229c2df22d27f2687551268277f7348bc5c`
Scenario file: `bench/field_day/scenarios.yaml`
Result: **23/23 PASS**

The feeder and breaker close the loop around the real `relay_core_step()` implementation. Waveforms are deterministic model outputs; this is not COMTRADE replay, hardware-in-the-loop, or a field validation. Fault current uses a 20 kV source and lumped line impedance. DC offset, CT saturation, motor start and transformer inrush are reduced-order approximations. Reported trip latency is the sample-index difference from the modeled event start at 4 kHz; it includes sample phase and relay confirmation/window behavior but excludes network, output transport and breaker travel. The target is 3 ms, so values above 3 ms are over target even when the scenario expectation passes. This model run does not prove the 3 ms requirement.

| Scenario | Result | Trips | Trip latency (ms) | BF | Harmonic restraint | SV blocked | AR close | Lockout | Breaker opened |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| load_nominal | PASS | 0 | — | 0 | 0 | 0 | 0 | 0 | False |
| load_high | PASS | 0 | — | 0 | 0 | 0 | 0 | 0 | False |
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
| ct_saturation | PASS | 1 | 5.5 | 0 | 1 | 0 | 0 | 0 | True |
| breaker_stuck | PASS | 1 | 3.25 | 1 | 0 | 0 | 0 | 0 | False |
| sv_bad_then_recovers | PASS | 1 | 41.5 | 0 | 0 | 1 | 0 | 0 | True |
| sv_bad_short_fault | PASS | 0 | — | 0 | 0 | 1 | 0 | 0 | False |
| self_clearing_ground_reclose | PASS | 1 | 1.25 | 0 | 0 | 0 | 1 | 0 | True |
| persistent_ground_lockout | PASS | 2 | 1.25 | 0 | 0 | 0 | 1 | 1 | True |
| invalid_sv_no_fault | PASS | 0 | — | 0 | 0 | 1 | 0 | 0 | False |
