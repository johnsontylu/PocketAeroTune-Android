# Host Tests (Native C++17 Blackbox DSP Engine)

Pure C++17 tests for `app/src/main/cpp/aeroscope/`. Build and run with
g++ only — no Android SDK, NDK, or Gradle required.

```bash
tests/host/run_tests.sh                 # synthetic grading + overshoot accuracy tests
tests/host/run_tests.sh flight.BBL ...  # + real-log regression printout
```

## Root-Cause Fix for Step Response v2 Quality & Window Selection

Earlier, `ComputeStepResponseV2` accepted every 1.6-second window with
`maxAbsX >= 35 deg/s`, pooling 100+ gentle cruising windows (near-zero stick
energy above 10 Hz, full propwash/aerodynamic noise) together with a handful
of sharp freestyle snaps. That diluted 15–40 Hz coherence and pushed even true
freestyle logs (e.g. `Volador_VX5_0001.BBL`) down to `fTrust ~12 Hz` / Grade C.

Simply lowering Grade B to `fTrust >= 7 Hz` / `meanCoh >= 0.15` (commit `76ffc11`)
was verified to be unsafe on 5 real logs (`MARK_5`, `TinyFly_0006/0007`,
`Volador_VX3/VX5`): below `fTrust ~22 Hz` / `meanCoh ~0.50`, `ToStepGrid`'s
`f2 = max(30 Hz, 1.5 * fTrust)` integrates uncorrelated noise and produces
+15% to +30% fake overshoot, causing false-positive PID prescriptions on
healthy 95–100/100 quads.

### Solution implemented in `aeroscope_dsp.h`

1. **75% Window Overlap (`step = nfft / 4`)**: Ensures crisp snap maneuvers land
   near the peak of a Hann window rather than being attenuated at boundaries.
2. **High-Excitation Window Selection**: Computes per-window stick slew RMS
   (`rmsSlew`); when >12 candidate windows exist, prefers windows with
   `rmsSlew >= 350 deg/s²` (if ≥8 qualify, else top-25% highest slew, min 12).
   On `Volador_VX5_0001.BBL`, this raises Roll `fTrust` from `12.2 Hz -> 27.0 Hz`
   and `meanCoh` from `0.325 -> 0.698` while keeping genuine low-slew cruise logs
   (`MARK_5`, `TinyFly_0006/0007`, `SnapStop = 0`) honestly at Grade C.
3. **Accuracy-Backed Grading Thresholds**:

| Grade | Windows | fTrust | meanCoh | NonCausal |
|-------|---------|--------|---------|-----------|
| A | ≥16 | ≥45 Hz | ≥0.75 | ≤0.05 |
| B | ≥8 | ≥22 Hz | ≥0.50 | ≤0.12 |
| C | otherwise (curve reference only, no overshoot CLI verdict) |

## Files

- `step_grade_test.cpp` — deterministic synthetic tests asserting both quality
  grade AND estimated overshoot accuracy against known 2nd-order truth
  (`zeta=0.70 -> 4.6%`, `zeta=0.45 -> 20.5%`, mixed cruise+freestyle, and
  low-coherence Grade-C safety rejection).
- `bbl_regression.cpp` — prints per-log stick activity and Step metrics for
  real `.BBL` files passed as arguments.
- `run_tests.sh` — builds and runs both.
