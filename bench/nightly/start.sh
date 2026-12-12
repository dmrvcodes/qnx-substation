#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Starts (or continues) the long run on relay-qnx (protd) or mu-qnx (mu_sim) at boot. Installed as
# /var/nightly/start.sh by bench/nightly.sh; stand/qnx/start_script.sh calls it after the process bus
# stack is up. It does nothing unless /var/nightly/armed exists.
#
# The machines are switched off in the evening by the power schedule, so the run goes in chunks: every
# boot starts a new chunk in /var/nightly/chunks/<n>/ and mu_sim injects the faults that are still
# missing (TOTAL minus the complete rows already in the earlier chunks' mu.csv; a chunk cut short by a power-off
# may end in half a line, so each file is counted on its own). When TOTAL is reached mu-qnx
# removes its armed file. Only standard QNX tools are used here (there is no cut, tr, ...).
#
# /var/nightly/conf (written by bench/nightly.sh): ROLE (relay or mu), PB_ADDR (this machine on the
# process bus), PEER (the other machine), TOTAL, MU_DELAY_S.
D=/var/nightly
[ -e "$D/armed" ] || exit 0
# shellcheck disable=SC1091
. "$D/conf"

# a run that is still going from before (a start without a reboot)
slay protd mu_sim 2>/dev/null
sleep 4 # protd needs a moment to close its sockets

N=$(ls "$D/chunks" 2>/dev/null | awk 'END{print NR + 1}')
OUT=$D/chunks/$N
mkdir -p "$OUT"
cd "$D" || exit 1
date -u > "$OUT/boot_clock.txt" # the clock is still at 1970 here; the monotonic times in the CSVs are what counts
export SOCK=/pb

case "$ROLE" in
relay)
    ./protd --bind "$PB_ADDR" --trip-to "$PEER:10102" --no-ar --priority 50 --cpu 2 \
        --csv "$OUT/protd.csv" --csv-trips-only --hist "$OUT/protd_hist.csv" --duration 259200 \
        > "$OUT/protd.out" 2> "$OUT/protd.err"
    ;;
mu)
    # protd must be up before the first fault
    sleep "$MU_DELAY_S"
    DONE=$(awk -F, 'FNR > 1 && NF >= 3 {n++} END{print n + 0}' "$D"/chunks/*/mu.csv 2>/dev/null)
    REM=$((TOTAL - DONE))
    if [ "$REM" -le 0 ]; then
        echo "all $TOTAL faults done" > "$OUT/mu.out"
        rm -f "$D/armed"
        exit 0
    fi
    echo "chunk $N: $DONE of $TOTAL done, $REM to go" > "$OUT/mu.err"
    ./mu_sim --bind "$PB_ADDR" --relay "$PEER" --trip-port 10102 --faults "$REM" --start-ms 3000 \
        --fault-ms 15 --interval-ms 10 --open-ms 10 --reclose-ms 40 --priority 50 --cpu 1 --csv "$OUT/mu.csv" \
        > "$OUT/mu.out" 2>> "$OUT/mu.err"
    # finished all of them (a stop by the schedule never gets here)
    if [ -s "$OUT/mu.out" ] && grep -q "faults injected" "$OUT/mu.out"; then
        DONE=$(awk -F, 'FNR > 1 && NF >= 3 {n++} END{print n + 0}' "$D"/chunks/*/mu.csv 2>/dev/null)
        [ "$DONE" -ge "$TOTAL" ] && rm -f "$D/armed"
    fi
    ;;
esac
