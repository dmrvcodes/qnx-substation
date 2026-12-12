#!/usr/bin/env bash
# Create the AWS stand: network, SSH key, ws, relay-qnx and mu-qnx (and relay-linux with --with-linux).
# Safe to run again: existing pieces are found by their Project tag and kept.
# shellcheck source=lib.sh
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"

usage() {
  cat <<EOF
Usage: ./stand-up.sh [--with-linux] [--without-mu] [--yes]

  --with-linux  also create relay-linux (Linux baseline on the same hardware)
  --without-mu  skip mu-qnx (second QNX node: merging unit and breaker IED)
  --yes         do not ask for confirmation
EOF
}

WITH_LINUX=0
WITH_MU=1
while [ $# -gt 0 ]; do
  case "$1" in
    --with-linux) WITH_LINUX=1 ;;
    --without-mu) WITH_MU=0 ;;
    -y|--yes) export ASSUME_YES=1 ;;
    -h|--help) usage; exit 0 ;;
    *) usage; die "unknown option: $1" ;;
  esac
  shift
done

need aws; need jq; need ssh; need ssh-keygen; need curl

ensure_network() {
  local vpc igw subnet psubnet az rt sg_int sg_admin cidr
  vpc=$(vpc_id)
  if empty "$vpc"; then
    vpc=$(awsr ec2 create-vpc --cidr-block "$VPC_CIDR" \
      --tag-specifications "$(tagspec vpc "$PROJECT-vpc")" --query Vpc.VpcId --output text)
    awsr ec2 wait vpc-available --vpc-ids "$vpc"
    awsr ec2 modify-vpc-attribute --vpc-id "$vpc" --enable-dns-hostnames '{"Value":true}'
    ok "created VPC $vpc ($VPC_CIDR)"
  else
    ok "VPC $vpc"
  fi

  igw=$(igw_id)
  if empty "$igw"; then
    igw=$(awsr ec2 create-internet-gateway \
      --tag-specifications "$(tagspec internet-gateway "$PROJECT-igw")" \
      --query InternetGateway.InternetGatewayId --output text)
    awsr ec2 attach-internet-gateway --internet-gateway-id "$igw" --vpc-id "$vpc"
    ok "created internet gateway $igw"
  else
    ok "internet gateway $igw"
  fi

  subnet=$(subnet_id)
  if empty "$subnet"; then
    az=$(pick_az)
    empty "$az" && die "no zone in $REGION offers $WS_TYPE, $QNX_TYPE, $MU_TYPE and $LINUX_TYPE together; set AZ"
    subnet=$(awsr ec2 create-subnet --vpc-id "$vpc" --cidr-block "$SUBNET_CIDR" --availability-zone "$az" \
      --tag-specifications "$(tagspec subnet "$PROJECT-subnet")" --query Subnet.SubnetId --output text)
    ok "created subnet $subnet in $az"
  else
    az=$(subnet_az "$subnet")
    ok "subnet $subnet in $az"
  fi

  if [ "$PROCESS_BUS" = 1 ]; then
    psubnet=$(process_subnet_id)
    if empty "$psubnet"; then
      # Same zone as the station subnet; no route to the internet (main route table, local only).
      psubnet=$(awsr ec2 create-subnet --vpc-id "$vpc" --cidr-block "$PROCESS_SUBNET_CIDR" --availability-zone "$az" \
        --tag-specifications "$(tagspec subnet "$PROJECT-process")" --query Subnet.SubnetId --output text)
      ok "created process bus subnet $psubnet ($PROCESS_SUBNET_CIDR)"
    else
      ok "process bus subnet $psubnet"
    fi
  fi

  rt=$(route_table_id)
  if empty "$rt"; then
    rt=$(awsr ec2 create-route-table --vpc-id "$vpc" \
      --tag-specifications "$(tagspec route-table "$PROJECT-rt")" --query RouteTable.RouteTableId --output text)
    awsr ec2 create-route --route-table-id "$rt" --destination-cidr-block 0.0.0.0/0 --gateway-id "$igw" >/dev/null
    awsr ec2 associate-route-table --route-table-id "$rt" --subnet-id "$subnet" >/dev/null
    ok "created route table $rt"
  else
    ok "route table $rt"
  fi

  sg_int=$(sg_id internal)
  if empty "$sg_int"; then
    sg_int=$(awsr ec2 create-security-group --group-name "$PROJECT-internal" --vpc-id "$vpc" \
      --description "All traffic between the stand machines" \
      --tag-specifications "$(tagspec security-group "$PROJECT-internal")" --query GroupId --output text)
    awsr ec2 authorize-security-group-ingress --group-id "$sg_int" \
      --ip-permissions "IpProtocol=-1,UserIdGroupPairs=[{GroupId=$sg_int}]" >/dev/null
    ok "created security group $PROJECT-internal ($sg_int)"
  else
    ok "security group $PROJECT-internal ($sg_int)"
  fi

  sg_admin=$(sg_id admin)
  if empty "$sg_admin"; then
    cidr=$(my_cidr)
    sg_admin=$(awsr ec2 create-security-group --group-name "$PROJECT-admin" --vpc-id "$vpc" \
      --description "SSH to ws from the admin address" \
      --tag-specifications "$(tagspec security-group "$PROJECT-admin")" --query GroupId --output text)
    awsr ec2 authorize-security-group-ingress --group-id "$sg_admin" --protocol tcp --port 22 --cidr "$cidr" >/dev/null
    state_set ADMIN_CIDR "$cidr"
    ok "created security group $PROJECT-admin ($sg_admin): SSH from $cidr"
  else
    ok "security group $PROJECT-admin ($sg_admin)"
  fi

  if [ "$USE_PLACEMENT_GROUP" = 1 ]; then
    if empty "$(placement_group)"; then
      awsr ec2 create-placement-group --group-name "$PROJECT-pg" --strategy cluster \
        --tag-specifications "$(tagspec placement-group "$PROJECT-pg")" >/dev/null
      ok "created cluster placement group $PROJECT-pg"
    else
      ok "placement group $PROJECT-pg"
    fi
  fi
}

log "Checking AWS access in $REGION"
acct=$(account_id) || die "AWS credentials do not work (aws sts get-caller-identity failed)"
ok "account $acct"

qnx_image=$(qnx_ami)
empty "$qnx_image" && die "no QNX OS 8.0 image found in $REGION; set QNX_AMI_ID"
ok "QNX image $qnx_image ($(ami_name "$qnx_image"))"
ws_image=$(ssm_ami "$WS_AMI_PARAM")
ok "ws image $ws_image (Ubuntu 22.04 x86_64)"
linux_image=""
if [ "$WITH_LINUX" = 1 ]; then
  linux_image=$(ssm_ami "$LINUX_AMI_PARAM")
  ok "relay-linux image $linux_image (Ubuntu 24.04 arm64)"
fi

cat >&2 <<EOF

This creates in $REGION:
  network   VPC $VPC_CIDR: station bus $SUBNET_CIDR$( if [ "$PROCESS_BUS" = 1 ]; then echo ", process bus $PROCESS_SUBNET_CIDR (no internet)"; fi );
            security groups, cluster placement group
  ws        $WS_TYPE, ${WS_DISK_GB} GB gp3, public IP (SSH from your address only)
  relay-qnx $QNX_TYPE, QNX OS 8.0 from AWS Marketplace, private IPs only
$( if [ "$WITH_MU" = 1 ]; then echo "  mu-qnx    $MU_TYPE, QNX OS 8.0 from AWS Marketplace, private IPs only"; fi )
$( if [ "$WITH_LINUX" = 1 ]; then echo "  relay-linux $LINUX_TYPE, ${LINUX_DISK_GB} GB gp3, private IPs only (binaries come from ws)"; fi )
$(hourly_cost_note)
The machines start running right away. Stop them with ./stand.sh stop.

EOF
confirm "Create the stand?" || die "cancelled, nothing was created"

log "Network"
ensure_network
log "SSH key"
ensure_key
log "Machines"
marketplace_check "$qnx_image" "$(subnet_id)"
ensure_instance ws "$WS_TYPE" "$ws_image" "$WS_DISK_GB" 1 "$STAND_DIR/cloud-init/ws.yaml"
ensure_instance relay-qnx "$QNX_TYPE" "$qnx_image" 0 0
if [ "$WITH_MU" = 1 ]; then
  ensure_instance mu-qnx "$MU_TYPE" "$qnx_image" 0 0
fi
if [ "$WITH_LINUX" = 1 ]; then
  ensure_instance relay-linux "$LINUX_TYPE" "$linux_image" "$LINUX_DISK_GB" 0 "$STAND_DIR/cloud-init/relay-linux.yaml"
fi
write_ssh_config

cat >&2 <<EOF

Stand is up. Next steps:
  ./stand.sh status                            machines and addresses (ProcessIp = process bus)
  ./stand.sh ssh ws cloud-init status --wait   wait until ws finishes installing packages (~3 min)
  ./stand.sh qnx-check relay-qnx               first login to QNX through ws; does QNX see both interfaces?
  ./stand.sh qnx-check mu-qnx
  ./stand-schedule.sh --analytics              weekday 09:00-17:00 ET schedule plus the Friday night soak
Plain ssh/scp also work:  ssh -F "$SSH_CONFIG" relay-qnx
EOF
