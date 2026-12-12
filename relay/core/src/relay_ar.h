/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef RELAY_AR_H
#define RELAY_AR_H

#include "relay/relay_core.h"

typedef struct {
    uint64_t now;          /* samples processed so far, including this one */
    bool prot_trip_edge;   /* protection (not breaker failure) asserted a new trip on this sample */
    bool bf_edge;          /* breaker failure on this sample */
    bool trip_active;
    relay_breaker_t breaker;
    bool line_dead;
    bool blocked;          /* sampled values are not trustworthy */
} relay_ar_inputs_t;

typedef struct {
    bool close_cmd;
    uint32_t events;       /* RELAY_EV_AR_* bits */
} relay_ar_result_t;

/*
 * Auto-reclose, in the order of a normal cycle:
 *   IDLE -> (trip) DEAD -> (dead time over, breaker open, line dead) CLOSING -> (pulse sent) RECLAIM
 *        -> (reclaim time over) IDLE
 * A new trip while CLOSING or RECLAIM starts the next shot, or LOCKOUT after the last one.
 * Breaker failure always goes to LOCKOUT. LOCKOUT ends by operator reset, or when the breaker has
 * been closed by hand for one reclaim time without a trip.
 */
void relay_ar_step(relay_core_t *core, const relay_ar_inputs_t *in, relay_ar_result_t *result);

void relay_ar_reset(relay_core_t *core);

#endif /* RELAY_AR_H */
