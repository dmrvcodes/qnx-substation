#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Runs on ws (Ubuntu 22.04 x86_64), started by ./stand/sdp-install.sh from your own computer.
# Installs the QNX Software Center, activates your myQNX license, installs QNX SDP 8.0 and
# builds a test program for the QNX target (aarch64le).
#
# Your myQNX user name and password are asked here, kept in memory only, and passed to the
# QNX Software Center on its command line (visible in `ps` on this machine while it runs).
#
# Usage: install-on-ws.sh <qnx-setup-lin.run>
set -euo pipefail

INSTALLER=${1:?usage: install-on-ws.sh <path to the QNX Software Center installer .run>}
QSC_PARENT="$HOME/qnxinstall"
CLT="$QSC_PARENT/qnxsoftwarecenter/qnxsoftwarecenter_clt"
SDP_DIR="$HOME/qnx800"
BASELINE=${SDP_BASELINE:-com.qnx.qnx800}

say()  { printf '\n\033[1;34m==>\033[0m %s\n' "$*"; }
fail() { printf '\033[1;31merror:\033[0m %s\n' "$*" >&2; exit 1; }

[ -f "$INSTALLER" ] || fail "installer not found: $INSTALLER"
case "$(uname -m)" in x86_64) ;; *) fail "QNX SDP 8.0 hosts must be x86_64, this is $(uname -m)" ;; esac

say "Preconditions"
df -h "$HOME" | awk 'NR==2 {print "free disk: " $4}'
echo "Before this works you need, in your myQNX account (https://www.qnx.com/account):"
echo "  1. a QNX SDP 8.0 license (for example the non-commercial QNX Everywhere one) accepted"
echo "     in the myQNX License Manager and deployed to your own account;"
echo "  2. a license that allows installing the SDP on a cloud virtual machine."
echo
echo "Running the installer below accepts the QNX Software Center license terms (EULA) for you."
read -r -p "Have you read them and do you accept? Type yes to continue: " answer
[ "$answer" = yes ] || fail "cancelled"

read -r -p "myQNX user name: " MYQNX_USER
read -r -s -p "myQNX password (not echoed): " MYQNX_PASSWORD
echo
[ -n "$MYQNX_USER" ] && [ -n "$MYQNX_PASSWORD" ] || fail "user name and password are required"
creds=(-myqnx.user="$MYQNX_USER" -myqnx.password="$MYQNX_PASSWORD")

if [ ! -x "$CLT" ]; then
  say "Installing the QNX Software Center into $QSC_PARENT"
  mkdir -p "$HOME/.qnx" "$QSC_PARENT"
  chmod a+x "$INSTALLER"
  "$INSTALLER" force-override disable-auto-start agree-to-license-terms "$QSC_PARENT"
  [ -x "$CLT" ] || fail "the installer did not create $CLT"
else
  say "The QNX Software Center is already installed"
fi

say "Activating your license"
"$CLT" -syncLicenseKeys "${creds[@]}" -activateAll -listLicenseKeys

say "Reading the package catalogue"
"$CLT" -mirror "${creds[@]}"
catalogue=$("$CLT" -listAccessible "${creds[@]}")
if ! grep -q "$BASELINE" <<<"$catalogue"; then
  echo "Package $BASELINE is not accessible to your account. Packages that mention QNX 8:" >&2
  grep -i -E 'qnx ?8|qnx800|sdp' <<<"$catalogue" | awk 'NR<=20' >&2 || true
  fail "no QNX SDP 8.0 package: check that the license is deployed to your account, or set SDP_BASELINE to the right id and run again"
fi

if [ -d "$SDP_DIR" ] && [ -n "$(ls -A "$SDP_DIR" 2>/dev/null)" ]; then
  say "$SDP_DIR already holds an installation; leaving it as it is (delete it to reinstall)"
else
  say "Installing $BASELINE into $SDP_DIR (this downloads several GB; 10 to 30 minutes)"
  "$CLT" -destination "$SDP_DIR" -installBaseline "$BASELINE" "${creds[@]}"
fi

[ -f "$SDP_DIR/qnxsdp-env.sh" ] || fail "no $SDP_DIR/qnxsdp-env.sh: the SDP installation is incomplete"

say "Setting up the shell environment"
marker="# QNX SDP 8.0 (added by install-on-ws.sh)"
if ! grep -qF "$marker" "$HOME/.bashrc"; then
  {
    echo "$marker"
    echo "[ -f $SDP_DIR/qnxsdp-env.sh ] && . $SDP_DIR/qnxsdp-env.sh >/dev/null"
  } >> "$HOME/.bashrc"
fi
set +u
# shellcheck disable=SC1091
. "$SDP_DIR/qnxsdp-env.sh" >/dev/null
set -u

say "Building a test program for the QNX target (aarch64le)"
work=$(mktemp -d)
cat > "$work/hello.c" <<'EOF'
#include <stdio.h>
#include <sys/utsname.h>

int main(void) {
    struct utsname u;
    uname(&u);
    printf("hello from %s %s on %s\n", u.sysname, u.release, u.machine);
    return 0;
}
EOF
qcc -Vgcc_ntoaarch64le -o "$HOME/hello-qnx" "$work/hello.c"
rm -rf "$work"
file "$HOME/hello-qnx" || true

say "Done: QNX SDP is in $SDP_DIR, test program is $HOME/hello-qnx"
unset MYQNX_PASSWORD
