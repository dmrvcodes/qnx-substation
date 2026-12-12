# Draft upstream pull request

Target: `mz-automation/libiec61850` → `v1.6_develop`  
Head: `dmrvcodes/libiec61850` → `qnx-8-port`  
Title: **Add QNX OS 8.0 support using the BSD HAL**

## Summary

- Select the existing BSD HAL for QNX OS 8.0 and link `libsocket`.
- Resolve QNX-specific filesystem and socket-polling build errors.
- Correct R-SESSION APDU length parsing. The encoder includes the two-byte length field; the decoder must exclude it before checking payload bounds. This issue also affects Linux.

## Validation

- Built libiec61850 and upstream R-SV/R-GOOSE examples with QNX SDP 8.0 (`qcc` 12, aarch64le) and mbedTLS 3.6.0.
- Exchanged authenticated R-SV and R-GOOSE messages on QNX loopback and between Linux and QNX over UDP.
- Verified a second QNX `io-sock` instance selected with `SOCK=/pb`.
- Applied all four commits to upstream `v1.6_develop` at `6e265c54`.

## Limitations

Raw layer-2 BPF on QNX hardware is unverified. The current AWS stand carries routed R-SV/R-GOOSE over UDP. Build and reproduction scripts are in [`port/`](README.md).
