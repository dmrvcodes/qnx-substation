/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * A feeder with a breaker, in closed loop with the relay: the breaker opens some samples after a trip,
 * closes some samples after a close command, and the fault only drives current while the breaker is
 * closed. Positions are reported to the relay on the sample after they change.
 */
#ifndef FEEDER_H
#define FEEDER_H

#include "rig.h"

typedef struct {
    rig_t rig;
    double load_rms;          /* balanced load while the breaker is closed */
    double fault_rms;         /* RMS in each faulted phase, replaces the load there */
    unsigned fault_phases;    /* bit 0 = A, bit 1 = B, bit 2 = C */
    uint64_t fault_start;
    uint64_t fault_end;       /* first sample without the fault; UINT64_MAX for a permanent fault */
    uint32_t open_delay;      /* samples from a trip to the breaker opening; 0: it never opens */
    uint32_t close_delay;     /* samples from a close command to the breaker closing */
    bool report_position;     /* false: the relay only ever sees RELAY_BREAKER_UNKNOWN */

    relay_breaker_t pos;      /* true position */
    int64_t open_at;
    int64_t close_at;
    int64_t opened_report;    /* index of the first sample that carried OPEN, -1 if none yet */
    int64_t closed_report;    /* index of the sample that carried the latest CLOSED after a close */
    uint32_t close_cmd_samples;
    int64_t first_close_cmd;
} feeder_t;

static inline void feeder_init(feeder_t *f, const relay_config_t *cfg)
{
    memset(f, 0, sizeof *f);
    rig_init(&f->rig, cfg);
    f->load_rms = 200.0;
    f->fault_rms = 10000.0;
    f->fault_phases = 7u;
    f->fault_start = UINT64_MAX;
    f->fault_end = UINT64_MAX;
    f->open_delay = 240; /* 60 ms at 4000 samples/s */
    f->close_delay = 320;
    f->report_position = true;
    f->pos = RELAY_BREAKER_CLOSED;
    f->open_at = -1;
    f->close_at = -1;
    f->opened_report = -1;
    f->closed_report = -1;
    f->first_close_cmd = -1;
}

static inline void feeder_step(feeder_t *f)
{
    const uint64_t n = f->rig.n;
    const bool fault_on = n >= f->fault_start && n < f->fault_end;
    double v[3];
    for (unsigned p = 0; p < 3; p++) {
        double rms = 0.0;
        if (f->pos == RELAY_BREAKER_CLOSED) {
            rms = (fault_on && ((f->fault_phases >> p) & 1u)) ? f->fault_rms : f->load_rms;
        }
        v[p] = rig_sine(rms * RIG_SQRT2, n, rig_phase_shift(p));
    }

    f->rig.breaker = f->report_position ? f->pos : RELAY_BREAKER_UNKNOWN;
    const relay_outputs_t *out = rig_feed(&f->rig, v[0], v[1], v[2], v[0] + v[1] + v[2]);

    if (out->close_cmd) {
        f->close_cmd_samples++;
        if (f->first_close_cmd < 0) {
            f->first_close_cmd = (int64_t)out->sample_index;
        }
    }
    if (f->pos == RELAY_BREAKER_CLOSED && out->trip && f->open_at < 0 && f->open_delay > 0) {
        f->open_at = (int64_t)n + (int64_t)f->open_delay;
    }
    if (f->pos == RELAY_BREAKER_OPEN && out->close_cmd && f->close_at < 0) {
        f->close_at = (int64_t)n + (int64_t)f->close_delay;
    }
    if (f->open_at >= 0 && (int64_t)n >= f->open_at) {
        f->pos = RELAY_BREAKER_OPEN;
        f->open_at = -1;
        f->opened_report = (int64_t)n + 1;
    }
    if (f->close_at >= 0 && (int64_t)n >= f->close_at) {
        f->pos = RELAY_BREAKER_CLOSED;
        f->close_at = -1;
        f->closed_report = (int64_t)n + 1;
    }
}

static inline void feeder_run(feeder_t *f, uint64_t samples)
{
    for (uint64_t k = 0; k < samples; k++) {
        feeder_step(f);
    }
}

/* Run until the rig has fed sample index `n` (exclusive). */
static inline void feeder_run_until(feeder_t *f, uint64_t n)
{
    while (f->rig.n < n) {
        feeder_step(f);
    }
}

#endif /* FEEDER_H */
