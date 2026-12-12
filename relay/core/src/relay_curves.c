/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "relay_curves.h"

#include <math.h>

double relay_curve_time(relay_curve_t curve, double tms, double m)
{
    switch (curve) {
    case RELAY_CURVE_DEFINITE_TIME:
        return tms;
    case RELAY_CURVE_IEC_SI:
        return tms * 0.14 / (pow(m, 0.02) - 1.0);
    case RELAY_CURVE_IEC_VI:
        return tms * 13.5 / (m - 1.0);
    case RELAY_CURVE_IEC_EI:
        return tms * 80.0 / (m * m - 1.0);
    case RELAY_CURVE_IEC_LTI:
        return tms * 120.0 / (m - 1.0);
    }
    return tms;
}
