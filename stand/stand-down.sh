#!/usr/bin/env bash
# Delete the whole stand: schedules, machines with their disks, network, key pair.
# Only resources tagged Project=$PROJECT (or named after it) are touched.
# The budget stays; remove it with ./stand-budget.sh --remove.
# shellcheck source=lib.sh
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"

PURGE_LOCAL=0
while [ $# -gt 0 ]; do
  case "$1" in
    --purge-local) PURGE_LOCAL=1 ;;
    -h|--help) echo "Usage: ./stand-down.sh [--purge-local]  (--purge-local also deletes the local SSH key)"; exit 0 ;;
    *) die "unknown option: $1" ;;
  esac
  shift
done

need aws
log "This permanently deletes the $PROJECT stand in $REGION: all machines and their disks, the network and the key pair."
printf 'Type the project name (%s) to continue: ' "$PROJECT" >&2
read -r answer || true
[ "$answer" = "$PROJECT" ] || die "cancelled, nothing was deleted"

log "Schedules"
ASSUME_YES=1 "$STAND_DIR/stand-schedule.sh" --remove

log "Machines"
ids=$(ids_for $ROLES)   # word splitting is intended
if [ -n "$ids" ]; then
  # shellcheck disable=SC2086
  awsr ec2 terminate-instances --instance-ids $ids >/dev/null
  # shellcheck disable=SC2086
  awsr ec2 wait instance-terminated --instance-ids $ids
  ok "terminated $ids"
fi

log "Network"
pg=$(placement_group)
if ! empty "$pg"; then awsr ec2 delete-placement-group --group-name "$pg"; ok "deleted placement group $pg"; fi

if awsr ec2 describe-key-pairs --key-names "$PROJECT" >/dev/null 2>&1; then
  awsr ec2 delete-key-pair --key-name "$PROJECT"
  ok "deleted key pair $PROJECT"
fi

vpc=$(vpc_id)
if ! empty "$vpc"; then
  for which in admin internal; do
    sg=$(sg_id "$which")
    if ! empty "$sg"; then
      # network interfaces of terminated machines take a moment to disappear
      retry 12 awsr ec2 delete-security-group --group-id "$sg" || die "could not delete security group $sg"
      ok "deleted security group $PROJECT-$which"
    fi
  done
  rt=$(route_table_id)
  if ! empty "$rt"; then
    for assoc in $(awsr ec2 describe-route-tables --route-table-ids "$rt" \
        --query 'RouteTables[0].Associations[?!Main].RouteTableAssociationId' --output text); do
      awsr ec2 disassociate-route-table --association-id "$assoc"
    done
    awsr ec2 delete-route-table --route-table-id "$rt"
    ok "deleted route table $rt"
  fi
  for subnet in "$(subnet_id)" "$(process_subnet_id)"; do
    if ! empty "$subnet"; then
      # network interfaces of terminated machines take a moment to disappear
      retry 12 awsr ec2 delete-subnet --subnet-id "$subnet" || die "could not delete subnet $subnet"
      ok "deleted subnet $subnet"
    fi
  done
  igw=$(igw_id)
  if ! empty "$igw"; then
    awsr ec2 detach-internet-gateway --internet-gateway-id "$igw" --vpc-id "$vpc"
    awsr ec2 delete-internet-gateway --internet-gateway-id "$igw"
    ok "deleted internet gateway $igw"
  fi
  awsr ec2 delete-vpc --vpc-id "$vpc"
  ok "deleted VPC $vpc"
fi

rm -f "$SSH_CONFIG" "$STATE_FILE" "$KNOWN_HOSTS"
if [ "$PURGE_LOCAL" = 1 ]; then rm -f "$KEY_FILE" "$KEY_FILE.pub"; ok "deleted the local SSH key"; fi
ok "stand deleted. Check the budget and the Marketplace subscription in the AWS console if you no longer need them."
