# Devpost submission draft

## QNX Substation

**A reproducible IEC 61850 protection-relay testbed on QNX with an isolated process bus.**

### Inspiration

After each protection-software change, engineers need repeatable evidence that sampled values reach the relay, trip messages reach the breaker, and unrelated station traffic does not disrupt the protection path. CIGRE's [B5.53 test-strategy proposal](https://www.cigre.org/userfiles/files/News/2018/TOR_WG_B5_53_Test_Strategy_for_PAC_on_IEC61850.pdf) identifies process-bus measurements, station-bus trip signals, sampled-value loss, jitter, synchronization loss, and isolation as relevant test cases. CIGRE's [2026 overview of virtual IEDs](https://www.cigre.org/article/use-of-virtual-intelligent-electronic-devices-for-substation-protection-and-control) describes remote testing as a potential VPAC capability and notes deterministic low-latency performance as a challenge. The protection-engineer persona in this project is fictional; we did not conduct utility interviews or claim a measured reduction in field-test time.

### What it does

QNX Substation runs an IEC 61850 merging-unit simulator and a protection process on QNX 8.0. The simulator sends sampled values over a dedicated process-bus `io-sock` instance. The protection core evaluates phase and ground overcurrent, harmonic restraint, sampled-value quality, autoreclose, and breaker failure, then publishes a trip to a breaker simulator. The station bus uses a separate `io-sock` instance. A matched Linux build provides a comparison.

The repository includes deterministic feeder scenarios, a 24-hour accelerated feeder profile, a sampled-value-loss regression, CPU-load and station-bus-flood measurements, a small MMS settings service that hands one bounded setting to the protection process through QNX `MsgSend`, and an evaluation protocol for an external simulated-fault dataset.

### How we built it

The protection core is portable C11 and is built into the QNX `protd` service and host/Linux test runners. We ported `libiec61850` to QNX 8.0 for R-SV and R-GOOSE. The AWS stand runs QNX 8.0 on Graviton for the relay and merging-unit simulator and Ubuntu on matching Graviton hardware for the Linux baseline. Python scripts generate scenarios, reports, and the dashboard. The source is GPL-3.0-or-later.

### Challenges

The first load test showed that a busy real-time thread between the process-bus network threads and the relay could starve sampled-value delivery. We raised the process-bus stack priority and measured the loop again under CPU load. A separate SV-loss test exposed that blocking protection for a full measurement cycle after a single missing sample could hide a short fault. The bounded concealment change and its regression results are documented with the exact test pattern and its limits.

### Results and limitations

- A 30,000-fault QNX verification run produced 30,000 trips with no misses; the maximum fault-to-trip measurement was 1,327 µs.
- The matched QNX/Linux comparison contains 30,020 faults per platform. Its latency distributions and the station-bus flood results are recorded with sample counts and provenance limits.
- All 27 deterministic feeder scenarios pass on QNX and Linux ARM64. The feeder is a reduced-order model, not a transient network solver or hardware-in-the-loop system. Some modeled trip latencies exceed the 3 ms target.
- Both platforms completed the accelerated 24-hour profile: 345.6 million samples each, 10 of 10 scheduled faults tripped, zero false trip edges, and zero breaker failures. See the [profile report](https://github.com/dmrvcodes/qnx-substation/blob/main/results/field-day/DAY-REPORT.md).
- In a QNX MMS/SLM recovery test, 1,140 of 1,140 faults tripped with no misses while SLM restarted `mmsd` after `SIGKILL`; the separate `protd` PID stayed alive. Valid settings were accepted before and after the restart, and an out-of-range setting was rejected. The [test report](https://github.com/dmrvcodes/qnx-substation/blob/main/results/mmsd-kill-REPORT.md) records two transient `MsgReceive` errors handled by the IPC worker's re-registration logic.
- The one-time PROTECT-90 holdout replay detected 3,186 of 6,318 simulated 90 kV fault episodes; 824 were late, 2,308 were missed, and zero tripped before the labeled event. The replay uses default 20 kV settings and fault-only data, so it is a cross-domain diagnostic, not a selectivity or compliance result.

We do not claim certification, field validation, or deployment readiness. Real fault recordings were not available; PROTECT-90 and the feeder scenarios are simulations. The station-bus flood was tested; termination of the station `io-sock` instance has not been exercised. SLM is manually started for the recovery test and is not configured to start at boot on the current AMI.

An earlier [pre-fix QNX long run](https://github.com/dmrvcodes/qnx-substation/blob/main/results/qnx-long-run-20261212.md) has 999,999 complete outcomes, four trips above 3 ms, and a 5.814 ms maximum. The last CSV row is incomplete. It is a separate experiment from the post-fix 30,000-fault verification above; the shorter verification cannot establish a million-fault tail bound. A one-hour QNX run on 2026-12-15 (68,400 faults, 0 missed, maximum 1,140 µs) did not reproduce multi-millisecond sender pauses, which appeared only while a system tracer was attached; the cause of the 5.8 ms outliers is still not established ([report](https://github.com/dmrvcodes/qnx-substation/blob/main/results/qnx-60min-verification.md)).

### Links

- Repository: https://github.com/dmrvcodes/qnx-substation
- Demo video (YouTube, 2:33): https://youtu.be/R1by59DNb74
- Planned demo scenes and narration: [docs/demo-script.md](https://github.com/dmrvcodes/qnx-substation/blob/main/docs/demo-script.md)
- QNX/Linux comparison: [results/linux-vs-qnx.txt](https://github.com/dmrvcodes/qnx-substation/blob/main/results/linux-vs-qnx.txt)
- Field-day scenario reports: [results/field-day](https://github.com/dmrvcodes/qnx-substation/tree/main/results/field-day)
- PROTECT-90 evaluation: [results/protect90-holdout-REPORT.md](https://github.com/dmrvcodes/qnx-substation/blob/main/results/protect90-holdout-REPORT.md)
