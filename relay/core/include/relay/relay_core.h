/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Protection core: ANSI 50/51, 50N/51N, second-harmonic restraint, 79 auto-reclose, 50BF breaker
 * failure and sampled-value supervision, fed one sample at a time.
 *
 * Properties the platform layer can rely on:
 *   - no dynamic memory, no system calls, no global state: the caller owns relay_core_t;
 *   - the cost of relay_core_step() does not depend on the input (a few dozen multiply-adds, plus one
 *     pow() while a time-overcurrent element is picked up);
 *   - time is the sample count, so the same input always gives the same output.
 *
 * One instance must be used from one thread at a time.
 */
#ifndef RELAY_CORE_H
#define RELAY_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "relay/relay_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RELAY_BREAKER_UNKNOWN = 0,
    RELAY_BREAKER_OPEN,
    RELAY_BREAKER_CLOSED
} relay_breaker_t;

typedef struct {
    double i[RELAY_CHANNELS]; /* IA, IB, IC, IN in amperes */
    bool quality_good;        /* sampled-value validity is good, not test, not blocked */
    relay_breaker_t breaker;  /* latest breaker position known to the platform */
} relay_sample_t;

/* Bits of relay_outputs_t.cause while a trip is active. */
#define RELAY_CAUSE_50_A (1u << 0)
#define RELAY_CAUSE_50_B (1u << 1)
#define RELAY_CAUSE_50_C (1u << 2)
#define RELAY_CAUSE_50_N (1u << 3)
#define RELAY_CAUSE_51_A (1u << 4)
#define RELAY_CAUSE_51_B (1u << 5)
#define RELAY_CAUSE_51_C (1u << 6)
#define RELAY_CAUSE_51_N (1u << 7)

/* Edge events: set in relay_outputs_t.events only for the sample on which they happen. */
#define RELAY_EV_TRIP         (1u << 0) /* trip asserted */
#define RELAY_EV_TRIP_RESET   (1u << 1)
#define RELAY_EV_BF_TRIP      (1u << 2) /* breaker failure */
#define RELAY_EV_SV_BLOCKED   (1u << 3)
#define RELAY_EV_SV_RESTORED  (1u << 4)
#define RELAY_EV_HARM_BLOCK   (1u << 5) /* second-harmonic restraint started */
#define RELAY_EV_HARM_RELEASE (1u << 6)
#define RELAY_EV_AR_CLOSE     (1u << 7) /* auto-reclose issued a close command */
#define RELAY_EV_AR_LOCKOUT   (1u << 8)
#define RELAY_EV_AR_SUCCESS   (1u << 9) /* reclaim time passed without a new trip */

typedef struct {
    bool trip;       /* trip command: held until the line is dead and the breaker is no longer closed */
    bool bf_trip;    /* breaker failure: trip the upstream breaker */
    bool close_cmd;  /* auto-reclose close command, a pulse of close_pulse_s */
    bool sv_blocked; /* protection is blocked because samples are missing or not good */
    bool harm_block; /* time-overcurrent elements are held by second-harmonic restraint */
    bool ar_lockout;
    uint32_t cause;  /* RELAY_CAUSE_* bits while trip is set */
    uint32_t events; /* RELAY_EV_* bits for this sample */
    uint64_t sample_index;          /* index of this sample; missing samples reported with relay_core_gap() count */
    double rms[RELAY_CHANNELS];     /* fundamental RMS of IA, IB, IC, IN in amperes */
} relay_outputs_t;

/* Auto-reclose states. Exposed so that tests and the platform log can name them. */
typedef enum {
    RELAY_AR_IDLE = 0,
    RELAY_AR_DEAD,
    RELAY_AR_CLOSING,
    RELAY_AR_RECLAIM,
    RELAY_AR_LOCKOUT
} relay_ar_state_t;

/* Everything below is private state. Treat the structure as opaque and use the functions. */
typedef struct relay_core {
    relay_config_t cfg;

    /* derived from cfg at init */
    double fs;
    double dt;
    double peak_pickup_phase;
    double peak_pickup_earth;
    uint64_t n_bf;
    uint64_t n_close_pulse;
    uint64_t n_reclaim;
    uint64_t n_dead[RELAY_AR_MAX_SHOTS];

    /* one-cycle sliding DFT per channel */
    double c1[RELAY_SPC];
    double s1[RELAY_SPC];
    double c2[RELAY_SPC];
    double s2[RELAY_SPC];
    double buf[RELAY_CHANNELS][RELAY_SPC];
    double re1[RELAY_CHANNELS];
    double im1[RELAY_CHANNELS];
    double re2[RELAY_CHANNELS];
    double im2[RELAY_CHANNELS];
    uint32_t pos;
    uint32_t resync_count;

    uint64_t clock; /* samples seen, including samples reported missing */

    /* sampled-value supervision */
    bool sv_blocked;
    uint32_t good_run;
    uint32_t pending_events;

    /* protection elements */
    uint32_t inst_run[RELAY_CHANNELS];
    double progress[RELAY_CHANNELS];
    bool harm_block;
    uint32_t harm_run;

    /* trip and breaker failure */
    bool trip;
    uint32_t cause;
    bool bf_pending;
    uint64_t bf_start;
    bool bf_trip;

    /* auto-reclose */
    relay_ar_state_t ar_state;
    uint32_t ar_shot;
    bool ar_base_set;
    uint64_t ar_t_base;
    uint64_t ar_t_close;
    uint64_t ar_closed_run;
} relay_core_t;

/* Validate the settings and prepare the instance. The instance is unusable if this fails. */
relay_status_t relay_core_init(relay_core_t *core, const relay_config_t *cfg);

/* Process one sample. `out` is filled completely on every call. */
void relay_core_step(relay_core_t *core, const relay_sample_t *sample, relay_outputs_t *out);

/* Tell the core that `missing` samples never arrived (detected from sample-counter jumps).
 * Time moves on, protection is blocked until `sv.recovery_samples` good samples have arrived. */
void relay_core_gap(relay_core_t *core, uint32_t missing);

/* Operator reset of the auto-reclose lockout. */
void relay_core_ar_reset(relay_core_t *core);

relay_ar_state_t relay_core_ar_state(const relay_core_t *core);

#ifdef __cplusplus
}
#endif

#endif /* RELAY_CORE_H */
