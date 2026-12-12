/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE
#include "platform.h"

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

const char *plat_name(void)
{
    return "Linux";
}

uint64_t plat_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint64_t plat_ticks(void)
{
    return plat_now_ns();
}

uint64_t plat_ticks_to_ns(uint64_t ticks)
{
    return ticks;
}

uint64_t plat_ns_to_ticks(uint64_t ns)
{
    return ns;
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
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(cpu, &set);
        const int e = pthread_setaffinity_np(pthread_self(), sizeof set, &set);
        if (e != 0) {
            snprintf(err, err_size, "cannot pin to CPU %d: %s", cpu, strerror(e));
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
