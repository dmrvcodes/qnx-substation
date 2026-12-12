#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds protd and mu_sim, on ws, after port/build.sh has built libiec61850 for QNX:
#   ./relay/build.sh qnx     for relay-qnx and mu-qnx (aarch64, QNX SDP)
#   ./relay/build.sh linux   aarch64 Linux binaries for relay-linux (cross-compiled on ws)
#   ./relay/build.sh all     both (default)
#
# Environment:
#   SRC          libiec61850 checkout made by port/build.sh        (default ~/src/libiec61850)
#   SDP_DIR      QNX SDP                                           (default ~/qnx800)
#   BUILD_ROOT   where the builds go                               (default ~/build)
set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(dirname "$HERE")
SRC=${SRC:-$HOME/src/libiec61850}
SDP_DIR=${SDP_DIR:-$HOME/qnx800}
BUILD_ROOT=${BUILD_ROOT:-$HOME/build}
what=${1:-all}

say() { printf '\n\033[1;34m==>\033[0m %s\n' "$*"; }
fail() { printf '\033[1;31merror:\033[0m %s\n' "$*" >&2; exit 1; }

[ -d "$SRC/.git" ] || fail "no libiec61850 checkout in $SRC (run port/build.sh first)"

build_qnx() {
  local lib=$BUILD_ROOT/libiec61850-qnx
  [ -f "$lib/src/libiec61850.a" ] || fail "libiec61850 for QNX is not built (run port/build.sh)"
  set +u
  # shellcheck disable=SC1091
  . "$SDP_DIR/qnxsdp-env.sh" >/dev/null
  set -u
  say "protd and mu_sim for QNX"
  cmake -S "$ROOT" -B "$BUILD_ROOT/relay-qnx" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ROOT/port/toolchain-qnx800-aarch64le.cmake" \
    -DRELAY_WERROR=ON -DRELAY_BUILD_PROTD=ON -DBUILD_TESTING=OFF -DRELAY_BUILD_TOOLS=ON \
    -DLIBIEC61850_SRC="$SRC" -DLIBIEC61850_BUILD="$lib"
  cmake --build "$BUILD_ROOT/relay-qnx"
}

build_linux() {
  local lib=$BUILD_ROOT/libiec61850-linux-aarch64
  local toolchain=$ROOT/relay/toolchain-linux-aarch64.cmake
  command -v aarch64-linux-gnu-gcc >/dev/null || fail "aarch64-linux-gnu-gcc is missing on ws"
  if [ ! -f "$lib/src/libiec61850.a" ]; then
    say "libiec61850 for aarch64 Linux"
    cmake -S "$SRC" -B "$lib" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$toolchain" \
      -DCONFIG_IEC61850_R_GOOSE=ON -DCONFIG_IEC61850_R_SMV=ON -DBUILD_EXAMPLES=OFF
    cmake --build "$lib"
  fi
  say "protd and mu_sim for aarch64 Linux"
  cmake -S "$ROOT" -B "$BUILD_ROOT/relay-linux-aarch64" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$toolchain" \
    -DRELAY_WERROR=ON -DRELAY_BUILD_PROTD=ON -DBUILD_TESTING=OFF \
    -DLIBIEC61850_SRC="$SRC" -DLIBIEC61850_BUILD="$lib"
  cmake --build "$BUILD_ROOT/relay-linux-aarch64"
}

case $what in
  qnx) build_qnx ;;
  linux) build_linux ;;
  all) build_linux; build_qnx ;;
  *) fail "usage: $0 [qnx|linux|all]" ;;
esac

say "Done"
ls -l "$BUILD_ROOT"/relay-*/relay/protd/protd "$BUILD_ROOT"/relay-*/sim/mu_sim 2>/dev/null || true
