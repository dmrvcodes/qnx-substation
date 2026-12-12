/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ANSI 79: auto-reclose, with a breaker and a fault in the loop. */
#include "feeder.h"
#include "testing.h"

#define DEAD_1 2000   /* 0.5 s */
#define PULSE 400     /* 0.1 s */
#define RECLAIM 40000 /* 10 s */

static relay_config_t ar_config(uint32_t shots)
{
    relay_config_t cfg = rig_quiet_config();
    cfg.inst_phase = (relay_inst_cfg_t){ .enabled = true, .pickup_a = 4000.0, .confirm_samples = 4 };
    cfg.bf = (relay_bf_cfg_t){ .enabled = true, .time_s = 0.15 };
    cfg.ar = (relay_ar_cfg_t){
        .enabled = true,
        .shots = shots,
        .dead_s = { 0.5, 1.0, 1.0 },
        .reclaim_s = 10.0,
        .close_pulse_s = 0.1
    };
    return cfg;
}

static void run_until_opened(feeder_t *f)
{
    while (f->opened_report < 0 && f->rig.n < 100000) {
        feeder_step(f);
    }
    CHECK(f->opened_report >= 0);
}

/* A fault that clears by itself: trip, 0.5 s dead time counted from the breaker opening, a 0.1 s
 * close pulse, and after 10 s without a trip the auto-reclose reports success and is ready again. */
static void test_successful_reclose(void)
{
    const relay_config_t cfg = ar_config(1);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.fault_end = 600;

    run_until_opened(&f);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_DEAD);
    feeder_run_until(&f, (uint64_t)f.opened_report + 1000);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_DEAD);
    CHECK(!f.rig.out.close_cmd);

    feeder_run_until(&f, (uint64_t)(f.opened_report + DEAD_1 + 10));
    const int64_t close = f.first_close_cmd;
    CHECK_EQ(close, f.opened_report + DEAD_1);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_CLOSING);

    feeder_run_until(&f, (uint64_t)(close + PULSE + 10));
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_RECLAIM);
    CHECK_EQ(f.close_cmd_samples, PULSE);
    CHECK(f.pos == RELAY_BREAKER_CLOSED);

    feeder_run_until(&f, (uint64_t)(close + RECLAIM + 100));
    CHECK_EQ(rig_first(&f.rig, RELAY_EV_AR_SUCCESS), close + RECLAIM);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_IDLE);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP), 1);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_CLOSE), 1);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_LOCKOUT), 0);
    CHECK(!f.rig.saw_bf_trip);
    CHECK(!f.rig.out.ar_lockout);
}

static void test_permanent_fault_locks_out_after_one_shot(void)
{
    const relay_config_t cfg = ar_config(1);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    feeder_run_until(&f, 60000);

    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP), 2);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_CLOSE), 1);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_LOCKOUT), 1);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_SUCCESS), 0);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_LOCKOUT);
    CHECK(f.rig.out.ar_lockout);
    CHECK(f.close_cmd_samples < PULSE); /* the close command is cut short by the new trip */
    CHECK(f.pos == RELAY_BREAKER_OPEN);
}

static void test_two_shots(void)
{
    const relay_config_t cfg = ar_config(2);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    feeder_run_until(&f, 80000);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP), 3);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_CLOSE), 2);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_LOCKOUT), 1);
}

static void test_second_shot_succeeds_when_the_fault_has_gone(void)
{
    const relay_config_t cfg = ar_config(2);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.fault_end = 5000; /* still there at the first reclose (about 2650), gone at the second (about 7200) */
    feeder_run_until(&f, 80000);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP), 2);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_CLOSE), 2);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_SUCCESS), 1);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_LOCKOUT), 0);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_IDLE);
}

static void test_breaker_failure_locks_out_without_a_reclose(void)
{
    const relay_config_t cfg = ar_config(2);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.open_delay = 0;
    feeder_run_until(&f, 20000);
    CHECK(f.rig.saw_bf_trip);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_CLOSE), 0);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_LOCKOUT);
}

static void test_operator_reset_ends_the_lockout(void)
{
    const relay_config_t cfg = ar_config(1);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    feeder_run_until(&f, 30000);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_LOCKOUT);

    relay_core_ar_reset(&f.rig.core);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_IDLE);
    feeder_run(&f, 1);
    CHECK(!f.rig.out.ar_lockout);

    relay_core_ar_reset(&f.rig.core); /* resetting a relay that is not locked out changes nothing */
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_IDLE);
}

/* Closing the breaker by hand during lockout ends it only after a full reclaim time without a trip. */
static void test_manual_close_ends_the_lockout_after_the_reclaim_time(void)
{
    const relay_config_t cfg = ar_config(1);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    feeder_run_until(&f, 30000);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_LOCKOUT);

    f.fault_start = UINT64_MAX; /* the fault has been cleared away */
    f.pos = RELAY_BREAKER_CLOSED;
    const uint64_t closed_at = f.rig.n;
    feeder_run_until(&f, closed_at + RECLAIM - 10);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_LOCKOUT);
    feeder_run_until(&f, closed_at + RECLAIM + 10);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_IDLE);
}

static void test_disabled_auto_reclose_never_closes(void)
{
    relay_config_t cfg = ar_config(1);
    cfg.ar.enabled = false;
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    feeder_run_until(&f, 20000);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_TRIP), 1);
    CHECK_EQ(rig_count(&f.rig, RELAY_EV_AR_CLOSE), 0);
    CHECK(relay_core_ar_state(&f.rig.core) == RELAY_AR_IDLE);
    CHECK(f.pos == RELAY_BREAKER_OPEN);
}

/* The close command waits for trustworthy samples: with bad samples over the end of the dead time the
 * command comes with the first sample after protection is released again. */
static void test_close_waits_for_good_samples(void)
{
    const relay_config_t cfg = ar_config(1);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.fault_start = 400;
    f.fault_end = 600;
    run_until_opened(&f);

    const int64_t base = f.opened_report;
    feeder_run_until(&f, (uint64_t)(base + 1900));
    f.rig.quality = false;
    feeder_run_until(&f, (uint64_t)(base + 2100));
    f.rig.quality = true;
    feeder_run_until(&f, (uint64_t)(base + 4000));
    CHECK_EQ(f.first_close_cmd, base + 2100 + RELAY_SPC - 1);
}

/* Without a position signal the dead time counts from the trip, and the trip resets on the dead line. */
static void test_unknown_breaker_position(void)
{
    const relay_config_t cfg = ar_config(1);
    feeder_t f;
    feeder_init(&f, &cfg);
    f.report_position = false;
    f.fault_start = 400;
    f.fault_end = 600;
    feeder_run_until(&f, 6000);
    const int64_t trip = rig_first(&f.rig, RELAY_EV_TRIP);
    CHECK_EQ(f.first_close_cmd, trip + DEAD_1);
    CHECK(!f.rig.saw_bf_trip);
}

int main(void)
{
    test_successful_reclose();
    test_permanent_fault_locks_out_after_one_shot();
    test_two_shots();
    test_second_shot_succeeds_when_the_fault_has_gone();
    test_breaker_failure_locks_out_without_a_reclose();
    test_operator_reset_ends_the_lockout();
    test_manual_close_ends_the_lockout_after_the_reclaim_time();
    test_disabled_auto_reclose_never_closes();
    test_close_waits_for_good_samples();
    test_unknown_breaker_position();
    return testing_finish("ar");
}
