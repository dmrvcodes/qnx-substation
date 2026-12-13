# QNX closed-loop verification: 30,000 faults

The archived run contains 30,000 injected faults, 30,000 measured trip messages, and zero misses. It used `mu_sim` on `mu-qnx`, `protd` on `relay-qnx`, and the dedicated process bus. Results were collected from the QNX hosts on 2026-12-13 into the ignored local directory `results/raw/nightly-20261213-1824/`.

## Results

Fault inception to first trip message was measured on `mu_sim`'s monotonic clock. It includes the 1 ms detection window.

| Metric | Result |
|---|---:|
| Faults injected / trips measured / missed | 30,000 / 30,000 / 0 |
| Fault-to-trip p50 | 1,044 µs |
| Fault-to-trip p99 | 1,052 µs |
| Fault-to-trip p99.9 | 1,071 µs |
| Fault-to-trip p99.99 | 1,094 µs |
| Fault-to-trip p99.9999 / maximum | 1,327 µs / 1,327 µs |
| Samples sent / late sender samples | 6,195,856 / 110 |
| Sample-processing p99.99 / maximum | 89 µs / 149 µs |
| Protection-side waits over 1 ms | 4; maximum 7,070 µs |
| SV samples concealed / CSV log records lost | 0 / 0 |

The four long gaps occurred before packet processing; none produced a missed trip in this run. They remain sender or receive-path timing anomalies and are not explained by the low processing-time histogram. The reported trip maximum is below the project's 3 ms total-trip target. This is a single AWS run, not a hard-real-time or field certification.

## Provenance limits

The run's QNX `boot_clock.txt` files start at 1970-01-01, so they do not establish the actual test time. The measurements use monotonic time and remain usable, but the archive only establishes that the files were collected on 2026-12-13. The CSV files do not embed a Git SHA or executable build ID. The checked `protd`, relay-core, and `mu_sim` source files in the AWS build workspace match the current tree by SHA-256; this establishes source correspondence, not an embedded binary attestation.

The archived CSVs are intentionally excluded from Git by `.gitignore`; the summary above is the tracked result. Re-run `./bench/nightly.sh collect` to create a new local raw-data directory.
