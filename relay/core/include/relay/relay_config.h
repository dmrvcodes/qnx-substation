/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Relay settings: what the protection functions are set to, and how they are validated.
 *
 * All currents are primary amperes, RMS. All times are seconds. The core never reads a clock:
 * every time in the settings is converted to a number of samples when the core is initialised.
 */
#ifndef RELAY_CONFIG_H
#define RELAY_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* IEC 61850-9-2LE fixes 80 samples per cycle: 4000 samples/s at 50 Hz, 4800 samples/s at 60 Hz. */
#define RELAY_SPC 80

/* Current channels, in the order of a 9-2LE current set: A, B, C, neutral. */
#define RELAY_CH_A 0
#define RELAY_CH_B 1
#define RELAY_CH_C 2
#define RELAY_CH_N 3
#define RELAY_CHANNELS 4

#define RELAY_AR_MAX_SHOTS 3

typedef enum {
    RELAY_OK = 0,
    RELAY_ERR_NULL,
    RELAY_ERR_NOMINAL_HZ,
    RELAY_ERR_RESIDUAL,
    RELAY_ERR_INST,
    RELAY_ERR_TIMED,
    RELAY_ERR_HARM,
    RELAY_ERR_AR,
    RELAY_ERR_BF,
    RELAY_ERR_SV,
    RELAY_ERR_DEAD_LINE
} relay_status_t;

/* Where the neutral (earth) current comes from. */
typedef enum {
    RELAY_RESIDUAL_CALCULATED, /* IN = IA + IB + IC, computed by the relay */
    RELAY_RESIDUAL_MEASURED    /* IN is the fourth current channel of the sample stream */
} relay_residual_t;

typedef enum {
    RELAY_CURVE_DEFINITE_TIME, /* delay = tms seconds */
    RELAY_CURVE_IEC_SI,        /* standard inverse:       t = tms * 0.14 / (m^0.02 - 1) */
    RELAY_CURVE_IEC_VI,        /* very inverse:           t = tms * 13.5 / (m - 1)      */
    RELAY_CURVE_IEC_EI,        /* extremely inverse:      t = tms * 80   / (m^2 - 1)    */
    RELAY_CURVE_IEC_LTI        /* long-time inverse:      t = tms * 120  / (m - 1)      */
} relay_curve_t;                /* m = I / pickup */

/* ANSI 50 / 50N: instantaneous element on instantaneous values.
 * It operates when |i| >= sqrt(2) * pickup_a for `confirm_samples` consecutive samples, so a current
 * with RMS value just above the pickup is needed before it can operate. The fixed detection window is
 * confirm_samples / sample rate (4 samples = 1 ms at 4000 samples/s). */
typedef struct {
    bool enabled;
    double pickup_a;
    uint32_t confirm_samples;
} relay_inst_cfg_t;

/* ANSI 51 / 51N: time-overcurrent element on the fundamental RMS value (one-cycle DFT).
 * The operating time follows the curve for the current ratio m = I / pickup_a and is integrated
 * sample by sample, so changing current is handled the way IEC 60255-151 describes. */
typedef struct {
    bool enabled;
    relay_curve_t curve;
    double pickup_a;
    double tms;     /* time multiplier, or the delay in seconds for definite time */
    double reset_s; /* 0: progress is cleared at once when the current drops; >0: it decays linearly */
} relay_timed_cfg_t;

/* Second-harmonic restraint for the time-overcurrent elements (transformer inrush).
 * The elements are held once I2 / I1 >= ratio in any phase has lasted 1.25 cycles, so the short
 * disturbance at the inception of an ordinary fault does not count; the hold ends below 0.9 * ratio.
 * Instantaneous elements are not restrained: set them above the expected inrush peak. */
typedef struct {
    bool enabled;
    double ratio;
    double min_fundamental_a; /* ignore the ratio while the fundamental is below this value */
} relay_harm_cfg_t;

/* ANSI 79: auto-reclose. `shots` is the number of reclose attempts after the first trip. */
typedef struct {
    bool enabled;
    uint32_t shots;
    double dead_s[RELAY_AR_MAX_SHOTS]; /* dead time before each shot, from the breaker opening */
    double reclaim_s;                  /* reclaim time, from the close command */
    double close_pulse_s;              /* length of the close command */
} relay_ar_cfg_t;

/* ANSI 50BF: breaker failure. After a trip, if the line is still not dead after time_s, bf_trip is set. */
typedef struct {
    bool enabled;
    double time_s;
} relay_bf_cfg_t;

/* Sampled-value supervision. Protection is blocked until this many consecutive good samples have
 * arrived (also right after power-up, which fills the one-cycle window). */
typedef struct {
    uint32_t recovery_samples;
} relay_sv_cfg_t;

typedef struct {
    double nominal_hz; /* 50 or 60 */
    relay_residual_t residual;
    relay_inst_cfg_t inst_phase;   /* 50  */
    relay_inst_cfg_t inst_earth;   /* 50N */
    relay_timed_cfg_t timed_phase; /* 51  */
    relay_timed_cfg_t timed_earth; /* 51N */
    relay_harm_cfg_t harm;
    relay_ar_cfg_t ar;
    relay_bf_cfg_t bf;
    relay_sv_cfg_t sv;
    /* The line counts as dead below this current in all phases. It resets the trip, cancels breaker
     * failure and allows the auto-reclose to close. */
    double dead_line_a;
} relay_config_t;

/* Fill in settings for a 20 kV feeder rated 400 A. */
void relay_config_default(relay_config_t *cfg);

relay_status_t relay_config_validate(const relay_config_t *cfg);

const char *relay_status_str(relay_status_t status);

#ifdef __cplusplus
}
#endif

#endif /* RELAY_CONFIG_H */
