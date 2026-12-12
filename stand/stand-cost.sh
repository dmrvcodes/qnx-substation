#!/usr/bin/env bash
# Cost estimate for the stand. Prices and hours come from config.env.
#   A: the stand also runs during judging (as in the original plan)
#   B: the stand runs only during development; disks are kept until the end of judging
#   C: like B, but every disk is deleted right after the deadline
# shellcheck source=lib.sh
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"

awk -v ws="$PRICE_WS_HOUR" -v qec2="$PRICE_QNX_EC2_HOUR" -v qsw="$PRICE_QNX_SW_HOUR" \
    -v mec2="$PRICE_MU_EC2_HOUR" -v msw="$PRICE_MU_SW_HOUR" -v hmudev="$HOURS_MU_DEV" \
    -v hmuper="$HOURS_MU_PERIOD" -v hmudead="$HOURS_MU_UNTIL_DEADLINE" \
    -v lin="$PRICE_LINUX_HOUR" -v gp3="$PRICE_GP3_GB_MONTH" -v ip="$PRICE_IPV4_HOUR" \
    -v wsgb="$WS_DISK_GB" -v qgb="$QNX_ROOT_GB" -v lgb="$LINUX_DISK_GB" \
    -v hdev="$HOURS_DEV" -v hjud="$HOURS_JUDGING" -v hlin="$HOURS_LINUX" -v hlind="$HOURS_LINUX_DISK" \
    -v hper="$HOURS_PERIOD" -v hdead="$HOURS_UNTIL_DEADLINE" \
    -v hana="$HOURS_ANALYTICS" -v hweek="$HOURS_WEEKEND_SOAK" -v h247="$HOURS_JUDGING_24_7" '
function disk(gb, hours) { return gb * gp3 * hours / 730 }
function row(label, a, b, c) { printf "%-34s %10.2f %10.2f %10.2f\n", label, a, b, c; ta += a; tb += b; tc += c }
BEGIN {
  ha = hdev + hjud; hb = hdev
  hma = hmudev + hjud; hmb = hmudev
  printf "%-34s %10s %10s %10s\n", "item, USD", "A", "B", "C"
  printf "%-34s %10s %10s %10s\n", "hours with ws + relay-qnx on", ha, hb, hb
  printf "%-34s %10s %10s %10s\n", "hours with mu-qnx on (from Dec 9)", hma, hmb, hmb
  row("ws " "m7i.xlarge",              ha * ws,   hb * ws,   hb * ws)
  row("relay-qnx EC2 c7g.xlarge",      ha * qec2, hb * qec2, hb * qec2)
  row("relay-qnx QNX software",        ha * qsw,  hb * qsw,  hb * qsw)
  row("mu-qnx EC2 c8g.large",          hma * mec2, hmb * mec2, hmb * mec2)
  row("mu-qnx QNX software",           hma * msw,  hmb * msw,  hmb * msw)
  row("relay-linux " hlin " h",        hlin * lin, hlin * lin, hlin * lin)
  row("EBS ws " wsgb " GB",            disk(wsgb, hper), disk(wsgb, hper), disk(wsgb, hdead))
  row("EBS relay-qnx " qgb " GB",      disk(qgb, hper),  disk(qgb, hper),  disk(qgb, hdead))
  row("EBS mu-qnx " qgb " GB",         disk(qgb, hmuper), disk(qgb, hmuper), disk(qgb, hmudead))
  row("EBS relay-linux " lgb " GB",    disk(lgb, hlind), disk(lgb, hlind), disk(lgb, hlind))
  row("public IPv4 on ws",             ha * ip,   hb * ip,   hb * ip)
  printf "%-34s %10.2f %10.2f %10.2f\n", "total before tax", ta, tb, tc
  stand = ws + qec2 + qsw + mec2 + msw + ip; linux = lin
  printf "\nMLK Day on in A: +%.2f.  Elastic IP for a stable judge link in A: +%.2f\n", \
    8 * stand, (hper - ha) * ip
  printf "\nAnalytics window add-ons (ws + relay-qnx + mu-qnx running outside 09-17; relay-linux in parallel extra):\n"
  printf "%-46s %8.2f  (+%.2f relay-linux)\n", "one night, " hana " h (stand-schedule.sh --analytics)", hana * stand, hana * linux
  printf "%-46s %8.2f  (+%.2f relay-linux)\n", "weekend, " hweek " h", hweek * stand, hweek * linux
  printf "%-46s %8.2f\n", "around the clock in judging, A only, +" (h247 - hjud) " h", (h247 - hjud) * stand
}'
