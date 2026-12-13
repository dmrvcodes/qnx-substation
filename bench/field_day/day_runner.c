/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Accelerated 24-hour feeder profile using the production relay core and feeder model. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../../relay/core/test/feeder.h"

#define DAY_SECONDS 86400u
#define SAMPLE_RATE 4000u
#define PACE_BLOCK_SECONDS 600u
#define PACE_FACTOR 12u

typedef enum { EV_FAULT, EV_MOTOR, EV_INRUSH, EV_HIGH_LOAD } event_kind_t;
typedef struct {
    uint32_t start_s;
    uint32_t duration_ms;
    event_kind_t kind;
    unsigned phases;
    double distance;
    double resistance;
    double amps;
} day_event_t;

static const day_event_t schedule[] = {
    {  3600, 150, EV_FAULT,   7, 0.05, 0.0,    0 },
    {  5400, 500, EV_MOTOR,  0, 0.00, 0.0, 1200 },
    {  9000, 300, EV_INRUSH, 0, 0.00, 0.0,  900 },
    { 10800, 150, EV_FAULT,  1, 0.20, 0.0,    0 },
    { 12600, 900000, EV_HIGH_LOAD, 0, 0.00, 0.0, 450 },
    { 18000, 150, EV_FAULT,  2, 0.40, 0.0,    0 },
    { 19800, 500, EV_MOTOR,  0, 0.00, 0.0, 1800 },
    { 23400, 300, EV_INRUSH, 0, 0.00, 0.0, 1400 },
    { 25200, 150, EV_FAULT,  4, 0.60, 0.0,    0 },
    { 30600, 900000, EV_HIGH_LOAD, 0, 0.00, 0.0, 450 },
    { 32400, 150, EV_FAULT,  3, 0.20, 0.5,    0 },
    { 34200, 500, EV_MOTOR,  0, 0.00, 0.0, 1200 },
    { 37800, 300, EV_INRUSH, 0, 0.00, 0.0,  900 },
    { 39600, 150, EV_FAULT,  6, 0.40, 0.0,    0 },
    { 45000, 900000, EV_HIGH_LOAD, 0, 0.00, 0.0, 450 },
    { 46800, 150, EV_FAULT,  5, 0.60, 0.0,    0 },
    { 48600, 500, EV_MOTOR,  0, 0.00, 0.0, 1800 },
    { 52200, 300, EV_INRUSH, 0, 0.00, 0.0, 1400 },
    { 54000, 150, EV_FAULT,  7, 0.80, 0.0,    0 },
    { 59400, 900000, EV_HIGH_LOAD, 0, 0.00, 0.0, 450 },
    { 61200, 150, EV_FAULT,  1, 0.80, 1.0,    0 },
    { 63000, 500, EV_MOTOR,  0, 0.00, 0.0, 1200 },
    { 66600, 300, EV_INRUSH, 0, 0.00, 0.0,  900 },
    { 68400, 150, EV_FAULT,  2, 0.80, 0.5,    0 },
};

static const char *kind_name(event_kind_t kind)
{
    switch (kind) {
    case EV_FAULT: return "fault";
    case EV_MOTOR: return "motor_start";
    case EV_INRUSH: return "transformer_inrush";
    case EV_HIGH_LOAD: return "high_load";
    }
    return "unknown";
}

static int64_t monotonic_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static int sleep_until_ns(int64_t deadline)
{
    for (;;) {
        const int64_t remaining = deadline - monotonic_ns();
        if (remaining <= 0) return 0;
        struct timespec req = { .tv_sec = remaining / 1000000000LL,
                                .tv_nsec = remaining % 1000000000LL };
        if (nanosleep(&req, NULL) == 0) return 0;
        if (errno != EINTR) return errno;
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        printf("usage: %s EVENTS.csv\nRuns a paced 24-hour feeder profile (simulated at 12x wall time).\n", argv[0]);
        return 0;
    }
    if (argc != 2) {
        fprintf(stderr, "usage: %s EVENTS.csv\n", argv[0]);
        return 2;
    }
    FILE *events_out = fopen(argv[1], "wx");
    if (events_out == NULL) {
        perror("open event log (refuses overwrite)");
        return 1;
    }
    if (fprintf(events_out, "simulated_second,event,detail,trip,bf,ar_close,ar_lockout,breaker\n") < 0) {
        perror("write event log header");
        fclose(events_out);
        return 1;
    }

    relay_config_t cfg;
    relay_config_default(&cfg);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.physical_fault = true;
    f.source_xr = 12.0;
    f.fault_start = UINT64_MAX;
    f.fault_end = UINT64_MAX;

    const size_t event_count = sizeof schedule / sizeof schedule[0];
    const uint64_t total_samples = (uint64_t)DAY_SECONDS * SAMPLE_RATE;
    const uint64_t block_samples = (uint64_t)PACE_BLOCK_SECONDS * SAMPLE_RATE;
    const int64_t wall_start = monotonic_ns();
    uint64_t trip_events = 0, bf_events = 0, reclose_events = 0, false_trip_events = 0;
    size_t next_event = 0;

    for (uint64_t n = 0; n < total_samples; ++n) {
        const uint64_t second = n / SAMPLE_RATE;
        while (next_event < event_count && second == schedule[next_event].start_s) {
            const day_event_t *e = &schedule[next_event];
            const uint64_t end = n + (uint64_t)e->duration_ms * SAMPLE_RATE / 1000u;
            switch (e->kind) {
            case EV_FAULT:
                f.fault_phases = e->phases;
                f.fault_distance = e->distance;
                f.fault_resistance_ohm = e->resistance;
                f.fault_start = n;
                f.fault_end = end;
                break;
            case EV_MOTOR:
                f.motor_start = n;
                f.motor_end = end;
                f.motor_start_rms = e->amps;
                break;
            case EV_INRUSH:
                f.inrush_start = n;
                f.inrush_end = end;
                f.inrush_rms = e->amps;
                break;
            case EV_HIGH_LOAD:
                f.load_rms = e->amps;
                break;
            }
            if (fprintf(events_out, "%" PRIu64 ",%s,start,0,0,0,0,%s\n", second,
                        kind_name(e->kind), f.pos == RELAY_BREAKER_CLOSED ? "closed" : "open") < 0) {
                perror("write event log");
                fclose(events_out);
                return 1;
            }
            next_event++;
        }
        if (next_event > 0 && schedule[next_event - 1].kind == EV_HIGH_LOAD &&
            second >= schedule[next_event - 1].start_s + schedule[next_event - 1].duration_ms / 1000u) {
            f.load_rms = 200.0;
        }

        feeder_step(&f);
        const uint32_t ev = f.rig.out.events;
        const bool fault_active = f.rig.out.sample_index >= f.fault_start && f.rig.out.sample_index < f.fault_end;
        if (ev & RELAY_EV_TRIP) {
            trip_events++;
            if (!fault_active) false_trip_events++;
            if (fprintf(events_out, "%" PRIu64 ",trip,%s,1,0,0,0,%s\n", second,
                        fault_active ? "scheduled_fault" : "outside_fault",
                        f.pos == RELAY_BREAKER_CLOSED ? "closed" : "open") < 0) {
                perror("write event log"); fclose(events_out); return 1;
            }
        }
        if (ev & RELAY_EV_BF_TRIP) bf_events++;
        if (ev & RELAY_EV_AR_CLOSE) reclose_events++;
        if ((n + 1) % block_samples == 0) {
            const uint64_t simulated_s = (n + 1) / SAMPLE_RATE;
            const int64_t target_wall = wall_start +
                (int64_t)(simulated_s * 1000000000ULL / PACE_FACTOR);
            if (sleep_until_ns(target_wall) != 0) {
                fprintf(stderr, "pacing sleep failed at simulated second %" PRIu64 "\n", simulated_s);
                fclose(events_out);
                return 1;
            }
            fprintf(stderr, "progress: %" PRIu64 "/%u simulated seconds; trips=%" PRIu64 "; wall=%.1f min\n",
                    simulated_s, DAY_SECONDS, trip_events, (monotonic_ns() - wall_start) / 60000000000.0);
            fflush(stderr);
        }
    }

    if (fflush(events_out) != 0 || fclose(events_out) != 0) {
        perror("flush event log");
        return 1;
    }
    const double wall_seconds = (monotonic_ns() - wall_start) / 1e9;
    printf("{\"simulated_hours\":24,\"samples\":\"%" PRIu64 "\",\"scheduled_events\":%zu,"
           "\"trips\":%" PRIu64 ",\"false_trip_edges\":%" PRIu64 ",\"breaker_failure\":%" PRIu64 ","
           "\"autoreclose\":%" PRIu64 ",\"duration_s\":%.3f,\"pace_factor_target\":%u}\n",
           total_samples, event_count, trip_events, false_trip_events, bf_events, reclose_events,
           wall_seconds, PACE_FACTOR);
    return false_trip_events == 0 && bf_events == 0 ? 0 : 3;
}
