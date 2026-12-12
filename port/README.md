# libiec61850 on QNX OS 8.0

[libiec61850](https://github.com/mz-automation/libiec61850) is the open source IEC 61850 stack (MMS, GOOSE, Sampled Values, R-GOOSE, R-SV) that the relay in this repository is built on. Upstream has no QNX support: its platform layer (the HAL) covers Linux, FreeBSD, macOS and Windows. This directory holds the work to run it on QNX OS 8.0 (aarch64le) and to send it upstream.

## Why a small change should be enough

The QNX OS 8.0 networking stack, `io-sock`, is derived from FreeBSD (14.x). Upstream already has a BSD HAL for exactly that API surface: BSD sockets, BPF for layer 2 GOOSE and Sampled Values, `getifaddrs`, `AF_LINK`, pthreads. So the first step is to select the BSD HAL when CMake targets QNX, and to fix whatever the real compiler and a real QNX machine turn up.

| File | What |
|---|---|
| [`patches/`](patches/) | Patches against the upstream commit pinned in `build.sh`, as `git format-patch` output (the author lines are placeholders; they are replaced when the change is committed for the upstream pull request) |
| [`toolchain-qnx800-aarch64le.cmake`](toolchain-qnx800-aarch64le.cmake) | CMake toolchain file for `qcc` from the QNX SDP |
| [`build.sh`](build.sh) | Fetches the pinned upstream commit and mbedtls 3.6.0, applies the patches, builds everything for QNX |

## Build

On `ws`, after [installing the SDP](../stand/README.md#qnx-sdp-on-ws):

```bash
scp -r -F stand/.stand/ssh_config port ws:
./stand/stand.sh ssh ws 'bash ~/port/build.sh'
```

The result is in `~/build/libiec61850-qnx` on `ws`. Copy the example programs to `relay-qnx` with `scp` through `ws`, as described in the stand README.

## Status

Measured on `ws` (QNX SDP 8.0.0, `qcc` 12) and `relay-qnx` (QNX OS 8.0.0, c7g.xlarge, Graviton3):

- **Builds.** The whole library with R-GOOSE and R-SV (mbedtls 3.6.0) and all upstream examples, as static and shared libraries, from the four patches in [`patches/`](patches/): the BSD HAL for QNX, two compile errors (QNX `struct dirent` has no `d_type`; `POLL_IN` used where `POLLIN` is meant), and the link line (QNX has no `librt` or `libpthread`).
- **R-SV and R-GOOSE run** (AES-128-GCM). The upstream publisher and subscriber examples exchange messages on `relay-qnx` over loopback, and in both directions between the Linux `ws` and `relay-qnx` over the VPC (R-SV: samples with both `svID`s; R-GOOSE: events with `stNum`/`sqNum`, valid, data set decoded). [`tests/build-rsv-test.sh`](tests/build-rsv-test.sh) builds the four programs with the addresses on the command line.
- **Both network stacks work.** With `SOCK=/pb` the same programs run on the process bus stack (`io-sock` instance two) and receive R-SV and R-GOOSE there. The stacks are separate: a program in the default stack cannot bind the process bus address and one in `/pb` cannot bind the station bus address, so a subscriber really is on the stack it was started for.
- **An upstream bug, found on the way** (patch 4, also reproducible on Linux x86_64): the R-session encoder writes `payloadSize + 2` as the APDU length, counting the length field itself, while the parser, since it got its bounds checks, takes the value as the payload size. Every R-GOOSE and R-SV message sent by this tree is then rejected with `ASDU length too large`. The parser now subtracts the two bytes.
- **A trap when testing on one machine:** the upstream publisher example binds port 102 as its local port, so it cannot run on the same host as the subscriber unless it gets another local address (`RSession_setLocalAddress(…, -1)`); the failed `bind` makes `sendto` return `EBADF`. The test programs take the local address as the second argument.

Not done yet:

- Messages across the process bus between two machines (needs `mu-qnx`); the `/pb` test above stays inside `relay-qnx`.
- Timing: the 3 ms trip budget is measured on the relay program, not on the examples.
- **BPF device path.** `hal/ethernet/bsd/ethernet_bsd.c` opens `/dev/bpf0`, `/dev/bpf1`, and so on. On QNX `io-sock` provides one `/dev/bpf` (and `/pb/dev/bpf` for the second stack of the stand). Needed for layer 2 GOOSE and Sampled Values on real hardware; not used by the stand, because an AWS VPC carries only IP traffic, which is why the relay uses R-GOOSE and R-SV (UDP).
- The four commits are published on the [QNX port branch](https://github.com/dmrvcodes/libiec61850/tree/qnx-8-port). The upstream PR is pending account permissions; the [ready-to-paste draft](UPSTREAM_PR.md) is in this directory.

`SOCK=/pb` selects the second `io-sock` instance for a program; the sockets API honors it without changes in this code. R-GOOSE and R-SV are marked beta upstream.
