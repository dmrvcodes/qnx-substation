/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "relay_dft.h"

#include <string.h>

#define RELAY_PI 3.14159265358979323846

void relay_dft_init_tables(relay_core_t *core)
{
    for (uint32_t m = 0; m < RELAY_SPC; m++) {
        const double angle = 2.0 * RELAY_PI * (double)m / (double)RELAY_SPC;
        core->c1[m] = cos(angle);
        core->s1[m] = sin(angle);
        core->c2[m] = cos(2.0 * angle);
        core->s2[m] = sin(2.0 * angle);
    }
    memset(core->buf, 0, sizeof core->buf);
    memset(core->re1, 0, sizeof core->re1);
    memset(core->im1, 0, sizeof core->im1);
    memset(core->re2, 0, sizeof core->re2);
    memset(core->im2, 0, sizeof core->im2);
}

void relay_dft_push(relay_core_t *core, uint32_t pos, const double x[RELAY_CHANNELS])
{
    const double c1 = core->c1[pos];
    const double s1 = core->s1[pos];
    const double c2 = core->c2[pos];
    const double s2 = core->s2[pos];

    for (unsigned ch = 0; ch < RELAY_CHANNELS; ch++) {
        const double delta = x[ch] - core->buf[ch][pos];
        core->buf[ch][pos] = x[ch];
        core->re1[ch] += delta * c1;
        core->im1[ch] -= delta * s1;
        core->re2[ch] += delta * c2;
        core->im2[ch] -= delta * s2;
    }
}

void relay_dft_resync(relay_core_t *core)
{
    for (unsigned ch = 0; ch < RELAY_CHANNELS; ch++) {
        double re1 = 0.0;
        double im1 = 0.0;
        double re2 = 0.0;
        double im2 = 0.0;
        for (uint32_t m = 0; m < RELAY_SPC; m++) {
            const double v = core->buf[ch][m];
            re1 += v * core->c1[m];
            im1 -= v * core->s1[m];
            re2 += v * core->c2[m];
            im2 -= v * core->s2[m];
        }
        core->re1[ch] = re1;
        core->im1[ch] = im1;
        core->re2[ch] = re2;
        core->im2[ch] = im2;
    }
}
