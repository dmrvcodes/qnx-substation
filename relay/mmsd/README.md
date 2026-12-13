# QNX MMS settings service

`mmsd` is a separate IEC 61850 MMS server for the QNX relay. It exposes one writable single-point setting, `QNXSubstationRelay/PTOC1.StrVal.setMag.f`, on TCP port 8102. The accepted timed-phase pickup range is 480–4,000 A.

The write callback validates the MMS value and sends a versioned request to `protd` with QNX `MsgSend`. The sample-processing thread applies the setting between samples and replies with the applied value. A rejected value or an unavailable protection service fails the MMS write. The MMS process is outside the trip process so its termination does not terminate protection; `bench/stress/mmsd_kill_test.sh` exercises that behavior during a fault series.

The current data model is intentionally small and is not an SCL-configured production IED model. The server does not implement authentication or TLS. Keep TCP 8102 restricted to a trusted station-bus segment and expose only the required setting. Do not connect it to an operational network.

The build is enabled by the top-level CMake configuration when building for QNX with `RELAY_BUILD_PROTD=ON`. The deployment example in [`../../stand/qnx/slm-relay.xml`](../../stand/qnx/slm-relay.xml) declares `mmsd` as a separate SLM component. The current QNX AMI includes `/usr/sbin/slm` but has no boot-time SLM configuration. The stress script starts SLM manually with this component file, then checks that `mmsd` is restarted after `SIGKILL` while `protd` stays alive and continues tripping.

The QNX write/rejection/SIGKILL exercise completed with 1,140/1,140 trips and zero missed outcomes. The report and raw evidence are in [`../../results/mmsd-kill-REPORT.md`](../../results/mmsd-kill-REPORT.md) and [`../../results/mmsd-kill/`](../../results/mmsd-kill/). The settings IPC thread had two `MsgReceive` errors during the run and successfully re-registered after both; their cause remains unknown.
