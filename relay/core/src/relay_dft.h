/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * One-cycle sliding DFT of the fundamental and the second harmonic, for every channel.
 *
 * The window is a circular buffer of RELAY_SPC samples. When a sample replaces the oldest one, each
 * of the four sums moves by (new - old) * coefficient, so one update costs a handful of multiply-adds
 * no matter what the signal looks like. The coefficient follows the slot in the buffer, not the time,
 * which only rotates the phasor: magnitudes are exactly those of a time-ordered DFT.
 *
 * Rounding errors in the running sums are removed by relay_dft_resync() every few seconds.
 */
#ifndef RELAY_DFT_H
#define RELAY_DFT_H

#include <math.h>

#include "relay/relay_core.h"

#define RELAY_SQRT2 1.4142135623730951

/* Fill the coefficient tables and clear the window. */
void relay_dft_init_tables(relay_core_t *core);

/* Store one sample per channel in slot `pos` and update the running sums. */
void relay_dft_push(relay_core_t *core, uint32_t pos, const double x[RELAY_CHANNELS]);

/* Recompute the running sums from the buffer. */
void relay_dft_resync(relay_core_t *core);

/* Fundamental RMS value of a channel. */
static inline double relay_dft_rms1(const relay_core_t *core, unsigned ch)
{
    const double re = core->re1[ch];
    const double im = core->im1[ch];
    return (RELAY_SQRT2 / (double)RELAY_SPC) * sqrt(re * re + im * im);
}

/* Squared magnitudes of the fundamental and second-harmonic bins, in the same (unscaled) units. */
static inline double relay_dft_mag1_sq(const relay_core_t *core, unsigned ch)
{
    return core->re1[ch] * core->re1[ch] + core->im1[ch] * core->im1[ch];
}

static inline double relay_dft_mag2_sq(const relay_core_t *core, unsigned ch)
{
    return core->re2[ch] * core->re2[ch] + core->im2[ch] * core->im2[ch];
}

#endif /* RELAY_DFT_H */
