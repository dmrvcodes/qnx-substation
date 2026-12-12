/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Feed three-phase float64 current samples to the production protection core. */
#include <stdio.h>

#include "relay/relay_core.h"

int main(void)
{
    relay_config_t cfg;
    relay_config_default(&cfg);
    cfg.ar.enabled = false;
    cfg.bf.enabled = false;
    relay_core_t core;
    if (relay_core_init(&core, &cfg) != RELAY_OK) {
        return 2;
    }
    double currents[3];
    long long first_trip = -1;
    unsigned trips = 0;
    unsigned n = 0;
    while (fread(currents, sizeof(double), 3, stdin) == 3) {
        relay_sample_t sample = {
            .i = {currents[0], currents[1], currents[2],
                  currents[0] + currents[1] + currents[2]},
            .quality_good = true,
            .breaker = RELAY_BREAKER_CLOSED
        };
        relay_outputs_t output;
        relay_core_step(&core, &sample, &output);
        if (output.events & RELAY_EV_TRIP) {
            if (first_trip < 0) {
                first_trip = (long long)n;
            }
            trips++;
        }
        n++;
    }
    if (ferror(stdin) != 0) {
        return 3;
    }
    printf("%u,%lld,%u\n", n, first_trip, trips);
    return 0;
}
