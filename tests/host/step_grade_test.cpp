// Host-side regression tests for Step Response v2 quality grading.
//
// Background (2026-12-26): real freestyle logs all graded C because the
// B bar (fTrust>=35Hz, meanCoh>=0.60) is unreachable under realistic
// propwash/disturbance SNR, regardless of stick sharpness. These tests
// pin the recalibrated thresholds:
//   A: n>=16, fTrust>=20Hz, meanCoh>=0.50, nonCausal<=0.05
//   B: n>=8,  fTrust>=7Hz,  meanCoh>=0.15, nonCausal<=0.20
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

// Synthetic flight: random step setpoint -> 2nd-order gyro response.
// rampMs limits setpoint slew; disturbAmp adds colored disturbance
// (propwash-like) on top of white gyro noise.
static BblLogData MakeSynth(double rampMs, double noiseSigma,
                            double disturbAmp, unsigned seed) {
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
  log.mixerThrottle.assign(N, 0.35f);
  log.rcThrottle.assign(N, 0.35f);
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
  std::uniform_real_distribution<double> amp(150.0, 350.0);
  std::uniform_int_distribution<int> sign(0, 1);
  double target[2] = {0, 0}, sp[2] = {0, 0};
  int nextChange[2] = {0, 200};
  const double wn = 2.0 * M_PI * 25.0, zeta = 0.7, dt = 1.0 / fs;
  double y[2] = {0, 0}, yd[2] = {0, 0}, dState[2] = {0, 0};
  const double rampRate = (rampMs <= 0.0) ? 1e9 : 600.0 / (rampMs / 1000.0);
  const double alpha = 1.0 - std::exp(-2.0 * M_PI * 30.0 * dt);

  for (int i = 0; i < N; ++i) {
    log.timeUs[i] = (uint32_t)(i * 1000);
    for (int a = 0; a < 2; ++a) {
      if (i >= nextChange[a]) {
        target[a] = (sign(rng) ? 1.0 : -1.0) * amp(rng);
        nextChange[a] = i + 400 + (int)(rng() % 400);
      }
      double d = target[a] - sp[a];
      double maxStep = rampRate * dt;
      sp[a] += std::max(-maxStep, std::min(maxStep, d));
      double ydd = wn * wn * (sp[a] - y[a]) - 2.0 * zeta * wn * yd[a];
      yd[a] += ydd * dt;
      y[a] += yd[a] * dt;
      double disturb = 0.0;
      if (disturbAmp > 0) {
        dState[a] += alpha * (noise(rng) * 8.0 - dState[a]);
        disturb = dState[a] * (disturbAmp / 5.0);
      }
      log.setpoint[a][i] = (float)sp[a];
      log.gyroAdc[a][i] = (float)(y[a] + noise(rng) + disturb);
      log.gyroUnfilt[a][i] = log.gyroAdc[a][i];
      log.axisP[a][i] = (float)(0.5 * (sp[a] - y[a]));
      log.axisD[a][i] = (float)(-0.02 * yd[a]);
    }
  }
  return log;
}

static void RunCase(const char* name, double rampMs, double noise,
                    double disturb, StepQualityGrade minGrade) {
  BblLogData log = MakeSynth(rampMs, noise, disturb, 42);
  DspResult dsp = DspEngine::Analyze(log);
  std::printf("%s\n", name);
  for (int a = 0; a < 2; ++a) {
    const StepResponseCurve& sr = dsp.stepOverall[a];
    std::printf("  %s grade=%d n=%d fTrust=%.1f meanCoh=%.3f nc=%.3f OS=%.1f\n",
                a == 0 ? "Roll " : "Pitch", (int)sr.grade, sr.windowCount,
                sr.fTrustHz, sr.meanCoh, sr.nonCausal, sr.overshootPct);
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%s axis grade >= %d",
                  a == 0 ? "Roll" : "Pitch", (int)minGrade);
    Check(sr.valid && sr.grade >= minGrade, buf);
  }
}

int main() {
  // Enum order: Invalid < C < B < A (verify in aeroscope_models.h).
  RunCase("ideal step, noise2", 0, 2.0, 0.0, StepQualityGrade::B);
  RunCase("ramp 80ms, noise2", 80, 2.0, 0.0, StepQualityGrade::B);
  // Realistic disturbance must still reach B after recalibration;
  // before the fix this graded C (fTrust ~7-9Hz, meanCoh ~0.16-0.21
  // on real logs).
  RunCase("ramp 30ms, noise2, disturb5", 30, 2.0, 5.0, StepQualityGrade::B);
  std::printf(g_failures == 0 ? "ALL PASS\n" : "%d FAILURES\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
