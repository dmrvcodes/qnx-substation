/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Determinism: the same samples always give the same outputs, from a fresh or a re-initialised core.
 * This is what makes recorded events replayable. */
#include <string.h>

#include "rig.h"
#include "testing.h"

typedef struct {
    uint64_t hash;
    uint32_t trips;
    uint32_t blocked_samples;
    uint32_t closes;
    uint32_t bf_trips;
} summary_t;

static uint64_t fnv_add(uint64_t h, uint64_t v)
{
    for (int i = 0; i < 8; i++) {
        h ^= (v >> (8 * i)) & 0xffu;
        h *= 1099511628211ULL;
    }
    return h;
}

static uint64_t double_bits(double d)
{
    uint64_t v;
    memcpy(&v, &d, sizeof v);
    return v;
}

static uint32_t lcg_next(uint64_t *state)
{
    *state = *state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(*state >> 33);
}

/* Load with noise, random faults of random phases and sizes, bad-quality bursts and gaps. The line is
 * opened some samples after a trip and closed again after a close command or a random time, so the
 * trip, breaker-failure and auto-reclose paths all run. Not physically meaningful, just varied. */
static summary_t run_scenario(relay_core_t *core, uint64_t seed, uint64_t samples)
{
    summary_t s = { 14695981039346656037ULL, 0, 0, 0, 0 };
    uint64_t rng = seed;
    uint32_t fault_left = 0;
    double fault_a = 0.0;
    unsigned fault_mask = 0;
    uint32_t bad_left = 0;
    relay_breaker_t breaker = RELAY_BREAKER_CLOSED;
    bool line_open = false;
    uint32_t open_countdown = 0;
    uint32_t reopen_countdown = 0;
    bool prev_trip = false;
    bool prev_close = false;

    for (uint64_t n = 0; n < samples; n++) {
        const uint32_t r = lcg_next(&rng);
        if (fault_left == 0 && r % 3000 == 0) {
            fault_left = 5 + lcg_next(&rng) % 400;
            fault_a = 800.0 + (double)(lcg_next(&rng) % 15000);
            fault_mask = 1u + lcg_next(&rng) % 7u;
        }
        if (bad_left == 0 && r % 5000 == 1) {
            bad_left = 1 + lcg_next(&rng) % 150;
        }
        if (r % 7000 == 2) {
            relay_core_gap(core, 1 + lcg_next(&rng) % 30);
        }

        if (!line_open && prev_trip && open_countdown == 0) {
            open_countdown = 50 + lcg_next(&rng) % 250;
        }
        if (open_countdown > 0 && --open_countdown == 0) {
            line_open = true;
            breaker = RELAY_BREAKER_OPEN;
            reopen_countdown = 1500 + lcg_next(&rng) % 4000;
        }
        if (line_open && (prev_close || (reopen_countdown > 0 && --reopen_countdown == 0))) {
            line_open = false;
            breaker = RELAY_BREAKER_CLOSED;
        }

        relay_sample_t sample = { .quality_good = bad_left == 0, .breaker = breaker };
        for (unsigned p = 0; p < 3; p++) {
            double amp = (fault_left > 0 && ((fault_mask >> p) & 1u)) ? fault_a : 150.0;
            if (line_open) {
                amp = 0.0;
            }
            const double noise = ((double)(lcg_next(&rng) % 2001) - 1000.0) * 0.002;
            sample.i[p] = rig_sine(amp * RIG_SQRT2, n, rig_phase_shift(p)) + noise;
        }
        sample.i[RELAY_CH_N] = sample.i[0] + sample.i[1] + sample.i[2];
        if (fault_left > 0) {
            fault_left--;
        }
        if (bad_left > 0) {
            bad_left--;
        }

        relay_outputs_t out;
        relay_core_step(core, &sample, &out);
        prev_trip = out.trip;
        prev_close = out.close_cmd;

        s.hash = fnv_add(s.hash, out.sample_index);
        s.hash = fnv_add(s.hash, out.events);
        s.hash = fnv_add(s.hash, out.cause);
        s.hash = fnv_add(s.hash, (uint64_t)out.trip | (uint64_t)out.bf_trip << 1 | (uint64_t)out.close_cmd << 2 |
                                     (uint64_t)out.sv_blocked << 3 | (uint64_t)out.harm_block << 4 |
                                     (uint64_t)out.ar_lockout << 5);
        for (unsigned ch = 0; ch < RELAY_CHANNELS; ch++) {
            s.hash = fnv_add(s.hash, double_bits(out.rms[ch]));
        }
        s.trips += (out.events & RELAY_EV_TRIP) ? 1u : 0u;
        s.blocked_samples += out.sv_blocked ? 1u : 0u;
        s.closes += (out.events & RELAY_EV_AR_CLOSE) ? 1u : 0u;
        s.bf_trips += (out.events & RELAY_EV_BF_TRIP) ? 1u : 0u;
    }
    return s;
}

static void test_same_input_same_output(void)
{
    relay_config_t cfg;
    relay_config_default(&cfg);

    relay_core_t a;
    relay_core_t b;
    CHECK(relay_core_init(&a, &cfg) == RELAY_OK);
    CHECK(relay_core_init(&b, &cfg) == RELAY_OK);

    const summary_t first = run_scenario(&a, 2026, 250000);
    const summary_t second = run_scenario(&b, 2026, 250000);
    CHECK(first.hash == second.hash);

    /* the scenario has to exercise the interesting paths for the comparison to mean anything */
    CHECK(first.trips > 5);
    CHECK(first.blocked_samples > 1000);
    CHECK(first.closes > 0 || first.bf_trips > 0);

    /* re-initialising a used core gives back the same behaviour */
    CHECK(relay_core_init(&a, &cfg) == RELAY_OK);
    const summary_t third = run_scenario(&a, 2026, 250000);
    CHECK(first.hash == third.hash);
}

static void test_different_input_different_output(void)
{
    relay_config_t cfg;
    relay_config_default(&cfg);
    relay_core_t a;
    relay_core_t b;
    CHECK(relay_core_init(&a, &cfg) == RELAY_OK);
    CHECK(relay_core_init(&b, &cfg) == RELAY_OK);
    CHECK(run_scenario(&a, 1, 50000).hash != run_scenario(&b, 2, 50000).hash);
}

int main(void)
{
    test_same_input_same_output();
    test_different_input_different_output();
    return testing_finish("replay");
}
