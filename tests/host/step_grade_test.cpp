// Host-side regression tests for Step Response v2 quality grading AND overshoot accuracy.
//
// Design invariants:
//   1. High-excitation window selection (75% overlap + rmsSlew >= 350 deg/s^2 preference)
//      prevents gentle cruise windows from diluting high-frequency coherence of freestyle snaps.
//   2. Grade A (n>=16, fTrust>=45Hz, meanCoh>=0.75, nc<=0.05) and
//      Grade B (n>=8,  fTrust>=22Hz, meanCoh>=0.50, nc<=0.12) must guarantee bounded overshoot
//      estimation error so healthy quads never receive false-positive underdamped CLI prescriptions.
//   3. Low-coherence gentle-cruise flights (fTrust < 22Hz or meanCoh < 0.50) must stay Grade C.
//
// Build/run: tests/host/run_tests.sh (g++ only, no Android/Gradle).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "aeroscope_models.h"
#include "aeroscope_decoder.h"
#include "aeroscope_dsp.h"

using namespace aeroscope;

static int g_failures = 0;
static void Check(bool ok, const char* what) {
  std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++g_failures;
}

// Synthetic flight: piecewise step/ramped setpoint -> 2nd-order gyro response.
// For zeta=0.70, analytical overshoot = exp(-pi*0.7/sqrt(1-0.49)) = 4.60%.
// For zeta=0.45, analytical overshoot = exp(-pi*0.45/sqrt(1-0.2025)) = 20.54%.
static BblLogData MakeSynth(double zeta, double rampMs, double noiseSigma,
                            double disturbAmp, bool mixGentleCruise, unsigned seed) {
  const double fs = 1000.0;
  const int N = 60000;
  BblLogData log;
  log.frameCount = N;
  log.sampleRateHz = fs;
  log.totalDurationSec = N / fs;
  log.craftName = "Synth";
  log.isBetaflight = true;
  log.hasAxisD = true;
  log.hasMixerThrottle = true;
  log.hasRcThrottle = true;
  log.hasGyroUnfilt = true;
  log.hasErpm = true;
  log.hasAccZ = true;
  log.hasVbat = true;
  log.hasCurrent = true;
  log.hasFlightModes = true;
  log.timeUs.resize(N);
  log.loopIteration.resize(N);
  log.flightModeFlags.assign(N, 0);
  log.isArmedFrame.assign(N, 1);
  // Proper units: mixerThrottle is 0..100%, rcThrottle is 1000..2000
  log.mixerThrottle.assign(N, 35.0f);
  log.rcThrottle.assign(N, 1350.0f);
  log.accZ.assign(N, 1.0f);
  log.vbatV.assign(N, 25.0f);
  log.currentA.assign(N, 10.0f);
  for (int a = 0; a < 3; ++a) {
    log.setpoint[a].assign(N, 0.0f);
    log.gyroAdc[a].assign(N, 0.0f);
    log.gyroUnfilt[a].assign(N, 0.0f);
    log.axisP[a].assign(N, 0.0f);
    log.axisI[a].assign(N, 0.0f);
    log.axisF[a].assign(N, 0.0f);
    log.rcStick[a].assign(N, 0.0f);
  }
  for (int a = 0; a < 2; ++a) log.axisD[a].assign(N, 0.0f);
  for (int m = 0; m < 4; ++m) {
    log.motor[m].assign(N, 800.0f);
    log.motor1PHz[m].assign(N, 200.0f);
  }

  std::mt19937 rng(seed);
  std::normal_distribution<double> noise(0.0, noiseSigma);
  std::uniform_real_distribution<double> amp(180.0, 420.0);
  std::uniform_int_distribution<int> sign(0, 1);
  double target[2] = {0, 0}, sp[2] = {0, 0};
  int nextChange[2] = {0, 200};
  const double wn = 2.0 * M_PI * 25.0, dt = 1.0 / fs;
  double y[2] = {0, 0}, yd[2] = {0, 0}, dState[2] = {0, 0};
  const double alpha = 1.0 - std::exp(-2.0 * M_PI * 30.0 * dt);

  for (int i = 0; i < N; ++i) {
    log.timeUs[i] = static_cast<uint32_t>(i * 1000);
    // When mixGentleCruise=true: first 80% is smooth low-frequency sinusoidal cruising,
    // last 20% has sharp freestyle maneuvers.
    const bool inGentlePhase = mixGentleCruise && (i < static_cast<int>(N * 0.80));
    const double curRampMs = inGentlePhase ? 250.0 : rampMs;
    const double rampRate = (curRampMs <= 0.0) ? 1e9 : 600.0 / (curRampMs / 1000.0);

    for (int a = 0; a < 2; ++a) {
      if (inGentlePhase) {
        const double t = i * dt;
        sp[a] = 55.0 * std::sin(2.0 * M_PI * (0.6 + 0.2 * a) * t);
      } else {
        if (i >= nextChange[a]) {
          target[a] = (sign(rng) ? 1.0 : -1.0) * amp(rng);
          nextChange[a] = i + 350 + static_cast<int>(rng() % 350);
        }
        const double d = target[a] - sp[a];
        const double maxStep = rampRate * dt;
        sp[a] += std::max(-maxStep, std::min(maxStep, d));
      }

      const double ydd = wn * wn * (sp[a] - y[a]) - 2.0 * zeta * wn * yd[a];
      yd[a] += ydd * dt;
      y[a] += yd[a] * dt;
      double disturb = 0.0;
      if (disturbAmp > 0.0) {
        dState[a] += alpha * (noise(rng) * 8.0 - dState[a]);
        disturb = dState[a] * (disturbAmp / 5.0);
      }
      log.setpoint[a][i] = static_cast<float>(sp[a]);
      log.gyroAdc[a][i] = static_cast<float>(y[a] + noise(rng) + disturb);
      log.gyroUnfilt[a][i] = log.gyroAdc[a][i];
      log.axisP[a][i] = static_cast<float>(0.5 * (sp[a] - y[a]));
      log.axisD[a][i] = static_cast<float>(-0.02 * yd[a]);
    }
  }
  return log;
}

static void RunCase(const char* name, double zeta, double rampMs, double noise,
                    double disturb, bool mixCruise,
                    StepQualityGrade minGrade, StepQualityGrade maxGrade,
                    double minExpectedOs, double maxExpectedOs) {
  BblLogData log = MakeSynth(zeta, rampMs, noise, disturb, mixCruise, 42);
  DspResult dsp = DspEngine::Analyze(log);
  std::printf("%s\n", name);
  for (int a = 0; a < 2; ++a) {
    const StepResponseCurve& sr = dsp.stepOverall[a];
    std::printf("  %s grade=%d n=%d fTrust=%.1f meanCoh=%.3f nc=%.3f OS=%.1f%%\n",
                a == 0 ? "Roll " : "Pitch", static_cast<int>(sr.grade), sr.windowCount,
                sr.fTrustHz, sr.meanCoh, sr.nonCausal, sr.overshootPct);
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%s grade in [%d..%d]",
                  a == 0 ? "Roll" : "Pitch", static_cast<int>(minGrade), static_cast<int>(maxGrade));
    Check(sr.valid && sr.grade >= minGrade && sr.grade <= maxGrade, buf);
    if (sr.grade >= StepQualityGrade::B) {
      std::snprintf(buf, sizeof(buf), "%s OS %.1f%% in [%.1f%%..%.1f%%]",
                    a == 0 ? "Roll" : "Pitch", sr.overshootPct, minExpectedOs, maxExpectedOs);
      Check(sr.overshootPct >= minExpectedOs && sr.overshootPct <= maxExpectedOs, buf);
    }
  }
}

int main() {
  // 1. Clean ideal step (zeta=0.7 -> analytical OS = 4.6%) -> Grade A, accurate OS
  RunCase("1. ideal step (zeta=0.7, true OS=4.6%)",
          0.70, 0.0, 2.0, 0.0, false,
          StepQualityGrade::A, StepQualityGrade::A, 2.5, 7.0);

  // 2. Ramped freestyle + realistic disturbance (true OS=4.6%) -> Grade B, OS stays < 9% (no false positive!)
  RunCase("2. ramp 30ms + disturbance (zeta=0.7, true OS=4.6%)",
          0.70, 30.0, 2.0, 5.0, false,
          StepQualityGrade::B, StepQualityGrade::A, 2.0, 9.5);

  // 3. Mixed 80% gentle cruise + 20% sharp freestyle -> HiEx filter must recover Grade >= B & accurate OS!
  RunCase("3. mixed 80% cruise + 20% freestyle (zeta=0.7, true OS=4.6%)",
          0.70, 25.0, 2.0, 4.0, true,
          StepQualityGrade::B, StepQualityGrade::A, 2.0, 9.5);

  // 4. Pure gentle low-slew cruise + disturbance -> MUST stay Grade C so noisy curve never fires false CLI!
  RunCase("4. pure gentle low-slew + heavy disturbance (must stay Grade C)",
          0.70, 220.0, 3.0, 12.0, false,
          StepQualityGrade::C, StepQualityGrade::C, 0.0, 100.0);

  // 5. Genuine underdamped plant (zeta=0.45 -> analytical OS = 20.5%) -> Grade >= B & detects real overshoot!
  RunCase("5. true underdamped (zeta=0.45, true OS=20.5%)",
          0.45, 25.0, 2.0, 4.0, false,
          StepQualityGrade::B, StepQualityGrade::A, 15.0, 26.0);

  std::printf(g_failures == 0 ? "ALL PASS\n" : "%d FAILURES\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
