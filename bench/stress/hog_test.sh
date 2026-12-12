#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# What does a loaded relay do to the trip? A run of mu_sim (on mu-qnx) against protd on the relay host,
# with busy threads (cpuhog) on every CPU of the relay host.
#
#   bench/stress/hog_test.sh NAME SECONDS HOG
#
# HOG: 0 no hogs (the baseline); N a real-time priority (QNX priority, Linux SCHED_FIFO) for the busy threads;
#      "other" ordinary time-sharing threads (Linux SCHED_OTHER, nice 0), the load of any busy process;
#      "flood" or "flood:N" (N sender threads, default 2) not a CPU load but a UDP flood from ws to the relay's
#      station-bus address (the protection runs on the process bus, a different interface and, on QNX, a
#      different network stack).
# Environment: TARGET=qnx (default, relay-qnx) or TARGET=linux (relay-linux).
#
# Needs mu_sim in /var/nightly on mu-qnx and the builds on ws: ./relay/build.sh qnx, ./relay/build.sh linux
# (protd and cpuhog are copied to the relay host by this script when TARGET=linux; on QNX use
# ./bench/nightly.sh deploy first). Results: results/raw/hog-NAME/ and the summary on the screen.
# On QNX, compare a run with HOG 30 (above the stack's threads at 21, below protd at 50) before and after
# raising the stack's priority (qnx.priority in /var/pb-io-sock.conf, see stand/qnx/start_script.sh).
set -euo pipefail

NAME=${1:?usage: hog_test.sh NAME SECONDS HOG}
SECONDS_RUN=${2:?}
HOG=${3:?}
TARGET=${TARGET:-qnx}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(dirname "$(dirname "$HERE")")
SSH_CONFIG=$ROOT/stand/.stand/ssh_config
OUT=$ROOT/results/raw/hog-$NAME
mkdir -p "$OUT"

MU_SSH=(ssh -F "$SSH_CONFIG" -o BatchMode=yes -l root)
case $TARGET in
  qnx)
    RELAY=relay-qnx
    RELAY_USER=root
    BIN=/var/nightly
    ENV_PREFIX="SOCK=/pb "
    NOHUP=""
    SUDO=""
    ;;
  linux)
    RELAY=relay-linux
    RELAY_USER=ubuntu
    BIN=/home/ubuntu/bin
    ENV_PREFIX=""
    NOHUP="nohup "
    SUDO="sudo "
    ;;
  *) echo "TARGET must be qnx or linux" >&2; exit 2 ;;
esac
RELAY_SSH=(ssh -F "$SSH_CONFIG" -o BatchMode=yes -l "$RELAY_USER")

# This test owns protd and mu_sim for its duration. Refuse to interrupt a long run or
# another operator's experiment; the old unconditional slay lost in-flight results.
busy() { # the process list of a machine, one command name per line
  if [ "$1" = "$RELAY" ] && [ "$TARGET" = linux ]; then
    "${RELAY_SSH[@]}" "$1" 'ps -eo comm=' </dev/null
  else
    "${MU_SSH[@]}" "$1" 'pidin ar' </dev/null
  fi
}
for host in "$RELAY" mu-qnx; do
  if busy "$host" | grep -Eq '(^|[[:space:]/])(\./)?(protd|mu_sim|cpuhog)([[:space:]]|$)'; then
    echo "$host already runs protd, mu_sim, or cpuhog; finish that run first" >&2
    exit 1
  fi
done

# shellcheck disable=SC2016  # the awk programs are meant for the remote shell
mu_pb=$("${MU_SSH[@]}" mu-qnx 'SOCK=/pb ifconfig ena1 | awk "/inet /{print \$2; exit}"' </dev/null)
if [ "$TARGET" = linux ]; then
  # shellcheck disable=SC2016
  relay_pb=$("${RELAY_SSH[@]}" "$RELAY" 'ip -4 -o addr show ens6 | awk "{split(\$4, a, \"/\"); print a[1]}"' </dev/null)
else
  # shellcheck disable=SC2016
  relay_pb=$("${RELAY_SSH[@]}" "$RELAY" 'SOCK=/pb ifconfig ena1 | awk "/inet /{print \$2; exit}"' </dev/null)
fi
[ -n "$relay_pb" ] && [ -n "$mu_pb" ] || { echo "the process bus is not up on both machines" >&2; exit 1; }

if [ "$TARGET" = linux ]; then
  ssh -F "$SSH_CONFIG" ws 'cd ~/build/relay-linux-aarch64 && tar c relay/protd/protd bench/stress/cpuhog bench/stress/jitter' \
    | "${RELAY_SSH[@]}" "$RELAY" "mkdir -p $BIN && tar x -C $BIN --strip-components=2 -f -"
else
  ssh -F "$SSH_CONFIG" ws 'cat ~/build/relay-qnx/bench/stress/cpuhog' \
    | "${RELAY_SSH[@]}" "$RELAY" "cat > $BIN/cpuhog && chmod 755 $BIN/cpuhog"
fi

# QNX's sshd keeps the session (and so the local ssh) open for as long as a program started from it runs,
# whatever is redirected. So a start is an ssh in the background that is dropped after a few seconds;
# the program carries on (nohup: so does it on Linux).
detach() {
  local pid
  "${RELAY_SSH[@]}" "$RELAY" "${SUDO}sh -c 'cd $BIN && $* &'" </dev/null >/dev/null 2>&1 &
  pid=$!
  sleep 4
  kill "$pid" 2>/dev/null || true
  wait "$pid" 2>/dev/null || true
}
detach "${ENV_PREFIX}${NOHUP}./protd --bind $relay_pb --trip-to $mu_pb:10102 --no-ar --priority 50 --cpu 2 --csv /tmp/h_protd.csv --csv-trips-only --hist /tmp/h_hist.csv --duration $((SECONDS_RUN + 120)) 2>/tmp/h_protd.err >/tmp/h_protd.out </dev/null"
case $HOG in
  0) ;;
  flood | flood:*)
    threads=${HOG#flood}
    threads=${threads#:}
    station_ip=$(ssh -F "$SSH_CONFIG" -G "$RELAY" | awk '$1 == "hostname" { print $2 }')
    ssh -F "$SSH_CONFIG" ws 'cat > /tmp/udpflood.c && gcc -O2 -pthread -o /tmp/udpflood /tmp/udpflood.c' <"$HERE/udpflood.c"
    ssh -F "$SSH_CONFIG" ws "nohup /tmp/udpflood --target $station_ip --threads ${threads:-2} --seconds $((SECONDS_RUN + 20)) >/tmp/h_flood.out 2>&1 </dev/null &" </dev/null
    echo "UDP flood from ws to the station address $station_ip of $RELAY"
    sleep 2
    ;;
  *)
    hog_priority=$HOG
    [ "$HOG" = other ] && hog_priority=0
    detach "${NOHUP}./cpuhog --priority $hog_priority --cpus 0,1,2,3 --seconds $((SECONDS_RUN + 12)) >/tmp/h_hog.err 2>&1 </dev/null"
    echo "hogs ($HOG) on CPUs 0-3 of $RELAY"
    ;;
esac
faults=$((SECONDS_RUN * 19))
"${MU_SSH[@]}" mu-qnx "cd /var/nightly && SOCK=/pb ./mu_sim --bind $mu_pb --relay $relay_pb --trip-port 10102 --faults $faults --start-ms 3000 --fault-ms 15 --interval-ms 10 --open-ms 10 --reclose-ms 40 --priority 50 --cpu 1 --csv /tmp/h_mu.csv >/tmp/h_mu.out 2>/tmp/h_mu.err </dev/null" || true
# Hogs above the priority of sshd (QNX: 10) starve it: wait until they have ended (they stop by themselves)
# and the machine answers again.
if [ "$TARGET" = linux ]; then
  stop_cmd="${SUDO}pkill -x cpuhog; ${SUDO}pkill -x protd; true"
else
  stop_cmd='slay cpuhog 2>/dev/null; slay protd 2>/dev/null; true'
fi
for _ in $(seq 1 40); do
  "${RELAY_SSH[@]}" -o ConnectTimeout=10 "$RELAY" "$stop_cmd" </dev/null 2>/dev/null && break
  sleep 5
done
sleep 3
mkdir -p "$OUT/mu" "$OUT/relay"
case $HOG in flood*)
  sleep 20 # the flood outlasts mu_sim by 20 s, so that the load is on to the last fault
  ssh -F "$SSH_CONFIG" ws 'cat /tmp/h_flood.out' </dev/null >"$OUT/flood.txt" || true
  ;;
esac
scp -F "$SSH_CONFIG" -q "root@mu-qnx:/tmp/h_mu.csv" "root@mu-qnx:/tmp/h_mu.out" "$OUT/mu/"
scp -F "$SSH_CONFIG" -q "$RELAY_USER@$RELAY:/tmp/h_protd.csv" "$RELAY_USER@$RELAY:/tmp/h_hist.csv" "$RELAY_USER@$RELAY:/tmp/h_protd.out" "$OUT/relay/"
mv "$OUT/mu/h_mu.csv" "$OUT/mu/mu.csv"; mv "$OUT/mu/h_mu.out" "$OUT/mu/mu.out"
mv "$OUT/relay/h_protd.csv" "$OUT/relay/protd.csv"; mv "$OUT/relay/h_hist.csv" "$OUT/relay/protd_hist.csv"; mv "$OUT/relay/h_protd.out" "$OUT/relay/protd.out"
python3 "$ROOT/bench/analyze.py" "$OUT" | tee "$OUT/summary.txt"
