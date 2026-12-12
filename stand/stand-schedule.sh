#!/usr/bin/env bash
# Power schedule for ws, relay-qnx and mu-qnx with EventBridge Scheduler (no Lambda needed):
#   dev        weekdays 09:00-17:00 ET until the deadline, final stop Dec 15 at 14:00 ET
#   judging    Jan 15 10:00 ET to Jan 29 17:00 ET, weekdays 09:00-17:00, MLK Day (Jan 18) off
#   guard      daily stop at GUARD_STOP_HOUR ET, in case a machine was started by hand and forgotten
#   analytics  optional: the machines keep running from ANALYTICS_FROM_UTC to ANALYTICS_UNTIL_UTC
#              (evening and guard stops are split around it) for a long soak run
# relay-linux is short-lived and not scheduled.
# shellcheck source=lib.sh
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"

usage() {
  cat <<EOF
Usage: ./stand-schedule.sh [--window dev|judging|all] [--analytics] [--yes]
       ./stand-schedule.sh --list
       ./stand-schedule.sh --remove [--yes]

Default window is dev: the stand runs only during development and the judges
get the video and a recorded dashboard. Use --window all to keep it live for judging too.
--analytics keeps the stand running through the analytics window from config.env
(default: Fri Dec 11 16:30 ET to Sat Dec 12 09:00 ET).
EOF
}

WINDOW=dev
ACTION=create
ANALYTICS=0
while [ $# -gt 0 ]; do
  case "$1" in
    --window) WINDOW=${2:-}; shift ;;
    --analytics) ANALYTICS=1 ;;
    --list) ACTION=list ;;
    --remove) ACTION=remove ;;
    -y|--yes) export ASSUME_YES=1 ;;
    -h|--help) usage; exit 0 ;;
    *) usage; die "unknown option: $1" ;;
  esac
  shift
done
case "$WINDOW" in dev|judging|all) ;; *) die "--window must be dev, judging or all" ;; esac

need aws; need jq
GROUP=$PROJECT
ROLE_NAME=$PROJECT-scheduler

clear_schedules() {
  local names name
  awsr scheduler get-schedule-group --name "$GROUP" >/dev/null 2>&1 || return 0
  names=$(awsr scheduler list-schedules --group-name "$GROUP" --query 'Schedules[].Name' --output text)
  for name in $names; do
    empty "$name" && continue
    awsr scheduler delete-schedule --group-name "$GROUP" --name "$name"
    ok "deleted schedule $name"
  done
}

remove_all() {
  clear_schedules
  if awsr scheduler get-schedule-group --name "$GROUP" >/dev/null 2>&1; then
    awsr scheduler delete-schedule-group --name "$GROUP"
    ok "deleted schedule group $GROUP"
  fi
  if aws iam get-role --role-name "$ROLE_NAME" >/dev/null 2>&1; then
    aws iam delete-role-policy --role-name "$ROLE_NAME" --policy-name start-stop >/dev/null 2>&1 || true
    aws iam delete-role --role-name "$ROLE_NAME"
    ok "deleted IAM role $ROLE_NAME"
  fi
}

if [ "$ACTION" = list ]; then
  awsr scheduler list-schedules --group-name "$GROUP" --query 'Schedules[].[Name,State]' --output table 2>/dev/null \
    || ok "no schedules"
  exit 0
fi

if [ "$ACTION" = remove ]; then
  confirm "Delete all stand schedules and the scheduler IAM role?" || die "cancelled"
  remove_all
  exit 0
fi

local_day_hour() { # epoch -> "<weekday 1-7> <hour>" in SCHEDULE_TZ (BSD date, then GNU date)
  TZ="$SCHEDULE_TZ" date -r "$1" '+%u %H' 2>/dev/null || TZ="$SCHEDULE_TZ" date -d "@$1" '+%u %H'
}

acct=$(account_id)
ids=$(ids_for ws relay-qnx mu-qnx)
[ -n "$ids" ] || die "no ws/relay-qnx/mu-qnx machines; run ./stand-up.sh first"
ids_json=$(printf '%s\n' $ids | jq -R . | jq -sc .)   # word splitting is intended
now=$(now_epoch)
dev_end=$(to_epoch "$DEV_RECURRING_END_UTC")
judging_from=$(to_epoch "$JUDGING_STOP_FROM_UTC")
judging_end=$(to_epoch "$JUDGING_END_UTC")
dev_open=0; judging_open=0
if [ "$WINDOW" != judging ] && [ "$now" -lt "$dev_end" ]; then dev_open=1; fi
if [ "$WINDOW" != dev ] && [ "$now" -lt "$judging_end" ]; then judging_open=1; fi
if [ "$WINDOW" = dev ] && [ "$dev_open" = 0 ]; then
  die "the development window has ended; use --window judging"
fi

analytics_stop_needed=1
if [ "$ANALYTICS" = 1 ]; then
  a_from=$(to_epoch "$ANALYTICS_FROM_UTC")
  a_until=$(to_epoch "$ANALYTICS_UNTIL_UTC")
  [ "$a_until" -gt "$a_from" ] || die "ANALYTICS_UNTIL_UTC must be after ANALYTICS_FROM_UTC"
  [ "$a_until" -gt "$now" ] || die "the analytics window ($ANALYTICS_FROM_UTC to $ANALYTICS_UNTIL_UTC) is already over"
  # No stop at the end of the window when it ends inside scheduled working hours:
  # the regular evening stop of that day takes over.
  read -r end_day end_hour <<< "$(local_day_hour "$a_until")"
  end_hour=$((10#$end_hour))
  if [ "$end_day" -le 5 ] && [ "$end_hour" -ge "$WORK_START_HOUR" ] && [ "$end_hour" -lt "$WORK_STOP_HOUR" ]; then
    if { [ "$dev_open" = 1 ] && [ "$a_until" -lt "$dev_end" ]; } ||
       { [ "$judging_open" = 1 ] && [ "$a_until" -gt "$judging_from" ] && [ "$a_until" -lt "$judging_end" ]; }; then
      analytics_stop_needed=0
    fi
  fi
  a_hours=$(( (a_until - a_from) / 3600 ))
fi

cat >&2 <<EOF
Machines: $ids
Time zone: $SCHEDULE_TZ
$( if [ "$dev_open" = 1 ]; then echo "  dev:       weekdays ${WORK_START_HOUR}:00 start, ${WORK_STOP_HOUR}:00 stop, final stop $DEV_FINAL_STOP_LOCAL"; fi )
$( if [ "$judging_open" = 1 ]; then echo "  judging:   start $JUDGING_FIRST_START_LOCAL, then weekdays from Jan 19 (MLK Day off) until Jan 29 ${WORK_STOP_HOUR}:00"; fi )
$( if [ -n "$GUARD_STOP_HOUR" ]; then echo "  guard:     stop every day at ${GUARD_STOP_HOUR}:00"; fi )
$( if [ "$ANALYTICS" = 1 ]; then echo "  analytics: running from $ANALYTICS_FROM_UTC to $ANALYTICS_UNTIL_UTC (UTC, about ${a_hours} h, \$$(awk -v h="$a_hours" -v p="$PRICE_WS_HOUR $PRICE_QNX_EC2_HOUR $PRICE_QNX_SW_HOUR $PRICE_MU_EC2_HOUR $PRICE_MU_SW_HOUR $PRICE_IPV4_HOUR" 'BEGIN{split(p,a," "); printf "%.2f", h*(a[1]+a[2]+a[3]+a[4]+a[5]+a[6])}') at most)"; fi )
Existing schedules in group $GROUP are replaced.
This also creates the IAM role $ROLE_NAME (start/stop only for instances tagged Project=$PROJECT).
EOF
confirm "Create the schedules?" || die "cancelled"

log "IAM role for EventBridge Scheduler"
trust=$(jq -nc --arg acct "$acct" '{
  Version: "2012-10-17",
  Statement: [{Effect: "Allow", Principal: {Service: "scheduler.amazonaws.com"}, Action: "sts:AssumeRole",
               Condition: {StringEquals: {"aws:SourceAccount": $acct}}}]}')
policy=$(jq -nc --arg acct "$acct" --arg region "$REGION" --arg project "$PROJECT" '{
  Version: "2012-10-17",
  Statement: [{Effect: "Allow", Action: ["ec2:StartInstances", "ec2:StopInstances"],
               Resource: ("arn:aws:ec2:" + $region + ":" + $acct + ":instance/*"),
               Condition: {StringEquals: {"aws:ResourceTag/Project": $project}}}]}')
if ! aws iam get-role --role-name "$ROLE_NAME" >/dev/null 2>&1; then
  aws iam create-role --role-name "$ROLE_NAME" --assume-role-policy-document "$trust" \
    --tags "Key=Project,Value=$PROJECT" >/dev/null
  ok "created role $ROLE_NAME"
fi
aws iam put-role-policy --role-name "$ROLE_NAME" --policy-name start-stop --policy-document "$policy"
ROLE_ARN=$(aws iam get-role --role-name "$ROLE_NAME" --query Role.Arn --output text)

awsr scheduler get-schedule-group --name "$GROUP" >/dev/null 2>&1 \
  || awsr scheduler create-schedule-group --name "$GROUP" --tags "Key=Project,Value=$PROJECT" >/dev/null
# Start from a clean group so that split schedules never coexist with older unsplit ones.
clear_schedules

# schedule <name> <expression> <start|stop> [start-date-utc] [end-date-utc] [time zone]
schedule() {
  local name=$1 expr=$2 action=$3 from=${4:-} until=${5:-} tz=${6:-$SCHEDULE_TZ} target
  target=$(jq -nc --arg arn "arn:aws:scheduler:::aws-sdk:ec2:${action}Instances" --arg role "$ROLE_ARN" \
    --argjson ids "$ids_json" '{Arn: $arn, RoleArn: $role, Input: ({InstanceIds: $ids} | tojson)}')
  awsr scheduler delete-schedule --group-name "$GROUP" --name "$name" >/dev/null 2>&1 || true
  set -- scheduler create-schedule --group-name "$GROUP" --name "$name" \
    --schedule-expression "$expr" --schedule-expression-timezone "$tz" \
    --flexible-time-window Mode=OFF --target "$target" --state ENABLED
  if [ -n "$from" ]; then set -- "$@" --start-date "$from"; fi
  if [ -n "$until" ]; then set -- "$@" --end-date "$until"; fi
  # A fresh IAM role takes a few seconds to become usable.
  retry 6 awsr "$@" >/dev/null || die "could not create schedule $name"
  ok "$name  $expr${from:+  from $from}${until:+  until $until}"
}

# A recurring stop must not fire inside the analytics window, so it is split in two around it.
# stop_schedule <name> <expression> <start-date-utc or empty> <end-date-utc>
stop_schedule() {
  local name=$1 expr=$2 from=$3 until=$4 f u
  if [ "$ANALYTICS" = 1 ]; then
    f=$now
    if [ -n "$from" ]; then f=$(to_epoch "$from"); fi
    u=$(to_epoch "$until")
    if [ "$a_from" -lt "$u" ] && [ "$a_until" -gt "$f" ]; then
      if [ "$a_from" -gt "$f" ] && [ "$a_from" -gt "$now" ]; then
        schedule "$name-a" "$expr" stop "$from" "$ANALYTICS_FROM_UTC"
      fi
      if [ "$a_until" -lt "$u" ]; then
        schedule "$name-b" "$expr" stop "$ANALYTICS_UNTIL_UTC" "$until"
      fi
      return 0
    fi
  fi
  schedule "$name" "$expr" stop "$from" "$until"
}

log "Schedules (group $GROUP)"
weekday_start="cron(0 $WORK_START_HOUR ? * MON-FRI *)"
weekday_stop="cron(0 $WORK_STOP_HOUR ? * MON-FRI *)"
if [ "$dev_open" = 1 ]; then
  schedule dev-start "$weekday_start" start "" "$DEV_RECURRING_END_UTC"
  stop_schedule dev-stop "$weekday_stop" "" "$DEV_RECURRING_END_UTC"
  schedule dev-final-stop "at($DEV_FINAL_STOP_LOCAL)" stop
fi
if [ "$judging_open" = 1 ]; then
  if [ "$now" -lt "$(to_epoch "$JUDGING_START_FROM_UTC")" ]; then
    schedule judging-first-start "at($JUDGING_FIRST_START_LOCAL)" start
  fi
  schedule judging-start "$weekday_start" start "$JUDGING_START_FROM_UTC" "$JUDGING_END_UTC"
  stop_schedule judging-stop "$weekday_stop" "$JUDGING_STOP_FROM_UTC" "$JUDGING_END_UTC"
fi
if [ -n "$GUARD_STOP_HOUR" ]; then
  if [ "$judging_open" = 1 ]; then guard_end=$JUDGING_END_UTC; else guard_end=$DEV_RECURRING_END_UTC; fi
  stop_schedule guard-stop "cron(0 $GUARD_STOP_HOUR * * ? *)" "" "$guard_end"
fi
if [ "$ANALYTICS" = 1 ]; then
  if [ "$a_from" -gt "$now" ]; then
    schedule analytics-start "at(${ANALYTICS_FROM_UTC%Z})" start "" "" UTC
  fi
  if [ "$analytics_stop_needed" = 1 ]; then
    schedule analytics-stop "at(${ANALYTICS_UNTIL_UTC%Z})" stop "" "" UTC
  else
    ok "analytics window ends in working hours; the regular evening stop takes over"
  fi
fi
ok "done; list them with ./stand-schedule.sh --list"
