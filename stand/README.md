# AWS test stand

Real QNX OS 8.0 on AWS Graviton, so relay timing is measured on real cores instead of QEMU emulation.

| Machine | Type | OS | Role |
|---|---|---|---|
| `ws` | m7i.xlarge, 120 GB | Ubuntu 22.04 x86_64 | QNX SDP 8.0 build host, feeder model, measurements, dashboard, SSH jump host |
| `relay-qnx` | c7g.xlarge | QNX OS 8.0 (AWS Marketplace) | The protection relay |
| `mu-qnx` | c8g.large | QNX OS 8.0 (AWS Marketplace) | Merging unit (publishes R-SV) and breaker IED (subscribes to the trip) |
| `relay-linux` | c7g.xlarge, 20 GB | Ubuntu 24.04 arm64 | The same relay on Linux, baseline runs only |

All machines sit in one cluster placement group in `us-east-1`. Only `ws` accepts SSH from the internet, and only from your address; the others are reached through `ws`.

Two networks, as in a digital substation:

- **station bus** (`10.61.1.0/24`): SSH, MMS/SCADA, and the feeder model on `ws` feeding raw samples to `mu-qnx`;
- **process bus** (`10.61.2.0/24`, no internet): R-SV and R-GOOSE between `mu-qnx` and the relay. `relay-qnx`, `mu-qnx` and `relay-linux` get a second network interface here (`ProcessIp` in `./stand/stand.sh status`).

AWS does not auto-assign a public IP to a machine with two interfaces, so `relay-linux` has no internet: its binaries are cross-compiled on `ws` (`aarch64-linux-gnu-gcc`) and copied over. Set `PROCESS_BUS=0` to fall back to one network.

All commands below are run from the repository root.

## AWS account isolation

Every script here calls AWS through [`aws.sh`](../aws.sh), which pins the AWS CLI to this project's `.aws/config` and `.aws/credentials` and refuses to run unless the credentials belong to the project's account. `stand/lib.sh` defines an `aws` shell function that routes any call through the wrapper, so even a command that forgets it cannot reach another account. Each call costs one extra account check (about a second), which is why `stand-up.sh` takes a minute or two.

## Before the first run

1. AWS CLI v2, plus `jq`, `ssh`, `curl`, and credentials in `.aws/credentials`.
   The IAM user needs the permissions in [`iam-policy.json`](iam-policy.json): EC2 and VPC in `us-east-1`, one scheduler role, EventBridge Scheduler, one budget, the public Ubuntu image parameters. The list was derived from the calls the scripts make and checked against them, but it has not been applied to a real account yet. Attach it as an inline policy in the IAM console (the scripts cannot grant themselves anything). Without it the first call fails with `UnauthorizedOperation`.
2. Subscribe to [QNX OS 8.0 in AWS Marketplace](https://aws.amazon.com/marketplace/pp/prodview-fyhziqwvrksrw) and accept its terms in the AWS console. Without this, launching the QNX image fails with `OptInRequired`. The subscription is free; the software fee is charged per running hour.
3. Check everything without creating anything:

```bash
./stand/stand.sh preflight
```

## Create the stand

```bash
./stand/stand-up.sh --without-mu       # network, key, ws, relay-qnx; asks before creating anything
./stand/stand-schedule.sh --analytics  # weekday 09:00-17:00 ET schedule plus the night soak run
BUDGET_EMAIL=you@example.com ./stand/stand-budget.sh
```

`mu-qnx` is added later: run `./stand/stand-up.sh` again (it creates only what is missing) and `./stand/stand-schedule.sh --analytics` again, so that the schedule covers the new machine.

`stand-up.sh` can be run again safely: existing parts are found by their `Project` tag. State lives in `stand/.stand/` (SSH key, generated `ssh_config`, known hosts), which is git-ignored.

## Daily use

```bash
./stand/stand.sh status
./stand/stand.sh start                # or: start ws | qnx | mu | linux
./stand/stand.sh ssh ws
./stand/stand.sh ssh relay-qnx        # or mu-qnx, relay-linux
./stand/stand.sh qnx-check relay-qnx  # system facts the project relies on, incl. the process bus interface
./stand/stand.sh tunnel               # dashboard on http://localhost:8080
./stand/stand.sh stop
scp -F stand/.stand/ssh_config build/protd relay-qnx:/tmp/
```

`ws` gets a new public IP after every start; `start` and `ssh-config` rewrite `stand/.stand/ssh_config`. If your own IP changes, run `./stand/stand.sh allow-my-ip`.

### QNX first login

SSH as `qnxuser` works with the stand key from the first boot, but `root` has no password and cannot log in over SSH. Do this once per `relay-qnx` / `mu-qnx`:

1. Open the EC2 serial console for the machine (EC2, Instances, Connect, "EC2 serial console"; allow it once per account and region under EC2 settings, "EC2 serial console"). Click into the window and press Enter.
2. The setup asks you to type the word `password` to continue, then asks for new `root` and `qnxuser` passwords. Choose them yourself and keep them in a password manager; do not paste them anywhere else.
3. Still on the console, log in as `qnxuser`, run `su -` (the prompt must become `#`; the commands fail with "Permission denied" as `qnxuser`), and allow root SSH by key only (the image ships with `PermitRootLogin no`, and `sshd` keeps its config in memory, so it needs a `kill -HUP`):

```sh
mkdir -p /root/.ssh && chmod 700 /root/.ssh
cp /tmp/authorized_keys /root/.ssh/authorized_keys && chmod 600 /root/.ssh/authorized_keys
cp /etc/ssh/sshd_config /etc/ssh/sshd_config.orig
grep -v PermitRootLogin /etc/ssh/sshd_config.orig > /tmp/sshd_new
echo "PermitRootLogin prohibit-password" >> /tmp/sshd_new
/usr/sbin/sshd -t -f /tmp/sshd_new && cp /tmp/sshd_new /etc/ssh/sshd_config
kill -HUP $(cat /var/run/sshd.pid)
```

After that `ssh -F stand/.stand/ssh_config -l root relay-qnx` works, and `./stand/stand.sh sync-time` can set the clock.

The QNX clock starts at 1 January 1970 after every boot and the image has no NTP client; `./stand/stand.sh sync-time` copies the time of the computer running it (about a second of error).

Facts from the QNX AMI technotes that the project uses:

- the writable partition (`/dev/nvme0t178` union-mounted at `/`) is small; keep binaries small or attach a data volume;
- `/var/start_script.sh` is picked up at boot to create the second `io-sock`; SLM is installed but no SLM manager is started automatically and `/etc/slm/slm.conf` is absent;
- `/dev/bpf` is present (raw Ethernet for local GOOSE tests).

### Process bus in its own network stack

On boot the image starts one `io-sock` that owns both interfaces. [`qnx/start_script.sh`](qnx/start_script.sh) (installed as `/var/start_script.sh`, which the image runs at the end of startup) moves `ena1`, the process bus, into a second `io-sock` instance with the socket prefix `/pb`:

```bash
./stand/stand.sh qnx-install relay-qnx   # once per machine; takes effect on the next boot
```

Programs pick the stack with `SOCK`: the default (`/dev/socket`) is the station bus with SSH and MMS, `SOCK=/pb` is the process bus (`SOCK=/pb ifconfig`, `SOCK=/pb ping 10.61.2.1`). A station-bus UDP flood was tested while the protection loop ran on the process bus; the trip tail stayed near 1.1 ms. The separate-stack crash scenario has not been run. The boot log is `/tmp/stack2.log`; `touch /var/no_stack2` skips the split on the next boot.

Two things were learned the hard way:

- The interface has to be taken down (`ifconfig ena1 down`) before it is detached with `umount /dev/io-sock/devs-ena.so/ena1`. Detaching a running ENA device left it unusable: the second stack attached it, but the ENA admin queue never completed a command, so no IO queues were created and the interface never reached `RUNNING`.
- The second stack needs `-m pci` (Plug and Play) so that it attaches the one NIC the first stack no longer holds; with `qnxdev=` and no PnP module it silently created nothing.

`qnx/slm-relay.xml` is an SLM component definition for `protd` and `mmsd`: it sets QNX FIFO priorities, CPU mask 2, `/pb` socket namespace for protection, logs, and restart-on-abnormal-exit with backoff. The AMI includes `/usr/sbin/slm` and its runtime libraries, but no boot configuration or active SLM manager. The test starts SLM manually with this file; boot-time supervision remains unconfigured.

### QNX SDP on ws

The SDP host tools run on x86_64 Linux or Windows; QNX SDP 8.0 supports neither macOS nor ARM hosts, which is why `ws` is an x86_64 machine and not a Graviton one.

1. In your [myQNX account](https://www.qnx.com/account), accept a QNX SDP 8.0 license (for example the free non-commercial QNX Everywhere one) in the myQNX License Manager and deploy it to your own account. Check that the license allows installing the SDP on your own cloud VM.
2. Sign in at [qnx.com](https://www.qnx.com/download/group.html?programid=29178) and download the **QNX Software Center for Linux hosts** installer (a `.run` file). It cannot be fetched without signing in, so use your browser.
3. Run, from the repository root:

```bash
./stand/sdp-install.sh ~/Downloads/<the installer>.run
```

It copies the installer to `ws`, then opens an interactive session there. You confirm the QNX Software Center license terms (the installer accepts them for you), then type your myQNX user name and password on `ws`; they are kept in memory only, and the QNX Software Center reads them from its command line, so they are visible in `ps` on `ws` while it runs. It then activates the license, installs the SDP baseline `com.qnx.qnx800` into `~/qnx800` (several GB, 10 to 30 minutes), adds `qnxsdp-env.sh` to `~/.bashrc`, builds a hello world with `qcc -Vgcc_ntoaarch64le`, and runs it on `relay-qnx`. If your catalogue names the baseline differently, run the script again with `SDP_BASELINE=<id>` set on `ws`.

The script can be run again safely: with `~/qnx800` already filled it skips the download and only re-activates the license and rebuilds the test program. When the project is over, release the license held by `ws` (`~/qnxinstall/qnxsoftwarecenter/qnxsoftwarecenter_clt -deactivateAll`, or the myQNX License Manager), so that it is not tied to a machine that no longer exists.

### Linux baseline

Build on `ws` with `./relay/build.sh linux`. This uses `aarch64-linux-gnu-gcc` and writes ARM binaries under `~/build/relay-linux-aarch64/`. A native build on the x86_64 `ws` host cannot run on `relay-linux`.

```bash
./stand/stand.sh linux-up     # about 10 hours of baseline runs are planned
./stand/stand.sh stop linux   # keep it stopped between runs; it is not in the power schedule
./stand/stand.sh linux-down   # terminate it when the baseline is done
```

## Power schedule

EventBridge Scheduler starts and stops `ws`, `relay-qnx` and `mu-qnx` directly (no Lambda). Times are in `America/New_York`. Run the schedule script again after adding or recreating a machine.

| Window | Schedules |
|---|---|
| `dev` (default) | weekdays start 09:00, stop 17:00; final stop Dec 15, 14:00 |
| `judging` | start Jan 15 10:00; weekdays start 09:00 from Jan 19 (MLK Day off); stop 17:00 until Jan 29 |
| always | `guard-stop` every day at 19:00, in case a machine was started by hand and forgotten |
| `--analytics` | the machines keep running from `ANALYTICS_FROM_UTC` to `ANALYTICS_UNTIL_UTC` (default Fri Dec 11 16:30 to Sat Dec 12 09:00 ET); evening and guard stops are split around the window |

```bash
./stand/stand-schedule.sh --window all   # keep the stand live for judging too
./stand/stand-schedule.sh --analytics    # add the overnight soak run before the deadline
./stand/stand-schedule.sh --list
./stand/stand-schedule.sh --remove
```

Every run replaces all schedules in the group. The analytics window is meant for a long soak run: at about 20 faults per second, 16 hours give over a million faults, enough to state a P99.9999 figure. Results collected after the submission deadline cannot go into the video or the description.

## Cost

```bash
./stand/stand-cost.sh
```

Prices are on-demand `us-east-1` before tax, and live in `config.env`. The QNX software fee ($0.45 per hour on c7g.xlarge, $0.43 on c8g.large) is taken from the Marketplace listing; check it there before subscribing. The QNX image's root disk is 4 GB.

| | A: live during judging | B: development only | C: B + delete disks after the deadline |
|---|---|---|---|
| Hours with ws + relay-qnx on | 148 | 69 | 69 |
| Hours with mu-qnx on (from Dec 9) | 116 | 37 | 37 |
| Total before tax | ~$199 | ~$95 | ~$80 |
| + one-night analytics window (16 h) | +$20.98 | +$20.98 | +$20.98 |
| + relay-linux in the same night | +$2.32 | +$2.32 | +$2.32 |
| + around the clock during judging (264 h) | +$346.20 | n/a | n/a |

## Delete everything

```bash
./stand/stand-down.sh            # asks you to type the project name
./stand/stand-budget.sh --remove
```

## Testing the scripts without AWS

The scripts were exercised against a stand-in `aws` command that records every call and keeps a small fake account state: create, repeat, start, stop, schedule, budget and delete. It also confirmed that the AWS CLI sees the project profile and `.aws/` paths on every call, and that a different account stops everything after the account check.
