#!/usr/bin/env bash
# Day-to-day control of the AWS stand.
# shellcheck source=lib.sh
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"

usage() {
  cat <<EOF
Usage: ./stand.sh <command> [args]

  status                      machines, states and addresses
  start [all|ws|qnx|mu|linux] start machines (default: all that exist)
  stop  [all|ws|qnx|mu|linux] stop machines; disks stay, compute billing stops
  ssh <ws|relay-qnx|mu-qnx|relay-linux> [command]
                              SSH through ws; only ws has a public address
  tunnel [port]               forward localhost:port to the dashboard on ws (default $DASHBOARD_PORT)
  qnx-check [relay-qnx|mu-qnx]
                              log in to QNX and print system facts the project relies on
  sync-time [relay-qnx|mu-qnx]
                              set the QNX clock from this computer (QNX boots at 1970 and has no NTP client)
  qnx-install [relay-qnx|mu-qnx]
                              install stand/qnx/start_script.sh (process bus in its own io-sock) on a QNX machine
  linux-up                    create relay-linux (Linux baseline)
  linux-down                  terminate relay-linux and delete its disk
  allow-my-ip                 point the ws SSH rule at your current public IP
  ssh-config                  rewrite .stand/ssh_config (ws gets a new public IP after each start)
  preflight                   read-only checks: credentials, image, Marketplace subscription
EOF
}

cmd_status() {
  awsr ec2 describe-instances \
    --filters "Name=tag:Project,Values=$PROJECT" "Name=instance-state-name,Values=pending,running,stopping,stopped" \
    --query 'Reservations[].Instances[].{Role:Tags[?Key==`Role`]|[0].Value,Id:InstanceId,Type:InstanceType,State:State.Name,PublicIp:PublicIpAddress,PrivateIp:PrivateIpAddress,ProcessIp:NetworkInterfaces[?Attachment.DeviceIndex==`1`]|[0].PrivateIpAddress}' \
    --output table
  hourly_cost_note
}

cmd_power() { # cmd_power start|stop <which>
  local action=$1 ids
  # shellcheck disable=SC2046
  ids=$(ids_for $(roles_for "$2"))
  [ -n "$ids" ] || die "no machines to $action; run ./stand-up.sh first"
  # $ids is a space-separated list on purpose
  # shellcheck disable=SC2086
  awsr ec2 "$action-instances" --instance-ids $ids >/dev/null
  if [ "$action" = start ]; then
    # shellcheck disable=SC2086
    awsr ec2 wait instance-running --instance-ids $ids
    write_ssh_config
    ok "running: $ids"
  else
    # shellcheck disable=SC2086
    awsr ec2 wait instance-stopped --instance-ids $ids
    ok "stopped: $ids"
  fi
}

cmd_ssh() {
  [ $# -ge 1 ] || die "usage: ./stand.sh ssh <ws|relay-qnx|relay-linux> [command]"
  [ -f "$SSH_CONFIG" ] || write_ssh_config
  grep -q "^Host $1\$" "$SSH_CONFIG" || write_ssh_config
  grep -q "^Host $1\$" "$SSH_CONFIG" || die "$1 is not running or does not exist (./stand.sh status)"
  exec ssh -F "$SSH_CONFIG" "$@"
}

cmd_tunnel() {
  local port=${1:-$DASHBOARD_PORT}
  [ -f "$SSH_CONFIG" ] || write_ssh_config
  log "Dashboard: http://localhost:$port (Ctrl-C to close the tunnel)"
  exec ssh -F "$SSH_CONFIG" -N -L "$port:localhost:$port" ws
}

cmd_qnx_check() {
  local host=${1:-relay-qnx} id pip
  case "$host" in relay-qnx|mu-qnx) ;; *) die "qnx-check works for relay-qnx or mu-qnx" ;; esac
  [ -f "$SSH_CONFIG" ] || write_ssh_config
  grep -q "^Host $host\$" "$SSH_CONFIG" || write_ssh_config
  id=$(instance_id "$host")
  empty "$id" && die "$host does not exist"
  pip=$(awsr ec2 describe-instances --instance-ids "$id" \
    --query 'Reservations[0].Instances[0].NetworkInterfaces[?Attachment.DeviceIndex==`1`]|[0].PrivateIpAddress' --output text)
  log "Logging in to $host through ws (on the very first boot QNX may ask for new passwords; see README)"
  ssh -F "$SSH_CONFIG" "$host" '
    echo "--- system";        uname -a
    echo "--- cpus";          pidin info 2>&1
    echo "--- network";       ifconfig
    echo "--- disks";         mount; df -h / 2>/dev/null
    echo "--- raw ethernet";  ls -l /dev/bpf* 2>/dev/null || echo "no /dev/bpf"
    echo "--- autostart";     ls -l /var/start_script.sh /etc/slm/slm.conf 2>&1
    echo "--- io-sock";       pidin -p io-sock arg 2>&1
  '
  if empty "$pip"; then
    warn "$host has no process bus interface (PROCESS_BUS=0?)"
  else
    log "Process bus check: AWS gave the second interface $pip. QNX must show it above with that address."
    log "If it is missing, the day-1 task is to bring it up, ideally in a second io-sock instance (see PLAN)."
  fi
}

cmd_qnx_install() {
  local host=${1:-relay-qnx}
  case "$host" in relay-qnx|mu-qnx) ;; *) die "qnx-install works for relay-qnx or mu-qnx" ;; esac
  [ -f "$SSH_CONFIG" ] || write_ssh_config
  grep -q "^Host $host\$" "$SSH_CONFIG" || write_ssh_config
  grep -q "^Host $host\$" "$SSH_CONFIG" || die "$host is not running or does not exist (./stand.sh status)"
  scp -F "$SSH_CONFIG" -q "$STAND_DIR/qnx/start_script.sh" "root@$host:/var/start_script.sh" \
    || die "could not copy the boot script to $host (is root SSH by key enabled?)"
  ssh -F "$SSH_CONFIG" -l root "$host" "chmod 755 /var/start_script.sh && sh -n /var/start_script.sh" \
    || die "the boot script on $host has a syntax error"
  # The process-bus stack runs above protd (50) so that busy real-time threads (up to 50) cannot starve it:
  # at the default 21 a priority-30 busy loop on every CPU stops every packet (results/hog-test.txt).
  scp -F "$SSH_CONFIG" -q "$STAND_DIR/qnx/pb-io-sock.conf" "root@$host:/var/pb-io-sock.conf" \
    || die "could not copy the process-bus stack settings to $host"
  ok "/var/start_script.sh installed on $host; it moves ena1 into a second io-sock on the next boot (log: /tmp/stack2.log)"
}

cmd_sync_time() {
  local host=${1:-relay-qnx} stamp
  case "$host" in relay-qnx|mu-qnx) ;; *) die "sync-time works for relay-qnx or mu-qnx" ;; esac
  [ -f "$SSH_CONFIG" ] || write_ssh_config
  grep -q "^Host $host\$" "$SSH_CONFIG" || write_ssh_config
  grep -q "^Host $host\$" "$SSH_CONFIG" || die "$host is not running or does not exist (./stand.sh status)"
  stamp=$(date -u +%m%d%H%M%Y.%S)
  # root logs in by key; see "QNX first login" in the README
  ssh -F "$SSH_CONFIG" -l root "$host" "date -u $stamp >/dev/null && date -u" \
    || die "could not set the clock on $host (is root SSH by key enabled?)"
  ok "$host clock set; accurate to about a second, enough for logs but not for one-way latency between machines"
  warn "the clock goes back to 1970 after every stop/start; run this command again after starting"
}

cmd_linux_up() {
  local image
  image=$(ssm_ami "$LINUX_AMI_PARAM")
  echo "relay-linux: $LINUX_TYPE, ${LINUX_DISK_GB} GB gp3, private IPs only, \$$PRICE_LINUX_HOUR per hour while running" >&2
  confirm "Create relay-linux?" || die "cancelled"
  ensure_instance relay-linux "$LINUX_TYPE" "$image" "$LINUX_DISK_GB" 0 "$STAND_DIR/cloud-init/relay-linux.yaml"
  write_ssh_config
  ok "./stand.sh ssh relay-linux cloud-init status --wait"
  ok "relay-linux has no internet: cross-compile on ws (aarch64-linux-gnu-gcc) and copy with scp -F .stand/ssh_config"
  warn "the power schedule does not cover relay-linux; stop it with ./stand.sh stop linux, delete it with ./stand.sh linux-down"
}

cmd_linux_down() {
  local id
  id=$(instance_id relay-linux)
  empty "$id" && { ok "relay-linux does not exist"; return; }
  confirm "Terminate relay-linux ($id) and delete its disk?" || die "cancelled"
  awsr ec2 terminate-instances --instance-ids "$id" >/dev/null
  awsr ec2 wait instance-terminated --instance-ids "$id"
  write_ssh_config
  ok "relay-linux terminated"
}

cmd_allow_my_ip() {
  local sg new old
  sg=$(sg_id admin)
  empty "$sg" && die "no admin security group; run ./stand-up.sh first"
  new=$(my_cidr)
  old=$(state_get ADMIN_CIDR)
  if [ "$new" = "$old" ]; then ok "SSH rule already allows $new"; return; fi
  if [ -n "$old" ]; then
    awsr ec2 revoke-security-group-ingress --group-id "$sg" --protocol tcp --port 22 --cidr "$old" >/dev/null 2>&1 || true
  fi
  awsr ec2 authorize-security-group-ingress --group-id "$sg" --protocol tcp --port 22 --cidr "$new" >/dev/null
  state_set ADMIN_CIDR "$new"
  ok "SSH to ws now allowed from $new"
}

cmd_preflight() {
  local acct image subnet
  need aws; need jq; need ssh; need curl
  acct=$(account_id) || die "AWS credentials do not work"
  ok "account $acct, region $REGION"
  ok "zone for the stand: $(pick_az)"
  image=$(qnx_ami)
  empty "$image" && die "no QNX OS 8.0 image found in $REGION"
  ok "QNX image $image ($(ami_name "$image"))"
  ok "ws image $(ssm_ami "$WS_AMI_PARAM"), relay-linux image $(ssm_ami "$LINUX_AMI_PARAM")"
  subnet=$(subnet_id)
  if empty "$subnet"; then marketplace_check "$image"; else marketplace_check "$image" "$subnet"; fi
  hourly_cost_note
}

cmd=${1:-}
[ $# -gt 0 ] && shift
case "$cmd" in
  status) cmd_status ;;
  start) cmd_power start "${1:-all}" ;;
  stop) cmd_power stop "${1:-all}" ;;
  ssh) cmd_ssh "$@" ;;
  tunnel) cmd_tunnel "$@" ;;
  qnx-check) cmd_qnx_check "$@" ;;
  sync-time) cmd_sync_time "$@" ;;
  qnx-install) cmd_qnx_install "$@" ;;
  linux-up) cmd_linux_up ;;
  linux-down) cmd_linux_down ;;
  allow-my-ip) cmd_allow_my_ip ;;
  ssh-config) write_ssh_config; ok "$SSH_CONFIG" ;;
  preflight) cmd_preflight ;;
  ""|-h|--help|help) usage ;;
  *) usage; die "unknown command: $cmd" ;;
esac
