#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The long run (default: one million short circuits through the whole chain on the process bus):
# mu_sim on mu-qnx injects faults, protd on relay-qnx trips them, everything is measured and logged on
# the QNX machines. The run starts by itself when the machines boot, so it can be armed before the
# power schedule starts them (./stand/stand-schedule.sh --analytics).
#
#   ./bench/nightly.sh deploy [TOTAL]    copy the programs, write the configuration, arm the run (default 1000000)
#   ./bench/nightly.sh arm | disarm      arm or cancel the start at the next boot
#   ./bench/nightly.sh start             start or continue the run now, without a reboot
#   ./bench/nightly.sh stop              pause: disarm and end the programs (the data stays)
#   ./bench/nightly.sh status            progress of a running or finished run
#   ./bench/nightly.sh collect           copy the results to results/raw/nightly-<date>/ and summarise them
#
# Needs the QNX builds on ws (./relay/build.sh qnx) and root SSH by key on both QNX machines.
# A fault cycle is about 45 ms (breaker opens 10 ms after the trip, operator close 40 ms later: the relay keeps
# its trip latched until the line has been dead for one measuring window of 20 ms, and a fault that arrives
# before that gives no new trip message), so one million faults take about 12.5 hours. The power schedule stops the machines at 17:00 ET, so the run
# goes in chunks: every boot continues where the last one stopped, until TOTAL is reached.
set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(dirname "$HERE")
SSH_CONFIG=$ROOT/stand/.stand/ssh_config
SSH=(ssh -F "$SSH_CONFIG" -o BatchMode=yes -l root)
TOTAL=${2:-1000000}
BUILD=${QNX_BUILD_ON_WS:-\$HOME/build/relay-qnx}

say() { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
die() { printf '\033[1;31merror:\033[0m %s\n' "$*" >&2; exit 1; }

[ -f "$SSH_CONFIG" ] || die "no $SSH_CONFIG (run ./stand/stand.sh ssh-config)"

pb_addr() { "${SSH[@]}" "$1" 'SOCK=/pb ifconfig ena1 | awk "/inet /{print \$2; exit}"'; }

# copy a file from ws to a QNX machine without keeping it on the Mac
from_ws() { # <path on ws> <host> <destination> <mode>
  ssh -F "$SSH_CONFIG" ws "cat $1" | "${SSH[@]}" "$2" "cat > $3 && chmod $4 $3"
}

write_conf() { # <host> <role> <own address> <peer address>
  "${SSH[@]}" "$1" "cat > /var/nightly/conf" <<CONF
ROLE=$2
PB_ADDR=$3
PEER=$4
TOTAL=$TOTAL
MU_DELAY_S=90
CONF
}

cmd_deploy() {
  local relay_pb mu_pb
  relay_pb=$(pb_addr relay-qnx)
  mu_pb=$(pb_addr mu-qnx)
  [ -n "$relay_pb" ] && [ -n "$mu_pb" ] || die "the process bus stack is not up on both machines (SOCK=/pb ifconfig ena1)"
  say "relay-qnx $relay_pb, mu-qnx $mu_pb, $TOTAL faults"

  for h in relay-qnx mu-qnx; do
    "${SSH[@]}" "$h" 'rm -f /var/nightly/armed; slay protd mu_sim 2>/dev/null; sleep 4; mkdir -p /var/nightly; rm -rf /var/nightly/chunks /var/nightly/out; true'
    "$ROOT/stand/stand.sh" qnx-install "$h" >/dev/null
    scp -F "$SSH_CONFIG" -q "$HERE/nightly/start.sh" "root@$h:/var/nightly/start.sh"
    "${SSH[@]}" "$h" 'chmod 755 /var/nightly/start.sh'
  done
  from_ws "$BUILD/relay/protd/protd" relay-qnx /var/nightly/protd 755
  from_ws "$BUILD/sim/mu_sim" mu-qnx /var/nightly/mu_sim 755
  write_conf relay-qnx relay "$relay_pb" "$mu_pb"
  write_conf mu-qnx mu "$mu_pb" "$relay_pb"
  cmd_arm
}

cmd_arm() {
  for h in relay-qnx mu-qnx; do "${SSH[@]}" "$h" 'touch /var/nightly/armed'; done
  say "armed: the run starts at the next boot of both machines (or start it now with: ./stand/stand.sh stop; ./stand/stand.sh start)"
}

# Start the run now, without rebooting the machines: relay-qnx first, mu-qnx waits MU_DELAY_S for it.
cmd_start() {
  cmd_arm >/dev/null
  for h in relay-qnx mu-qnx; do
    "${SSH[@]}" "$h" 'sh -c "/var/nightly/start.sh > /var/nightly/boot.log 2>&1 &"' < /dev/null > /dev/null 2>&1
  done
  say "started; follow it with ./bench/nightly.sh status"
}

cmd_disarm() {
  for h in relay-qnx mu-qnx; do "${SSH[@]}" "$h" 'rm -f /var/nightly/armed'; done
  say "disarmed (a running protd and mu_sim keep going; ./bench/nightly.sh stop ends them too)"
}

# Pause: disarm and end protd and mu_sim. The chunks stay; "start" continues the run later.
cmd_stop() {
  for h in relay-qnx mu-qnx; do "${SSH[@]}" "$h" 'rm -f /var/nightly/armed; slay protd mu_sim 2>/dev/null; true' </dev/null; done
  say "stopped; ./bench/nightly.sh start continues the run where it ended"
}

cmd_status() {
  for h in relay-qnx mu-qnx; do
    say "$h"
    "${SSH[@]}" "$h" 'ls /var/nightly/armed 2>/dev/null && echo "(armed)"; n=$(ls /var/nightly/chunks 2>/dev/null | awk "END{print NR}"); echo "chunks: $n"; c=/var/nightly/chunks/$n; for f in $c/protd.err $c/mu.err; do [ -f $f ] && awk "{l[NR]=\$0} END{print l[NR]}" $f; done; awk -F, "FNR > 1 && NF >= 3 {n++} END{if (n > 0) print n \" fault rows in mu.csv so far\"}" /var/nightly/chunks/*/mu.csv 2>/dev/null; true'
  done
}

cmd_collect() {
  local dir
  dir=$ROOT/results/raw/nightly-$(date +%Y%m%d-%H%M)
  mkdir -p "$dir/relay" "$dir/mu"
  scp -F "$SSH_CONFIG" -q -r "root@relay-qnx:/var/nightly/chunks/*" "$dir/relay/" || true
  scp -F "$SSH_CONFIG" -q -r "root@mu-qnx:/var/nightly/chunks/*" "$dir/mu/" || true
  say "results in $dir"
  python3 "$HERE/analyze.py" "$dir" | tee "$dir/summary.txt"
}

case ${1:-} in
  deploy) cmd_deploy ;;
  arm) cmd_arm ;;
  start) cmd_start ;;
  disarm) cmd_disarm ;;
  stop) cmd_stop ;;
  status) cmd_status ;;
  collect) cmd_collect ;;
  *) sed -n '2,/^set -euo/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
