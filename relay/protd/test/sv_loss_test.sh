#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Closed-loop test of protd with sampled values lost on the wire (Linux, loopback, no root needed):
# mu_sim sends through udp_loss.py, which drops packets, and counts the faults that got no trip.
#
#   relay/protd/test/sv_loss_test.sh BUILD_DIR     (the directory with relay/protd/protd and sim/mu_sim)
#
# Expected: with no loss every fault is tripped. With one packet lost now and then and --conceal 2 the
# result is the same; with --conceal 0 (block for one cycle on every loss) the faults whose short circuit
# is shorter than the block (15 ms here, the block is 20 ms) go without a trip.
set -euo pipefail

BUILD=${1:?usage: sv_loss_test.sh BUILD_DIR}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
TMP=$(mktemp -d)
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$TMP"' EXIT
FAULTS=${FAULTS:-600}

run() { # <name> <conceal> <loss period> <loss burst>; prints the number of faults without a trip
  python3 "$HERE/udp_loss.py" 10102 10112 "$3" "$4" 2>"$TMP/loss.txt" &
  local fwd=$!
  sleep 0.5
  "$BUILD/relay/protd/protd" --bind 127.0.0.1 --sv-port 10112 --pos-port 10103 --trip-to 127.0.0.1:10104 \
    --no-ar --priority 0 --conceal "$2" --duration 600 >"$TMP/protd.out" 2>"$TMP/protd.err" &
  local relay=$!
  sleep 1
  # reclose 40 ms: the relay keeps a trip latched until the line has been dead for one 20 ms window
  "$BUILD/sim/mu_sim" --bind 127.0.0.1 --relay 127.0.0.1:10102 --pos-port 10103 --trip-port 10104 \
    --faults "$FAULTS" --start-ms 1500 --fault-ms 15 --interval-ms 10 --open-ms 10 --reclose-ms 40 \
    --priority 0 --csv "$TMP/mu.csv" >"$TMP/mu.out" 2>/dev/null
  kill "$relay" 2>/dev/null || true
  wait "$relay" 2>/dev/null || true
  wait "$fwd" 2>/dev/null || true
  local missed
  missed=$(grep -c missed "$TMP/mu.csv" || true)
  printf '%-44s %s  missed %s of %s\n' "$1" "$(tr -d '\n' <"$TMP/loss.txt")" "$missed" "$FAULTS"
  echo "$missed" >"$TMP/last"
}

run "no loss" 2 0 0
[ "$(cat "$TMP/last")" = 0 ] || { echo "FAIL: faults went untripped without any loss"; exit 1; }
run "1 packet in 400 lost, --conceal 2" 2 400 1
[ "$(cat "$TMP/last")" = 0 ] || { echo "FAIL: a single lost sample must not stop a trip"; exit 1; }
run "1 packet in 400 lost, --conceal 0 (blocks)" 0 400 1
echo "PASS"
