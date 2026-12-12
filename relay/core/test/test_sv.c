/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Sampled-value supervision: bad quality, bad values, missing samples. */
#include "rig.h"
#include "testing.h"

static relay_config_t sv_config(void)
{
    relay_config_t cfg = rig_quiet_config();
    cfg.inst_phase = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 1000.0, .confirm_samples = 4 };
    return cfg;
}

/* Right after power-up the window is empty. Nothing may operate until 80 good samples have arrived,
 * even with a large fault current from the very first sample. */
static void test_startup_blocks_protection_until_the_window_is_full(void)
{
    const relay_config_t cfg = sv_config();
    rig_t rig;
    rig_init(&rig, &cfg);

    for (int k = 0; k < RELAY_SPC - 1; k++) {
        rig_feed_balanced(&rig, 10000.0, 1);
        CHECK(rig.out.sv_blocked);
    }
    CHECK(!rig.saw_trip);

    rig_feed_balanced(&rig, 10000.0, 1);
    CHECK(!rig.out.sv_blocked);
    CHECK_EQ(rig_first(&rig, RELAY_EV_SV_RESTORED), RELAY_SPC - 1);
    CHECK_EQ(rig_count(&rig, RELAY_EV_SV_BLOCKED), 0); /* it started blocked */

    rig_feed_balanced(&rig, 10000.0, RELAY_SPC);
    CHECK(rig.saw_trip);
    CHECK(rig_first(&rig, RELAY_EV_TRIP) >= RELAY_SPC - 1);
}

static void test_a_bad_sample_blocks_until_a_cycle_of_good_samples(void)
{
    const relay_config_t cfg = sv_config();
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    CHECK(!rig.out.sv_blocked);

    const int64_t bad = (int64_t)rig.n;
    rig.quality = false;
    rig_feed_balanced(&rig, 10000.0, 1);
    rig.quality = true;
    CHECK(rig.out.sv_blocked);
    CHECK_EQ(rig_last(&rig, RELAY_EV_SV_BLOCKED), bad);

    rig_feed_balanced(&rig, 10000.0, 300);
    CHECK(rig.saw_trip);
    CHECK(rig_first(&rig, RELAY_EV_TRIP) >= bad + RELAY_SPC);
    CHECK_EQ(rig_last(&rig, RELAY_EV_SV_RESTORED), bad + RELAY_SPC);
}

/* NaN, infinity and absurd values are not measurements: they count as bad samples and must not
 * leave anything behind in the running sums. */
static void test_values_that_are_not_measurements(void)
{
    const double bad_values[] = { NAN, INFINITY, -INFINITY, 1e300, -1e300 };
    for (unsigned k = 0; k < sizeof bad_values / sizeof bad_values[0]; k++) {
        const relay_config_t cfg = sv_config();
        rig_t rig;
        rig_init(&rig, &cfg);
        rig_feed_balanced(&rig, 300.0, 200);
        rig_feed(&rig, bad_values[k], 0.0, 0.0, 0.0);
        CHECK(rig.out.sv_blocked);
        CHECK(isfinite(rig.out.rms[0]) && isfinite(rig.out.rms[1]) && isfinite(rig.out.rms[3]));

        rig_feed_balanced(&rig, 300.0, 400);
        CHECK(!rig.out.sv_blocked);
        CHECK_NEAR(rig.out.rms[0], 300.0, 1e-6);
        CHECK_NEAR(rig.out.rms[1], 300.0, 1e-6);
        CHECK(!rig.saw_trip);
    }
}

static void test_measured_residual_is_checked_too(void)
{
    relay_config_t cfg = sv_config();
    cfg.residual = RELAY_RESIDUAL_MEASURED;
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    rig_feed(&rig, 0.0, 0.0, 0.0, NAN);
    CHECK(rig.out.sv_blocked);
}

static void test_missing_samples(void)
{
    const relay_config_t cfg = sv_config();
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);

    relay_core_gap(&rig.core, 0); /* nothing missing: nothing happens */
    rig_feed_balanced(&rig, 100.0, 1);
    CHECK(!rig.out.sv_blocked);
    CHECK_EQ(rig.out.sample_index, 160);

    relay_core_gap(&rig.core, 10);
    relay_core_gap(&rig.core, 5); /* a second report while already blocked adds time, not events */
    rig_feed_balanced(&rig, 100.0, 1);
    CHECK(rig.out.sv_blocked);
    CHECK_EQ(rig.out.sample_index, 161 + 15);
    CHECK_EQ(rig_count(&rig, RELAY_EV_SV_BLOCKED), 1);

    rig_feed_balanced(&rig, 100.0, 2 * RELAY_SPC);
    CHECK(!rig.out.sv_blocked);
    CHECK_EQ(rig_last(&rig, RELAY_EV_SV_RESTORED), 161 + 15 + RELAY_SPC - 1);
}

/* A trip is a command to the breaker: it stays while the samples cannot be trusted, and only resets
 * after the line is seen dead again with good samples. */
static void test_trip_holds_while_blocked(void)
{
    const relay_config_t cfg = sv_config();
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    rig_feed_balanced(&rig, 10000.0, 40);
    CHECK(rig.out.trip);

    rig.breaker = RELAY_BREAKER_OPEN;
    rig.quality = false;
    for (int k = 0; k < 300; k++) {
        rig_feed(&rig, 0.0, 0.0, 0.0, 0.0);
        CHECK(rig.out.trip);
    }
    rig.quality = true;
    rig_feed_balanced(&rig, 0.0, 4 * RELAY_SPC);
    CHECK(!rig.out.trip);
    CHECK_EQ(rig_count(&rig, RELAY_EV_TRIP_RESET), 1);
}

static void test_short_recovery_setting(void)
{
    relay_config_t cfg = sv_config();
    cfg.sv.recovery_samples = 1;
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_feed_balanced(&rig, 100.0, 1);
    CHECK(!rig.out.sv_blocked);
    rig.quality = false;
    rig_feed_balanced(&rig, 100.0, 1);
    CHECK(rig.out.sv_blocked);
    rig.quality = true;
    rig_feed_balanced(&rig, 100.0, 1);
    CHECK(!rig.out.sv_blocked);
}

int main(void)
{
    test_startup_blocks_protection_until_the_window_is_full();
    test_a_bad_sample_blocks_until_a_cycle_of_good_samples();
    test_values_that_are_not_measurements();
    test_measured_residual_is_checked_too();
    test_missing_samples();
    test_trip_holds_while_blocked();
    test_short_recovery_setting();
    return testing_finish("sv");
}
