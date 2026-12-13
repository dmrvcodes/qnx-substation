# PROTECT-90 holdout partition replay

- Dataset: [PROTECT-90, Zenodo record 21109169](https://zenodo.org/records/21109169)
- Partition: holdout (6,318 episodes)
- Replay completed on 2026-12-13 (one day before the scheduled field-day block).
- Split SHA-256: `29a4e55cce3acfacef6a38dcbd58e9506bfe4e0e09386dae6fb2152cd9cf54fb`
- Archive MD5: `7cf176f169299b825ba6a6be102edca8`
- Settings and replay mode: `relay_config_default; AR and breaker failure disabled; breaker held closed`

This is an **open-loop replay of simulated 90 kV faults** through the 20 kV relay core, not a field recording or a QNX timing measurement. The held-out partition is evaluated once with the settings frozen before the replay. A `pre_event` trip occurs before the labeled fault onset; `late` means the first trip occurred after its labeled end.

| Outcome | Episodes | Share |
|---|---:|---:|
| detected | 3186 | 50.43% |
| pre_event | 0 | 0.00% |
| late | 824 | 13.04% |
| missed | 2308 | 36.53% |

| Fault type | Detected | Pre-event | Late | Missed |
|---|---:|---:|---:|---:|
| 0 | 318 | 0 | 808 | 466 |
| 1 | 322 | 0 | 0 | 1254 |
| 2 | 1290 | 0 | 8 | 298 |
| 3 | 1256 | 0 | 8 | 290 |

Detected trip latency, event onset to first trip: p50 3.290 ms, p99 13.258 ms, max 19.564 ms.

Input: three phase currents at `Bus_1_Line_01_02A`, linearly resampled from 6.4 to 4 kHz. No voltage, directionality, or breaker feedback was used. The dataset contains faults, so there is no false-trip rate for normal events. The source network and relay settings have different nominal voltages; this result measures cross-domain behavior, not protection compliance.
