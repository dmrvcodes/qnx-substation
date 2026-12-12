#!/usr/bin/env bash
# Installs QNX SDP 8.0 on ws, from your own computer, and runs a hello world on relay-qnx.
#
#   ./stand/sdp-install.sh ~/Downloads/qnx-setup-....-linux.run
#
# The QNX Software Center installer (Linux hosts) can only be downloaded after signing in to
# myQNX, so download it in your browser first; see stand/README.md ("QNX SDP on ws").
# Your myQNX password is typed on ws in an interactive session and never passes through
# this script.
# shellcheck source=lib.sh
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"

installer=${1:-}
[ -n "$installer" ] || die "usage: ./stand/sdp-install.sh <path to the QNX Software Center installer for Linux hosts (.run)>"
[ -f "$installer" ] || die "no such file: $installer"
case "$installer" in *.run) ;; *) die "expected the Linux installer (a .run file), got: $installer" ;; esac
need ssh; need scp

[ -f "$SSH_CONFIG" ] || write_ssh_config
grep -q "^Host ws\$" "$SSH_CONFIG" || write_ssh_config
grep -q "^Host ws\$" "$SSH_CONFIG" || die "ws is not running (./stand/stand.sh start ws)"

log "Copying the installer and the install script to ws"
scp -F "$SSH_CONFIG" -q "$installer" ws:qnx-setup-lin.run
scp -F "$SSH_CONFIG" -q "$STAND_DIR/sdp/install-on-ws.sh" ws:install-sdp.sh

log "Starting the interactive installation on ws (it asks for your myQNX user name and password)"
ssh -t -F "$SSH_CONFIG" ws 'bash ~/install-sdp.sh ~/qnx-setup-lin.run' \
  || die "the installation on ws failed; fix what it printed and run this command again"

log "Running the test program on relay-qnx"
ssh -F "$SSH_CONFIG" ws 'cat ~/hello-qnx' \
  | ssh -F "$SSH_CONFIG" relay-qnx 'cat > /tmp/hello-qnx && chmod +x /tmp/hello-qnx && /tmp/hello-qnx' \
  || die "the program built on ws did not run on relay-qnx"
ok "QNX SDP works: built on ws, ran on relay-qnx"
