/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ANSI 50 / 50N: instantaneous elements. */
#include "rig.h"
#include "testing.h"

static relay_config_t inst_config(void)
{
    relay_config_t cfg = rig_quiet_config();
    cfg.inst_phase = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 1000.0, .confirm_samples = 4 };
    return cfg;
}

/* A-phase fault of 10 kA RMS from a current zero. The independent detector below counts samples at or
 * above sqrt(2) * pickup; the relay has to trip on the fourth in a row, and not before. */
static void test_trips_on_the_fourth_consecutive_sample(void)
{
    const relay_config_t cfg = inst_config();
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    CHECK_EQ(rig.n % RELAY_SPC, 0);

    const uint64_t start = rig.n;
    int64_t expected = -1;
    int run = 0;
    for (int k = 0; k < 40; k++) {
        const double ia = rig_sine(10000.0 * RIG_SQRT2, rig.n, 0.0);
        const double ib = rig_sine(100.0 * RIG_SQRT2, rig.n, rig_phase_shift(1));
        const double ic = rig_sine(100.0 * RIG_SQRT2, rig.n, rig_phase_shift(2));
        run = (fabs(ia) >= 1000.0 * RIG_SQRT2) ? run + 1 : 0;
        if (run == 4 && expected < 0) {
            expected = (int64_t)rig.n;
        }
        rig_feed(&rig, ia, ib, ic, ia + ib + ic);
    }

    CHECK_EQ(expected - (int64_t)start, 5); /* samples 2, 3, 4, 5 are the first four above 1414 A */
    CHECK_EQ(rig_first(&rig, RELAY_EV_TRIP), expected);
    CHECK_EQ(rig_count(&rig, RELAY_EV_TRIP), 1);
    CHECK_EQ(rig.out.cause, RELAY_CAUSE_50_A);
}

static void test_every_phase_reports_its_own_cause(void)
{
    for (unsigned p = 0; p < 3; p++) {
        const relay_config_t cfg = inst_config();
        rig_t rig;
        rig_init(&rig, &cfg);
        rig_warm_up(&rig, 100.0);
        double rms[3] = { 100.0, 100.0, 100.0 };
        rms[p] = 10000.0;
        rig_feed_rms(&rig, rms[0], rms[1], rms[2], 0.0, 40);
        CHECK(rig.out.trip);
        CHECK_EQ(rig.out.cause, RELAY_CAUSE_50_A << p);
    }
}

static void test_fault_starting_on_the_negative_half_cycle(void)
{
    const relay_config_t cfg = inst_config();
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    const uint64_t start = rig.n;
    for (int k = 0; k < 40; k++) {
        const double ia = rig_sine(10000.0 * RIG_SQRT2, rig.n, RIG_PI); /* starts negative */
        rig_feed(&rig, ia, 0.0, 0.0, ia);
    }
    CHECK_EQ(rig_first(&rig, RELAY_EV_TRIP) - (int64_t)start, 5);
}

/* The element needs the RMS value to exceed the setting: at the setting itself the peak only touches the
 * threshold once per half-cycle. How far above it takes to get four samples in a row depends on how the
 * waveform falls between the samples (1 % is enough for some phases and not for others), 5 % always is. */
static void test_needs_the_current_to_exceed_the_setting(void)
{
    const double factor[] = { 0.9, 1.0 };
    for (unsigned k = 0; k < 2; k++) {
        const relay_config_t cfg = inst_config();
        rig_t rig;
        rig_init(&rig, &cfg);
        rig_warm_up(&rig, 100.0);
        rig_feed_balanced(&rig, 1000.0 * factor[k], 4000);
        CHECK(!rig.saw_trip);
    }
    const relay_config_t cfg = inst_config();
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    rig_feed_balanced(&rig, 1000.0 * 1.05, 200);
    CHECK(rig.saw_trip);
}

static void test_short_spikes_are_ignored(void)
{
    for (int width = 3; width <= 4; width++) {
        const relay_config_t cfg = inst_config();
        rig_t rig;
        rig_init(&rig, &cfg);
        rig_warm_up(&rig, 100.0);
        for (int k = 0; k < 200; k++) {
            const double base = rig_sine(100.0 * RIG_SQRT2, rig.n, 0.0);
            const double ia = (k >= 20 && k < 20 + width) ? 20000.0 : base;
            rig_feed(&rig, ia, 0.0, 0.0, ia);
        }
        CHECK_EQ(rig.saw_trip, width == 4);
    }
}

static void test_earth_element_with_measured_residual(void)
{
    relay_config_t cfg = rig_quiet_config();
    cfg.residual = RELAY_RESIDUAL_MEASURED;
    cfg.inst_earth = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 200.0, .confirm_samples = 4 };
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0); /* residual channel is zero here: the phases are balanced */
    CHECK(!rig.saw_trip);

    for (int k = 0; k < 40; k++) {
        const double in = rig_sine(500.0 * RIG_SQRT2, rig.n, 0.0);
        rig_feed(&rig, 0.0, 0.0, 0.0, in);
    }
    CHECK(rig.out.trip);
    CHECK_EQ(rig.out.cause, RELAY_CAUSE_50_N);
}

static void test_calculated_residual_sees_a_single_phase_fault(void)
{
    relay_config_t cfg = inst_config();
    cfg.inst_earth = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 200.0, .confirm_samples = 4 };
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    rig_feed_rms(&rig, 10000.0, 100.0, 100.0, 0.0, 40);
    CHECK_EQ(rig.out.cause, RELAY_CAUSE_50_A | RELAY_CAUSE_50_N);
}

static void test_balanced_load_leaves_the_calculated_residual_at_zero(void)
{
    relay_config_t cfg = inst_config();
    cfg.inst_earth = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 5.0, .confirm_samples = 1 };
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_feed_balanced(&rig, 300.0, 4000);
    CHECK(!rig.saw_trip);
    CHECK_NEAR(rig.out.rms[RELAY_CH_N], 0.0, 1e-6);
}

static void test_disabled_element_does_not_operate(void)
{
    relay_config_t cfg = inst_config();
    cfg.inst_phase.enabled = false;
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    rig_feed_balanced(&rig, 10000.0, 400);
    CHECK(!rig.saw_trip);
}

int main(void)
{
    test_trips_on_the_fourth_consecutive_sample();
    test_every_phase_reports_its_own_cause();
    test_fault_starting_on_the_negative_half_cycle();
    test_needs_the_current_to_exceed_the_setting();
    test_short_spikes_are_ignored();
    test_earth_element_with_measured_residual();
    test_calculated_residual_sees_a_single_phase_fault();
    test_balanced_load_leaves_the_calculated_residual_at_zero();
    test_disabled_element_does_not_operate();
    return testing_finish("inst");
}
