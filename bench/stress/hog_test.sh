#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# What does a loaded relay-qnx do to the trip? A run of mu_sim (on mu-qnx) against protd (on relay-qnx),
# with busy threads (cpuhog) at a given priority on every CPU of relay-qnx.
#
#   bench/stress/hog_test.sh NAME SECONDS HOG_PRIORITY    HOG_PRIORITY 0: no hogs (the baseline)
#
# Needs the programs of ./bench/nightly.sh deploy on both machines (protd, mu_sim in /var/nightly) and the
# QNX build on ws (./relay/build.sh qnx). Results: results/raw/hog-NAME/ and the summary on the screen.
# Compare a run with HOG_PRIORITY 30 (above the stack's threads at 21, below protd at 50) before and after
# raising the stack's priority (qnx.priority in /var/pb-io-sock.conf, see stand/qnx/start_script.sh).
set -euo pipefail

NAME=${1:?usage: hog_test.sh NAME SECONDS HOG_PRIORITY}
SECONDS_RUN=${2:?}
HOG=${3:?}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(dirname "$(dirname "$HERE")")
SSH_CONFIG=$ROOT/stand/.stand/ssh_config
SSH=(ssh -F "$SSH_CONFIG" -o BatchMode=yes -l root)
OUT=$ROOT/results/raw/hog-$NAME
mkdir -p "$OUT"

# This test owns protd and mu_sim for its duration. Refuse to interrupt a long run or
# another operator's experiment; the old unconditional slay lost in-flight results.
for host in relay-qnx mu-qnx; do
  processes=$("${SSH[@]}" "$host" 'pidin ar')
  if grep -Eq '[[:space:]](\./)?(protd|mu_sim|cpuhog)([[:space:]]|$)' <<<"$processes"; then
    echo "$host already runs protd, mu_sim, or cpuhog; finish that run first" >&2
    exit 1
  fi
done

# shellcheck disable=SC2016  # the awk program is meant for the remote shell
pb() { "${SSH[@]}" "$1" 'SOCK=/pb ifconfig ena1 | awk "/inet /{print \$2; exit}"'; }
relay_pb=$(pb relay-qnx)
mu_pb=$(pb mu-qnx)
[ -n "$relay_pb" ] && [ -n "$mu_pb" ] || { echo "the process bus is not up on both machines" >&2; exit 1; }

ssh -F "$SSH_CONFIG" ws 'cat ~/build/relay-qnx/bench/stress/cpuhog' | "${SSH[@]}" relay-qnx 'cat > /var/nightly/cpuhog && chmod 755 /var/nightly/cpuhog'

# QNX's sshd keeps the session (and so the local ssh) open for as long as a program started from it runs,
# whatever is redirected. So a start is an ssh in the background that is dropped after a few seconds;
# the program carries on.
detach() {
  local host=$1
  shift
  "${SSH[@]}" "$host" "sh -c '$* </dev/null >/dev/null 2>&1 &'" </dev/null >/dev/null 2>&1 &
  local pid=$!
  sleep 4
  kill "$pid" 2>/dev/null || true
  wait "$pid" 2>/dev/null || true
}
detach relay-qnx "cd /var/nightly && SOCK=/pb ./protd --bind $relay_pb --trip-to $mu_pb:10102 --no-ar --priority 50 --cpu 2 --csv /tmp/h_protd.csv --csv-trips-only --hist /tmp/h_hist.csv --duration $((SECONDS_RUN + 120)) 2>/tmp/h_protd.err >/tmp/h_protd.out"
if [ "$HOG" -gt 0 ]; then
  detach relay-qnx "cd /var/nightly && ./cpuhog --priority $HOG --cpus 0,1,2,3 --seconds $((SECONDS_RUN + 12)) >/tmp/h_hog.err 2>&1"
  echo "hogs at priority $HOG on CPUs 0-3 of relay-qnx"
fi
faults=$((SECONDS_RUN * 19))
"${SSH[@]}" mu-qnx "cd /var/nightly && SOCK=/pb ./mu_sim --bind $mu_pb --relay $relay_pb --trip-port 10102 --faults $faults --start-ms 3000 --fault-ms 15 --interval-ms 10 --open-ms 10 --reclose-ms 40 --priority 50 --cpu 1 --csv /tmp/h_mu.csv >/tmp/h_mu.out 2>/tmp/h_mu.err </dev/null" || true
# Hogs above the priority of sshd (10) starve it: wait until they have ended (they stop by themselves)
# and the machine answers again.
for _ in $(seq 1 40); do
  "${SSH[@]}" -o ConnectTimeout=10 relay-qnx 'slay cpuhog 2>/dev/null; slay protd 2>/dev/null; true' </dev/null 2>/dev/null && break
  sleep 5
done
sleep 3
mkdir -p "$OUT/mu" "$OUT/relay"
scp -F "$SSH_CONFIG" -q "root@mu-qnx:/tmp/h_mu.csv" "root@mu-qnx:/tmp/h_mu.out" "$OUT/mu/"
scp -F "$SSH_CONFIG" -q "root@relay-qnx:/tmp/h_protd.csv" "root@relay-qnx:/tmp/h_hist.csv" "root@relay-qnx:/tmp/h_protd.out" "$OUT/relay/"
mv "$OUT/mu/h_mu.csv" "$OUT/mu/mu.csv"; mv "$OUT/mu/h_mu.out" "$OUT/mu/mu.out"
mv "$OUT/relay/h_protd.csv" "$OUT/relay/protd.csv"; mv "$OUT/relay/h_hist.csv" "$OUT/relay/protd_hist.csv"; mv "$OUT/relay/h_protd.out" "$OUT/relay/protd.out"
python3 "$ROOT/bench/analyze.py" "$OUT" | tee "$OUT/summary.txt"
