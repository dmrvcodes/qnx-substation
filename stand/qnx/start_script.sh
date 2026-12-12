#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# QNX boot customization hook.
#
# The AWS QNX image runs "sh /var/start_script.sh" at the end of startup
# (/proc/boot/customize_startup.sh), after io-sock, dhcpcd and sshd are up.
# Install this file there on relay-qnx and mu-qnx.
#
# It moves the process bus NIC (ena1) out of the first io-sock instance, which
# serves the station bus (ena0, SSH, MMS), into a second instance with its own
# socket prefix, so that the protection traffic does not share a network stack
# with the SCADA side. Applications select the stacks like this:
#
#   station bus (default stack):   no setup, /dev/socket
#   process bus (second stack):    SOCK=/pb <command>
#
# This script never touches ena0, so SSH keeps working if anything below fails.
# To skip the split on the next boot: touch /var/no_stack2
# If /var/pb-io-sock.conf exists it holds io-sock tunables for the second stack.
# If /var/nightly/start.sh exists it is started at the end (see bench/nightly.sh).

PB_IF=ena1
PB_PREFIX=/pb
LOG=/tmp/stack2.log

log() { echo "$(date -u '+%H:%M:%S') $*" >>"$LOG"; }

if [ -e /var/no_stack2 ]; then
    log "skipped: /var/no_stack2 exists"
    exit 0
fi

# Address and mask the first stack got from the VPC for this interface.
# The AWS interface keeps its private address, so the second stack reuses it.
ADDR=""
MASK=""
n=0
while [ $n -lt 30 ]; do
    # word splitting is intended: "<address> <mask>"
    # shellcheck disable=SC2046
    set -- $(ifconfig "$PB_IF" 2>/dev/null | awk '/inet /{print $2, $4; exit}')
    ADDR=$1
    MASK=$2
    [ -n "$ADDR" ] && break
    n=$((n + 1))
    sleep 1
done
if [ -z "$ADDR" ]; then
    log "no address on $PB_IF after 30 s, leaving it in the first stack"
    exit 0
fi
log "$PB_IF has $ADDR mask $MASK in the first stack"

# Take the interface down cleanly before detaching it; a detach while the
# device is running left the ENA admin queue unusable in the second stack.
ifconfig "$PB_IF" down
sleep 1
if ! umount "/dev/io-sock/devs-ena.so/$PB_IF"; then
    log "umount of $PB_IF from the first stack failed"
    ifconfig "$PB_IF" up
    exit 0
fi

# Plug and Play in the second stack attaches the one NIC the first stack
# no longer holds (the PCI server allows one exclusive owner per device).
# Optional tunables for this stack only (for example qnx.priority="50" to move its threads above the default 21):
# put them in /var/pb-io-sock.conf, one name="value" per line, no spaces around the equals sign.
PB_OPTS="prefix=$PB_PREFIX"
if [ -f /var/pb-io-sock.conf ]; then
    PB_OPTS="$PB_OPTS,config=/var/pb-io-sock.conf"
    log "second stack uses /var/pb-io-sock.conf"
fi
io-sock -o "$PB_OPTS" -m pci -d ena
n=0
while [ $n -lt 15 ] && [ ! -e "$PB_PREFIX/dev/io-sock/devs-ena.so/$PB_IF" ]; do
    n=$((n + 1))
    sleep 1
done
if [ ! -e "$PB_PREFIX/dev/io-sock/devs-ena.so/$PB_IF" ]; then
    log "second stack did not attach $PB_IF"
    exit 0
fi

SOCK=$PB_PREFIX ifconfig "$PB_IF" inet "$ADDR" netmask "$MASK" up
sleep 3
if SOCK=$PB_PREFIX ifconfig "$PB_IF" | grep -q RUNNING; then
    log "second stack up: $PB_IF $ADDR mask $MASK, prefix $PB_PREFIX"
else
    log "second stack attached $PB_IF but it is not RUNNING (see slog2info | grep ena)"
fi

# A long run armed with bench/nightly.sh starts here, in the background, so that boot continues.
if [ -x /var/nightly/start.sh ]; then
    /var/nightly/start.sh >>/var/nightly/boot.log 2>&1 &
fi
exit 0
