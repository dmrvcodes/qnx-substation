# Frozen settings for the PROTECT-90 replay

The full tuning partition was evaluated on 2026-12-13 after the waveform archive matched the Zenodo MD5. The relay settings remain those used for the project's 20 kV feeder model. They were not lowered to improve scores on PROTECT-90's 90 kV fault-only simulations: those data cannot test false-trip selectivity, and changing the settings for the different nominal voltage would change the protection problem.

| Setting | Frozen value |
|---|---:|
| Nominal frequency | 50 Hz |
| Residual current | Calculated from three phase currents |
| Instantaneous phase pickup / confirmation | 4,000 A / 4 samples |
| Instantaneous earth pickup / confirmation | 800 A / 4 samples |
| Timed phase pickup / curve / TMS | 480 A / IEC SI / 0.2 |
| Timed earth pickup / curve / TMS | 80 A / IEC SI / 0.3 |
| Second-harmonic restraint | 0.15 ratio; 40 A minimum fundamental |
| Sampled-value recovery window | 80 good samples |
| Replay-only changes | Auto-reclose and breaker-failure disabled; breaker held closed |

For the one held-out replay, use `relay_config_default()` from [`relay_config.c`](../relay/core/src/relay_config.c) and the open-loop behavior in [`replay_core.c`](replay_core.c). Do not tune against holdout output. The frozen configuration source SHA-256 is `b57b3cca1f3fc20e204da2f8fda30e62d25ea1bc16d1d58f37da7e5c0056da5e`; the ID split SHA-256 is `29a4e55cce3acfacef6a38dcbd58e9506bfe4e0e09386dae6fb2152cd9cf54fb`.

The annotated Git tag `settings-frozen` identifies the commit used for the holdout run. The holdout remains sealed until the scheduled single replay on 2026-12-14.
