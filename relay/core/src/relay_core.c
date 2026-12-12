/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "relay/relay_core.h"

#include <math.h>
#include <string.h>

#include "relay_ar.h"
#include "relay_curves.h"
#include "relay_dft.h"

/* A sample with a larger magnitude (or NaN, or infinity) is not a measurement. It is replaced by zero
 * and counted as a bad sample, so it can neither poison the running sums nor operate an element. */
#define RELAY_MAX_SAMPLE_A 1.0e7

/* Time-overcurrent elements integrate above this current ratio and drop out below the second one. */
#define RELAY_MIN_RATIO 1.001
#define RELAY_DROPOUT_RATIO 0.95

/* Second-harmonic restraint is released below this fraction of its setting. */
#define RELAY_HARM_RELEASE 0.9

/* The ratio has to stay above the setting for 1.25 cycles before restraint starts. A step in the
 * current, for example the inception of a fault, leaves a window that is part before and part after
 * the step; it shows a large second harmonic (above 70 %) for up to 0.97 of a cycle (measured for fully
 * offset faults with X/R from 1 to 30). Inrush keeps it for many cycles. */
#define RELAY_HARM_PERSIST_SAMPLES (RELAY_SPC + RELAY_SPC / 4)

/* The running DFT sums are recomputed from the window this often (about 16 s at 4000 samples/s). */
#define RELAY_RESYNC_PERIOD 65536u

static uint64_t seconds_to_samples(double seconds, double fs)
{
    return (uint64_t)ceil(seconds * fs - 1e-9);
}

relay_status_t relay_core_init(relay_core_t *core, const relay_config_t *cfg)
{
    const relay_status_t status = relay_config_validate(cfg);
    if (status != RELAY_OK) {
        return status;
    }
    if (core == NULL) {
        return RELAY_ERR_NULL;
    }

    memset(core, 0, sizeof *core);
    core->cfg = *cfg;
    core->fs = cfg->nominal_hz * (double)RELAY_SPC;
    core->dt = 1.0 / core->fs;
    core->peak_pickup_phase = RELAY_SQRT2 * cfg->inst_phase.pickup_a;
    core->peak_pickup_earth = RELAY_SQRT2 * cfg->inst_earth.pickup_a;
    core->n_bf = seconds_to_samples(cfg->bf.time_s, core->fs);
    core->n_close_pulse = seconds_to_samples(cfg->ar.close_pulse_s, core->fs);
    core->n_reclaim = seconds_to_samples(cfg->ar.reclaim_s, core->fs);
    for (uint32_t i = 0; i < RELAY_AR_MAX_SHOTS; i++) {
        core->n_dead[i] = seconds_to_samples(cfg->ar.dead_s[i], core->fs);
    }

    relay_dft_init_tables(core);
    core->sv_blocked = true; /* the window is empty until recovery_samples good samples have arrived */
    return RELAY_OK;
}

/* Second-harmonic restraint. Returns RELAY_EV_HARM_* bits for a change. */
static uint32_t evaluate_harmonic(relay_core_t *core, const double rms[RELAY_CHANNELS])
{
    const relay_harm_cfg_t *cfg = &core->cfg.harm;
    if (!cfg->enabled) {
        return 0;
    }

    double max_ratio_sq = 0.0;
    for (unsigned ch = RELAY_CH_A; ch <= RELAY_CH_C; ch++) {
        if (rms[ch] < cfg->min_fundamental_a) {
            continue;
        }
        const double m1 = relay_dft_mag1_sq(core, ch);
        if (m1 > 0.0) {
            const double ratio_sq = relay_dft_mag2_sq(core, ch) / m1;
            if (ratio_sq > max_ratio_sq) {
                max_ratio_sq = ratio_sq;
            }
        }
    }

    if (!core->harm_block) {
        if (max_ratio_sq >= cfg->ratio * cfg->ratio) {
            if (core->harm_run < RELAY_HARM_PERSIST_SAMPLES) {
                core->harm_run++;
            }
            if (core->harm_run >= RELAY_HARM_PERSIST_SAMPLES) {
                core->harm_block = true;
                return RELAY_EV_HARM_BLOCK;
            }
        } else {
            core->harm_run = 0;
        }
        return 0;
    }

    const double release = cfg->ratio * RELAY_HARM_RELEASE;
    if (max_ratio_sq < release * release) {
        core->harm_block = false;
        core->harm_run = 0;
        return RELAY_EV_HARM_RELEASE;
    }
    return 0;
}

static void count_instantaneous(relay_core_t *core, unsigned ch, bool enabled, double peak_pickup, double value)
{
    if (enabled && fabs(value) >= peak_pickup) {
        if (core->inst_run[ch] < UINT32_MAX) {
            core->inst_run[ch]++;
        }
    } else {
        core->inst_run[ch] = 0;
    }
}

/* ANSI 50 and 50N. Returns RELAY_CAUSE_50_* bits. */
static uint32_t evaluate_instantaneous(relay_core_t *core, const double x[RELAY_CHANNELS])
{
    const relay_inst_cfg_t *phase = &core->cfg.inst_phase;
    const relay_inst_cfg_t *earth = &core->cfg.inst_earth;
    uint32_t cause = 0;

    for (unsigned ch = RELAY_CH_A; ch <= RELAY_CH_C; ch++) {
        count_instantaneous(core, ch, phase->enabled, core->peak_pickup_phase, x[ch]);
        if (phase->enabled && core->inst_run[ch] >= phase->confirm_samples) {
            cause |= RELAY_CAUSE_50_A << ch;
        }
    }
    count_instantaneous(core, RELAY_CH_N, earth->enabled, core->peak_pickup_earth, x[RELAY_CH_N]);
    if (earth->enabled && core->inst_run[RELAY_CH_N] >= earth->confirm_samples) {
        cause |= RELAY_CAUSE_50_N;
    }
    return cause;
}

/* One time-overcurrent element: integrate 1 / t(m) while picked up, drop out below the dropout ratio. */
static bool timed_operates(relay_core_t *core, unsigned ch, const relay_timed_cfg_t *cfg, double rms)
{
    const double m = rms / cfg->pickup_a;

    if (m > RELAY_MIN_RATIO) {
        core->progress[ch] += core->dt / relay_curve_time(cfg->curve, cfg->tms, m);
        if (core->progress[ch] >= 1.0) {
            core->progress[ch] = 1.0;
            return true;
        }
    } else if (m < RELAY_DROPOUT_RATIO) {
        if (cfg->reset_s <= 0.0) {
            core->progress[ch] = 0.0;
        } else {
            core->progress[ch] -= core->dt / cfg->reset_s;
            if (core->progress[ch] < 0.0) {
                core->progress[ch] = 0.0;
            }
        }
    }
    return false;
}

/* ANSI 51 and 51N. Returns RELAY_CAUSE_51_* bits. While second-harmonic restraint is active the
 * elements hold their progress. */
static uint32_t evaluate_timed(relay_core_t *core, const double rms[RELAY_CHANNELS])
{
    uint32_t cause = 0;
    if (core->harm_block) {
        return 0;
    }
    if (core->cfg.timed_phase.enabled) {
        for (unsigned ch = RELAY_CH_A; ch <= RELAY_CH_C; ch++) {
            if (timed_operates(core, ch, &core->cfg.timed_phase, rms[ch])) {
                cause |= RELAY_CAUSE_51_A << ch;
            }
        }
    }
    if (core->cfg.timed_earth.enabled && timed_operates(core, RELAY_CH_N, &core->cfg.timed_earth, rms[RELAY_CH_N])) {
        cause |= RELAY_CAUSE_51_N;
    }
    return cause;
}

void relay_core_step(relay_core_t *core, const relay_sample_t *sample, relay_outputs_t *out)
{
    uint32_t events = core->pending_events;
    core->pending_events = 0;

    /* 1. Take the sample into the window. A value that is not a measurement counts as a bad sample. */
    bool good = sample->quality_good;
    double x[RELAY_CHANNELS];
    for (unsigned ch = RELAY_CH_A; ch <= RELAY_CH_C; ch++) {
        x[ch] = sample->i[ch];
        if (!(fabs(x[ch]) <= RELAY_MAX_SAMPLE_A)) {
            x[ch] = 0.0;
            good = false;
        }
    }
    if (core->cfg.residual == RELAY_RESIDUAL_CALCULATED) {
        x[RELAY_CH_N] = x[RELAY_CH_A] + x[RELAY_CH_B] + x[RELAY_CH_C];
    } else {
        x[RELAY_CH_N] = sample->i[RELAY_CH_N];
        if (!(fabs(x[RELAY_CH_N]) <= RELAY_MAX_SAMPLE_A)) {
            x[RELAY_CH_N] = 0.0;
            good = false;
        }
    }

    relay_dft_push(core, core->pos, x);
    core->pos = (core->pos + 1u == RELAY_SPC) ? 0u : core->pos + 1u;
    if (++core->resync_count >= RELAY_RESYNC_PERIOD) {
        relay_dft_resync(core);
        core->resync_count = 0;
    }

    const uint64_t index = core->clock;
    core->clock++;
    const uint64_t now = core->clock;

    /* 2. Sampled-value supervision. */
    if (good) {
        if (core->good_run < UINT32_MAX) {
            core->good_run++;
        }
    } else {
        core->good_run = 0;
    }
    const bool was_blocked = core->sv_blocked;
    core->sv_blocked = core->good_run < core->cfg.sv.recovery_samples;
    if (core->sv_blocked && !was_blocked) {
        events |= RELAY_EV_SV_BLOCKED;
    } else if (!core->sv_blocked && was_blocked) {
        events |= RELAY_EV_SV_RESTORED;
    }

    /* 3. Measurements. */
    double rms[RELAY_CHANNELS];
    for (unsigned ch = 0; ch < RELAY_CHANNELS; ch++) {
        rms[ch] = relay_dft_rms1(core, ch);
    }
    const double dead = core->cfg.dead_line_a;
    const bool line_dead = rms[RELAY_CH_A] < dead && rms[RELAY_CH_B] < dead && rms[RELAY_CH_C] < dead;

    /* 4. Protection, trip, breaker failure. Blocked samples change nothing but the clock. */
    bool prot_trip_edge = false;
    bool bf_edge = false;
    if (core->sv_blocked) {
        memset(core->inst_run, 0, sizeof core->inst_run);
        core->harm_run = 0;
    } else {
        events |= evaluate_harmonic(core, rms);
        const uint32_t cause = evaluate_instantaneous(core, x) | evaluate_timed(core, rms);

        if (cause != 0) {
            if (!core->trip) {
                core->trip = true;
                prot_trip_edge = true;
                events |= RELAY_EV_TRIP;
                core->bf_pending = core->cfg.bf.enabled;
                core->bf_start = now;
            }
            core->cause |= cause;
        }

        if (core->bf_pending) {
            if (line_dead) {
                core->bf_pending = false;
            } else if (now - core->bf_start >= core->n_bf) {
                core->bf_pending = false;
                core->bf_trip = true;
                bf_edge = true;
                events |= RELAY_EV_BF_TRIP;
            }
        }

        if (cause == 0 && core->trip && line_dead && sample->breaker != RELAY_BREAKER_CLOSED) {
            core->trip = false;
            core->cause = 0;
            core->bf_pending = false;
            core->bf_trip = false;
            events |= RELAY_EV_TRIP_RESET;
        }
    }

    /* 5. Auto-reclose. */
    relay_ar_result_t ar;
    const relay_ar_inputs_t ar_in = {
        .now = now,
        .prot_trip_edge = prot_trip_edge,
        .bf_edge = bf_edge,
        .trip_active = core->trip,
        .breaker = sample->breaker,
        .line_dead = line_dead,
        .blocked = core->sv_blocked
    };
    relay_ar_step(core, &ar_in, &ar);
    events |= ar.events;

    /* 6. Outputs. */
    out->trip = core->trip;
    out->bf_trip = core->bf_trip;
    out->close_cmd = ar.close_cmd;
    out->sv_blocked = core->sv_blocked;
    out->harm_block = core->harm_block;
    out->ar_lockout = core->ar_state == RELAY_AR_LOCKOUT;
    out->cause = core->trip ? core->cause : 0u;
    out->events = events;
    out->sample_index = index;
    for (unsigned ch = 0; ch < RELAY_CHANNELS; ch++) {
        out->rms[ch] = rms[ch];
    }
}

void relay_core_gap(relay_core_t *core, uint32_t missing)
{
    if (missing == 0) {
        return;
    }
    core->clock += missing;
    core->good_run = 0;
    memset(core->inst_run, 0, sizeof core->inst_run);
    if (!core->sv_blocked) {
        core->sv_blocked = true;
        core->pending_events |= RELAY_EV_SV_BLOCKED;
    }
}

void relay_core_ar_reset(relay_core_t *core)
{
    relay_ar_reset(core);
}

relay_ar_state_t relay_core_ar_state(const relay_core_t *core)
{
    return core->ar_state;
}
