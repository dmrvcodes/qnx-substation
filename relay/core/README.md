# Protection core

The relay's protection logic as a small C11 library with no operating-system dependency: it takes one sample of the three phase currents at a time and returns trip, breaker-failure and close commands. The QNX relay process (`protd`) feeds it from IEC 61850-9-2LE sampled values; the same library runs on a Mac or Linux for testing and as the Linux baseline.

```c
relay_config_t cfg;
relay_config_default(&cfg);              /* 20 kV feeder, 400 A; change what you need */
relay_core_t core;
if (relay_core_init(&core, &cfg) != RELAY_OK) { /* relay_status_str() says why */ }

for (;;) {
    relay_sample_t s = {
        .i = { ia, ib, ic, 0.0 },        /* amperes, primary */
        .quality_good = sample_is_valid, /* from the SV validity bits */
        .breaker = latest_position,      /* from the breaker's GOOSE, or RELAY_BREAKER_UNKNOWN */
    };
    if (missing_samples) relay_core_gap(&core, missing_samples);   /* smpCnt jumped */

    relay_outputs_t out;
    relay_core_step(&core, &s, &out);
    if (out.events & RELAY_EV_TRIP) { /* send the GOOSE trip, timestamp the event */ }
}
```

## Properties

- **No allocation, no system calls, no global state.** The caller owns `relay_core_t` (about 6 KB).
- **Constant work per sample.** One step costs 40 to 90 ns on an Apple M2 Pro (`bench_step`), which is 0.01 % of the 1.2 ms the IEC 61850-10 method leaves for processing in one device. The time of the relay is receiving the sample, scheduling, and sending the trip; this library does not add to it noticeably.
- **Time is the sample count.** Dead times, breaker-failure time and reclaim time are converted to samples at init. The same input always gives the same output, so a recorded stream can be replayed.

## Functions

All currents are primary amperes RMS, and `RELAY_SPC` is 80 samples per cycle (4000 samples/s at 50 Hz, 4800 at 60 Hz, as in 9-2LE).

| Function | Behaviour |
|---|---|
| ANSI 50 / 50N | Instantaneous, on sample values: operates when `\|i\| >= sqrt(2) * pickup` for `confirm_samples` samples in a row (default 4 = 1 ms). The detection window is fixed, so what a test measures after it is the platform. Works through CT saturation and DC offset. Needs an RMS value a few percent above the setting to get four samples in a row. |
| ANSI 51 / 51N | Time-overcurrent on the fundamental RMS of a one-cycle sliding DFT. IEC standard, very, extremely and long-time inverse, or definite time. The operating time is integrated sample by sample (IEC 60255-151). Progress is held between 0.95 and 1.0 x the setting; below 0.95 it clears at once or decays linearly (`reset_s`). |
| 2nd-harmonic restraint | Holds the 51 / 51N elements while `I2/I1 >= ratio` (default 15 %) in any phase. Starts only after 1.25 cycles above the ratio, ends below 0.9 x the ratio. Instantaneous elements are not restrained: set them above the inrush peak. |
| ANSI 79 | Auto-reclose with 1 to 3 shots. Dead time counts from the breaker opening (from the trip if no position is known); the close command waits for a dead line and trustworthy samples. A trip during the close pulse or the reclaim time starts the next shot or locks out. Breaker failure locks out. A lockout ends by `relay_core_ar_reset()` or by closing the breaker by hand for one reclaim time. |
| ANSI 50BF | After a trip, if the line is still not dead after `time_s`, `bf_trip` is set and held until the trip resets. Cancelled when the line goes dead. |
| Trip | Held until the line is dead (all phases below `dead_line_a`) and the breaker no longer reads closed. The cause mask collects every element that operated. |
| SV supervision | A sample with bad quality, NaN, infinity or an absurd value (above 10 MA) blocks protection until 80 good samples have arrived (`sv.recovery_samples`); the same applies after power-up and after `relay_core_gap()`. While blocked nothing operates, 51 progress and the trip are held, and the clock keeps running. |

## Limits

These are choices and consequences, not unknowns:

- **Breaker-failure time must include the breaker's own opening time and one cycle.** The "line is dead" decision comes from a one-cycle DFT, so it lags the current interruption by up to 20 ms. The default of 150 ms leaves room for a 100 ms breaker.
- **Timers stop when samples stop.** Time comes from samples; a dead stream freezes dead times and breaker failure. The platform supervises the stream and reports `relay_core_gap()` when it resumes; a trip already issued stays asserted.
- **A fault inception leaves the DFT window half before and half after the step.** The second harmonic then reads 70 to 260 % for up to 0.97 of a cycle (measured for steps from load to 2 and 5 kA, and for fully offset faults with X/R from 1 to 30). That is why the restraint needs 1.25 cycles, and why 51 elements are delayed by about half a cycle at the start of a fault.
- **No voltage, no direction.** Radial feeder, currents only.
- **One breaker, three-pole trip.**

## Tests

```bash
cmake -S . -B build -DRELAY_WERROR=ON && cmake --build build && ctest --test-dir build --output-on-failure
```

| Suite | What it checks |
|---|---|
| `config` | defaults, every rejected setting, disabled elements not validated |
| `dft` | sliding DFT against a direct DFT on random data, pure sine, second harmonic, DC and third-harmonic rejection, no drift over 300 000 samples |
| `inst` | trip on exactly the fourth sample, per-phase causes, glitches of 3 and 4 samples, measured and calculated residual |
| `timed` | operating times of five curves against the formulas (5 % + 25 ms), reset and hold behaviour, changing current, 51N |
| `harm` | inrush held, plain overload not, fault inception with X/R 1 to 30 not mistaken for inrush, release, small currents |
| `sv` | power-up blocking, bad samples, NaN/infinity, missing samples, trip held while blocked |
| `trip_bf` | seal-in, breaker failure at exactly 600 samples, cancellation, a breaker that never opens, cause accumulation |
| `ar` | a full cycle to the sample (dead time, pulse, reclaim), lockout, two shots, reset, manual close, blocked samples, unknown position |
| `replay` | identical outputs from identical input, from a fresh and from a re-initialised core |

The suites run under AddressSanitizer and UBSan in CI. To check that they notice mistakes, 13 deliberate bugs were inserted one at a time (a timer off by one, a wrong table, a missing cancel, a NaN let through and so on); every one made at least one suite fail.
