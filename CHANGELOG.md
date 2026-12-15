# Changelog

Versions follow [Semantic Versioning](https://semver.org/). Tags are the release points.

## 1.0.0 (2026-12-15)

First release, for the QNX Global Hackathon (tag `v1.0`).

- Relay (`protd`) and merging-unit simulator (`mu_sim`) on QNX OS 8.0, with R-SV and R-GOOSE on a separate process-bus network stack.
- libiec61850 port to QNX 8.0 (four patches in `port/patches/`). The upstream pull request is prepared, not yet submitted.
- Measured results and their reports: `results/qnx-30k-verification.md`, `results/mmsd-kill-REPORT.md`, `results/linux-vs-qnx.txt`, `results/qnx-60min-verification.md`.
- Known limits: outliers of 5.8 ms (pre-fix million-fault run) and 6.85 ms (diagnostic run with a tracer attached); the cause is not established. SLM is not configured to start at boot.
- Demo video: https://youtu.be/R1by59DNb74

## 0.1.0

Development versions before the release. The `settings-frozen` tag marks the 20 kV protection defaults, frozen before the PROTECT-90 holdout replay.
