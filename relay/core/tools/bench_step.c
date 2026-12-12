/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Cost of one relay_core_step() on the machine it runs on, for three kinds of input. This is the
 * computation share of the relay's processing time; it does not include receiving the sample,
 * scheduling or sending the trip.
 */
#define _POSIX_C_SOURCE 200809L

#include <math.h>
#include <stdio.h>
#include <time.h>

#include "relay/relay_core.h"

#define BATCH 1000
#define BATCHES 2000

static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static void bench(const char *name, const relay_config_t *cfg, double rms_a)
{
    relay_core_t core;
    if (relay_core_init(&core, cfg) != RELAY_OK) {
        fprintf(stderr, "bench: invalid settings\n");
        return;
    }

    /* one precomputed cycle, so that the loop measures the relay and not sin() */
    double cycle[RELAY_SPC][3];
    const double two_pi = 6.283185307179586;
    for (unsigned n = 0; n < RELAY_SPC; n++) {
        for (unsigned p = 0; p < 3; p++) {
            cycle[n][p] = rms_a * 1.4142135623730951 * sin(two_pi * (double)n / (double)RELAY_SPC - (double)p * two_pi / 3.0);
        }
    }

    relay_outputs_t out;
    unsigned pos = 0;
    double total = 0.0;
    double worst = 0.0;
    for (unsigned b = 0; b < BATCHES; b++) {
        const double t0 = now_ns();
        for (unsigned k = 0; k < BATCH; k++) {
            const relay_sample_t sample = {
                .i = { cycle[pos][0], cycle[pos][1], cycle[pos][2], 0.0 },
                .quality_good = true,
                .breaker = RELAY_BREAKER_CLOSED
            };
            relay_core_step(&core, &sample, &out);
            pos = (pos + 1u == RELAY_SPC) ? 0u : pos + 1u;
        }
        const double per_sample = (now_ns() - t0) / BATCH;
        total += per_sample;
        if (per_sample > worst) {
            worst = per_sample;
        }
    }
    printf("%-34s mean %6.1f ns/sample, worst batch %6.1f ns/sample  (%s)\n", name, total / BATCHES, worst,
           out.trip ? "tripped" : "no trip");
}

int main(void)
{
    relay_config_t load;
    relay_config_default(&load);

    /* the time-overcurrent elements stay picked up but never operate during the run */
    relay_config_t picked_up = load;
    picked_up.timed_phase.tms = 1e6;
    picked_up.inst_phase.pickup_a = 1e6;

    relay_config_t fault = load;
    fault.ar.enabled = false;

    bench("load 300 A (nothing picked up)", &load, 300.0);
    bench("1.25 x pickup (pow() every sample)", &picked_up, 600.0);
    bench("fault 10 kA (tripped, BF running)", &fault, 10000.0);
    return 0;
}
