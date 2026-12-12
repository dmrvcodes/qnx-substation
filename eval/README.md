# Held-out waveform evaluation

The evaluation plan requires a 30% tuning / 70% held-out split **before** waveform inspection. Export an `id,label` CSV containing only record identifiers and event labels, then run:

```bash
python3 eval/split.py metadata.csv --out eval/split.json
git add eval/split.json
git commit -m "Seal held-out event IDs"
```

The command refuses to overwrite an existing split. Keep the emitted SHA-256 in the evaluation report. Freeze relay settings after tuning, then run the held-out IDs once.

The publicly indexed [ORNL GESL dataset](https://openenergyhub.ornl.gov/explore/assets/gesl/) currently exposes forced oscillations and ring-down, with phasor and frequency fields. Those records cannot validate short-circuit protection at a 4 kHz sample rate. Obtain suitable fault-current waveforms and their IDs from the [GESL waveform library](https://darknet-01.ornl.gov/user-guide.html) or use a different, clearly identified fault dataset. Do not report the public phasor dataset as a short-circuit test.
