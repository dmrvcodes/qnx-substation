#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Make the generated narration snappier: shorten long pauses inside a scene, speak about 6 % faster at the same pitch,
# add a little presence and compression. Usage: voice_polish.sh IN_DIR OUT_DIR [TEMPO]
set -euo pipefail
in=$1; out=$2; tempo=${3:-1.06}
mkdir -p "$out"
for n in problem build series port flood mmsd close; do
  ffmpeg -y -loglevel error -i "$in/$n.wav" -af \
    "highpass=f=70,silenceremove=stop_periods=-1:stop_duration=0.35:stop_threshold=-38dB:stop_silence=0.2,\
atempo=$tempo,equalizer=f=3200:t=q:w=1:g=2.5,acompressor=threshold=-22dB:ratio=3:attack=5:release=80:makeup=3" \
    -ar 44100 -ac 1 "$out/$n.wav"
  printf '%s: %s s\n' "$n" "$(ffprobe -v error -show_entries format=duration -of default=nw=1:nk=1 "$out/$n.wav" | cut -c1-5)"
done
