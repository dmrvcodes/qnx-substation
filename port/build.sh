#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds libiec61850 (upstream, plus the QNX patches in port/patches) for QNX OS 8.0 aarch64le.
# Runs on ws, where the QNX SDP is installed (see stand/README.md, "QNX SDP on ws").
#
#   scp -r -F stand/.stand/ssh_config port ws:          # from the repository root
#   ./stand/stand.sh ssh ws 'bash ~/port/build.sh'
#
# Environment:
#   UPSTREAM_REF  upstream commit to build (default: the one the patches were written against)
#   SDP_DIR       QNX SDP location (default: ~/qnx800)
#   SRC, OUT      source checkout and build output directories
#   CMAKE_ARGS    extra arguments for cmake, e.g. "-DDEBUG=ON" for the library's own debug prints
set -euo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
UPSTREAM_URL=https://github.com/mz-automation/libiec61850.git
UPSTREAM_REF=${UPSTREAM_REF:-6e265c54af66ea686453b6d31c4dcce1cf7ad2bd}
MBEDTLS_URL=https://github.com/Mbed-TLS/mbedtls/archive/refs/tags/v3.6.0.tar.gz
SDP_DIR=${SDP_DIR:-$HOME/qnx800}
SRC=${SRC:-$HOME/src/libiec61850}
OUT=${OUT:-$HOME/build/libiec61850-qnx}

say()  { printf '\n\033[1;34m==>\033[0m %s\n' "$*"; }
fail() { printf '\033[1;31merror:\033[0m %s\n' "$*" >&2; exit 1; }

[ -f "$SDP_DIR/qnxsdp-env.sh" ] || fail "QNX SDP not found in $SDP_DIR (run ./stand/sdp-install.sh first)"
set +u
# shellcheck disable=SC1091
. "$SDP_DIR/qnxsdp-env.sh" >/dev/null
set -u
command -v qcc >/dev/null || fail "qcc is not on PATH after sourcing qnxsdp-env.sh"

say "Fetching libiec61850 $UPSTREAM_REF"
if [ ! -d "$SRC/.git" ]; then
  mkdir -p "$SRC"
  git -C "$SRC" init -q
  git -C "$SRC" remote add origin "$UPSTREAM_URL"
fi
rm -rf "$SRC/.git/rebase-apply"   # leftover of an interrupted earlier run
git -C "$SRC" fetch -q --depth 1 origin "$UPSTREAM_REF"
git -C "$SRC" checkout -q -f "$UPSTREAM_REF"
git -C "$SRC" clean -q -fdx -e third_party/mbedtls

say "Applying the QNX patches"
# --keep-cr: hal/CMakeLists.txt upstream has CRLF line endings
git -C "$SRC" -c user.name=build -c user.email=build@localhost am -q --keep-cr "$HERE"/patches/*.patch

if [ ! -d "$SRC/third_party/mbedtls/mbedtls-3.6.0" ]; then
  say "Fetching mbedtls 3.6.0 (R-GOOSE and R-SV need it)"
  curl -fsSL "$MBEDTLS_URL" | tar -xz -C "$SRC/third_party/mbedtls"
fi

say "Configuring"
cmake -S "$SRC" -B "$OUT" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$HERE/toolchain-qnx800-aarch64le.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_EXAMPLES=ON \
  -DCONFIG_INCLUDE_GOOSE_SUPPORT=ON \
  -DCONFIG_IEC61850_R_GOOSE=ON \
  -DCONFIG_IEC61850_R_SMV=ON \
  ${CMAKE_ARGS:-}

say "Building"
cmake --build "$OUT" -j"$(nproc)"

say "Done. Examples that matter for the relay:"
find "$OUT/examples" -maxdepth 2 -type f -perm -u+x \
  \( -name 'rsv_*' -o -name 'r_goose_*' -o -name 'sv_*' -o -name 'goose_*' -o -name 'server_example_basic_io' \) \
  2>/dev/null | sort || true
