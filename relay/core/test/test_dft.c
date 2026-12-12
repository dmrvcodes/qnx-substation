/* SPDX-License-Identifier: GPL-3.0-or-later */
/* White-box tests of the sliding DFT against a direct DFT computed independently of the core. */
#include <math.h>
#include <stdint.h>

#include "relay_dft.h"
#include "rig.h"
#include "testing.h"

static double lcg_uniform(uint64_t *state) /* uniform in [-1, 1) */
{
    *state = *state * 6364136223846793005ULL + 1442695040888963407ULL;
    return ((double)(*state >> 11) / 9007199254740992.0) * 2.0 - 1.0;
}

/* Squared magnitude of bin k of one time-ordered cycle. */
static double direct_mag_sq(const double x[RELAY_SPC], unsigned k)
{
    double re = 0.0;
    double im = 0.0;
    for (unsigned m = 0; m < RELAY_SPC; m++) {
        const double angle = 2.0 * RIG_PI * (double)k * (double)m / (double)RELAY_SPC;
        re += x[m] * cos(angle);
        im -= x[m] * sin(angle);
    }
    return re * re + im * im;
}

static void test_matches_direct_dft(void)
{
    relay_config_t cfg = rig_quiet_config();
    relay_core_t core;
    CHECK(relay_core_init(&core, &cfg) == RELAY_OK);

    double hist[RELAY_CHANNELS][RELAY_SPC] = { { 0.0 } };
    uint64_t seed = 12345;
    uint32_t pos = 0;
    int checked = 0;

    for (uint64_t n = 1; n <= 20000; n++) {
        double x[RELAY_CHANNELS];
        for (unsigned ch = 0; ch < RELAY_CHANNELS; ch++) {
            x[ch] = 1000.0 * lcg_uniform(&seed);
            hist[ch][pos] = x[ch];
        }
        relay_dft_push(&core, pos, x);
        pos = (pos + 1) % RELAY_SPC;

        if (n >= RELAY_SPC && n % 997 == 0) {
            for (unsigned ch = 0; ch < RELAY_CHANNELS; ch++) {
                double ordered[RELAY_SPC];
                for (unsigned m = 0; m < RELAY_SPC; m++) {
                    ordered[m] = hist[ch][(pos + m) % RELAY_SPC]; /* the oldest sample is at pos */
                }
                const double want1 = direct_mag_sq(ordered, 1);
                const double want2 = direct_mag_sq(ordered, 2);
                CHECK_NEAR(relay_dft_mag1_sq(&core, ch), want1, 1e-9 * want1 + 1e-9);
                CHECK_NEAR(relay_dft_mag2_sq(&core, ch), want2, 1e-9 * want2 + 1e-9);
                checked++;
            }
        }
    }
    CHECK_EQ(checked, 20 * RELAY_CHANNELS); /* every 997th sample from the 80th: 20 checkpoints */
}

static void test_pure_sine_gives_its_rms(void)
{
    relay_config_t cfg = rig_quiet_config();
    relay_core_t core;
    CHECK(relay_core_init(&core, &cfg) == RELAY_OK);

    uint32_t pos = 0;
    for (uint64_t n = 0; n < 3 * RELAY_SPC; n++) {
        const double v = rig_sine(100.0, n, 0.3);
        const double x[RELAY_CHANNELS] = { v, 2.0 * v, 0.0, -v };
        relay_dft_push(&core, pos, x);
        pos = (pos + 1) % RELAY_SPC;
    }
    CHECK_NEAR(relay_dft_rms1(&core, 0), 100.0 / RIG_SQRT2, 1e-9);
    CHECK_NEAR(relay_dft_rms1(&core, 1), 200.0 / RIG_SQRT2, 1e-9);
    CHECK_NEAR(relay_dft_rms1(&core, 2), 0.0, 1e-9);
    CHECK_NEAR(relay_dft_rms1(&core, 3), 100.0 / RIG_SQRT2, 1e-9);
}

static void test_second_harmonic_ratio(void)
{
    relay_config_t cfg = rig_quiet_config();
    relay_core_t core;
    CHECK(relay_core_init(&core, &cfg) == RELAY_OK);

    uint32_t pos = 0;
    for (uint64_t n = 0; n < 3 * RELAY_SPC; n++) {
        const double v = rig_sine(100.0, n, 0.0) + rig_sine(30.0, 2 * n, 0.7);
        const double x[RELAY_CHANNELS] = { v, 0.0, 0.0, 0.0 };
        relay_dft_push(&core, pos, x);
        pos = (pos + 1) % RELAY_SPC;
    }
    CHECK_NEAR(sqrt(relay_dft_mag2_sq(&core, 0) / relay_dft_mag1_sq(&core, 0)), 0.3, 1e-9);
}

static void test_dc_and_third_harmonic_are_rejected(void)
{
    relay_config_t cfg = rig_quiet_config();
    relay_core_t core;
    CHECK(relay_core_init(&core, &cfg) == RELAY_OK);

    uint32_t pos = 0;
    for (uint64_t n = 0; n < 3 * RELAY_SPC; n++) {
        const double v = 50.0 + rig_sine(40.0, 3 * n, 0.2);
        const double x[RELAY_CHANNELS] = { v, 0.0, 0.0, 0.0 };
        relay_dft_push(&core, pos, x);
        pos = (pos + 1) % RELAY_SPC;
    }
    CHECK_NEAR(relay_dft_rms1(&core, 0), 0.0, 1e-9);
    CHECK_NEAR(relay_dft_mag2_sq(&core, 0), 0.0, 1e-9);
}

static void test_resync_matches_running_sums(void)
{
    relay_config_t cfg = rig_quiet_config();
    relay_core_t core;
    CHECK(relay_core_init(&core, &cfg) == RELAY_OK);

    uint64_t seed = 99;
    uint32_t pos = 0;
    for (int n = 0; n < 5000; n++) {
        double x[RELAY_CHANNELS];
        for (unsigned ch = 0; ch < RELAY_CHANNELS; ch++) {
            x[ch] = 500.0 * lcg_uniform(&seed);
        }
        relay_dft_push(&core, pos, x);
        pos = (pos + 1) % RELAY_SPC;
    }
    const double before = relay_dft_mag1_sq(&core, 2);
    relay_dft_resync(&core);
    CHECK_NEAR(relay_dft_mag1_sq(&core, 2), before, 1e-9 * before);
}

/* Through relay_core_step, which re-synchronises the sums every 65536 samples: after 300000 noisy
 * samples the reported RMS still equals a direct DFT of the last cycle. */
static void test_no_drift_over_a_long_run(void)
{
    relay_config_t cfg = rig_quiet_config();
    rig_t rig;
    rig_init(&rig, &cfg);

    double hist[RELAY_SPC] = { 0.0 };
    uint64_t seed = 7;
    for (uint64_t n = 0; n < 300000; n++) {
        const double v = rig_sine(300.0, n, 0.1) + 40.0 * lcg_uniform(&seed);
        hist[n % RELAY_SPC] = v;
        rig_feed(&rig, v, 0.0, 0.0, 0.0);
    }
    double ordered[RELAY_SPC];
    for (unsigned m = 0; m < RELAY_SPC; m++) {
        ordered[m] = hist[(300000 + m) % RELAY_SPC];
    }
    const double want = (RIG_SQRT2 / (double)RELAY_SPC) * sqrt(direct_mag_sq(ordered, 1));
    CHECK_NEAR(rig.out.rms[0], want, 1e-9 * want);
}

int main(void)
{
    test_matches_direct_dft();
    test_pure_sine_gives_its_rms();
    test_second_harmonic_ratio();
    test_dc_and_third_harmonic_are_rejected();
    test_resync_matches_running_sums();
    test_no_drift_over_a_long_run();
    return testing_finish("dft");
}
