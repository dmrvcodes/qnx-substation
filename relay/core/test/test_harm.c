/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Second-harmonic restraint of the time-overcurrent elements. */
#include "rig.h"
#include "testing.h"

#define FS 4000.0

static relay_config_t harm_config(void)
{
    relay_config_t cfg = rig_quiet_config();
    cfg.timed_phase = (relay_timed_cfg_t){
        .enabled = true, .curve = RELAY_CURVE_IEC_SI, .pickup_a = 480.0, .tms = 0.2, .reset_s = 0.0
    };
    cfg.harm = (relay_harm_cfg_t){ .enabled = true, .ratio = 0.15, .min_fundamental_a = 40.0 };
    return cfg;
}

/* 700 A is 1.46 x the setting: the SI curve needs 3.7 s. With 30 % second harmonic nothing happens in
 * 8 s; without it the element operates. */
static void test_inrush_does_not_trip_but_a_plain_overload_does(void)
{
    const relay_config_t cfg = harm_config();

    rig_t inrush;
    rig_init(&inrush, &cfg);
    rig_warm_up(&inrush, 100.0);
    rig_feed_rms(&inrush, 700.0, 700.0, 700.0, 0.30, (uint64_t)(8.0 * FS));
    CHECK(!inrush.saw_trip);
    CHECK(inrush.saw_harm_block);
    CHECK_EQ(rig_count(&inrush, RELAY_EV_HARM_BLOCK), 1);

    rig_t overload;
    rig_init(&overload, &cfg);
    rig_warm_up(&overload, 100.0);
    rig_feed_rms(&overload, 700.0, 700.0, 700.0, 0.0, (uint64_t)(8.0 * FS));
    CHECK(overload.saw_trip);
    CHECK(!overload.saw_harm_block);
}

/* A fault current with the largest DC offset (inception at the voltage zero). */
static void feed_offset_fault(rig_t *rig, double rms, double tau_s, uint64_t samples)
{
    const double peak = rms * RIG_SQRT2;
    for (uint64_t k = 0; k < samples; k++) {
        const double t = (double)k / FS;
        /* inception at the voltage zero with the largest offset: i = I * (cos(wt) - exp(-t/tau)) */
        const double ia = peak * (-rig_sine(1.0, rig->n, RIG_PI / 2.0 + RIG_PI) - exp(-t / tau_s));
        const double ib = rig_sine(100.0 * RIG_SQRT2, rig->n, rig_phase_shift(1));
        const double ic = rig_sine(100.0 * RIG_SQRT2, rig->n, rig_phase_shift(2));
        rig_feed(rig, ia, ib, ic, ia + ib + ic);
    }
}

/* A fault inception leaves the one-cycle window part before and part after the step, which shows a
 * second harmonic of 70 % and more for up to 0.97 of a cycle (X/R = 1), and a fully offset current
 * adds its decaying DC component on top. None of this may be taken for inrush, whatever the X/R ratio.
 * The 51 element then operates as usual. */
static void test_fault_inception_is_not_mistaken_for_inrush(void)
{
    const double x_over_r[] = { 1.0, 3.0, 10.0, 30.0 };
    for (unsigned k = 0; k < sizeof x_over_r / sizeof x_over_r[0]; k++) {
        const relay_config_t cfg = harm_config();
        rig_t rig;
        rig_init(&rig, &cfg);
        rig_warm_up(&rig, 100.0);
        feed_offset_fault(&rig, 2000.0, x_over_r[k] / (2.0 * RIG_PI * 50.0), (uint64_t)(2.0 * FS));
        CHECK(!rig.saw_harm_block);
        CHECK(rig.saw_trip);
    }
}

/* The same without any DC offset, from a load to 2 kA and to 5 kA. */
static void test_plain_step_is_not_mistaken_for_inrush(void)
{
    const double rms[] = { 2000.0, 5000.0 };
    for (unsigned k = 0; k < 2; k++) {
        const relay_config_t cfg = harm_config();
        rig_t rig;
        rig_init(&rig, &cfg);
        rig_warm_up(&rig, 100.0);
        rig_feed_rms(&rig, rms[k], 100.0, 100.0, 0.0, (uint64_t)(1.0 * FS));
        CHECK(!rig.saw_harm_block);
        CHECK(rig.saw_trip);
    }
}

/* The restraint lets go as the second harmonic decays, and the element then runs on. */
static void test_release_when_the_harmonic_decays(void)
{
    const relay_config_t cfg = harm_config();
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    const uint64_t start = rig.n;
    for (uint64_t k = 0; k < (uint64_t)(10.0 * FS); k++) {
        const double h2 = 0.40 * exp(-(double)k / (0.5 * FS)); /* 40 % decaying with a time constant of 0.5 s */
        rig_feed_rms(&rig, 700.0, 700.0, 700.0, h2, 1);
    }
    const int64_t blocked = rig_first(&rig, RELAY_EV_HARM_BLOCK);
    const int64_t released = rig_first(&rig, RELAY_EV_HARM_RELEASE);
    const int64_t tripped = rig_first(&rig, RELAY_EV_TRIP);
    CHECK(blocked >= 0);
    CHECK(released > blocked);
    CHECK(tripped > released);
    /* 40 % * exp(-t/0.5) falls below 13.5 % (0.9 x the setting) after 0.54 s */
    CHECK_NEAR((double)(released - (int64_t)start) / FS, 0.54, 0.1);
    /* the SI curve needs 3.7 s, and the element held its progress during the restraint */
    CHECK((double)(tripped - (int64_t)start) / FS > 3.7);
}

static void test_small_currents_are_ignored(void)
{
    const relay_config_t cfg = harm_config();
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_feed_rms(&rig, 30.0, 30.0, 30.0, 0.5, 2000); /* below the 40 A minimum fundamental */
    CHECK(!rig.saw_harm_block);
}

static void test_instantaneous_elements_are_not_restrained(void)
{
    relay_config_t cfg = harm_config();
    cfg.inst_phase = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 1000.0, .confirm_samples = 4 };
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    rig_feed_rms(&rig, 3000.0, 3000.0, 3000.0, 0.40, 200);
    CHECK(rig.saw_harm_block);
    CHECK(rig.out.trip);
    CHECK((rig.out.cause & RELAY_CAUSE_50_A) != 0);
    CHECK((rig.out.cause & (RELAY_CAUSE_51_A | RELAY_CAUSE_51_B | RELAY_CAUSE_51_C)) == 0);
}

static void test_disabled_restraint_lets_inrush_trip(void)
{
    relay_config_t cfg = harm_config();
    cfg.harm.enabled = false;
    rig_t rig;
    rig_init(&rig, &cfg);
    rig_warm_up(&rig, 100.0);
    rig_feed_rms(&rig, 700.0, 700.0, 700.0, 0.30, (uint64_t)(8.0 * FS));
    CHECK(rig.saw_trip);
    CHECK(!rig.saw_harm_block);
}

int main(void)
{
    test_inrush_does_not_trip_but_a_plain_overload_does();
    test_fault_inception_is_not_mistaken_for_inrush();
    test_plain_step_is_not_mistaken_for_inrush();
    test_release_when_the_harmonic_decays();
    test_small_currents_are_ignored();
    test_instantaneous_elements_are_not_restrained();
    test_disabled_restraint_lets_inrush_trip();
    return testing_finish("harm");
}
