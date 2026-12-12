/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * cpuhog: busy threads at a chosen real-time priority, to see what a loaded machine does to protd.
 *
 *   cpuhog --priority 30 --cpus 0,1,3 --seconds 60
 *
 * One thread per CPU in the list, each pinned to its CPU and spinning at SCHED_FIFO `priority`. A hog above
 * the priority of the network stack's threads (21 on a stock io-sock) starves the stack: a packet then sits
 * in the driver or the socket until the hog lets go. The relay must be unaffected as long as protd runs
 * above the hogs and the stack runs above them as well.
 */
#define _POSIX_C_SOURCE 200809L

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"

typedef struct {
    int cpu;
    int priority;
    uint64_t end_ns;
} hog_t;

static void *hog_main(void *arg)
{
    const hog_t *h = arg;
    char err[160] = "";
    if (plat_rt_setup(h->priority, h->cpu, err, sizeof err) != 0) {
        fprintf(stderr, "cpuhog: warning: %s\n", err);
    }
    while (plat_now_ns() < h->end_ns) {
    }
    return NULL;
}

int main(int argc, char **argv)
{
    int priority = 30;
    int seconds = 60;
    const char *cpus = "0";
    for (int k = 1; k + 1 < argc; k += 2) {
        if (strcmp(argv[k], "--priority") == 0) {
            priority = atoi(argv[k + 1]);
        } else if (strcmp(argv[k], "--seconds") == 0) {
            seconds = atoi(argv[k + 1]);
        } else if (strcmp(argv[k], "--cpus") == 0) {
            cpus = argv[k + 1];
        } else {
            fprintf(stderr, "usage: %s [--priority N] [--cpus 0,1,3] [--seconds S]\n", argv[0]);
            return 2;
        }
    }
    enum { MAX_HOGS = 64 };
    hog_t hogs[MAX_HOGS];
    pthread_t threads[MAX_HOGS];
    int n = 0;
    const uint64_t end_ns = plat_now_ns() + (uint64_t)seconds * 1000000000u;
    char list[256];
    snprintf(list, sizeof list, "%s", cpus);
    for (char *save = NULL, *tok = strtok_r(list, ",", &save); tok != NULL && n < MAX_HOGS; tok = strtok_r(NULL, ",", &save)) {
        hogs[n] = (hog_t){ .cpu = atoi(tok), .priority = priority, .end_ns = end_ns };
        if (pthread_create(&threads[n], NULL, hog_main, &hogs[n]) == 0) {
            n++;
        }
    }
    fprintf(stderr, "cpuhog: %d thread(s) at priority %d for %d s\n", n, priority, seconds);
    for (int k = 0; k < n; k++) {
        pthread_join(threads[k], NULL);
    }
    return 0;
}
