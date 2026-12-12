/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "relay_ar.h"

static void enter_lockout(relay_core_t *core, relay_ar_result_t *result)
{
    core->ar_state = RELAY_AR_LOCKOUT;
    core->ar_closed_run = 0;
    result->events |= RELAY_EV_AR_LOCKOUT;
}

static void start_dead_time(relay_core_t *core, uint64_t now)
{
    core->ar_state = RELAY_AR_DEAD;
    core->ar_base_set = false; /* the dead time restarts when the breaker is seen open */
    core->ar_t_base = now;
}

static void trip_during_cycle(relay_core_t *core, uint64_t now, relay_ar_result_t *result)
{
    if (core->ar_shot < core->cfg.ar.shots) {
        core->ar_shot++;
        start_dead_time(core, now);
    } else {
        enter_lockout(core, result);
    }
}

void relay_ar_step(relay_core_t *core, const relay_ar_inputs_t *in, relay_ar_result_t *result)
{
    result->close_cmd = false;
    result->events = 0;

    if (!core->cfg.ar.enabled) {
        return;
    }

    if (in->bf_edge) {
        if (core->ar_state != RELAY_AR_LOCKOUT) {
            enter_lockout(core, result);
        }
        return;
    }

    switch (core->ar_state) {
    case RELAY_AR_IDLE:
        if (in->prot_trip_edge) {
            core->ar_shot = 1;
            start_dead_time(core, in->now);
        }
        break;

    case RELAY_AR_DEAD:
        if (!core->ar_base_set && in->breaker == RELAY_BREAKER_OPEN) {
            core->ar_base_set = true;
            core->ar_t_base = in->now;
        }
        if (!in->trip_active && !in->blocked && in->breaker != RELAY_BREAKER_CLOSED && in->line_dead &&
            in->now - core->ar_t_base >= core->n_dead[core->ar_shot - 1]) {
            core->ar_state = RELAY_AR_CLOSING;
            core->ar_t_close = in->now;
            result->close_cmd = true;
            result->events |= RELAY_EV_AR_CLOSE;
        }
        break;

    case RELAY_AR_CLOSING:
        if (in->prot_trip_edge) {
            trip_during_cycle(core, in->now, result);
        } else if (in->now - core->ar_t_close < core->n_close_pulse) {
            result->close_cmd = true;
        } else {
            core->ar_state = RELAY_AR_RECLAIM;
        }
        break;

    case RELAY_AR_RECLAIM:
        if (in->prot_trip_edge) {
            trip_during_cycle(core, in->now, result);
        } else if (in->now - core->ar_t_close >= core->n_reclaim) {
            core->ar_state = RELAY_AR_IDLE;
            core->ar_shot = 0;
            result->events |= RELAY_EV_AR_SUCCESS;
        }
        break;

    case RELAY_AR_LOCKOUT:
        if (in->breaker == RELAY_BREAKER_CLOSED && !in->trip_active) {
            core->ar_closed_run++;
        } else {
            core->ar_closed_run = 0;
        }
        if (core->ar_closed_run >= core->n_reclaim) {
            core->ar_state = RELAY_AR_IDLE;
            core->ar_shot = 0;
            core->ar_closed_run = 0;
        }
        break;
    }
}

void relay_ar_reset(relay_core_t *core)
{
    if (core->ar_state == RELAY_AR_LOCKOUT) {
        core->ar_state = RELAY_AR_IDLE;
        core->ar_shot = 0;
        core->ar_closed_run = 0;
    }
}
