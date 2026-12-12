/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "platform.h"

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <time.h>

const char *plat_name(void)
{
    return "QNX";
}

uint64_t plat_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* ClockCycles() reads the CPU's own counter without a kernel call. */
uint64_t plat_ticks(void)
{
    return ClockCycles();
}

uint64_t plat_ticks_to_ns(uint64_t ticks)
{
    const uint64_t cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;
    /* whole seconds first, so that the products stay below 2^64 for any uptime */
    return (ticks / cps) * 1000000000ull + (ticks % cps) * 1000000000ull / cps;
}

uint64_t plat_ns_to_ticks(uint64_t ns)
{
    const uint64_t cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;
    return (ns / 1000000000ull) * cps + (ns % 1000000000ull) * cps / 1000000000ull;
}

void plat_sleep_until_ns(uint64_t deadline_ns)
{
    struct timespec ts = { .tv_sec = (time_t)(deadline_ns / 1000000000ull),
                           .tv_nsec = (long)(deadline_ns % 1000000000ull) };
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
    }
}

int plat_rt_setup(int priority, int cpu, char *err, unsigned err_size)
{
    int rc = 0;
    if (cpu >= 0) {
        /* The run mask has one bit per CPU. */
        if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)(1u << cpu)) == -1) {
            snprintf(err, err_size, "cannot pin to CPU %d: %s", cpu, strerror(errno));
            rc = -1;
        }
    }
    if (priority > 0) {
        struct sched_param sp = { .sched_priority = priority };
        const int e = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
        if (e != 0) {
            snprintf(err, err_size, "cannot set SCHED_FIFO %d: %s", priority, strerror(e));
            rc = -1;
        }
    }
    return rc;
}
