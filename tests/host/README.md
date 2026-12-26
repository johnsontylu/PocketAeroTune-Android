# Host Tests (AeroScope native engine)

Pure C++17 tests for `app/src/main/cpp/aeroscope/`. Build and run with
g++ only — no Android SDK, NDK, or Gradle required.

```bash
tests/host/run_tests.sh                 # synthetic grading tests
tests/host/run_tests.sh flight.BBL ...  # + real-log regression printout
```

## Why these tests exist (2026-12-26)

Step Response v2 quality grading originally required, for grade B,
`fTrust >= 35 Hz` and `meanCoh >= 0.60`. Three real freestyle logs
(MARK5 + TinyFly, 6 valid flight segments) all graded C, with
`fTrust` 7.7–10.1 Hz and `meanCoh` 0.17–0.33, and the report blamed
"gentle stick inputs".

Investigation with the harnesses in this directory showed:

1. Stick activity in those logs was aggressive (setpoint max
   250–342 deg/s, p99 133–159 deg/s) — not gentle cruising.
2. Synthetic ideal-step excitation into a known 2nd-order system
   reaches grade A/B easily, so the estimator itself works.
3. Real setpoint excitation + a perfect simulated system drops to
   grade C as soon as σ=2 deg/s gyro noise is added, and matches the
   real logs (fTrust ~7–9 Hz, meanCoh ~0.16–0.21) with mild colored
   disturbance. **Coherence is dominated by propwash/disturbance
   SNR, not stick sharpness** — the old B bar was unreachable in
   real flight no matter how sharp the stops were.

## Recalibrated thresholds

| Grade | Windows | fTrust | meanCoh | NonCausal |
|-------|---------|--------|---------|-----------|
| A | ≥16 | ≥20 Hz | ≥0.50 | ≤0.05 |
| B | ≥8 | ≥7 Hz | ≥0.15 | ≤0.20 |
| C | otherwise (curve reference only, no overshoot verdict) |

Calibrated so the 6 real segments above grade B (usable damping
verdict) while synthetic disturbance cases stay honest. The grade-C
report text no longer attributes low coherence to stick inputs.

## Files

- `step_grade_test.cpp` — deterministic synthetic tests with
  assertions (ideal step, ramped setpoint, realistic disturbance).
- `bbl_regression.cpp` — prints per-log stick activity and Step
  metrics for real `.BBL` files passed as arguments. BBL fixtures
  are not committed (10+ MB each); pass local paths.
- `run_tests.sh` — builds and runs both.
