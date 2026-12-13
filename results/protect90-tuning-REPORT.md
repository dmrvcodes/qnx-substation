# PROTECT-90 tuning partition replay

Dataset: PROTECT-90 Zenodo 21109169  
Partition: tuning (2704 episodes)  
Split SHA-256: `29a4e55cce3acfacef6a38dcbd58e9506bfe4e0e09386dae6fb2152cd9cf54fb`  
Archive MD5: `7cf176f169299b825ba6a6be102edca8`  
Settings and replay mode: `relay_config_default; AR and breaker failure disabled; breaker held closed`  

This is an **open-loop replay of simulated 90 kV faults** through the 20 kV relay core, not a field recording or a QNX timing measurement. This tuning partition may be used to assess candidate settings; it is not an independent score. A `pre_event` trip occurs before the labeled fault onset; `late` means the first trip occurred after its labeled end.

| Outcome | Episodes | Share |
|---|---:|---:|
| detected | 1385 | 51.22% |
| pre_event | 0 | 0.00% |
| late | 335 | 12.39% |
| missed | 984 | 36.39% |

| Fault type | Detected | Pre-event | Late | Missed |
|---|---:|---:|---:|---:|
| 0 | 152 | 0 | 330 | 199 |
| 1 | 134 | 0 | 1 | 540 |
| 2 | 555 | 0 | 2 | 126 |
| 3 | 544 | 0 | 2 | 119 |

Detected trip latency, event onset to first trip: p50 3.145 ms, p99 12.378 ms, max 20.879 ms.

Input: three phase currents at `Bus_1_Line_01_02A`, linearly resampled from 6.4 to 4 kHz. No voltage, directionality, or breaker feedback was used. The dataset contains faults, so there is no false-trip rate for normal events. The source network and relay settings have different nominal voltages; this result measures cross-domain behavior, not protection compliance.
