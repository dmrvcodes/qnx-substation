/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The few things the relay process needs from the operating system, with one implementation for QNX
 * (platform_qnx.c) and one for Linux (platform_linux.c), so that protd runs unchanged on both and the
 * two can be compared.
 */
#ifndef RELAY_PLATFORM_H
#define RELAY_PLATFORM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* "QNX" or "Linux", for logs and result files. */
const char *plat_name(void);

/* A monotonic time stamp that is cheap to take on the sample path. The unit is platform specific:
 * convert differences with plat_ticks_to_ns(), and not on the sample path (it may divide). */
uint64_t plat_ticks(void);
uint64_t plat_ticks_to_ns(uint64_t ticks);
uint64_t plat_ns_to_ticks(uint64_t ns);

/* Real-time setup for the calling thread: fixed-priority FIFO scheduling at `priority` (0 leaves the
 * scheduler alone) and, if `cpu` >= 0, the thread runs on that CPU only. Returns 0 on success, or -1
 * with a message in `err` (the program can still run, just without the guarantee). */
int plat_rt_setup(int priority, int cpu, char *err, unsigned err_size);

/* Sleep until the absolute time `deadline_ns` on the clock of plat_now_ns(); used by the simulators. */
uint64_t plat_now_ns(void);
void plat_sleep_until_ns(uint64_t deadline_ns);

#ifdef __cplusplus
}
#endif

#endif /* RELAY_PLATFORM_H */
