# QNX long run collected 2026-12-12

This is the archived, pre-fix long run from `results/raw/nightly-20261212-0052/`. The intended target was one million injected short circuits. The collected CSVs contain one million rows across three chunks; one row is incomplete, leaving **999,999 measurable outcomes**. The archive has no embedded Git SHA or executable build ID, so it cannot prove the exact binary revision. It must not be presented as a post-fix million-fault pass.

| Metric | Archived result |
|---|---:|
| Analyzed fault outcomes | 999,999 |
| Rows marked `missed` in collected `mu.csv` files | 0 |
| Fault inception to first trip, p50 | 1,066 µs |
| Fault inception to first trip, p99.99 | 1,316 µs |
| Fault inception to first trip, p99.9999 / maximum | 5,814 µs |
| Measured trips over 3 ms | 4 |
| Samples in protection-side histograms | 126,027,750 |
| Protection-side packet pickup to processing completion, p99.99 | 94 µs |

The archived `summary.txt` reports 999,999 injected faults and trips. Independent CSV row counts are 190,628 + 809,367 + 5 = 1,000,000; the last line of `mu/1/mu.csv` lacks `latency_us` and is excluded by the analyzer. Of the 999,999 complete outcomes, four exceed 3 ms: 3,315.2, 4,577.7, 5,556.5, and 5,814.4 µs. One chunk's protection event count exceeds its MU trip count. The old histogram's maximum bucket caps values at 4,096 µs and cannot reconstruct the exact stall. The run used multiple chunks, so the reported high percentile is not a claim about uninterrupted service.

The relay log has a trip row with **9 µs from packet pickup to completion of the protection step**, but **4,728 µs from packet pickup to trip publication** (`relay/2/protd.csv`, sample 9,412,120). This places at least one long relay-side pause after the core decision, inside or around GOOSE publication. The log does not separate serialization, encryption, socket send, and scheduling, so the root cause cannot be assigned to one of them. It also does not establish a one-to-one match to the 5,814.4 µs end-to-end event across the two machines' clocks.

The later [30,000-fault QNX verification](qnx-30k-verification.md) used the SV-loss and logging fixes and reported 30,000/30,000 trips, no misses, and 1,327 µs maximum. These are separate experiments with different provenance. The 30,000-fault verification is the supported post-fix trip result for the submission.

Local raw archive is ignored by Git. For reproducibility of this archived summary, the SHA-256 values of its `mu.csv` chunks are:

- `mu/1/mu.csv`: `7910c590aba16ce38f4e9c54756e0602259072a38a8a6bfaa9f81343f3192430`
- `mu/2/mu.csv`: `cd01668bbd25d4d3848b5f631a073aceabbb9f99e3c503e63835016`
- `mu/3/mu.csv`: `ad728e54587da28f04dfa5934ac85d93a660b13bb5dfec588988b9debdcf5ce3`
