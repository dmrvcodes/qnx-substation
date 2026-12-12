/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Test rig around one relay core: feeds samples, records when each event first happened, and builds
 * three-phase waveforms. feeder.h adds a breaker and a fault on top of it.
 */
#ifndef RIG_H
#define RIG_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "relay/relay_core.h"
#include "testing.h"

#define RIG_PI 3.14159265358979323846
#define RIG_SQRT2 1.4142135623730951

typedef struct {
    relay_config_t cfg;
    relay_core_t core;
    relay_outputs_t out;
    relay_breaker_t breaker;
    bool quality;
    uint64_t n;                /* samples fed so far */
    int64_t first_event[32];   /* sample index of the first sample carrying each event, -1 if never */
    int64_t last_event[32];
    uint32_t event_count[32];
    bool saw_trip;
    bool saw_harm_block;
    bool saw_bf_trip;
} rig_t;

/* Every protection function off: a quiet starting point for a test that enables what it needs. */
static inline relay_config_t rig_quiet_config(void)
{
    relay_config_t cfg;
    relay_config_default(&cfg);
    cfg.inst_phase.enabled = false;
    cfg.inst_earth.enabled = false;
    cfg.timed_phase.enabled = false;
    cfg.timed_earth.enabled = false;
    cfg.harm.enabled = false;
    cfg.ar.enabled = false;
    cfg.bf.enabled = false;
    return cfg;
}

static inline void rig_init(rig_t *rig, const relay_config_t *cfg)
{
    memset(rig, 0, sizeof *rig);
    rig->cfg = *cfg;
    const relay_status_t status = relay_core_init(&rig->core, &rig->cfg);
    CHECK(status == RELAY_OK);
    rig->breaker = RELAY_BREAKER_CLOSED;
    rig->quality = true;
    for (int k = 0; k < 32; k++) {
        rig->first_event[k] = -1;
        rig->last_event[k] = -1;
    }
}

static inline int rig_event_bit(uint32_t ev)
{
    int k = 0;
    while (k < 31 && (ev >> k) != 1u) {
        k++;
    }
    return k;
}

/* Sample index of the first sample that carried event `ev` (one RELAY_EV_* bit), or -1. */
static inline int64_t rig_first(const rig_t *rig, uint32_t ev)
{
    return rig->first_event[rig_event_bit(ev)];
}

static inline int64_t rig_last(const rig_t *rig, uint32_t ev)
{
    return rig->last_event[rig_event_bit(ev)];
}

static inline uint32_t rig_count(const rig_t *rig, uint32_t ev)
{
    return rig->event_count[rig_event_bit(ev)];
}

static inline const relay_outputs_t *rig_feed(rig_t *rig, double ia, double ib, double ic, double in)
{
    const relay_sample_t sample = {
        .i = { ia, ib, ic, in },
        .quality_good = rig->quality,
        .breaker = rig->breaker
    };
    relay_core_step(&rig->core, &sample, &rig->out);
    rig->n++;

    for (int k = 0; k < 32; k++) {
        if (rig->out.events & (1u << k)) {
            if (rig->first_event[k] < 0) {
                rig->first_event[k] = (int64_t)rig->out.sample_index;
            }
            rig->last_event[k] = (int64_t)rig->out.sample_index;
            rig->event_count[k]++;
        }
    }
    rig->saw_trip = rig->saw_trip || rig->out.trip;
    rig->saw_harm_block = rig->saw_harm_block || rig->out.harm_block;
    rig->saw_bf_trip = rig->saw_bf_trip || rig->out.bf_trip;
    return &rig->out;
}

/* Instantaneous value of a sine with this peak at sample n, phase in radians. Samples are
 * synchronous with the nominal frequency, so the angle only depends on n modulo one cycle. */
static inline double rig_sine(double peak, uint64_t n, double phase)
{
    return peak * sin(2.0 * RIG_PI * (double)(n % RELAY_SPC) / (double)RELAY_SPC + phase);
}

static inline double rig_phase_shift(unsigned phase)
{
    static const double shift[3] = { 0.0, -2.0 * RIG_PI / 3.0, 2.0 * RIG_PI / 3.0 };
    return shift[phase];
}

/* Feed `count` samples of three-phase current with the given RMS values per phase. `h2` adds a second
 * harmonic with that amplitude relative to the fundamental. The residual channel carries the sum. */
static inline void rig_feed_rms(rig_t *rig, double a, double b, double c, double h2, uint64_t count)
{
    const double pk[3] = { a * RIG_SQRT2, b * RIG_SQRT2, c * RIG_SQRT2 };
    for (uint64_t k = 0; k < count; k++) {
        double v[3];
        for (unsigned p = 0; p < 3; p++) {
            const double shift = rig_phase_shift(p);
            v[p] = rig_sine(pk[p], rig->n, shift) + rig_sine(pk[p] * h2, 2 * rig->n, 2.0 * shift);
        }
        rig_feed(rig, v[0], v[1], v[2], v[0] + v[1] + v[2]);
    }
}

static inline void rig_feed_balanced(rig_t *rig, double rms, uint64_t count)
{
    rig_feed_rms(rig, rms, rms, rms, 0.0, count);
}

/* Fill the one-cycle window with a normal load so that protection is released. */
static inline void rig_warm_up(rig_t *rig, double load_rms)
{
    rig_feed_balanced(rig, load_rms, 2 * RELAY_SPC);
}

#endif /* RIG_H */
