/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * rngprobe: what does asking the system for random bytes 4000 times a second cost a real-time thread?
 *
 *   rngprobe --mode open|keep --priority 50 --cpu 1 --seconds 300 --threshold-us 500
 *
 * mode open: open("/dev/urandom"), read 16 bytes, close, every 250 us (what seeding a new generator for
 *            every message costs).  mode keep: one open descriptor, read 16 bytes every 250 us.
 * Prints every call slower than the threshold with its start time, and a summary line.
 */
#define _POSIX_C_SOURCE 200809L
#include "platform.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    int priority = 50, cpu = -1, seconds = 60;
    unsigned thr = 500;
    int keep = 0;
    for (int k = 1; k + 1 < argc; k += 2) {
        if (!strcmp(argv[k], "--mode")) keep = !strcmp(argv[k + 1], "keep");
        else if (!strcmp(argv[k], "--priority")) priority = atoi(argv[k + 1]);
        else if (!strcmp(argv[k], "--cpu")) cpu = atoi(argv[k + 1]);
        else if (!strcmp(argv[k], "--seconds")) seconds = atoi(argv[k + 1]);
        else if (!strcmp(argv[k], "--threshold-us")) thr = (unsigned)atoi(argv[k + 1]);
    }
    char err[160] = "";
    if (plat_rt_setup(priority, cpu, err, sizeof err) != 0) fprintf(stderr, "rngprobe: warning: %s\n", err);
    const uint64_t start = plat_now_ns(), end = start + (uint64_t)seconds * 1000000000ull;
    uint64_t next = start, calls = 0, slow = 0, worst = 0;
    int fd = keep ? open("/dev/urandom", O_RDONLY) : -1;
    unsigned char buf[16];
    while (plat_now_ns() < end) {
        const uint64_t a = plat_now_ns();
        int f = keep ? fd : open("/dev/urandom", O_RDONLY);
        if (f >= 0) { ssize_t r = read(f, buf, sizeof buf); (void)r; if (!keep) close(f); }
        const uint64_t b = plat_now_ns();
        calls++;
        const uint64_t d = (b - a) / 1000u;
        if (d > worst) worst = d;
        if (d >= thr) { slow++; printf("t=%.3f s call %llu us\n", (double)(a - start) / 1e9, (unsigned long long)d); }
        next += 250000u;
        while (plat_now_ns() < next) { }
    }
    printf("rngprobe %s: %llu calls in %d s, %llu slower than %u us, worst %llu us\n", keep ? "keep" : "open",
           (unsigned long long)calls, seconds, (unsigned long long)slow, thr, (unsigned long long)worst);
    return 0;
}
