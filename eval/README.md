# Held-out waveform evaluation

The evaluation plan requires a 30% tuning / 70% held-out split **before** waveform inspection. Export an `id,label` CSV containing only record identifiers and event labels, then run:

```bash
python3 eval/split.py metadata.csv --out eval/split.json
git add eval/split.json
git commit -m "Seal held-out event IDs"
```

The command refuses to overwrite an existing split. Keep the emitted SHA-256 in the evaluation report. Freeze relay settings after tuning, then run the held-out IDs once.

## Dataset decision for the hackathon

The publicly indexed [ORNL GESL dataset](https://openenergyhub.ornl.gov/explore/assets/gesl/) currently exposes forced oscillations and ring-down, with phasor and frequency fields. Those records cannot validate short-circuit protection at a 4 kHz sample rate. The [GESL waveform library](https://darknet-01.ornl.gov/user-guide.html) requires registration and has not yielded a confirmed fault-current manifest for this project.

The closed-loop feeder-model field day is **simulation evidence**. It is not a held-out real-fault evaluation.

[PROTECT-90](https://zenodo.org/records/21109169) is the named external alternative: 9,022 simulated fault episodes at 6.4 kHz with machine-readable fault labels, under CC BY 4.0. It is also simulation data, requires resampling for the 4 kHz relay, and the waveform archive is 12 GB. The one-time held-out replay is complete; see [`results/protect90-holdout-REPORT.md`](../results/protect90-holdout-REPORT.md).

## PROTECT-90 sealed split

Only `hv_double_line_90kv_labels.csv` was downloaded before the split; its MD5 matched the Zenodo record (`5f015330f77ed53b76bd5db26e83c48d`). [`protect90_manifest.py`](protect90_manifest.py) extracted `sample_id` and `sc_type`, without opening any waveforms. [`split.json`](split.json) fixes 2,704 tuning IDs and 6,318 holdout IDs, stratified by `sc_type`. Its SHA-256 is `29a4e55cce3acfacef6a38dcbd58e9506bfe4e0e09386dae6fb2152cd9cf54fb`. The waveform archive must only be accessed after this split is committed.

## Predeclared replay protocol

The observed circuit is `Bus_1_Line_01_02A`, using its three phase-current columns. Each 6.4 kHz episode is linearly resampled to 4 kHz and fed to the production protection core with `relay_config_default()`. Auto-reclose and breaker-failure are disabled because the replay is open loop; the breaker position stays closed. No settings are selected from held-out results. The first trip is compared to the metadata event onset and end; counts are reported for `detected`, `pre_event`, `late`, and `missed`. The dataset contains fault simulations, so this protocol cannot estimate a false-trip rate on normal events. The 90 kV network is outside the 20 kV design point of the default settings; report that domain mismatch with the result.

## Tuning partition result

The complete tuning split was replayed after the local ZIP matched Zenodo's MD5. With `relay_config_default()` and open-loop replay mode, 1,385 of 2,704 simulated faults were detected, 335 were late, and 984 were missed. No pre-event trips occurred. See [`results/protect90-tuning-REPORT.md`](../results/protect90-tuning-REPORT.md) and the per-episode [`results/protect90-tuning.json`](../results/protect90-tuning.json).

The settings remain at the 20 kV feeder-model defaults. PROTECT-90 is a simulated 90 kV network, and it contains only fault episodes, so it cannot measure false-trip selectivity. Recalibrating the 20 kV relay to this out-of-domain fault-only set would optimize a different protection problem. The report is therefore a tuning-partition diagnostic, not a success score. The exact settings are recorded in [`settings-frozen.md`](settings-frozen.md); the 70% holdout was replayed once on 2026-12-13 after the freeze; see the held-out report.

The ZIP contains pandas pickle files, so run [`run_protect90.py`](run_protect90.py) in an OS sandbox with no network access when using a local archive. The script restricts globals loaded by pickle to pandas/numpy and selected builtins, and verifies the ZIP against Zenodo's MD5 before replay. Requirements are pinned in [`requirements.txt`](requirements.txt). Build `replay_core` with CMake, or compile it with the core sources. The holdout runner refuses partial runs and refuses to overwrite a result file.
