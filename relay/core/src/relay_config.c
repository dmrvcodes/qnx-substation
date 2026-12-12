/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "relay/relay_config.h"

#include <math.h>
#include <string.h>

void relay_config_default(relay_config_t *cfg)
{
    memset(cfg, 0, sizeof *cfg);

    cfg->nominal_hz = 50.0;
    cfg->residual = RELAY_RESIDUAL_CALCULATED;

    /* The instantaneous elements sit above the inrush peak of the transformers on the feeder. */
    cfg->inst_phase = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 4000.0, .confirm_samples = 4 };
    cfg->inst_earth = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 800.0, .confirm_samples = 4 };

    cfg->timed_phase = (relay_timed_cfg_t){
        .enabled = true, .curve = RELAY_CURVE_IEC_SI, .pickup_a = 480.0, .tms = 0.2, .reset_s = 0.0
    };
    cfg->timed_earth = (relay_timed_cfg_t){
        .enabled = true, .curve = RELAY_CURVE_IEC_SI, .pickup_a = 80.0, .tms = 0.3, .reset_s = 0.0
    };

    cfg->harm = (relay_harm_cfg_t){ .enabled = true, .ratio = 0.15, .min_fundamental_a = 40.0 };

    cfg->ar = (relay_ar_cfg_t){
        .enabled = true,
        .shots = 1,
        .dead_s = { 0.5, 15.0, 15.0 },
        .reclaim_s = 10.0,
        .close_pulse_s = 0.1
    };

    cfg->bf = (relay_bf_cfg_t){ .enabled = true, .time_s = 0.15 };
    cfg->sv = (relay_sv_cfg_t){ .recovery_samples = RELAY_SPC };
    cfg->dead_line_a = 20.0;
}

static bool finite_positive(double v)
{
    return isfinite(v) && v > 0.0;
}

static bool finite_non_negative(double v)
{
    return isfinite(v) && v >= 0.0;
}

static bool inst_ok(const relay_inst_cfg_t *c)
{
    return !c->enabled ||
           (finite_positive(c->pickup_a) && c->confirm_samples >= 1 && c->confirm_samples <= RELAY_SPC);
}

static bool timed_ok(const relay_timed_cfg_t *c)
{
    if (!c->enabled) {
        return true;
    }
    const bool curve_ok = c->curve >= RELAY_CURVE_DEFINITE_TIME && c->curve <= RELAY_CURVE_IEC_LTI;
    return curve_ok && finite_positive(c->pickup_a) && finite_positive(c->tms) && finite_non_negative(c->reset_s);
}

static bool harm_ok(const relay_harm_cfg_t *c)
{
    return !c->enabled || (isfinite(c->ratio) && c->ratio > 0.0 && c->ratio < 1.0 &&
                           finite_non_negative(c->min_fundamental_a));
}

static bool ar_ok(const relay_ar_cfg_t *c)
{
    if (!c->enabled) {
        return true;
    }
    if (c->shots < 1 || c->shots > RELAY_AR_MAX_SHOTS) {
        return false;
    }
    for (uint32_t i = 0; i < c->shots; i++) {
        if (!finite_non_negative(c->dead_s[i])) {
            return false;
        }
    }
    return finite_positive(c->close_pulse_s) && isfinite(c->reclaim_s) && c->reclaim_s > c->close_pulse_s;
}

relay_status_t relay_config_validate(const relay_config_t *c)
{
    if (c == NULL) {
        return RELAY_ERR_NULL;
    }
    if (c->nominal_hz != 50.0 && c->nominal_hz != 60.0) {
        return RELAY_ERR_NOMINAL_HZ;
    }
    if (c->residual != RELAY_RESIDUAL_CALCULATED && c->residual != RELAY_RESIDUAL_MEASURED) {
        return RELAY_ERR_RESIDUAL;
    }
    if (!inst_ok(&c->inst_phase) || !inst_ok(&c->inst_earth)) {
        return RELAY_ERR_INST;
    }
    if (!timed_ok(&c->timed_phase) || !timed_ok(&c->timed_earth)) {
        return RELAY_ERR_TIMED;
    }
    if (!harm_ok(&c->harm)) {
        return RELAY_ERR_HARM;
    }
    if (!ar_ok(&c->ar)) {
        return RELAY_ERR_AR;
    }
    if (c->bf.enabled && !finite_positive(c->bf.time_s)) {
        return RELAY_ERR_BF;
    }
    if (c->sv.recovery_samples < 1 || c->sv.recovery_samples > 4 * RELAY_SPC) {
        return RELAY_ERR_SV;
    }
    if (!finite_positive(c->dead_line_a)) {
        return RELAY_ERR_DEAD_LINE;
    }
    /* A dead-line threshold at or above a phase pickup would make the line look dead under fault. */
    if ((c->inst_phase.enabled && c->dead_line_a >= c->inst_phase.pickup_a) ||
        (c->timed_phase.enabled && c->dead_line_a >= c->timed_phase.pickup_a)) {
        return RELAY_ERR_DEAD_LINE;
    }
    return RELAY_OK;
}

const char *relay_status_str(relay_status_t status)
{
    switch (status) {
    case RELAY_OK:
        return "ok";
    case RELAY_ERR_NULL:
        return "null pointer";
    case RELAY_ERR_NOMINAL_HZ:
        return "nominal frequency must be 50 or 60 Hz";
    case RELAY_ERR_RESIDUAL:
        return "unknown residual current source";
    case RELAY_ERR_INST:
        return "instantaneous element: pickup must be positive, confirm samples in 1..80";
    case RELAY_ERR_TIMED:
        return "time-overcurrent element: unknown curve, or pickup/tms not positive, or reset time negative";
    case RELAY_ERR_HARM:
        return "harmonic restraint: ratio must be in (0,1), minimum fundamental not negative";
    case RELAY_ERR_AR:
        return "auto-reclose: shots 1..3, dead times not negative, reclaim time longer than close pulse";
    case RELAY_ERR_BF:
        return "breaker failure: time must be positive";
    case RELAY_ERR_SV:
        return "sampled-value supervision: recovery samples must be in 1..320";
    case RELAY_ERR_DEAD_LINE:
        return "dead-line current must be positive and below the phase pickups";
    }
    return "unknown status";
}
