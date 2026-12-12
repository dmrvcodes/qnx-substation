/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * jitter: how long is a spinning real-time thread away from its CPU? No network involved.
 *
 *   jitter --priority 50 --cpu 1 --seconds 900 --threshold-us 100
 *
 * Reads the monotonic clock in a tight loop and reports every gap above the threshold with the time at
 * which it happened, and at the end a histogram of the gaps. Whatever takes the CPU from the thread (an
 * interrupt, the kernel, the hypervisor) shows up here. Run it on the machine under test while the stand
 * is otherwise quiet, and compare the times with those of the stalls seen by protd and mu_sim.
 */
#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"

int main(int argc, char **argv)
{
    int priority = 50, cpu = -1, seconds = 60;
    unsigned threshold_us = 100;
    for (int k = 1; k + 1 < argc; k += 2) {
        if (strcmp(argv[k], "--priority") == 0) {
            priority = atoi(argv[k + 1]);
        } else if (strcmp(argv[k], "--cpu") == 0) {
            cpu = atoi(argv[k + 1]);
        } else if (strcmp(argv[k], "--seconds") == 0) {
            seconds = atoi(argv[k + 1]);
        } else if (strcmp(argv[k], "--threshold-us") == 0) {
            threshold_us = (unsigned)atoi(argv[k + 1]);
        } else {
            fprintf(stderr, "usage: %s [--priority N] [--cpu N] [--seconds S] [--threshold-us U]\n", argv[0]);
            return 2;
        }
    }
    char err[160] = "";
    if (plat_rt_setup(priority, cpu, err, sizeof err) != 0) {
        fprintf(stderr, "jitter: warning: %s\n", err);
    }
    enum { BUCKETS = 12 }; /* 100 us .. 100 ms by factors of two */
    uint64_t bucket[BUCKETS] = { 0 };
    const uint64_t start = plat_now_ns();
    const uint64_t end = start + (uint64_t)seconds * 1000000000u;
    const uint64_t threshold = (uint64_t)threshold_us * 1000u;
    uint64_t prev = start;
    uint64_t n = 0;
    for (;;) {
        const uint64_t now = plat_now_ns();
        const uint64_t gap = now - prev;
        prev = now;
        n++;
        if (gap > threshold) {
            printf("t=%.3f s gap %llu us\n", (double)(now - start) / 1e9, (unsigned long long)(gap / 1000u));
            fflush(stdout);
            int b = 0;
            for (uint64_t g = gap / threshold; g > 1 && b < BUCKETS - 1; g >>= 1) {
                b++;
            }
            bucket[b]++;
        }
        if (now >= end) {
            break;
        }
    }
    printf("jitter: %llu reads in %d s; gaps above %u us:", (unsigned long long)n, seconds, threshold_us);
    for (int b = 0; b < BUCKETS; b++) {
        printf(" [>=%u us] %llu", threshold_us << b, (unsigned long long)bucket[b]);
    }
    printf("\n");
    return 0;
}
