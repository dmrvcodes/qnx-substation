#!/usr/bin/env bash
# Monthly AWS Budget with e-mail alerts at 50/80/100% of actual spend and 100% of forecast.
# The budget covers the whole account (Marketplace software fees included).
# shellcheck source=lib.sh
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"

usage() {
  cat <<EOF
Usage: BUDGET_EMAIL=you@example.com ./stand-budget.sh [--amount USD] [--yes]
       ./stand-budget.sh --remove [--yes]
EOF
}

ACTION=create
while [ $# -gt 0 ]; do
  case "$1" in
    --amount) BUDGET_MONTHLY_USD=${2:-}; shift ;;
    --remove) ACTION=remove ;;
    -y|--yes) export ASSUME_YES=1 ;;
    -h|--help) usage; exit 0 ;;
    *) usage; die "unknown option: $1" ;;
  esac
  shift
done

need aws; need jq
acct=$(account_id)
NAME=$PROJECT

exists() { aws budgets describe-budget --account-id "$acct" --budget-name "$NAME" >/dev/null 2>&1; }

if [ "$ACTION" = remove ]; then
  exists || { ok "no budget named $NAME"; exit 0; }
  confirm "Delete budget $NAME?" || die "cancelled"
  aws budgets delete-budget --account-id "$acct" --budget-name "$NAME"
  ok "deleted budget $NAME"
  exit 0
fi

[ -n "$BUDGET_EMAIL" ] || { usage; die "set BUDGET_EMAIL (in config.env or the environment)"; }
echo "Budget $NAME: \$$BUDGET_MONTHLY_USD per month for the whole account, alerts to $BUDGET_EMAIL" >&2
confirm "Create it?" || die "cancelled"

budget=$(jq -nc --arg name "$NAME" --arg amount "$BUDGET_MONTHLY_USD" \
  '{BudgetName: $name, BudgetLimit: {Amount: $amount, Unit: "USD"}, TimeUnit: "MONTHLY", BudgetType: "COST"}')
notifications=$(jq -nc --arg email "$BUDGET_EMAIL" '
  def alert(kind; pct): {
    Notification: {NotificationType: kind, ComparisonOperator: "GREATER_THAN", Threshold: pct, ThresholdType: "PERCENTAGE"},
    Subscribers: [{SubscriptionType: "EMAIL", Address: $email}]};
  [alert("ACTUAL"; 50), alert("ACTUAL"; 80), alert("ACTUAL"; 100), alert("FORECASTED"; 100)]')

if exists; then
  aws budgets delete-budget --account-id "$acct" --budget-name "$NAME"
fi
aws budgets create-budget --account-id "$acct" --budget "$budget" --notifications-with-subscribers "$notifications"
ok "budget $NAME created; AWS sends a confirmation only when a threshold is crossed"
