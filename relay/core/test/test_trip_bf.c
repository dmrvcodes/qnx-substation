/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Trip seal-in, trip cause, and breaker failure (ANSI 50BF), with a breaker in the loop. */
#include "feeder.h"
#include "testing.h"

#define FS 4000.0
#define BF_SAMPLES 600 /* 0.15 s */

static relay_config_t bf_config(void)
{
    relay_config_t cfg = rig_quiet_config();
    cfg.inst_phase = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 4000.0, .confirm_samples = 4 };
    cfg.bf = (relay_bf_cfg_t){ .enabled = true, .time_s = 0.15 };
    return cfg;
}

static void test_load_does_not_trip(void)
{
    const relay_config_t cfg = bf_config();
    feeder_t f;
    feeder_init(&f, &cfg);
    feeder_run(&f, 8000);
    CHECK(!f.rig.saw_trip);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP), 0);
}

static void test_normal_clearing_resets_the_trip_after_the_breaker_opens(void)
{
    const relay_config_t cfg = bf_config();
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    feeder_run_until(&f, 2000);

    const int64_t trip = rig_first(&f.rig, RELAY_EV_TRIP);
    CHECK(trip >= (int64_t)f.fault_start + 2 && trip <= (int64_t)f.fault_start + 6);
    CHECK_EQ(f.opened_report, trip + 240 + 1);

    const int64_t reset = rig_first(&f.rig, RELAY_EV_TRIP_RESET);
    CHECK(reset > f.opened_report);                  /* not before the breaker is seen open */
    CHECK(reset <= f.opened_report + RELAY_SPC + 20); /* about one cycle for the window to empty */
    CHECK(!f.rig.saw_bf_trip);
    CHECK(!f.rig.out.trip);
    CHECK_EQ(f.rig.out.cause, 0);
}

static void test_a_slow_breaker_makes_breaker_failure_operate_exactly_on_time(void)
{
    const relay_config_t cfg = bf_config();
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.open_delay = 800; /* 200 ms, longer than the 150 ms setting */
    feeder_run_until(&f, 3000);

    const int64_t trip = rig_first(&f.rig, RELAY_EV_TRIP);
    CHECK_EQ(rig_first(&f.rig, RELAY_EV_BF_TRIP), trip + BF_SAMPLES);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_BF_TRIP), 1);

    /* the breaker does open in the end, and then both outputs reset together */
    CHECK(f.opened_report > rig_first(&f.rig, RELAY_EV_BF_TRIP));
    CHECK(!f.rig.out.trip);
    CHECK(!f.rig.out.bf_trip);
}

static void test_a_breaker_that_clears_in_time_cancels_the_timer(void)
{
    const relay_config_t cfg = bf_config();
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.open_delay = 400; /* 100 ms plus one cycle for the window is still inside 150 ms */
    feeder_run_until(&f, 3000);
    CHECK(!f.rig.saw_bf_trip);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP_RESET), 1);
}

/* The current disappears (the fault is cleared further up the network) while the breaker still reads
 * closed. There is nothing left to fail to clear: breaker failure must not operate, and the trip stays
 * because the breaker has not opened. */
static void test_a_dead_line_cancels_breaker_failure_even_if_the_breaker_reads_closed(void)
{
    const relay_config_t cfg = bf_config();
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.open_delay = 0;
    feeder_run_until(&f, 800); /* tripped, 100 ms after the fault began */
    CHECK(f.rig.out.trip);

    f.load_rms = 0.0;
    f.fault_end = 0;
    feeder_run_until(&f, 400 + 5 + 3000);
    CHECK(!f.rig.saw_bf_trip);
    CHECK(f.rig.out.trip);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP_RESET), 0);
}

static void test_a_breaker_that_never_opens_keeps_the_trip_until_it_does(void)
{
    const relay_config_t cfg = bf_config();
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.open_delay = 0;
    feeder_run_until(&f, 4000);
    CHECK(f.rig.out.trip);
    CHECK(f.rig.out.bf_trip);

    /* the fault is cleared upstream and the line goes dead, but the breaker still reads closed */
    f.load_rms = 0.0;
    f.fault_end = 0;
    feeder_run(&f, 2000);
    CHECK(f.rig.out.trip);
    CHECK(f.rig.out.bf_trip);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP_RESET), 0);

    /* an operator opens the breaker */
    f.pos = RELAY_BREAKER_OPEN;
    feeder_run(&f, 2000);
    CHECK(!f.rig.out.trip);
    CHECK(!f.rig.out.bf_trip);
}

static void test_disabled_breaker_failure_never_operates(void)
{
    relay_config_t cfg = bf_config();
    cfg.bf.enabled = false;
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.open_delay = 0;
    feeder_run_until(&f, 4000);
    CHECK(f.rig.out.trip);
    CHECK(!f.rig.saw_bf_trip);
}

/* The cause mask collects every element that operates while the trip is active. */
static void test_cause_accumulates_while_the_trip_is_active(void)
{
    const relay_config_t cfg = bf_config();
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.fault_phases = 1u; /* A only */
    f.open_delay = 2000;
    feeder_run_until(&f, 500);
    CHECK(f.rig.out.trip);
    CHECK_EQ(f.rig.out.cause, RELAY_CAUSE_50_A);

    f.fault_phases = 3u; /* the fault grows into B */
    feeder_run(&f, 100);
    CHECK_EQ(f.rig.out.cause, RELAY_CAUSE_50_A | RELAY_CAUSE_50_B);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP), 1); /* still one trip */
}

static void test_a_second_fault_after_the_trip_reset_is_a_new_trip(void)
{
    const relay_config_t cfg = bf_config();
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.fault_end = 600;
    feeder_run_until(&f, 3000);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP), 1);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP_RESET), 1);

    f.pos = RELAY_BREAKER_CLOSED; /* closed by hand */
    f.fault_start = f.rig.n + 100;
    f.fault_end = UINT64_MAX;
    feeder_run(&f, 1000);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP), 2);
}

int main(void)
{
    test_load_does_not_trip();
    test_normal_clearing_resets_the_trip_after_the_breaker_opens();
    test_a_slow_breaker_makes_breaker_failure_operate_exactly_on_time();
    test_a_breaker_that_clears_in_time_cancels_the_timer();
    test_a_dead_line_cancels_breaker_failure_even_if_the_breaker_reads_closed();
    test_a_breaker_that_never_opens_keeps_the_trip_until_it_does();
    test_disabled_breaker_failure_never_operates();
    test_cause_accumulates_while_the_trip_is_active();
    test_a_second_fault_after_the_trip_reset_is_a_new_trip();
    return testing_finish("trip_bf");
}
