/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ANSI 51 / 51N: time-overcurrent elements. */
#include "rig.h"
#include "testing.h"

#define PICKUP 500.0
#define FS 4000.0

/* Operating-time formulas written out independently of the core. */
static double expected_time(relay_curve_t curve, double tms, double m)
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
    return -1.0;
}

static relay_config_t timed_config(relay_curve_t curve, double tms, double reset_s)
{
    relay_config_t cfg = rig_quiet_config();
    cfg.timed_phase = (relay_timed_cfg_t){
        .enabled = true, .curve = curve, .pickup_a = PICKUP, .tms = tms, .reset_s = reset_s
    };
    return cfg;
}

/* Seconds from a step to `m * PICKUP` until the trip, or -1 if it does not trip within `limit_s`. */
static double operate_time(const relay_config_t *cfg, double m, double limit_s)
{
    rig_t rig;
    rig_init(&rig, cfg);
    rig_warm_up(&rig, 100.0);
    const uint64_t start = rig.n;
    rig_feed_balanced(&rig, m * PICKUP, (uint64_t)(limit_s * FS));
    const int64_t trip = rig_first(&rig, RELAY_EV_TRIP);
    return trip < 0 ? -1.0 : (double)(trip - (int64_t)start) / FS;
}

/* The one-cycle window needs up to 20 ms to follow a step, so the tolerance is 5 % + 25 ms. */
static void test_operating_times_follow_the_curves(void)
{
    static const struct {
        relay_curve_t curve;
        double tms;
        double m;
    } cases[] = {
        { RELAY_CURVE_IEC_SI, 0.1, 2.0 },
        { RELAY_CURVE_IEC_SI, 0.3, 1.5 },
        { RELAY_CURVE_IEC_SI, 0.1, 10.0 },
        { RELAY_CURVE_IEC_VI, 0.2, 3.0 },
        { RELAY_CURVE_IEC_EI, 0.1, 5.0 },
        { RELAY_CURVE_IEC_LTI, 0.1, 2.0 },
        { RELAY_CURVE_DEFINITE_TIME, 0.5, 1.2 },
    };
    for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        const relay_config_t cfg = timed_config(cases[k].curve, cases[k].tms, 0.0);
        const double want = expected_time(cases[k].curve, cases[k].tms, cases[k].m);
        const double got = operate_time(&cfg, cases[k].m, want * 1.5 + 1.0);
        CHECK(got > 0.0);
        CHECK_NEAR(got, want, 0.05 * want + 0.025);
    }
}

static void test_no_operation_at_or_just_above_the_setting(void)
{
    const relay_config_t cfg = timed_config(RELAY_CURVE_IEC_SI, 0.05, 0.0);
    CHECK(operate_time(&cfg, 0.99, 10.0) < 0.0);
    CHECK(operate_time(&cfg, 1.0005, 10.0) < 0.0); /* between the setting and the integration threshold */
    CHECK(operate_time(&cfg, 0.5, 10.0) < 0.0);
}

static void test_all_three_phases_operate_for_a_balanced_fault(void)
{
    const relay_config_t cfg = timed_config(RELAY_CURVE_IEC_SI, 0.1, 0.0);
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    rig_feed_balanced(&rig, 2.0 * PICKUP, (uint64_t)(1.5 * FS));
    CHECK(rig.out.trip);
    CHECK_EQ(rig.out.cause, RELAY_CAUSE_51_A | RELAY_CAUSE_51_B | RELAY_CAUSE_51_C);
}

/* 0.9 s at twice the setting is less than the 1.003 s the curve asks for. With an instant reset the
 * dip in between clears the progress; with a slow reset most of it is kept and the second pulse trips. */
static void test_reset_behaviour(void)
{
    const relay_config_t instant = timed_config(RELAY_CURVE_IEC_SI, 0.1, 0.0);
    const relay_config_t slow = timed_config(RELAY_CURVE_IEC_SI, 0.1, 10.0);
    const relay_config_t* configs[2] = { &instant, &slow };

    for (unsigned k = 0; k < 2; k++) {
        rig_t rig;
        rig_init(&rig, configs[k]);
        rig_warm_up(&rig, 100.0);
        rig_feed_balanced(&rig, 2.0 * PICKUP, (uint64_t)(0.9 * FS));
        CHECK(!rig.saw_trip);
        rig_feed_balanced(&rig, 100.0, (uint64_t)(0.2 * FS)); /* the current drops to load */
        CHECK(!rig.saw_trip);
        const uint64_t second_start = rig.n;
        rig_feed_balanced(&rig, 2.0 * PICKUP, (uint64_t)(0.9 * FS));
        if (k == 0) {
            CHECK(!rig.saw_trip);
        } else {
            CHECK(rig.saw_trip);
            const double after = (double)(rig_first(&rig, RELAY_EV_TRIP) - (int64_t)second_start) / FS;
            CHECK(after > 0.05 && after < 0.3);
        }
    }
}

/* Between the drop-out (0.95 x the setting) and the setting itself the progress is held: it neither
 * grows nor clears. Half of the 1.003 s was done at twice the setting, so about half is left afterwards;
 * a cleared progress would need the full second. */
static void test_progress_is_held_between_dropout_and_pickup(void)
{
    const relay_config_t cfg = timed_config(RELAY_CURVE_IEC_SI, 0.1, 0.0);
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    rig_feed_balanced(&rig, 2.0 * PICKUP, (uint64_t)(0.5 * FS));
    rig_feed_balanced(&rig, 0.97 * PICKUP, (uint64_t)(1.5 * FS));
    CHECK(!rig.saw_trip);

    const uint64_t second = rig.n;
    rig_feed_balanced(&rig, 2.0 * PICKUP, (uint64_t)(1.0 * FS));
    CHECK(rig.saw_trip);
    const double after = (double)(rig_first(&rig, RELAY_EV_TRIP) - (int64_t)second) / FS;
    CHECK_NEAR(after, 0.52, 0.06);
}

/* A rising current is handled by integration: 1 s at 1.5 x the setting followed by a jump to 3 x. */
static void test_changing_current_integrates_the_curve(void)
{
    const relay_config_t cfg = timed_config(RELAY_CURVE_IEC_SI, 0.1, 0.0);
    const double t1 = expected_time(RELAY_CURVE_IEC_SI, 0.1, 1.5);
    const double t3 = expected_time(RELAY_CURVE_IEC_SI, 0.1, 3.0);
    const double fraction = 1.0 / t1;                 /* progress made in the first second */
    const double want = 1.0 + (1.0 - fraction) * t3;  /* seconds from the start of the first step */

    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    const uint64_t start = rig.n;
    rig_feed_balanced(&rig, 1.5 * PICKUP, (uint64_t)(1.0 * FS));
    CHECK(!rig.saw_trip);
    rig_feed_balanced(&rig, 3.0 * PICKUP, (uint64_t)(2.0 * FS));
    CHECK(rig.saw_trip);
    const double got = (double)(rig_first(&rig, RELAY_EV_TRIP) - (int64_t)start) / FS;
    CHECK_NEAR(got, want, 0.05 * want + 0.04);
}

static void test_earth_element(void)
{
    relay_config_t cfg = rig_quiet_config();
    cfg.timed_earth = (relay_timed_cfg_t){
        .enabled = true, .curve = RELAY_CURVE_IEC_SI, .pickup_a = 50.0, .tms = 0.1, .reset_s = 0.0
    };
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    const uint64_t start = rig.n;
    rig_feed_rms(&rig, 200.0, 0.0, 0.0, 0.0, (uint64_t)(1.5 * FS)); /* residual = IA = 200 A, m = 4 */
    CHECK(rig.saw_trip);
    CHECK_EQ(rig.out.cause, RELAY_CAUSE_51_N);
    const double want = expected_time(RELAY_CURVE_IEC_SI, 0.1, 4.0);
    const double got = (double)(rig_first(&rig, RELAY_EV_TRIP) - (int64_t)start) / FS;
    CHECK_NEAR(got, want, 0.05 * want + 0.025);
}

static void test_disabled_element_does_not_operate(void)
{
    relay_config_t cfg = timed_config(RELAY_CURVE_IEC_SI, 0.1, 0.0);
    cfg.timed_phase.enabled = false;
    CHECK(operate_time(&cfg, 5.0, 3.0) < 0.0);
}

int main(void)
{
    test_operating_times_follow_the_curves();
    test_no_operation_at_or_just_above_the_setting();
    test_all_three_phases_operate_for_a_balanced_fault();
    test_reset_behaviour();
    test_progress_is_held_between_dropout_and_pickup();
    test_changing_current_integrates_the_curve();
    test_earth_element();
    test_disabled_element_does_not_operate();
    return testing_finish("timed");
}
