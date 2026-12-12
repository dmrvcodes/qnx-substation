#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds r_sv_pub, r_sv_sub, r_goose_pub and r_goose_sub for QNX from the upstream R-SV and R-GOOSE
# examples: the same programs, with the addresses taken from the command line so that two processes
# can run on one machine or on two.
#   r_*_pub <remote address> [local address]
#   r_*_sub <local address> [multicast group]
# Run it on ws after port/build.sh. Needs the QNX SDP; B (build dir) and T (output dir) can be set.
set -euo pipefail
set +u
# shellcheck disable=SC1090,SC1091
. ~/qnx800/qnxsdp-env.sh >/dev/null
set -u
S=~/src/libiec61850; B=${B:-~/build/libiec61850-qnx}; T=${T:-~/rsv-test}
rm -rf "$T"; mkdir -p "$T"; cd "$T"
cp "$S"/examples/rsv_publisher_example/r_sv_publisher_example.c pub.c
cp "$S"/examples/rsv_subscriber_example/r_sv_subscriber_example.c sub.c
cp "$S"/examples/r_goose_publisher_example/r_goose_publisher_example.c gpub.c
cp "$S"/examples/r_goose_receiver_example/r_goose_subscriber_example.c gsub.c
python3 - <<'PY'
p=open('pub.c').read()
p=p.replace('RSession_setRemoteAddress(rSession, "230.0.10.10", 102);','RSession_setRemoteAddress(rSession, argc > 1 ? argv[1] : "230.0.10.10", 102);\n        if (argc > 2) RSession_setLocalAddress(rSession, argv[2], -1);\n        setvbuf(stdout, NULL, _IOLBF, 0);')
open('pub.c','w').write(p)
s=open('sub.c').read()
s=s.replace('RSession_setLocalAddress(rSession, "0.0.0.0", 102);','RSession_setLocalAddress(rSession, argc > 1 ? argv[1] : "0.0.0.0", 102);\n        setvbuf(stdout, NULL, _IOLBF, 0);')
s=s.replace('RSession_addMulticastGroup(rSession, "230.0.10.10");','if (argc > 2) RSession_addMulticastGroup(rSession, argv[2]);')
open('sub.c','w').write(s)
g=open('gpub.c').read()
g=g.replace('RSession_setRemoteAddress(rSession, dstAddress, 102);','RSession_setRemoteAddress(rSession, dstAddress, 102);\n        if (argc > 2) RSession_setLocalAddress(rSession, argv[2], -1);\n        setvbuf(stdout, NULL, _IOLBF, 0);')
open('gpub.c','w').write(g)
r=open('gsub.c').read()
r=r.replace('RSession_setLocalAddress(sessionP, "0.0.0.0", 102);','RSession_setLocalAddress(sessionP, argc > 1 ? argv[1] : "0.0.0.0", 102);\n        setvbuf(stdout, NULL, _IOLBF, 0);')
r=r.replace('RSession_addMulticastGroup(sessionP, "230.0.10.11");','if (argc > 2) RSession_addMulticastGroup(sessionP, argv[2]);')
r=r.replace('GooseSubscriber_setAppId(subscriber, 1000);','GooseSubscriber_setAppId(subscriber, 0x4001); /* the publisher example uses 0x4001 */')
open('gsub.c','w').write(r)
PY
INC="-I$B/config -I$S/src/common/inc -I$S/src/goose -I$S/src/sampled_values -I$S/src/r_session -I$S/hal/inc -I$S/src/hal/inc -I$S/src/iec61850/inc -I$S/src/mms/inc -I$S/src/logging -I$S/src/mms/iso_mms/common -I$S/src/iec61850/inc_private -I$S/src/mms/inc_private -I$S/src/mms/iso_mms/asn1c"
for pair in pub:r_sv_pub sub:r_sv_sub gpub:r_goose_pub gsub:r_goose_sub; do
  # shellcheck disable=SC2086
  qcc -Vgcc_ntoaarch64le -O2 $INC -o "${pair#*:}" "${pair%%:*}.c" "$B/src/libiec61850.a" "$B/hal/libhal.a" -lm -lsocket
done
ls -l r_sv_pub r_sv_sub r_goose_pub r_goose_sub
