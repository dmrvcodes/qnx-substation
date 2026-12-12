# Three-minute demo script

This is a shot list, not a claim that every planned experiment has passed. Replace bracketed values with the committed report before recording.

| Time | Visual | Voiceover |
|---|---|---|
| 0:00–0:20 | One-line operator persona and a protection-event waveform | “A protection engineer has to prove after each software change that faults trip quickly and disturbances do not trip at all.” |
| 0:20–0:45 | Architecture: QNX merging unit → R-SV over process bus → QNX relay → R-GOOSE breaker | “This prototype runs on two QNX OS 8 machines. The relay uses a port of libiec61850 and closes the loop with a simulated breaker.” |
| 0:45–1:10 | QNX `pidin`, two `io-sock` processes, `/pb` interface; source of four port commits | “The station and process buses have separate QNX network stacks. Protection runs at fixed priority on its own CPU.” |
| 1:10–1:35 | Live trip counter and latency histogram from a completed run | “In [N] injected faults, [N] produced trip messages. Median fault-to-trip was [P50] microseconds, worst [MAX]. The measurement includes the one-millisecond detection window.” |
| 1:35–2:05 | Side-by-side baseline and station-bus stress results, using only completed runs | “The test holds the fault stream constant while loading the station side. QNX [observed effect]; Linux [observed effect]. These are AWS measurements, not hard-real-time certification.” |
| 2:05–2:30 | Sampled-value loss regression, 600-event result | “One lost SV sample used to block protection for a full cycle. Bounded interpolation recovered short faults: 0 misses in 600 under periodic loss, against 35 with concealment disabled.” |
| 2:30–2:50 | Field-day report and held-out dataset card, only if completed | “The scenario report records each expected and observed result. The held-out data was split by ID before waveform inspection.” |
| 2:50–3:00 | GitHub repository and upstream contribution branch/PR | “Source, measurements, build instructions, and the libiec61850 contribution are public.” |

## Capture checklist

Use the exact commit SHA and test conditions from the report on screen. Do not show a GESL short-circuit score unless suitable fault-current waveforms were obtained and the split was committed first. If the upstream PR is still blocked by account permissions, show the published fork branch and say so in the video.
