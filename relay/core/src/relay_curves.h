/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef RELAY_CURVES_H
#define RELAY_CURVES_H

#include "relay/relay_config.h"

/* Operating time in seconds for the current ratio m = I / pickup, for m > 1.
 * Definite time ignores m and returns tms. */
double relay_curve_time(relay_curve_t curve, double tms, double m);

#endif /* RELAY_CURVES_H */
