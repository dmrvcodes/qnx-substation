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

[PROTECT-90](https://zenodo.org/records/21109169) is the named external alternative: 9,022 simulated fault episodes at 6.4 kHz with machine-readable fault labels, under CC BY 4.0. It is also simulation data, requires resampling for the 4 kHz relay, and the waveform archive is 12 GB. No held-out score is claimed yet.

## PROTECT-90 sealed split

Only `hv_double_line_90kv_labels.csv` was downloaded before the split; its MD5 matched the Zenodo record (`5f015330f77ed53b76bd5db26e83c48d`). [`protect90_manifest.py`](protect90_manifest.py) extracted `sample_id` and `sc_type`, without opening any waveforms. [`split.json`](split.json) fixes 2,704 tuning IDs and 6,318 holdout IDs, stratified by `sc_type`. Its SHA-256 is `29a4e55cce3acfacef6a38dcbd58e9506bfe4e0e09386dae6fb2152cd9cf54fb`. The waveform archive must only be accessed after this split is committed.
