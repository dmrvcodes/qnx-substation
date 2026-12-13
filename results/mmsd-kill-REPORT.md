# MMS setting and process recovery test

- Run date: 2026-12-13
- Target: QNX 8.0 `relay-qnx` with QNX `mu-qnx` over the process bus
- Run: `dayfinal-resilient-20261213`
- Fault series: 1,140 short circuits, 6,000 A, 15 ms duration, 40 ms reclose

## Result

| Check | Result |
|---|---|
| Valid MMS setting before failure | 600 A accepted and applied through `MsgSend` |
| Out-of-range setting | 4,500 A rejected |
| `mmsd` `SIGKILL` | SLM restarted it with a new PID |
| Protection process | `protd` retained the same PID while `mmsd` restarted |
| Valid setting after restart | 700 A accepted and applied through `MsgSend` |
| Fault outcomes | 1,140 trips from 1,140 faults; 0 missed; 0 late samples |
| Fault-to-trip latency | p50 1,032 µs; p99 1,046 µs; max 1,076 µs |
| `protd` packet-pickup to trip send | p50 49 µs; p99 84 µs; max 114 µs |
| `protd` packet-pickup to end of protection step | p50 6 µs; p99 13 µs; max 26 µs |

The latency includes the simulator's 1 ms detection window. `protd` processed 242,694 samples; two waits exceeded 1 ms (1,290 µs and 1,192 µs), and no sample exceeded 200 µs from packet pickup to processing completion.

## IPC recovery observed

The settings thread received `MsgReceive` errors reported as `Bad address` twice during the run. It detached and registered `protd-settings` again each time. The post-restart 700 A write succeeded, and the protection process continued the full fault series without a missed trip. The cause of these QNX receive errors remains unknown; the IPC worker now retries registration after a receive failure rather than permanently dropping the MMS setting path.

SLM was started manually with a temporary version of the checked-in component configuration. It restarted `mmsd` after `SIGKILL`; this does not mean SLM is configured to start at boot on the current AMI. The test does not cover TLS, MMS authentication, or a production SCL model.

## Reproduction and artifacts

Run from the repository root while the QNX instances are up and idle:

```bash
bench/stress/mmsd_kill_test.sh dayfinal-resilient-20261213
```

The report is backed by the [trip summary](mmsd-kill/summary.txt), [fault outcomes](mmsd-kill/mu.csv), [protection event log](mmsd-kill/protd.csv), [sample latency histogram](mmsd-kill/protd_hist.csv), [SLM log](mmsd-kill/slm.out), and [post-restart setting result](mmsd-kill/mmsd-client-after-restart.txt). The temporary SLM configuration and MMS client outputs are also included in [`mmsd-kill/`](mmsd-kill/).
