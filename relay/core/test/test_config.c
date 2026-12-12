/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>

#include "relay/relay_core.h"
#include "testing.h"

/* Mutate a copy of the default settings with `stmt` (which sees it as `c_`), expect `err`. */
#define EXPECT_ERR(stmt, err)                         \
    do {                                              \
        relay_config_t c_;                            \
        relay_config_default(&c_);                    \
        stmt;                                         \
        CHECK(relay_config_validate(&c_) == (err));   \
    } while (0)

static void test_defaults_are_valid(void)
{
    relay_config_t cfg;
    relay_config_default(&cfg);
    CHECK(relay_config_validate(&cfg) == RELAY_OK);

    relay_core_t core;
    CHECK(relay_core_init(&core, &cfg) == RELAY_OK);
    CHECK_NEAR(core.fs, 4000.0, 0.0);
    CHECK(relay_core_ar_state(&core) == RELAY_AR_IDLE);

    cfg.nominal_hz = 60.0;
    CHECK(relay_core_init(&core, &cfg) == RELAY_OK);
    CHECK_NEAR(core.fs, 4800.0, 0.0);
}

static void test_null_arguments(void)
{
    relay_config_t cfg;
    relay_config_default(&cfg);
    relay_core_t core;
    CHECK(relay_config_validate(NULL) == RELAY_ERR_NULL);
    CHECK(relay_core_init(&core, NULL) == RELAY_ERR_NULL);
    CHECK(relay_core_init(NULL, &cfg) == RELAY_ERR_NULL);
}

static void test_rejected_settings(void)
{
    EXPECT_ERR(c_.nominal_hz = 55.0, RELAY_ERR_NOMINAL_HZ);
    EXPECT_ERR(c_.residual = (relay_residual_t)7, RELAY_ERR_RESIDUAL);

    EXPECT_ERR(c_.inst_phase.pickup_a = 0.0, RELAY_ERR_INST);
    EXPECT_ERR(c_.inst_phase.pickup_a = NAN, RELAY_ERR_INST);
    EXPECT_ERR(c_.inst_phase.confirm_samples = 0, RELAY_ERR_INST);
    EXPECT_ERR(c_.inst_phase.confirm_samples = RELAY_SPC + 1, RELAY_ERR_INST);
    EXPECT_ERR(c_.inst_earth.pickup_a = -5.0, RELAY_ERR_INST);

    EXPECT_ERR(c_.timed_phase.tms = 0.0, RELAY_ERR_TIMED);
    EXPECT_ERR(c_.timed_phase.pickup_a = INFINITY, RELAY_ERR_TIMED);
    EXPECT_ERR(c_.timed_phase.curve = (relay_curve_t)9, RELAY_ERR_TIMED);
    EXPECT_ERR(c_.timed_earth.reset_s = -1.0, RELAY_ERR_TIMED);

    EXPECT_ERR(c_.harm.ratio = 0.0, RELAY_ERR_HARM);
    EXPECT_ERR(c_.harm.ratio = 1.0, RELAY_ERR_HARM);
    EXPECT_ERR(c_.harm.min_fundamental_a = -1.0, RELAY_ERR_HARM);

    EXPECT_ERR(c_.ar.shots = 0, RELAY_ERR_AR);
    EXPECT_ERR(c_.ar.shots = RELAY_AR_MAX_SHOTS + 1, RELAY_ERR_AR);
    EXPECT_ERR(c_.ar.dead_s[0] = -0.1, RELAY_ERR_AR);
    EXPECT_ERR(c_.ar.close_pulse_s = 0.0, RELAY_ERR_AR);
    EXPECT_ERR(c_.ar.reclaim_s = c_.ar.close_pulse_s, RELAY_ERR_AR);

    EXPECT_ERR(c_.bf.time_s = 0.0, RELAY_ERR_BF);

    EXPECT_ERR(c_.sv.recovery_samples = 0, RELAY_ERR_SV);
    EXPECT_ERR(c_.sv.recovery_samples = 4 * RELAY_SPC + 1, RELAY_ERR_SV);

    EXPECT_ERR(c_.dead_line_a = 0.0, RELAY_ERR_DEAD_LINE);
    EXPECT_ERR(c_.dead_line_a = c_.timed_phase.pickup_a, RELAY_ERR_DEAD_LINE);
    EXPECT_ERR(c_.dead_line_a = c_.inst_phase.pickup_a, RELAY_ERR_DEAD_LINE);
}

static void test_disabled_elements_are_not_checked(void)
{
    EXPECT_ERR((c_.inst_phase.enabled = false, c_.inst_phase.pickup_a = 0.0), RELAY_OK);
    EXPECT_ERR((c_.timed_earth.enabled = false, c_.timed_earth.tms = -1.0), RELAY_OK);
    EXPECT_ERR((c_.harm.enabled = false, c_.harm.ratio = 5.0), RELAY_OK);
    EXPECT_ERR((c_.ar.enabled = false, c_.ar.shots = 99), RELAY_OK);
    EXPECT_ERR((c_.bf.enabled = false, c_.bf.time_s = 0.0), RELAY_OK);
}

static void test_failed_init_reports_the_reason(void)
{
    relay_config_t cfg;
    relay_config_default(&cfg);
    cfg.bf.time_s = -1.0;
    relay_core_t core;
    const relay_status_t status = relay_core_init(&core, &cfg);
    CHECK(status == RELAY_ERR_BF);
    CHECK(strlen(relay_status_str(status)) > 10);
}

static void test_every_status_has_text(void)
{
    for (int s = RELAY_OK; s <= RELAY_ERR_DEAD_LINE; s++) {
        const char *text = relay_status_str((relay_status_t)s);
        CHECK(text != NULL && text[0] != '\0');
        CHECK(strcmp(text, "unknown status") != 0);
    }
    CHECK(strcmp(relay_status_str((relay_status_t)99), "unknown status") == 0);
}

int main(void)
{
    test_defaults_are_valid();
    test_null_arguments();
    test_rejected_settings();
    test_disabled_elements_are_not_checked();
    test_failed_init_reports_the_reason();
    test_every_status_has_text();
    return testing_finish("config");
}
