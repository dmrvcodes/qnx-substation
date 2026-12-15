# Demo script: the protection must keep working

Target duration: **2:45**, leaving 15 seconds below three minutes. This is a proposed storyboard and English narration, not an existing recording. [Russian version](demo-script-ru.md).

Introduce the power line and the relay's job before explaining protocols and QNX. Reuse one diagram and reveal technical labels gradually.

## 0:00–0:25 — What needs protecting?

**Picture:** Source → breaker → line → building. Label this **Illustration**. Show normal current, then a red short circuit downstream of the breaker. Highlight the trip command and mechanical opening as separate steps.

**Narration:**

> This line supplies electricity to a building. A short circuit suddenly sends too much current through it. A circuit breaker must disconnect the fault. But what tells it to open? A protection relay: it watches the current, detects the fault, and sends the trip command. That is the part we built and tested.

## 0:25–0:50 — What did we build?

**Picture:** Add the current sensor and relay: **Measure → Decide → Trip**. Transition to the actual bench: **QNX simulator → QNX relay → simulated breaker**. Keep **Simulated power system · QNX 8.0 on AWS** visible.

**Narration:**

> Our test bench creates the current measurements in software. A relay running on QNX reads them and sends a trip back to a simulated breaker. Opening that breaker changes the simulated current, closing the loop. We can repeat a fault safely and measure how long the trip takes.

## 0:50–1:10 — Follow one fault

**Picture:** Actual QNX target output and a fault/trip event from the same capture. Keep the simple diagram beside it. Label slow replay **Slowed for explanation**. The measurement arrow ends at **Trip received**, before mechanical opening.

**Narration:**

> Here is the relay running on QNX. Watch the sequence: the fault starts, the relay sends a trip, and the simulated breaker opens. The timer measures from fault inception to receipt of the trip command. The breaker's mechanical opening time is a separate part of the sequence.

## 1:10–1:50 — Crash the management service

**Picture:** Add a branch labelled **Management: read status / change settings**. Reveal `mmsd` and `protd`. Show their PIDs, the actual termination of `mmsd`, and SLM restarting it with a new PID while `protd` retains its PID. Show fault outcomes from that same run. If reviewing saved artifacts, label them **Recorded test results**.

**Narration:**

> There is also a management service for reading status and changing settings. What happens if that service crashes during a fault series? We terminate it deliberately. QNX's service manager restarts it, while the separate protection process stays alive. In the recorded recovery test, all 1,140 faults produced a trip. This is why we separate management from protection and test the failure directly.

## 1:50–2:15 — Explain how QNX is used

**Picture:** Reveal `R-SV` on incoming measurements, `R-GOOSE` on the trip, separate process/station `io-sock` instances, and `MsgSend` on the settings path. Briefly show the corresponding repository files.

**Narration:**

> Underneath the diagram are IEC 61850 measurements and trip messages. We ported libiec61850 to QNX 8.0, separated the process and station network stacks, and used QNX message passing for settings. The protection process runs at a fixed priority on a dedicated CPU core. These are concrete design choices that the repository lets you inspect and reproduce.

## 2:15–2:45 — Evidence and the contribution

**Picture:** Three result cards, each with its report path:

- **30,000 faults → 30,000 trips** — `results/qnx-30k-verification.md`
- **Maximum fault-to-trip: 1.327 ms in that run** — same report
- **27/27 model scenarios on QNX and Linux** — expanded field-day reports

End on the public repository, QNX port, build/run instructions, and tests. Keep **Simulation and cloud measurements** visible.

**Narration:**

> In a separate QNX run, all 30,000 faults produced a trip; the longest measured time was 1.327 milliseconds. The model suite also passes 27 scenarios on QNX and Linux. Those scenario passes do not establish a universal three-millisecond limit. This is a simulation and cloud test bench. Our contribution is the open-source QNX port, the working relay loop, and repeatable tests you can run yourself.

## Production notes

- Use actual target output for the working demonstration. Result cards alone do not demonstrate execution on QNX.
- A new capture must use its own measured results. The 1,140-fault recovery result and 30,000-fault timing result belong to different runs.
- The recovery report supports the `mmsd` crash. Termination of station `io-sock` has not been tested.
- The simplified diagram and sequence highlights are proposed visuals, not existing dashboard features.
- Reveal protocol names after showing what travels along each arrow. Highlight one terminal event at a time.
- Rehearse against the capture: the scene durations are a plan, not a measured narration duration.
- Detailed Linux comparisons and external dataset results remain in the repository. Do not imply that the model suite establishes field validation or that QNX always outperforms Linux.

## Evidence and reproduction

- [QNX recovery test: artifacts and reproduction command](../results/mmsd-kill-REPORT.md)
- [30,000-fault QNX verification and provenance](../results/qnx-30k-verification.md)
- [Expanded QNX scenarios](../results/field-day/REPORT-qnx-27.md)
- [Expanded Linux scenarios](../results/field-day/REPORT-linux-27.md)
- [QNX/Linux timing experiments and limitations](../results/linux-vs-qnx.txt)
- [Accelerated feeder profile](../results/field-day/DAY-REPORT.md)
- [External simulated-fault evaluation](../results/protect90-holdout-REPORT.md)
- [QNX port](../port/README.md)
