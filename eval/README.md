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

We will report the closed-loop feeder-model field day as **simulation evidence**. We will not label it a held-out real-fault evaluation. An external validation can be added only after suitable IDs and waveforms are acquired and `split.json` is committed before waveform inspection.

[PROTECT-90](https://zenodo.org/records/21109169) is a viable named alternative: 9,022 simulated fault episodes at 6.4 kHz with machine-readable fault labels, under CC BY 4.0. It is also simulation data, requires resampling for the 4 kHz relay, and the waveform archive is 12 GB. Its labels may be used for a future sealed split; no score is claimed here.
