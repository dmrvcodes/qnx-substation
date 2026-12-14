/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Deterministic closed-loop 20 kV feeder model against the real protection core. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../relay/core/test/feeder.h"

int main(int argc, char **argv)
{
    if (argc != 13) {
        fprintf(stderr, "usage: runner KIND PHASES DISTANCE R_OHM LOAD_A DURATION_MS CT_KNEE MOTOR_A INRUSH_A BREAKER_STUCK BAD_SAMPLES AUTORECLOSE\n");
        return 2;
    }
    relay_config_t cfg;
    relay_config_default(&cfg);
    cfg.ar.enabled = atoi(argv[12]) != 0;
    feeder_t f;
    feeder_init(&f, &cfg);
    const char *kind = argv[1];
    f.fault_phases = (unsigned)strtoul(argv[2], NULL, 10);
    f.fault_distance = strtod(argv[3], NULL);
    f.fault_resistance_ohm = strtod(argv[4], NULL);
    f.load_rms = strtod(argv[5], NULL);
    const uint64_t duration = (uint64_t)(strtod(argv[6], NULL) * 4.0);
    f.ct_knee_a = strtod(argv[7], NULL);
    f.motor_start_rms = strtod(argv[8], NULL);
    f.inrush_rms = strtod(argv[9], NULL);
    if (atoi(argv[10]) != 0) {
        f.open_delay = 0;
    }
    const uint64_t bad_samples = strtoull(argv[11], NULL, 10);
    const uint64_t event_start = 200;
    if (strcmp(kind, "fault") == 0 || strcmp(kind, "developing") == 0) {
        f.physical_fault = true;
        f.fault_start = event_start;
        f.fault_end = event_start + duration;
        if (strcmp(kind, "developing") == 0) {
            f.develop_at = event_start + 160;
            f.develop_phases = 7u;
        }
    } else if (strcmp(kind, "harmonic") == 0) {
        f.load_h5_ratio = 0.1;
        f.load_h7_ratio = 0.1;
    } else if (strcmp(kind, "motor") == 0) {
        f.motor_start = event_start;
        f.motor_end = event_start + duration;
    } else if (strcmp(kind, "inrush") == 0) {
        f.inrush_start = event_start;
        f.inrush_end = event_start + duration;
    } else if (strcmp(kind, "load") != 0 && strcmp(kind, "quality") != 0) {
        fprintf(stderr, "unknown kind: %s\n", kind);
        return 2;
    }
    const uint64_t total_samples = event_start + duration + 4000 > 6000 ?
        event_start + duration + 4000 : 6000;
    for (uint64_t n = 0; n < total_samples; n++) {
        f.rig.quality = !(bad_samples > 0 && n >= event_start && n < event_start + bad_samples);
        feeder_step(&f);
    }
    const int64_t first = rig_first(&f.rig, RELAY_EV_TRIP);
    printf("{\"trip_count\":%u,\"first_trip_sample\":%lld,\"bf_count\":%u,"
           "\"harm_count\":%u,\"sv_block_count\":%u,\"close_count\":%u,"
           "\"lockout_count\":%u,\"breaker_opened\":%s}\n",
           rig_count(&f.rig, RELAY_EV_TRIP), (long long)first,
           rig_count(&f.rig, RELAY_EV_BF_TRIP), rig_count(&f.rig, RELAY_EV_HARM_BLOCK),
           rig_count(&f.rig, RELAY_EV_SV_BLOCKED), rig_count(&f.rig, RELAY_EV_AR_CLOSE),
           rig_count(&f.rig, RELAY_EV_AR_LOCKOUT), f.opened_report >= 0 ? "true" : "false");
    return 0;
}
