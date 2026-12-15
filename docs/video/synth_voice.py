#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Speak the seven narration sections in the voice of a short reference recording (zero-shot voice cloning with the
open-source Chatterbox model), one WAV per scene for `render_demo.py --audio-dir`.

    python3 synth_voice.py REFERENCE.mp3 NARRATION.txt OUT_DIR [--device mps|cpu]

NARRATION.txt is the file the renderer writes next to the video (seven paragraphs). Use a voice you have the right to
use; the reference here is the author's own sample.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

import torch
import torchaudio

NAMES = ["problem", "build", "series", "port", "flood", "mmsd", "close"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("reference")
    ap.add_argument("narration")
    ap.add_argument("out")
    ap.add_argument("--device", default="mps" if torch.backends.mps.is_available() else "cpu")
    ap.add_argument("--exaggeration", type=float, default=0.65)
    ap.add_argument("--cfg", type=float, default=0.3)
    ap.add_argument("--only")
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    ref = out / "reference.wav"
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", a.reference, "-ar", "24000", "-ac", "1", str(ref)],
                   check=True)
    paras = [p.strip() for p in Path(a.narration).read_text().strip().split("\n\n")]
    if len(paras) != len(NAMES):
        sys.exit(f"expected {len(NAMES)} paragraphs, found {len(paras)}")
    from chatterbox.tts import ChatterboxTTS

    model = ChatterboxTTS.from_pretrained(device=a.device)
    for name, text in zip(NAMES, paras):
        if a.only and name not in a.only.split(","):
            continue
        if (out / f"{name}.wav").exists() and not a.force:
            print(f"{name}: kept the existing file (use --force to redo)", flush=True)
            continue
        pieces = []
        for sent in re.split(r"(?<=[.!?])\s+", text):
            wav = model.generate(sent, audio_prompt_path=str(ref), exaggeration=a.exaggeration, cfg_weight=a.cfg)
            pieces.append(wav.cpu())
            pieces.append(torch.zeros(1, int(model.sr * 0.15)))  # short pause between sentences
        audio = torch.cat(pieces[:-1], dim=1)
        torchaudio.save(str(out / f"{name}.wav"), audio, model.sr)
        print(f"{name}: {audio.shape[1] / model.sr:.1f} s", flush=True)


if __name__ == "__main__":
    main()
