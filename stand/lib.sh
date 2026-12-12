#!/usr/bin/env bash
# Shared helpers for the QNX substation AWS stand scripts.
# Written for bash 3.2 (stock macOS) and newer: no associative arrays, no mapfile.
set -euo pipefail

STAND_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=config.env
. "$STAND_DIR/config.env"

STATE_DIR="$STAND_DIR/.stand"
STATE_FILE="$STATE_DIR/state.env"
SSH_CONFIG="$STATE_DIR/ssh_config"
KNOWN_HOSTS="$STATE_DIR/known_hosts"
KEY_FILE="$STATE_DIR/id_stand"
mkdir -p "$STATE_DIR"
chmod 700 "$STATE_DIR"
export AWS_PAGER=""

ROLES="ws relay-qnx mu-qnx relay-linux"

log()  { printf '\033[1;34m==>\033[0m %s\n' "$*" >&2; }
ok()   { printf '\033[1;32m  ok\033[0m %s\n' "$*" >&2; }
warn() { printf '\033[1;33mwarning:\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31merror:\033[0m %s\n' "$*" >&2; exit 1; }

need() { command -v "$1" >/dev/null 2>&1 || die "'$1' is required but not installed"; }

# Every AWS call of the stand goes through the project's aws.sh, which pins this project's credentials
# and refuses to run against any other account. The function below shadows the aws binary for all
# scripts that source this file, so a call that forgets the wrapper is still routed through it.
AWS_WRAPPER=$(cd "$STAND_DIR/.." && pwd)/aws.sh
command -v aws >/dev/null 2>&1 || die "the AWS CLI is not installed"
[ -x "$AWS_WRAPPER" ] || die "$AWS_WRAPPER is missing or not executable"
aws() { "$AWS_WRAPPER" "$@"; }

awsr() { aws --region "$REGION" "$@"; }

# The AWS CLI prints "None" for an empty text result.
empty() { [ -z "${1:-}" ] || [ "$1" = "None" ] || [ "$1" = "null" ]; }

retry() { # retry <attempts> <command...>
  local attempts=$1 i=1
  shift
  until "$@"; do
    [ "$i" -ge "$attempts" ] && return 1
    i=$((i + 1))
    sleep 5
  done
}

confirm() { # confirm "question"; ASSUME_YES=1 skips the prompt
  [ "${ASSUME_YES:-0}" = 1 ] && return 0
  local answer
  printf '%s [y/N] ' "$1" >&2
  read -r answer || true
  case "$answer" in y|Y|yes|YES) return 0 ;; *) return 1 ;; esac
}

state_get() {
  [ -f "$STATE_FILE" ] || return 0
  grep -E "^$1=" "$STATE_FILE" | tail -n 1 | cut -d= -f2- || true
}

state_set() {
  local tmp
  tmp=$(mktemp "$STATE_DIR/.state.XXXXXX")
  if [ -f "$STATE_FILE" ]; then grep -vE "^$1=" "$STATE_FILE" > "$tmp" || true; fi
  printf '%s=%s\n' "$1" "$2" >> "$tmp"
  mv "$tmp" "$STATE_FILE"
}

to_epoch() { # to_epoch 2026-12-15T19:00:00Z (BSD date on macOS, GNU date on Linux)
  date -u -j -f '%Y-%m-%dT%H:%M:%SZ' "$1" +%s 2>/dev/null || date -u -d "$1" +%s
}

now_epoch() { date -u +%s; }

tagspec() { # tagspec <resource-type> <name> [role]
  local tags="{Key=Project,Value=$PROJECT},{Key=Name,Value=$2}"
  if [ -n "${3:-}" ]; then tags="$tags,{Key=Role,Value=$3}"; fi
  printf 'ResourceType=%s,Tags=[%s]' "$1" "$tags"
}

my_cidr() {
  if [ -n "${ADMIN_CIDR:-}" ]; then echo "$ADMIN_CIDR"; return; fi
  local ip
  ip=$(curl -fsS --max-time 10 https://checkip.amazonaws.com | tr -d '[:space:]') \
    || die "cannot detect your public IP; set ADMIN_CIDR=x.x.x.x/32"
  echo "$ip/32"
}

# ---------------------------------------------------------------- lookups

account_id() { awsr sts get-caller-identity --query Account --output text; }

pick_az() {
  if [ -n "${AZ:-}" ]; then echo "$AZ"; return; fi
  local types count
  types="$WS_TYPE,$QNX_TYPE,$MU_TYPE,$LINUX_TYPE"
  count=$(echo "$types" | tr ',' '\n' | sort -u | wc -l | tr -d ' ')
  awsr ec2 describe-instance-type-offerings --location-type availability-zone \
    --filters "Name=instance-type,Values=$types" \
    --query 'InstanceTypeOfferings[].[Location,InstanceType]' --output text |
    sort -u | awk '{print $1}' | uniq -c | awk -v n="$count" '$1 == n {print $2; exit}'
}

qnx_ami() {
  if [ -n "${QNX_AMI_ID:-}" ]; then echo "$QNX_AMI_ID"; return; fi
  awsr ec2 describe-images --owners aws-marketplace \
    --filters "Name=name,Values=$QNX_AMI_NAME_PATTERN" "Name=architecture,Values=arm64" "Name=state,Values=available" \
    --query 'reverse(sort_by(Images,&CreationDate))[0].ImageId' --output text
}

ami_name() { awsr ec2 describe-images --image-ids "$1" --query 'Images[0].Name' --output text; }

ssm_ami() { awsr ssm get-parameter --name "$1" --query Parameter.Value --output text; }

vpc_id() {
  awsr ec2 describe-vpcs --filters "Name=tag:Project,Values=$PROJECT" --query 'Vpcs[0].VpcId' --output text
}

igw_id() {
  awsr ec2 describe-internet-gateways --filters "Name=tag:Project,Values=$PROJECT" \
    --query 'InternetGateways[0].InternetGatewayId' --output text
}

subnet_id() { # station bus subnet
  awsr ec2 describe-subnets --filters "Name=tag:Project,Values=$PROJECT" "Name=tag:Name,Values=$PROJECT-subnet" \
    --query 'Subnets[0].SubnetId' --output text
}

process_subnet_id() { # process bus subnet (R-SV, R-GOOSE)
  awsr ec2 describe-subnets --filters "Name=tag:Project,Values=$PROJECT" "Name=tag:Name,Values=$PROJECT-process" \
    --query 'Subnets[0].SubnetId' --output text
}

# Machines that get a second network interface on the process bus.
on_process_bus() { [ "$PROCESS_BUS" = 1 ] && case "$1" in relay-qnx|mu-qnx|relay-linux) true ;; *) false ;; esac; }

subnet_az() { awsr ec2 describe-subnets --subnet-ids "$1" --query 'Subnets[0].AvailabilityZone' --output text; }

route_table_id() {
  awsr ec2 describe-route-tables --filters "Name=tag:Project,Values=$PROJECT" \
    --query 'RouteTables[0].RouteTableId' --output text
}

sg_id() { # sg_id internal|admin
  local vpc
  vpc=$(vpc_id)
  if empty "$vpc"; then echo None; return; fi
  awsr ec2 describe-security-groups \
    --filters "Name=vpc-id,Values=$vpc" "Name=group-name,Values=$PROJECT-$1" \
    --query 'SecurityGroups[0].GroupId' --output text
}

placement_group() {
  awsr ec2 describe-placement-groups --filters "Name=group-name,Values=$PROJECT-pg" \
    --query 'PlacementGroups[0].GroupName' --output text
}

instance_id() { # instance_id <role>; ignores terminated instances
  awsr ec2 describe-instances \
    --filters "Name=tag:Project,Values=$PROJECT" "Name=tag:Role,Values=$1" \
              "Name=instance-state-name,Values=pending,running,stopping,stopped" \
    --query 'Reservations[].Instances[].InstanceId | [0]' --output text
}

instance_field() { # instance_field <id> <PublicIpAddress|PrivateIpAddress|State.Name>
  awsr ec2 describe-instances --instance-ids "$1" --query "Reservations[0].Instances[0].$2" --output text
}

roles_for() { # roles_for all|ws|qnx|mu|linux
  case "$1" in
    all) echo "$ROLES" ;;
    ws) echo ws ;;
    qnx|relay-qnx) echo relay-qnx ;;
    mu|mu-qnx) echo mu-qnx ;;
    linux|relay-linux) echo relay-linux ;;
    *) die "unknown machine '$1' (use all, ws, qnx, mu or linux)" ;;
  esac
}

ids_for() { # ids_for <roles...>; prints existing instance ids separated by spaces
  local role id ids=""
  for role in "$@"; do
    id=$(instance_id "$role")
    empty "$id" || ids="$ids $id"
  done
  echo "$ids" | sed 's/^ //'
}

# ---------------------------------------------------------------- checks

# A dry run tells whether the account is subscribed to the QNX Marketplace product
# without starting anything.
marketplace_check() { # marketplace_check <ami> [subnet]
  local out
  if [ -n "${2:-}" ]; then
    out=$(awsr ec2 run-instances --dry-run --image-id "$1" --instance-type "$QNX_TYPE" --subnet-id "$2" 2>&1 || true)
  else
    out=$(awsr ec2 run-instances --dry-run --image-id "$1" --instance-type "$QNX_TYPE" 2>&1 || true)
  fi
  case "$out" in
    *DryRunOperation*) ok "QNX Marketplace subscription is active" ;;
    *OptInRequired*) die "subscribe to QNX OS 8.0 in AWS Marketplace first ($QNX_MARKETPLACE_URL), then run this again" ;;
    *) warn "could not confirm the Marketplace subscription: $(echo "$out" | head -n 2 | tr '\n' ' ')" ;;
  esac
}

# ---------------------------------------------------------------- key and instances

ensure_key() {
  local created=0
  if [ ! -f "$KEY_FILE" ]; then
    ssh-keygen -q -t rsa -b 4096 -N '' -C "$PROJECT" -f "$KEY_FILE"
    created=1
  fi
  if awsr ec2 describe-key-pairs --key-names "$PROJECT" >/dev/null 2>&1; then
    if [ "$created" = 1 ]; then
      die "key pair '$PROJECT' already exists in AWS but the local key was just generated; delete it with: ./aws.sh --region $REGION ec2 delete-key-pair --key-name $PROJECT"
    fi
    ok "key pair $PROJECT"
  else
    awsr ec2 import-key-pair --key-name "$PROJECT" --public-key-material "fileb://$KEY_FILE.pub" \
      --tag-specifications "$(tagspec key-pair "$PROJECT")" >/dev/null
    ok "imported key pair $PROJECT ($KEY_FILE)"
  fi
}

# launch_instance <role> <type> <ami> <disk_gb|0 keeps the AMI size> <public 0|1> [user-data file]
launch_instance() {
  local role=$1 type=$2 ami=$3 disk=$4 public=$5 userdata=${6:-}
  local subnet psubnet sg_int sg_admin groups public_json nics root ebs id
  subnet=$(subnet_id)
  sg_int=$(sg_id internal)
  sg_admin=$(sg_id admin)
  empty "$subnet" && die "network is missing; run ./stand-up.sh first"

  groups="\"$sg_int\""
  if [ "$role" = ws ]; then groups="$groups,\"$sg_admin\""; fi
  if [ "$public" = 1 ]; then public_json=true; else public_json=false; fi
  if on_process_bus "$role"; then
    psubnet=$(process_subnet_id)
    empty "$psubnet" && die "process bus subnet is missing; run ./stand-up.sh first"
    [ "$public" = 1 ] && die "$role cannot have a public IP and two network interfaces"
    # eth0: station bus, eth1: process bus. AWS refuses AssociatePublicIpAddress with two interfaces.
    nics="[{\"DeviceIndex\":0,\"SubnetId\":\"$subnet\",\"Groups\":[$groups],\"DeleteOnTermination\":true},"
    nics="$nics{\"DeviceIndex\":1,\"SubnetId\":\"$psubnet\",\"Groups\":[\"$sg_int\"],\"DeleteOnTermination\":true}]"
  else
    nics="[{\"DeviceIndex\":0,\"SubnetId\":\"$subnet\",\"Groups\":[$groups],\"AssociatePublicIpAddress\":$public_json,\"DeleteOnTermination\":true}]"
  fi
  root=$(awsr ec2 describe-images --image-ids "$ami" --query 'Images[0].RootDeviceName' --output text)
  if [ "$disk" -gt 0 ]; then
    ebs="{\"VolumeSize\":$disk,\"VolumeType\":\"gp3\",\"DeleteOnTermination\":true}"
  else
    ebs="{\"VolumeType\":\"gp3\",\"DeleteOnTermination\":true}"
  fi

  set -- ec2 run-instances --image-id "$ami" --instance-type "$type" --key-name "$PROJECT" \
    --network-interfaces "$nics" \
    --block-device-mappings "[{\"DeviceName\":\"$root\",\"Ebs\":$ebs}]" \
    --tag-specifications "$(tagspec instance "$PROJECT-$role" "$role")" "$(tagspec volume "$PROJECT-$role" "$role")" \
      "$(tagspec network-interface "$PROJECT-$role" "$role")" \
    --query 'Instances[0].InstanceId' --output text
  if [ "$USE_PLACEMENT_GROUP" = 1 ]; then set -- "$@" --placement "GroupName=$PROJECT-pg"; fi
  if [ -n "$userdata" ]; then set -- "$@" --user-data "file://$userdata"; fi
  # Ubuntu takes IMDSv2-only. The QNX image is left at the AMI default.
  case "$role" in
    relay-qnx|mu-qnx) ;;
    *) set -- "$@" --metadata-options "HttpTokens=required,HttpEndpoint=enabled" ;;
  esac

  id=$(awsr "$@") || die "could not launch $role. On InsufficientInstanceCapacity retry with USE_PLACEMENT_GROUP=0 or another AZ"
  awsr ec2 wait instance-running --instance-ids "$id"
  ok "$role $id ($type) is running"
  # A new machine may reuse an old private IP; drop stale host keys.
  local ip
  for ip in $(instance_field "$id" PrivateIpAddress) $(instance_field "$id" PublicIpAddress); do
    empty "$ip" || ssh-keygen -R "$ip" -f "$KNOWN_HOSTS" >/dev/null 2>&1 || true
  done
}

ensure_instance() { # same arguments as launch_instance
  local id
  id=$(instance_id "$1")
  if empty "$id"; then
    launch_instance "$@"
  else
    ok "$1 already exists: $id ($(instance_field "$id" State.Name))"
  fi
}

write_ssh_config() {
  local id ws_ip qnx_ip mu_ip linux_ip
  id=$(instance_id ws); ws_ip=None
  empty "$id" || ws_ip=$(instance_field "$id" PublicIpAddress)
  id=$(instance_id relay-qnx); qnx_ip=None
  empty "$id" || qnx_ip=$(instance_field "$id" PrivateIpAddress)
  id=$(instance_id mu-qnx); mu_ip=None
  empty "$id" || mu_ip=$(instance_field "$id" PrivateIpAddress)
  id=$(instance_id relay-linux); linux_ip=None
  empty "$id" || linux_ip=$(instance_field "$id" PrivateIpAddress)

  {
    printf '# Generated by the stand scripts. Usage: ssh -F "%s" <ws|relay-qnx|relay-linux>\n' "$SSH_CONFIG"
    printf 'Host *\n  IdentityFile "%s"\n  IdentitiesOnly yes\n  UserKnownHostsFile "%s"\n' "$KEY_FILE" "$KNOWN_HOSTS"
    printf '  StrictHostKeyChecking accept-new\n  ServerAliveInterval 30\n\n'
    if ! empty "$ws_ip"; then
      printf 'Host ws\n  HostName %s\n  User ubuntu\n\n' "$ws_ip"
    else
      printf '# ws has no public IP right now (stopped?)\n\n'
    fi
    if ! empty "$qnx_ip"; then
      printf 'Host relay-qnx\n  HostName %s\n  User %s\n  ProxyCommand ssh -F "%s" -W %%h:%%p ws\n\n' \
        "$qnx_ip" "$QNX_USER" "$SSH_CONFIG"
    fi
    if ! empty "$mu_ip"; then
      printf 'Host mu-qnx\n  HostName %s\n  User %s\n  ProxyCommand ssh -F "%s" -W %%h:%%p ws\n\n' \
        "$mu_ip" "$QNX_USER" "$SSH_CONFIG"
    fi
    if ! empty "$linux_ip"; then
      printf 'Host relay-linux\n  HostName %s\n  User ubuntu\n  ProxyCommand ssh -F "%s" -W %%h:%%p ws\n\n' \
        "$linux_ip" "$SSH_CONFIG"
    fi
  } > "$SSH_CONFIG"
  chmod 600 "$SSH_CONFIG"
}

hourly_cost_note() {
  echo "Running cost per hour: ws \$$PRICE_WS_HOUR; relay-qnx \$$PRICE_QNX_EC2_HOUR EC2 + \$$PRICE_QNX_SW_HOUR QNX;" \
    "mu-qnx \$$PRICE_MU_EC2_HOUR EC2 + \$$PRICE_MU_SW_HOUR QNX; relay-linux \$$PRICE_LINUX_HOUR"
}
