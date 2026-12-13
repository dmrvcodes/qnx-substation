#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Exercise the MMS setting path over the station bus, kill mmsd during a fault
# series, and verify that SLM restarts it while protd keeps tripping.
#
#   bench/stress/mmsd_kill_test.sh [NAME]
#
# Requires protd and mmsd on relay-qnx, mu_sim on mu-qnx, and /usr/sbin/slm.
set -euo pipefail

NAME=${1:-$(date +%Y%m%d-%H%M%S)}
[[ "$NAME" =~ ^[A-Za-z0-9._-]+$ ]] || { echo "NAME may contain only letters, digits, dot, underscore, hyphen" >&2; exit 2; }
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(dirname "$(dirname "$HERE")")
SSH_CONFIG=$ROOT/stand/.stand/ssh_config
OUT=$ROOT/results/raw/mmsd-kill-$NAME
SSH=(ssh -F "$SSH_CONFIG" -o BatchMode=yes -l root)
FAULTS=${FAULTS:-1140}
INTERVAL_MS=${INTERVAL_MS:-10}

die() { echo "mmsd_kill_test: $*" >&2; exit 1; }

[[ -f "$SSH_CONFIG" ]] || die "missing $SSH_CONFIG"
[[ "$FAULTS" =~ ^[1-9][0-9]*$ ]] || die "FAULTS must be a positive integer"
[[ "$INTERVAL_MS" =~ ^[1-9][0-9]*$ ]] || die "INTERVAL_MS must be a positive integer"
[[ ! -e "$OUT" ]] || die "refusing to overwrite $OUT"
mkdir -p "$OUT/relay" "$OUT/mu"

busy() {
    "${SSH[@]}" "$1" "pidin ar | awk '\$2 ~ /(^|\/)(protd|mu_sim|mmsd|slm)$/ {print}'"
}
for host in relay-qnx mu-qnx; do
    existing=$(busy "$host")
    [[ -z "$existing" ]] || die "$host already runs a relay, simulator, or MMS service: $existing"
done

pb_addr() {
    "${SSH[@]}" "$1" "SOCK=/pb ifconfig ena1 | awk '/inet /{print \$2; exit}'"
}
relay_station_addr() {
    "${SSH[@]}" relay-qnx "ifconfig ena0 | awk '/inet /{print \$2; exit}'"
}
relay_pb=$(pb_addr relay-qnx)
mu_pb=$(pb_addr mu-qnx)
relay_station=$(relay_station_addr)
ipv4_regex='^([0-9]{1,3}\.){3}[0-9]{1,3}$'
[[ "$relay_pb" =~ $ipv4_regex && "$mu_pb" =~ $ipv4_regex && "$relay_station" =~ $ipv4_regex ]] \
    || die "station or process bus is not up on both QNX machines"

"${SSH[@]}" relay-qnx 'test -x /var/nightly/protd && test -x /var/nightly/mmsd'
"${SSH[@]}" mu-qnx 'test -x /var/nightly/mu_sim'
"${SSH[@]}" relay-qnx 'test -x /usr/sbin/slm'

MMS_CLIENT=/home/ubuntu/build/relay-qnx/relay/mmsd/mmsd_client
tmp_client=$(mktemp "${TMPDIR:-/tmp}/mmsd-client.XXXXXX")
tmp_slm_config=$(mktemp "${TMPDIR:-/tmp}/slm-relay-test.XXXXXX")
trap 'rm -f "$tmp_client" "$tmp_slm_config"' EXIT
scp -F "$SSH_CONFIG" -q "ubuntu@ws:$MMS_CLIENT" "$tmp_client"
scp -F "$SSH_CONFIG" -q "$tmp_client" root@mu-qnx:/var/nightly/mmsd_client
"${SSH[@]}" mu-qnx 'chmod 755 /var/nightly/mmsd_client'

protd_csv=/var/nightly/mmsd-kill-$NAME-protd.csv
protd_hist=/var/nightly/mmsd-kill-$NAME-protd-hist.csv
protd_log=/var/nightly/mmsd-kill-$NAME-protd.out
mmsd_log=/var/nightly/mmsd-kill-$NAME-mmsd.log
protd_stderr=/var/nightly/mmsd-kill-$NAME-protd.err
mu_out=/var/nightly/mmsd-kill-$NAME-mu.out
mu_err=/var/nightly/mmsd-kill-$NAME-mu.err
mu_csv=/var/nightly/mmsd-kill-$NAME-mu.csv

cleanup() {
    "${SSH[@]}" relay-qnx 'slay slm 2>/dev/null; sleep 1; slay mmsd protd 2>/dev/null; rm -f /var/nightly/slm-relay-test.xml; true' </dev/null >/dev/null 2>&1 || true
    "${SSH[@]}" mu-qnx 'slay mu_sim 2>/dev/null; true' </dev/null >/dev/null 2>&1 || true
}
trap 'cleanup; rm -f "$tmp_client" "$tmp_slm_config"' EXIT

detach() {
    local host=$1 command=$2 pid
    "${SSH[@]}" "$host" "sh -c '$command'" </dev/null >/dev/null 2>&1 &
    pid=$!
    sleep 4
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
}

python3 - "$ROOT/stand/qnx/slm-relay.xml" "$tmp_slm_config" "$relay_pb" "$mu_pb" \
    "$protd_csv" "$protd_hist" "$protd_log" "$protd_stderr" "$mmsd_log" <<'PY'
from pathlib import Path
import sys

source, target, relay_ip, mu_ip, csv_path, hist_path, protd_out, protd_err, mmsd_err = sys.argv[1:]
text = Path(source).read_text(encoding="utf-8")
old_args = "--bind 10.61.2.196 --trip-to 10.61.2.180:10102 --priority 50 --cpu 2 --no-ar"
new_args = (
    f"--bind {relay_ip} --trip-to {mu_ip}:10102 --priority 50 --cpu 2 --no-ar "
    f"--csv {csv_path} --csv-trips-only --hist {hist_path} --duration 120"
)
if text.count(old_args) != 1:
    raise SystemExit("expected one default protd args element in the SLM example")
text = text.replace(old_args, new_args)
text = text.replace("/var/log/protd.out", protd_out).replace("/var/log/protd.err", protd_err)
text = text.replace("/var/log/mmsd.err", mmsd_err)
Path(target).write_text(text, encoding="utf-8")
PY
cp "$tmp_slm_config" "$OUT/relay/slm-relay-test.xml"
scp -F "$SSH_CONFIG" -q "$tmp_slm_config" root@relay-qnx:/var/nightly/slm-relay-test.xml
"${SSH[@]}" relay-qnx 'chmod 644 /var/nightly/slm-relay-test.xml'
slm_log=/var/nightly/mmsd-kill-$NAME-slm.out
detach relay-qnx "/usr/sbin/slm -s all /var/nightly/slm-relay-test.xml > $slm_log 2>&1 </dev/null &"
sleep 5
"${SSH[@]}" relay-qnx "pidin ar | awk '\$2 ~ /(^|\/)slm$/ {print \$1}'" >"$OUT/relay/slm-pid.txt"
slm_pid=$(cat "$OUT/relay/slm-pid.txt")
[[ -n "$slm_pid" && "$slm_pid" != *$'\n'* ]] || die "SLM did not start exactly once: $slm_pid"

"${SSH[@]}" relay-qnx "pidin ar | awk '\$2==\"protd\" || \$2==\"./protd\" || \$2==\"/var/nightly/protd\" {print \$1}'" >"$OUT/relay/protd-pid-before.txt"
"${SSH[@]}" relay-qnx "pidin ar | awk '\$2==\"mmsd\" || \$2==\"./mmsd\" || \$2==\"/var/nightly/mmsd\" {print \$1}'" >"$OUT/relay/mmsd-pid-before.txt"
protd_pid=$(cat "$OUT/relay/protd-pid-before.txt")
mmsd_pid=$(cat "$OUT/relay/mmsd-pid-before.txt")
[[ -n "$protd_pid" && "$protd_pid" != *$'\n'* ]] || die "protd did not start exactly once: $protd_pid"
[[ -n "$mmsd_pid" && "$mmsd_pid" != *$'\n'* ]] || die "mmsd did not start exactly once: $mmsd_pid"

"${SSH[@]}" mu-qnx "cd /var/nightly && SOCK=/pb ./mu_sim --bind $mu_pb --relay $relay_pb --trip-port 10102 --faults $FAULTS --start-ms 1000 --fault-ms 15 --interval-ms $INTERVAL_MS --open-ms 10 --reclose-ms 40 --priority 50 --cpu 1 --csv $mu_csv > $mu_out 2> $mu_err </dev/null" \
    >"$OUT/mu/mu.out" 2>"$OUT/mu/mu.err" &
mu_ssh_pid=$!
sleep 3

"${SSH[@]}" mu-qnx "/var/nightly/mmsd_client $relay_station 8102 600" \
    >"$OUT/relay/mmsd-client-valid.txt" 2>&1
if "${SSH[@]}" mu-qnx "/var/nightly/mmsd_client $relay_station 8102 4500" \
    >"$OUT/relay/mmsd-client-invalid.txt" 2>&1; then
    die "MMS server accepted an out-of-range pickup"
fi

sleep 5
"${SSH[@]}" relay-qnx "kill -9 $mmsd_pid"
printf 'killed mmsd PID %s during the fault series\n' "$mmsd_pid" >"$OUT/relay/mmsd-killed.txt"
sleep 2
current_protd_pid=$("${SSH[@]}" relay-qnx "pidin ar | awk '\$2==\"protd\" || \$2==\"./protd\" || \$2==\"/var/nightly/protd\" {print \$1}'")
[[ "$current_protd_pid" == "$protd_pid" ]] || die "protd did not remain alive as the same process after mmsd SIGKILL"
printf 'protd remained alive as PID %s after mmsd SIGKILL\n' "$protd_pid" >>"$OUT/relay/mmsd-killed.txt"

restarted_mmsd_pid=
for _ in {1..15}; do
    restarted_mmsd_pid=$("${SSH[@]}" relay-qnx "pidin ar | awk '\$2==\"mmsd\" || \$2==\"./mmsd\" || \$2==\"/var/nightly/mmsd\" {print \$1}'")
    [[ -n "$restarted_mmsd_pid" && "$restarted_mmsd_pid" != "$mmsd_pid" ]] && break
    sleep 1
done
[[ -n "$restarted_mmsd_pid" && "$restarted_mmsd_pid" != "$mmsd_pid" ]] || die "SLM did not restart mmsd after SIGKILL"
printf 'SLM restarted mmsd as PID %s\n' "$restarted_mmsd_pid" >>"$OUT/relay/mmsd-killed.txt"
"${SSH[@]}" mu-qnx "/var/nightly/mmsd_client $relay_station 8102 700" \
    >"$OUT/relay/mmsd-client-after-restart.txt" 2>&1

wait "$mu_ssh_pid"
cleanup
trap 'rm -f "$tmp_client" "$tmp_slm_config"' EXIT

scp -F "$SSH_CONFIG" -q "root@relay-qnx:$protd_csv" "root@relay-qnx:$protd_hist" \
    "root@relay-qnx:$protd_log" "root@relay-qnx:$protd_stderr" "root@relay-qnx:$mmsd_log" \
    "root@relay-qnx:$slm_log" "$OUT/relay/"
scp -F "$SSH_CONFIG" -q "root@mu-qnx:$mu_csv" "root@mu-qnx:$mu_out" "root@mu-qnx:$mu_err" "$OUT/mu/"
mv "$OUT/relay/$(basename "$protd_csv")" "$OUT/relay/protd.csv"
mv "$OUT/relay/$(basename "$protd_hist")" "$OUT/relay/protd_hist.csv"
mv "$OUT/relay/$(basename "$protd_log")" "$OUT/relay/protd.out"
mv "$OUT/relay/$(basename "$protd_stderr")" "$OUT/relay/protd.err"
mv "$OUT/relay/$(basename "$mmsd_log")" "$OUT/relay/mmsd.log"
mv "$OUT/relay/$(basename "$slm_log")" "$OUT/relay/slm.out"
mv "$OUT/mu/$(basename "$mu_csv")" "$OUT/mu/mu.csv"
mv "$OUT/mu/$(basename "$mu_out")" "$OUT/mu/mu-remote.out"
mv "$OUT/mu/$(basename "$mu_err")" "$OUT/mu/mu-remote.err"

python3 "$ROOT/bench/analyze.py" "$OUT" | tee "$OUT/summary.txt"
python3 - "$OUT/mu/mu.csv" "$FAULTS" <<'PY'
import csv
import sys

path, expected_text = sys.argv[1:]
expected = int(expected_text)
with open(path, newline="", encoding="utf-8") as source:
    rows = list(csv.DictReader(source))
missed = sum(row.get("latency_us") == "missed" for row in rows)
print(f"MMS fault-series check: {len(rows)}/{expected} outcomes, {missed} missed")
if len(rows) != expected or missed != 0:
    raise SystemExit(1)
PY
