#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "aeroscope_models.h"
#include "aeroscope_decoder.h"
#include "aeroscope_dsp.h"
#include "aeroscope_diag_fusion.h"

using namespace aeroscope;

static double Percentile(std::vector<double> v, double p) {
  if (v.empty()) return 0.0;
  std::sort(v.begin(), v.end());
  size_t idx = (size_t)std::min<double>(v.size() - 1, p / 100.0 * v.size());
  return v[idx];
}

static const char* GradeName(StepQualityGrade g) {
  switch (g) {
    case StepQualityGrade::A: return "A";
    case StepQualityGrade::B: return "B";
    case StepQualityGrade::C: return "C";
    default: return "Invalid";
  }
}

int main(int argc, char** argv) {
  for (int ai = 1; ai < argc; ++ai) {
    const std::string path = argv[ai];
    // First pass: scan to learn how many logs are inside.
    BblDecoder::MultiLogScanResult scan;
    BblLogData probe;
    if (!BblDecoder::DecodeBestOrTargetLog(path, 0, scan, probe)) {
      std::printf("%s: DECODE FAILED\n", path.c_str());
      continue;
    }
    std::printf("== %s : %zu log(s), best=#%d\n", path.c_str(),
                scan.summaries.size(), scan.bestLogIndex);
    for (const auto& s : scan.summaries) {
      std::printf("   summary #%d frames=%d active=%d dur=%.1fs fs=%.0f valid=%d %s\n",
                  s.logIndex, s.frameCount, s.activeFrames, s.durationSec,
                  s.sampleRateHz, (int)s.valid, s.skipReason.c_str());
    }
    for (const auto& s : scan.summaries) {
      if (!s.valid) continue;
      BblDecoder::MultiLogScanResult scan2;
      BblLogData log;
      if (!BblDecoder::DecodeBestOrTargetLog(path, s.logIndex, scan2, log)) {
        std::printf("   log #%d decode failed\n", s.logIndex);
        continue;
      }
      const double fs = log.sampleRateHz;
      std::printf("-- log #%d craft=%s frames=%d fs=%.0f dur=%.1fs\n",
                  s.logIndex, log.craftName.c_str(), log.frameCount, fs,
                  log.totalDurationSec);
      // Stick activity per axis (Roll/Pitch): setpoint amplitude + slew.
      for (int a = 0; a < 2; ++a) {
        const auto& sp = log.setpoint[a];
        if (sp.empty()) continue;
        std::vector<double> absSp, slew;
        absSp.reserve(sp.size()); slew.reserve(sp.size());
        double maxAbs = 0.0;
        for (size_t i = 0; i < sp.size(); ++i) {
          double v = std::fabs(sp[i]);
          absSp.push_back(v);
          maxAbs = std::max(maxAbs, v);
          if (i > 0) slew.push_back(std::fabs(sp[i] - sp[i - 1]) * fs);
        }
        std::printf("   %s setpoint deg/s: max=%.0f p99=%.0f p95=%.0f | slew deg/s^2: p99=%.0f p95=%.0f max=%.0f\n",
                    a == 0 ? "Roll " : "Pitch", maxAbs, Percentile(absSp, 99),
                    Percentile(absSp, 95), Percentile(slew, 99),
                    Percentile(slew, 95), Percentile(slew, 100));
      }
      DspResult dsp = DspEngine::Analyze(log);
      std::printf("   activeFlightSec=%.1f\n", dsp.activeFlightSec);
      for (int a = 0; a < 2; ++a) {
        const StepResponseCurve& sr = dsp.stepOverall[a];
        std::printf("   Step %s: grade=%s valid=%d n=%d trim=%d fTrust=%.1fHz meanCoh=%.3f nonCausal=%.3f OS=%.1f%% OS0=%.1f%% steady=%.2f\n",
                    a == 0 ? "Roll " : "Pitch", GradeName(sr.grade),
                    (int)sr.valid, sr.windowCount, sr.trimmedWindows,
                    sr.fTrustHz, sr.meanCoh, sr.nonCausal, sr.overshootPct,
                    sr.overshootNoFfPct, sr.steadyGain);
      }
    }
  }
  return 0;
}
