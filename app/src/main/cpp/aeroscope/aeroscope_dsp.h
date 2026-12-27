#pragma once

#include "aeroscope_models.h"
#include <limits>
#include <set>

namespace aeroscope {

class DspEngine {
public:
  static constexpr double kPi = 3.14159265358979323846;

  static double AliasFreq(double f, double fs) {
    if (fs <= 0.0) return f;
    return std::fabs(f - fs * std::round(f / fs));
  }

  static int NextPow2(int v) {
    int p = 1;
    while (p < v) p <<= 1;
    return p;
  }

  static void Fft(double* re, double* im, int n, bool inverse) {
    int j = 0;
    for (int i = 1; i < n; ++i) {
      int bit = n >> 1;
      while ((j & bit) != 0) {
        j ^= bit;
        bit >>= 1;
      }
      j ^= bit;
      if (i < j) {
        std::swap(re[i], re[j]);
        std::swap(im[i], im[j]);
      }
    }

    const double sign = inverse ? (2.0 * kPi) : (-2.0 * kPi);
    for (int len = 2; len <= n; len <<= 1) {
      const double ang = sign / static_cast<double>(len);
      const double wlenR = std::cos(ang);
      const double wlenI = std::sin(ang);
      const int half = len >> 1;
      for (int i = 0; i < n; i += len) {
        double wR = 1.0, wI = 0.0;
        for (int k = 0; k < half; ++k) {
          const int uIdx = i + k;
          const int vIdx = i + k + half;
          const double uR = re[uIdx], uI = im[uIdx];
          const double vR = re[vIdx] * wR - im[vIdx] * wI;
          const double vI = re[vIdx] * wI + im[vIdx] * wR;
          re[uIdx] = uR + vR;
          im[uIdx] = uI + vI;
          re[vIdx] = uR - vR;
          im[vIdx] = uI - vI;
          const double nwR = wR * wlenR - wI * wlenI;
          wI = wR * wlenI + wI * wlenR;
          wR = nwR;
        }
      }
    }

    if (inverse) {
      const double invN = 1.0 / static_cast<double>(n);
      for (int i = 0; i < n; ++i) {
        re[i] *= invN;
        im[i] *= invN;
      }
    }
  }

  static double Percentile(const std::vector<double>& sorted, double pct) {
    if (sorted.empty()) return 0.0;
    const double k = static_cast<double>(sorted.size() - 1) * pct / 100.0;
    const size_t f = static_cast<size_t>(std::floor(k));
    const size_t c = static_cast<size_t>(std::ceil(k));
    if (f == c) return sorted[f];
    return sorted[f] * (static_cast<double>(c) - k) + sorted[c] * (k - static_cast<double>(f));
  }

  static std::vector<double> MakePeriodicHann(int n, double& winPow) {
    std::vector<double> w(static_cast<size_t>(n));
    double p = 0.0;
    for (int i = 0; i < n; ++i) {
      const double v = 0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(n)));
      w[static_cast<size_t>(i)] = v;
      p += v * v;
    }
    winPow = p;
    return w;
  }

  static double LpfPhaseRad(int type, double fc, double f) {
    if (fc <= 0.0 || f <= 0.0) return 0.0;
    const double r = f / fc;
    switch (type) {
      case 1: return std::atan2(r / 0.70710678, 1.0 - r * r);
      case 2: return 2.0 * std::atan(r / 1.553774);
      case 3: return 3.0 * std::atan(r / 1.961459);
      default: return std::atan(r);
    }
  }

  static double NotchPhaseRad(double f0, double q, double f) {
    if (f0 <= 0.0 || q <= 0.0 || f <= 0.0 || f >= f0) return 0.0;
    return std::atan2(f * f0 / q, f0 * f0 - f * f);
  }

  static double DynLpfCutoff(double thr01, double minHz, double maxHz, double expo) {
    if (minHz <= 0.0 || maxHz <= minHz) return minHz;
    const double t = std::max(0.0, std::min(1.0, thr01));
    const double curve = t * (1.0 - t) * (expo / 10.0) + t;
    return minHz + (maxHz - minHz) * curve;
  }

  static double PhaseToDelayMs(double phaseRad, double f) {
    if (f <= 0.0) return 0.0;
    return 1000.0 * phaseRad / (2.0 * kPi * f);
  }

  static CraftClass ClassifyCraft(
      const BblLogData& log,
      double median1PHz,
      double p90_1PHz,
      double vbatStart,
      bool& lowConfidence) {
    lowConfidence = false;
    const double vmax = std::max(static_cast<double>(log.getHeaderInt("vbatref", 0)) / 100.0, vbatStart);
    const int cells = (vmax >= 2.5) ? static_cast<int>(std::ceil(vmax / 4.40)) : 0;

    if (cells > 0 && cells <= 2) {
      return CraftClass::Micro;
    }
    if (log.hasErpm && median1PHz > 20.0) {
      if (median1PHz >= 340.0 || p90_1PHz >= 480.0 || (log.motorPoles <= 12 && median1PHz >= 300.0)) {
        return CraftClass::Micro;
      }
      if (median1PHz >= 250.0) {
        return CraftClass::Mid;
      }
      return CraftClass::Large;
    }
    lowConfidence = true;
    if (cells == 0) return CraftClass::Large;
    if (cells <= 4) return CraftClass::Mid;
    return CraftClass::Large;
  }

  static DspResult Analyze(const BblLogData& log, bool isZhHant = false) {
    DspResult res;
    const int N = log.frameCount;
    const double fs = std::max(100.0, log.sampleRateHz);
    if (N < 10) return res;

    res.highFreqBandLoHz  = 150.0;
    res.highFreqBandHiHz  = std::min(1000.0, 0.45 * fs);
    res.isAliasedHighBand = (fs < 1850.0);

    // 0. Arm/Disarm isolation + Cross-Axis Physical Impact Detection with 250ms cooldown
    std::vector<uint8_t> isArmedAndClean(static_cast<size_t>(N), 0);
    double impactCooldownMs = 0.0;
    bool hasPrevGyro = false;
    double prevGyro0 = 0.0, prevGyro1 = 0.0;
    const double nomDtMs = 1000.0 / fs;

    for (int i = 0; i < N; ++i) {
      const size_t ui = static_cast<size_t>(i);
      const bool isArmed = (ui < log.isArmedFrame.size()) ? (log.isArmedFrame[ui] != 0) : true;
      double dtMs = nomDtMs;
      if (i > 0) {
        const uint32_t dtUs = log.timeUs[ui] - log.timeUs[ui - 1];
        if (dtUs > 0u && dtUs < 100000u) dtMs = static_cast<double>(dtUs) * 1e-3;
        else hasPrevGyro = false;
      }

      if (!isArmed) {
        ++res.disarmedExcludedFrames;
        impactCooldownMs = 0.0;
        hasPrevGyro = false;
        isArmedAndClean[ui] = 0;
        continue;
      }

      bool anyImpact = false;
      for (int a = 0; a < 2; ++a) {
        const double g = log.gyroAdc[a][ui];
        const double s = log.setpoint[a][ui];
        const double absG = std::fabs(g);
        const double absS = std::fabs(s);
        const double prevG = (a == 0) ? prevGyro0 : prevGyro1;
        const bool gyroSpike = (absG > 500.0 && absG > absS + 450.0);
        const bool accelSpike = hasPrevGyro &&
                                (std::fabs(g - prevG) / std::max(dtMs, 0.25) > 250.0) &&
                                (absG > absS + 250.0);
        if (gyroSpike || accelSpike) anyImpact = true;
      }
      prevGyro0 = log.gyroAdc[0][ui];
      prevGyro1 = log.gyroAdc[1][ui];
      hasPrevGyro = true;

      if (anyImpact) {
        if (impactCooldownMs <= 0.0) ++res.impactEventCount;
        impactCooldownMs = 250.0;
      } else if (impactCooldownMs > 0.0) {
        impactCooldownMs = std::max(0.0, impactCooldownMs - dtMs);
      }

      const bool clean = !anyImpact && (impactCooldownMs <= 0.0);
      if (!clean) ++res.impactExcludedFrames;
      isArmedAndClean[ui] = clean ? 1u : 0u;
    }

    // 1. Active & In-Air Frame Extraction
    const float mSpanF = std::max(1.0f, static_cast<float>(log.motorOutMax - log.motorOutMin));
    std::vector<int> activeIdx;
    activeIdx.reserve(static_cast<size_t>(N));
    int firstAct = -1, lastAct = -1;
    int angleFrames = 0;

    for (int i = 0; i < N; ++i) {
      const size_t ui = static_cast<size_t>(i);
      if (!isArmedAndClean[ui]) continue;
      const float avgMotPct = 0.25f * (log.motor[0][ui] + log.motor[1][ui] + log.motor[2][ui] + log.motor[3][ui] -
                                       4.0f * static_cast<float>(log.motorOutMin)) / mSpanF * 100.0f;
      const bool thrActive = log.hasMixerThrottle ? (log.mixerThrottle[ui] > 12.0f) : (log.rcThrottle[ui] > 1130.0f);
      const bool airManeuver = avgMotPct > 8.0f &&
                               (std::fabs(log.gyroAdc[0][ui]) > 25.0f || std::fabs(log.gyroAdc[1][ui]) > 25.0f);
      if (thrActive || airManeuver) {
        activeIdx.push_back(i);
        if (firstAct < 0) firstAct = i;
        lastAct = i;
      }
    }

    std::vector<int> inAirIdx;
    if (firstAct >= 0 && lastAct >= firstAct) {
      inAirIdx.reserve(static_cast<size_t>(lastAct - firstAct + 1));
      for (int i = firstAct; i <= lastAct; ++i) {
        const size_t ui = static_cast<size_t>(i);
        if (!isArmedAndClean[ui]) continue;
        inAirIdx.push_back(i);
        if (log.hasFlightModes && (log.flightModeFlags[ui] & 0x06u) != 0u) ++angleFrames;
      }
      double inAirUs = 0.0;
      for (size_t k = 1; k < inAirIdx.size(); ++k) {
        if (inAirIdx[k] == inAirIdx[k - 1] + 1) {
          const uint32_t dt = log.timeUs[static_cast<size_t>(inAirIdx[k])] -
                              log.timeUs[static_cast<size_t>(inAirIdx[k - 1])];
          if (dt < 5000000u) inAirUs += static_cast<double>(dt);
        }
      }
      res.inAirSpanSec    = inAirUs / 1e6;
      res.activeFlightSec = static_cast<double>(activeIdx.size()) / fs;
      res.lowThrottleSec  = std::max(0.0, static_cast<double>(inAirIdx.size() - activeIdx.size()) / fs);
      res.activeRatioPct  = 100.0 * static_cast<double>(activeIdx.size()) / std::max<size_t>(1, inAirIdx.size());
      res.angleModePct    = 100.0 * static_cast<double>(angleFrames) / std::max<size_t>(1, inAirIdx.size());
    } else {
      for (int i = 0; i < N; ++i) {
        if (isArmedAndClean[static_cast<size_t>(i)]) inAirIdx.push_back(i);
      }
      if (inAirIdx.empty()) {
        for (int i = 0; i < N; ++i) inAirIdx.push_back(i);
      }
      activeIdx = inAirIdx;
      res.inAirSpanSec    = 0.0;
      res.activeFlightSec = 0.0;
      res.lowThrottleSec  = log.totalDurationSec;
      res.activeRatioPct  = 0.0;
    }

    const double maxGapUs = std::max(3000.0, log.medianDtUs * 6.0);
    const std::vector<std::vector<int>> activeSegs = BuildSegments(log, activeIdx, maxGapUs);
    const std::vector<std::vector<int>> inAirSegs  = BuildSegments(log, inAirIdx, maxGapUs);

    // 2. Throttle, Battery, Current
    std::vector<double> thrList;
    thrList.reserve(inAirIdx.size());
    int tz[5]{};
    for (int idx : inAirIdx) {
      const float t = log.mixerThrottle[static_cast<size_t>(idx)];
      thrList.push_back(t);
      if (t <= 10.0f) ++tz[0];
      else if (t <= 25.0f) ++tz[1];
      else if (t <= 45.0f) ++tz[2];
      else if (t <= 70.0f) ++tz[3];
      else ++tz[4];
    }
    std::sort(thrList.begin(), thrList.end());
    res.thrP10    = Percentile(thrList, 10);
    res.thrP25    = Percentile(thrList, 25);
    res.thrMedian = Percentile(thrList, 50);
    res.thrP75    = Percentile(thrList, 75);
    res.thrP90    = Percentile(thrList, 90);
    res.thrMax    = thrList.empty() ? 0.0 : thrList.back();
    for (int b = 0; b < 5; ++b) {
      res.throttleZonePct[b] = 100.0 * static_cast<double>(tz[b]) / std::max<size_t>(1, inAirIdx.size());
    }

    if (log.hasVbat && !inAirIdx.empty()) {
      std::vector<double> vbs;
      vbs.reserve(inAirIdx.size());
      for (int idx : inAirIdx) vbs.push_back(log.vbatV[static_cast<size_t>(idx)]);
      res.vbatStart = vbs.front();
      res.vbatEnd   = vbs.back();
      std::sort(vbs.begin(), vbs.end());
      res.vbatMin    = vbs.front();
      res.vbatMedian = Percentile(vbs, 50);
    }
    if (log.hasCurrent && !inAirIdx.empty()) {
      std::vector<double> amps;
      amps.reserve(inAirIdx.size());
      double sumA = 0.0;
      for (int idx : inAirIdx) {
        const double a = log.currentA[static_cast<size_t>(idx)];
        amps.push_back(a);
        sumA += a;
      }
      res.currentMean = sumA / static_cast<double>(amps.size());
      std::sort(amps.begin(), amps.end());
      res.currentP90 = Percentile(amps, 90);
      res.currentMax = amps.back();
    }

    // 3. Motor Stats, 1P Hz, KvRatio, and High-Freq Motor Output RMS %
    const char* mPosRev[4] = {"M1 RR (CCW)", "M2 FR (CW)", "M3 RL (CW)", "M4 FL (CCW)"};
    const char* mPosStd[4] = {"M1 RR (CW)", "M2 FR (CCW)", "M3 RL (CCW)", "M4 FL (CW)"};
    const char* const* mPos = log.yawMotorsReversed ? mPosRev : mPosStd;
    const double mSpan = std::max(1.0, static_cast<double>(log.motorOutMax - log.motorOutMin));
    double minP10 = 1e9, maxP90 = 0.0, sumMed = 0.0;
    double rawKv[4]{};
    const int nfftPsd = std::max(256, std::min(2048, NextPow2(static_cast<int>(std::round(0.25 * fs)))));

    for (int m = 0; m < 4; ++m) {
      MotorStats ms;
      ms.index = m;
      ms.positionLabel = mPos[m];
      std::vector<double> mVals;
      std::vector<double> hzVals;
      std::vector<double> kvVals;
      mVals.reserve(activeIdx.size());
      if (log.hasErpm) {
        hzVals.reserve(activeIdx.size());
        kvVals.reserve(activeIdx.size());
      }
      double sumM = 0.0;
      int satCnt = 0;
      for (int idx : activeIdx) {
        const size_t ui = static_cast<size_t>(idx);
        const double mv = log.motor[m][ui];
        mVals.push_back(mv);
        sumM += mv;
        if (mv >= static_cast<double>(log.motorOutMax - 50)) ++satCnt;
        if (log.hasErpm) {
          const double h = log.motor1PHz[m][ui];
          hzVals.push_back(h);
          const double cmd = mv - static_cast<double>(log.motorOutMin);
          if (cmd > 120.0 && h > 20.0) kvVals.push_back(h / cmd);
        }
      }
      std::sort(mVals.begin(), mVals.end());
      ms.meanRaw = mVals.empty() ? 0.0 : (sumM / static_cast<double>(mVals.size()));
      ms.meanPct = (ms.meanRaw - static_cast<double>(log.motorOutMin)) / mSpan * 100.0;
      ms.p90Raw  = Percentile(mVals, 90);
      ms.saturationPct = 100.0 * static_cast<double>(satCnt) / std::max<size_t>(1, mVals.size());

      const SignalSpectrum mSpec = ComputeWelchPsd(
          "M", log.motor[m], activeSegs, fs, nfftPsd, 20.0, 70.0, res.highFreqBandHiHz);
      ms.hfRmsPct = mSpec.bands[5].rms / mSpan * 100.0;
      if (ms.hfRmsPct > res.maxMotorHfRmsPct) res.maxMotorHfRmsPct = ms.hfRmsPct;

      if (!hzVals.empty()) {
        std::sort(hzVals.begin(), hzVals.end());
        ms.hz1PP10    = Percentile(hzVals, 10);
        ms.hz1PMedian = Percentile(hzVals, 50);
        ms.hz1PP90    = Percentile(hzVals, 90);
        ms.hz1PMax    = hzVals.back();
        if (ms.hz1PP10 < minP10) minP10 = ms.hz1PP10;
        if (ms.hz1PP90 > maxP90) maxP90 = ms.hz1PP90;
        sumMed += ms.hz1PMedian;
      }
      if (kvVals.size() >= 20) {
        std::sort(kvVals.begin(), kvVals.end());
        rawKv[m] = Percentile(kvVals, 50);
      }
      res.motors[m] = ms;
    }

    std::vector<double> kvAll;
    for (int m = 0; m < 4; ++m) {
      if (rawKv[m] > 0.0) kvAll.push_back(rawKv[m]);
    }
    if (kvAll.size() == 4) {
      std::sort(kvAll.begin(), kvAll.end());
      const double medKv = Percentile(kvAll, 50);
      for (int m = 0; m < 4; ++m) {
        res.motors[m].kvRatio = rawKv[m] / std::max(1e-9, medKv);
      }
    }

    res.leftRightDiff = 0.5 * (res.motors[2].meanRaw + res.motors[3].meanRaw) -
                        0.5 * (res.motors[0].meanRaw + res.motors[1].meanRaw);
    res.frontRearDiff = 0.5 * (res.motors[1].meanRaw + res.motors[3].meanRaw) -
                        0.5 * (res.motors[0].meanRaw + res.motors[2].meanRaw);
    const double diagDiff = 0.5 * (res.motors[0].meanRaw + res.motors[3].meanRaw) -
                            0.5 * (res.motors[1].meanRaw + res.motors[2].meanRaw);
    res.cwCcwDiff  = log.yawMotorsReversed ? -diagDiff : diagDiff;
    res.min1PP10Hz = (minP10 < 1e8) ? minP10 : 0.0;
    res.max1PP90Hz = maxP90;
    res.median1PHz = log.hasErpm ? (sumMed * 0.25) : 0.0;

    res.detectedClass = ClassifyCraft(log, res.median1PHz, res.max1PP90Hz, res.vbatStart, res.classLowConfidence);
    if (res.detectedClass == CraftClass::Micro) {
      res.propwashBandLoHz = 30.0;
      res.propwashBandHiHz = 120.0;
    } else if (res.detectedClass == CraftClass::Mid) {
      res.propwashBandLoHz = 25.0;
      res.propwashBandHiHz = 90.0;
    } else {
      res.propwashBandLoHz = 20.0;
      res.propwashBandHiHz = 70.0;
    }

    // 4. Welch PSD Spectra
    const char* axNames[3] = {"Roll", "Pitch", "Yaw"};
    for (int a = 0; a < 3; ++a) {
      res.gyroUnfiltSpec[a] = ComputeWelchPsd(
          std::string(axNames[a]) + " gyroUnfilt", log.gyroUnfilt[a], activeSegs, fs, nfftPsd,
          res.propwashBandLoHz, res.propwashBandHiHz, res.highFreqBandHiHz);
      res.gyroAdcSpec[a] = ComputeWelchPsd(
          std::string(axNames[a]) + " gyroADC", log.gyroAdc[a], activeSegs, fs, nfftPsd,
          res.propwashBandLoHz, res.propwashBandHiHz, res.highFreqBandHiHz);
      if (a < 2) {
        res.axisDSpec[a] = ComputeWelchPsd(
            std::string(axNames[a]) + " axisD", log.axisD[a], activeSegs, fs, nfftPsd,
            res.propwashBandLoHz, res.propwashBandHiHz, res.highFreqBandHiHz);
      }
      std::vector<float> errArr(static_cast<size_t>(N));
      for (int i = 0; i < N; ++i) {
        const size_t ui = static_cast<size_t>(i);
        errArr[ui] = log.gyroAdc[a][ui] - log.setpoint[a][ui];
      }
      res.errorSpec[a] = ComputeWelchPsd(
          std::string(axNames[a]) + " error", errArr, activeSegs, fs, nfftPsd,
          res.propwashBandLoHz, res.propwashBandHiHz, res.highFreqBandHiHz);

      for (int b = 0; b < 6; ++b) {
        const double pu = res.gyroUnfiltSpec[a].bands[b].power;
        const double pf = res.gyroAdcSpec[a].bands[b].power;
        res.filterAttenDb[a][b] = (log.hasGyroUnfilt && pu > 1e-18 && pf > 1e-18)
            ? (10.0 * std::log10(pf / pu))
            : 0.0;
      }
    }
    res.accZSpec = ComputeWelchPsd(
        "AccZ", log.accZ, activeSegs, fs, nfftPsd,
        res.propwashBandLoHz, res.propwashBandHiHz, res.highFreqBandHiHz);

    // 5. 2D Spectrograms & Vibration Source Classification
    for (int a = 0; a < 2; ++a) {
      res.unfiltSpectrogram[a] = ComputeSpectrogram2D(
          std::string(axNames[a]) + (isZhHant ? " 原始陀螺儀 (Unfilt)" : " Raw Gyro (Unfilt)"),
          log, log.gyroUnfilt[a], inAirSegs, fs);
      res.adcSpectrogram[a] = ComputeSpectrogram2D(
          std::string(axNames[a]) + (isZhHant ? " 濾波後陀螺儀 (ADC)" : " Filtered Gyro (ADC)"),
          log, log.gyroAdc[a], inAirSegs, fs);
      res.axisDSpectrogram[a] = ComputeSpectrogram2D(
          std::string(axNames[a]) + " D-Term", log, log.axisD[a], inAirSegs, fs);
    }
    res.vibAnalysis = ClassifyVibrationSource(log, activeSegs, fs, res.min1PP10Hz, res.max1PP90Hz, res.motors, isZhHant);

    // 6. Step Response v2 & TPA Aligned Segments
    for (int a = 0; a < 3; ++a) {
      res.stepOverall[a] = ComputeStepResponseV2(
          std::string(axNames[a]) + (isZhHant ? " 全段" : " Full"),
          log, a, inAirSegs, fs, 0.0, 100.0, false);
    }
    ComputeTpaSegments(log, res, inAirSegs, fs);

    // 7. FF/RC, Anti-Gravity/I-term, Filter Phase Delay
    res.ffRc        = ComputeFfRcHealth(log, inAirIdx, activeSegs, fs, res.detectedClass);
    res.agIterm     = ComputeAntiGravityIterm(log, inAirSegs, fs);
    res.filterDelay = ComputeFilterDelay(log, res, res.detectedClass);

    // 8. Per-Axis Tracking Delay, Snap-Stop & Quiet-Stick Propwash
    std::vector<int> quietIdx;
    for (int idx : activeIdx) {
      const size_t ui = static_cast<size_t>(idx);
      if (std::fabs(log.setpoint[0][ui]) < 25.0f && std::fabs(log.setpoint[1][ui]) < 25.0f) {
        quietIdx.push_back(idx);
      }
    }

    const double pwCenter = std::sqrt(res.propwashBandLoHz * res.propwashBandHiHz);
    const double pwQ = pwCenter / std::max(10.0, res.propwashBandHiHz - res.propwashBandLoHz);
    const int filterWarmupSamp = std::max(8, static_cast<int>(std::round(0.020 * fs)));
    const uint32_t firstAirTimeUs = inAirIdx.empty() ? 0u : log.timeUs[static_cast<size_t>(inAirIdx.front())];

    for (int a = 0; a < 3; ++a) {
      AxisTrackingStats st;
      st.axisName = axNames[a];
      std::vector<double> spAbs;
      std::vector<double> gyAbs;
      spAbs.reserve(inAirIdx.size());
      gyAbs.reserve(inAirIdx.size());

      for (int idx : inAirIdx) {
        const size_t ui = static_cast<size_t>(idx);
        const double absSp = std::fabs(log.setpoint[a][ui]);
        const double absGy = std::fabs(log.gyroAdc[a][ui]);
        spAbs.push_back(absSp);
        if (absGy <= absSp + 300.0) gyAbs.push_back(absGy);
      }
      std::sort(spAbs.begin(), spAbs.end());
      std::sort(gyAbs.begin(), gyAbs.end());
      st.p99SetpointDps = Percentile(spAbs, 99);
      st.maxSetpointDps = spAbs.empty() ? 0.0 : spAbs.back();
      st.p99GyroDps     = Percentile(gyAbs, 99);
      st.maxGyroDps     = gyAbs.empty() ? 0.0 : gyAbs.back();

      const int minLag = -static_cast<int>(0.015 * fs);
      const int maxLag =  static_cast<int>(0.035 * fs);
      const int nLags = maxLag - minLag + 1;
      if (nLags >= 5 && !inAirSegs.empty()) {
        std::vector<double> corrs(static_cast<size_t>(nLags), 0.0);
        int64_t pairCount = 0;
        for (const auto& seg : inAirSegs) {
          const int L = static_cast<int>(seg.size());
          const int kStart = std::max(0, -minLag);
          const int kEnd = L - std::max(0, maxLag);
          if (kEnd - kStart < 10) continue;
          pairCount += (kEnd - kStart);
          for (int li = 0; li < nLags; ++li) {
            const int lag = minLag + li;
            double sxy = 0.0;
            for (int k = kStart; k < kEnd; ++k) {
              const size_t iSp = static_cast<size_t>(seg[static_cast<size_t>(k)]);
              if (log.hasFlightModes && (log.flightModeFlags[iSp] & 0x06u) != 0u) continue;
              const size_t iGy = static_cast<size_t>(seg[static_cast<size_t>(k + lag)]);
              sxy += static_cast<double>(log.setpoint[a][iSp]) * static_cast<double>(log.gyroAdc[a][iGy]);
            }
            corrs[static_cast<size_t>(li)] += sxy;
          }
        }

        if (pairCount >= 20) {
          int bestIdx = 0;
          double bestVal = -1e30;
          for (int li = 0; li < nLags; ++li) {
            if (corrs[static_cast<size_t>(li)] > bestVal) {
              bestVal = corrs[static_cast<size_t>(li)];
              bestIdx = li;
            }
          }
          double lagRef = static_cast<double>(minLag + bestIdx);
          if (bestIdx > 0 && bestIdx < nLags - 1) {
            const double y0 = corrs[static_cast<size_t>(bestIdx - 1)];
            const double y1 = corrs[static_cast<size_t>(bestIdx)];
            const double y2 = corrs[static_cast<size_t>(bestIdx + 1)];
            const double den = y0 - 2.0 * y1 + y2;
            if (std::fabs(den) > 1e-12) {
              lagRef = static_cast<double>(minLag + bestIdx) + 0.5 * (y0 - y2) / den;
            }
          }
          st.trackingDelayMs = lagRef / fs * 1000.0;
          const int ilag = static_cast<int>(std::round(lagRef));

          double sqRaw = 0.0, sqAln = 0.0;
          int rawCnt = 0, alnCnt = 0;
          std::vector<double> ratios;
          for (const auto& seg : inAirSegs) {
            const int L = static_cast<int>(seg.size());
            for (int k = 0; k < L; ++k) {
              const size_t ik = static_cast<size_t>(seg[static_cast<size_t>(k)]);
              const double spv = log.setpoint[a][ik];
              const double gyv = log.gyroAdc[a][ik];
              const double e = gyv - spv;
              sqRaw += e * e;
              ++rawCnt;
              const int kl = k + ilag;
              if (kl >= 0 && kl < L) {
                const double gyAln = log.gyroAdc[a][static_cast<size_t>(seg[static_cast<size_t>(kl)])];
                const double ea = gyAln - spv;
                sqAln += ea * ea;
                ++alnCnt;
                if (std::fabs(spv) > 80.0) ratios.push_back(gyAln / spv);
              }
            }
          }
          st.rawErrorRmsDps     = std::sqrt(sqRaw / std::max(1, rawCnt));
          st.alignedErrorRmsDps = std::sqrt(sqAln / std::max(1, alnCnt));
          std::sort(ratios.begin(), ratios.end());
          st.activeGainRatio = Percentile(ratios, 50);
        }
      }

      double sumP2 = 0.0, sumI2 = 0.0, sumD2 = 0.0, sumF2 = 0.0;
      for (int idx : activeIdx) {
        const size_t ui = static_cast<size_t>(idx);
        const double vp = log.axisP[a][ui]; sumP2 += vp * vp;
        const double vi = log.axisI[a][ui]; sumI2 += vi * vi;
        const double vf = log.axisF[a][ui]; sumF2 += vf * vf;
        if (a < 2) {
          const double vd = log.axisD[a][ui]; sumD2 += vd * vd;
        }
      }
      const double invAct = 1.0 / static_cast<double>(std::max<size_t>(1, activeIdx.size()));
      st.pRms = std::sqrt(sumP2 * invAct);
      st.iRms = std::sqrt(sumI2 * invAct);
      st.dRms = std::sqrt(sumD2 * invAct);
      st.fRms = std::sqrt(sumF2 * invAct);

      if (quietIdx.size() > 50 && a < 2) {
        double qU = 0.0, qA = 0.0, qD = 0.0;
        for (int idx : quietIdx) {
          const size_t ui = static_cast<size_t>(idx);
          const double vu = log.gyroUnfilt[a][ui]; qU += vu * vu;
          const double va = log.gyroAdc[a][ui];    qA += va * va;
          const double vd = log.axisD[a][ui];      qD += vd * vd;
        }
        const double invQ = 1.0 / static_cast<double>(quietIdx.size());
        st.quietGyroUnfiltRms = std::sqrt(qU * invQ);
        st.quietGyroAdcRms    = std::sqrt(qA * invQ);
        st.quietAxisDRms      = std::sqrt(qD * invQ);
      }

      if (a < 2 && !inAirSegs.empty()) {
        const int wDrop  = std::max(10, static_cast<int>(0.080 * fs));
        const int wHold  = std::max(10, static_cast<int>(0.100 * fs));
        const int wPost0 = std::max(4,  static_cast<int>(0.015 * fs));
        const int wPost1 = std::max(wPost0 + 10, static_cast<int>(0.140 * fs));
        std::vector<double> bncList;
        std::vector<double> pctList;

        for (const auto& seg : inAirSegs) {
          const int L = static_cast<int>(seg.size());
          if (L <= wDrop + wPost1 + 2) continue;
          for (int k = wDrop; k < L - wPost1; ++k) {
            const size_t ik = static_cast<size_t>(seg[static_cast<size_t>(k)]);
            if (log.hasFlightModes && (log.flightModeFlags[ik] & 0x06u) != 0u) continue;
            const double spCur  = log.setpoint[a][ik];
            const double spPrev = log.setpoint[a][static_cast<size_t>(seg[static_cast<size_t>(k - 1)])];
            if (std::fabs(spCur) < 25.0 && std::fabs(spPrev) >= 25.0) {
              bool staysQuiet = true;
              for (int m = k; m < k + wHold && m < L; ++m) {
                if (std::fabs(log.setpoint[a][static_cast<size_t>(seg[static_cast<size_t>(m)])]) >= 35.0f) {
                  staysQuiet = false;
                  break;
                }
              }
              if (!staysQuiet) continue;

              double pk = 0.0;
              for (int m = k - wDrop; m < k; ++m) {
                const double spv = log.setpoint[a][static_cast<size_t>(seg[static_cast<size_t>(m)])];
                if (std::fabs(spv) > std::fabs(pk)) pk = spv;
              }
              if (std::fabs(pk) >= 150.0) {
                const double sgn = (pk > 0.0) ? 1.0 : -1.0;
                double maxBnc = 0.0;
                for (int m = k + wPost0; m < k + wPost1; ++m) {
                  const double b = -sgn * static_cast<double>(log.gyroAdc[a][static_cast<size_t>(seg[static_cast<size_t>(m)])]);
                  if (b > maxBnc) maxBnc = b;
                }
                const double osPct = maxBnc / std::fabs(pk) * 100.0;
                if (std::isnan(osPct) || std::isinf(osPct) || osPct > 85.0) {
                  ++res.snapOutlierDroppedCount;
                } else {
                  bncList.push_back(maxBnc);
                  pctList.push_back(osPct);
                }
                k += wPost1;
              }
            }
          }
        }
        st.snapStopCount = static_cast<int>(bncList.size());
        std::sort(bncList.begin(), bncList.end());
        std::sort(pctList.begin(), pctList.end());
        st.snapBounceMedDps    = Percentile(bncList, 50);
        st.snapBounceP90Dps    = Percentile(bncList, 90);
        st.snapOvershootMedPct = Percentile(pctList, 50);
        st.snapOvershootP90Pct = Percentile(pctList, 90);

        const int winLen = std::max(32, static_cast<int>(0.250 * fs));
        const int stepW  = std::max(16, winLen / 2);
        std::vector<PropwashEvent> quietEv;
        std::vector<double> qRms, loRms, midRms, hiRms;

        for (const auto& seg : inAirSegs) {
          const int L = static_cast<int>(seg.size());
          if (L < filterWarmupSamp + winLen) continue;

          std::vector<double> errSeg(static_cast<size_t>(L));
          for (int k = 0; k < L; ++k) {
            const size_t ik = static_cast<size_t>(seg[static_cast<size_t>(k)]);
            errSeg[static_cast<size_t>(k)] = static_cast<double>(log.gyroAdc[a][ik] - log.setpoint[a][ik]);
          }
          const std::vector<double> bp = BiquadBandpass(errSeg, fs, pwCenter, pwQ);

          for (int w = filterWarmupSamp; w + winLen <= L; w += stepW) {
            double sq = 0.0, mn = 1e9, mx = -1e9, thSum = 0.0, sp2 = 0.0, spMax = 0.0, p2 = 0.0, d2 = 0.0;
            int zc = 0;
            for (int m = 0; m < winLen; ++m) {
              const double v = bp[static_cast<size_t>(w + m)];
              sq += v * v;
              if (v < mn) mn = v;
              if (v > mx) mx = v;
              if (m > 0) {
                const double pv = bp[static_cast<size_t>(w + m - 1)];
                if ((pv <= 0.0 && v > 0.0) || (pv >= 0.0 && v < 0.0)) ++zc;
              }
              const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(w + m)]);
              thSum += log.mixerThrottle[idx];
              const double spv = log.setpoint[a][idx];
              sp2 += spv * spv;
              if (std::fabs(spv) > spMax) spMax = std::fabs(spv);
              const double pv = log.axisP[a][idx]; p2 += pv * pv;
              const double dv = log.axisD[a][idx]; d2 += dv * dv;
            }
            const double spRms = std::sqrt(sp2 / static_cast<double>(winLen));
            if (!(spRms < 40.0 && spMax < 90.0)) continue;

            const double rms = std::sqrt(sq / static_cast<double>(winLen));
            const double thMean = thSum / static_cast<double>(winLen);
            qRms.push_back(rms);
            if (thMean <= 25.0) loRms.push_back(rms);
            else if (thMean <= 50.0) midRms.push_back(rms);
            else hiRms.push_back(rms);

            PropwashEvent ev;
            ev.axis            = a;
            ev.timeSec         = static_cast<double>(log.timeUs[static_cast<size_t>(seg[static_cast<size_t>(w)])] - firstAirTimeUs) / 1e6;
            ev.rmsDps          = rms;
            ev.peakToPeakDps   = mx - mn;
            ev.dominantHz      = static_cast<double>(zc) / (2.0 * (static_cast<double>(winLen) / fs));
            ev.meanThrottlePct = thMean;
            ev.stickRmsDps     = spRms;
            ev.pRms            = std::sqrt(p2 / static_cast<double>(winLen));
            ev.dRms            = std::sqrt(d2 / static_cast<double>(winLen));
            ev.isQuietStick    = true;
            quietEv.push_back(ev);
          }
        }

        st.quietPropwashWinCount = static_cast<int>(qRms.size());
        std::sort(qRms.begin(), qRms.end());
        std::sort(loRms.begin(), loRms.end());
        std::sort(midRms.begin(), midRms.end());
        std::sort(hiRms.begin(), hiRms.end());
        st.propwashMedDps     = Percentile(qRms, 50);
        st.propwashP90Dps     = Percentile(qRms, 90);
        st.propwashMaxDps     = qRms.empty() ? 0.0 : qRms.back();
        st.propwashLowThrP90  = Percentile(loRms, 90);
        st.propwashMidThrP90  = Percentile(midRms, 90);
        st.propwashHighThrP90 = Percentile(hiRms, 90);

        std::sort(quietEv.begin(), quietEv.end(), [](const PropwashEvent& x, const PropwashEvent& y) {
          return x.rmsDps > y.rmsDps;
        });
        for (size_t i = 0; i < quietEv.size() && st.topPropwashEvents.size() < 8; ++i) {
          bool sep = true;
          for (const auto& existing : st.topPropwashEvents) {
            if (std::fabs(quietEv[i].timeSec - existing.timeSec) < 1.0) {
              sep = false;
              break;
            }
          }
          if (sep) st.topPropwashEvents.push_back(quietEv[i]);
        }
      }

      res.axisStats[a] = st;
    }

    return res;
  }

private:
  static SignalSpectrum ComputeWelchPsd(
      const std::string& label,
      const std::vector<float>& signal,
      const std::vector<std::vector<int>>& segments,
      double fs,
      int nfft,
      double pwLo,
      double pwHi,
      double hfHi) {
    SignalSpectrum spec;
    spec.label = label;
    spec.nfft = nfft;
    const int nBins = nfft / 2 + 1;
    spec.freqs.resize(static_cast<size_t>(nBins));
    spec.psd.assign(static_cast<size_t>(nBins), 0.0);
    spec.psdDb.assign(static_cast<size_t>(nBins), -120.0);
    for (int k = 0; k < nBins; ++k) {
      spec.freqs[static_cast<size_t>(k)] = static_cast<double>(k) * fs / static_cast<double>(nfft);
    }

    double winPow = 0.0;
    const std::vector<double> win = MakePeriodicHann(nfft, winPow);
    std::vector<double> re(static_cast<size_t>(nfft), 0.0);
    std::vector<double> im(static_cast<size_t>(nfft), 0.0);
    std::vector<double> acc(static_cast<size_t>(nBins), 0.0);
    const int step = nfft / 2;
    int nWin = 0;

    for (const auto& seg : segments) {
      const int L = static_cast<int>(seg.size());
      if (L < nfft) continue;
      for (int st = 0; st + nfft <= L; st += step) {
        double mean = 0.0;
        for (int i = 0; i < nfft; ++i) {
          mean += signal[static_cast<size_t>(seg[static_cast<size_t>(st + i)])];
        }
        mean /= static_cast<double>(nfft);
        for (int i = 0; i < nfft; ++i) {
          re[static_cast<size_t>(i)] =
              (static_cast<double>(signal[static_cast<size_t>(seg[static_cast<size_t>(st + i)])]) - mean) *
              win[static_cast<size_t>(i)];
          im[static_cast<size_t>(i)] = 0.0;
        }
        Fft(re.data(), im.data(), nfft, false);
        for (int k = 0; k < nBins; ++k) {
          double p = re[static_cast<size_t>(k)] * re[static_cast<size_t>(k)] +
                     im[static_cast<size_t>(k)] * im[static_cast<size_t>(k)];
          if (k > 0 && k < nfft / 2) p *= 2.0;
          acc[static_cast<size_t>(k)] += p;
        }
        ++nWin;
      }
    }

    spec.windowCount = nWin;
    if (nWin > 0) {
      const double scale = 1.0 / (static_cast<double>(nWin) * fs * winPow);
      for (int k = 0; k < nBins; ++k) {
        spec.psd[static_cast<size_t>(k)] = acc[static_cast<size_t>(k)] * scale;
        spec.psdDb[static_cast<size_t>(k)] = 10.0 * std::log10(std::max(spec.psd[static_cast<size_t>(k)], 1e-18));
      }
    }

    char bn1[32], bn2[32], bn5[32];
    std::snprintf(bn1, sizeof(bn1), "%.0f-%.0fHz", pwLo, pwHi);
    std::snprintf(bn2, sizeof(bn2), "%.0f-150Hz", pwHi);
    std::snprintf(bn5, sizeof(bn5), "150-%.0fHz", hfHi);
    const char* bNames[6] = {"5-20Hz", bn1, bn2, "150-400Hz", ">400Hz", bn5};
    const double bLos[6]  = {5.0, pwLo, pwHi, 150.0, 400.0, 150.0};
    const double bHis[6]  = {20.0, pwHi, 150.0, std::min(400.0, hfHi), hfHi, hfHi};
    const double df = (nBins > 1) ? (spec.freqs[1] - spec.freqs[0]) : 1.0;

    for (int b = 0; b < 6; ++b) {
      const double flo = bLos[b];
      const double fhi = bHis[b];
      double pw = 0.0;
      if (fhi > flo) {
        for (int k = 0; k < nBins; ++k) {
          const double fk = spec.freqs[static_cast<size_t>(k)];
          if (fk >= flo && fk < fhi) pw += spec.psd[static_cast<size_t>(k)] * df;
        }
      }
      spec.bands[b].name    = bNames[b];
      spec.bands[b].lowHz   = flo;
      spec.bands[b].highHz  = fhi;
      spec.bands[b].power   = pw;
      spec.bands[b].rms     = std::sqrt(std::max(pw, 0.0));
      spec.bands[b].powerDb = 10.0 * std::log10(std::max(pw, 1e-18));
    }

    if (nWin > 0) {
      std::vector<SpectralPeak> cands;
      const double fMax = std::min(hfHi, fs * 0.5 - df);
      for (int k = 1; k < nBins - 1; ++k) {
        const double f = spec.freqs[static_cast<size_t>(k)];
        if (f < 15.0 || f > fMax) continue;
        const double pk = spec.psd[static_cast<size_t>(k)];
        if (pk >= spec.psd[static_cast<size_t>(k - 1)] && pk >= spec.psd[static_cast<size_t>(k + 1)]) {
          SpectralPeak spk;
          spk.freqHz  = f;
          spk.psd     = pk;
          spk.powerDb = spec.psdDb[static_cast<size_t>(k)];
          cands.push_back(spk);
        }
      }
      std::sort(cands.begin(), cands.end(), [](const SpectralPeak& a, const SpectralPeak& b) {
        return a.psd > b.psd;
      });
      for (size_t i = 0; i < cands.size() && spec.topPeaks.size() < 8; ++i) {
        bool far = true;
        for (const auto& existing : spec.topPeaks) {
          if (std::fabs(cands[i].freqHz - existing.freqHz) < 14.0) {
            far = false;
            break;
          }
        }
        if (far) spec.topPeaks.push_back(cands[i]);
      }
    }
    return spec;
  }

  static Spectrogram2D ComputeSpectrogram2D(
      const std::string& label,
      const BblLogData& log,
      const std::vector<float>& signal,
      const std::vector<std::vector<int>>& inAirSegs,
      double fs) {
    const int nfft = std::max(256, std::min(1024, NextPow2(static_cast<int>(std::round(0.25 * fs)))));
    constexpr int thrBins = 20;
    const double maxF = std::min(1000.0, fs * 0.5);
    const int maxBin = std::min(nfft / 2, static_cast<int>(std::floor(maxF * nfft / fs)));
    const int fBins = std::max(1, maxBin + 1);
    const double qNan = std::numeric_limits<double>::quiet_NaN();

    Spectrogram2D sg;
    sg.label        = label;
    sg.throttleBins = thrBins;
    sg.freqBins     = fBins;
    sg.maxFreqHz    = maxF;
    sg.freqAxis.resize(static_cast<size_t>(fBins));
    for (int k = 0; k < fBins; ++k) sg.freqAxis[static_cast<size_t>(k)] = static_cast<double>(k) * fs / nfft;
    sg.throttleAxis.resize(thrBins);
    for (int t = 0; t < thrBins; ++t) sg.throttleAxis[static_cast<size_t>(t)] = (t + 0.5) * (100.0 / thrBins);
    sg.gridDb.assign(static_cast<size_t>(thrBins * fBins), qNan);
    sg.motor1PByThr.assign(thrBins, qNan);
    sg.countsByThr.assign(thrBins, 0);

    std::vector<double> acc(static_cast<size_t>(thrBins * fBins), 0.0);
    std::vector<double> hzLists[thrBins];

    double winPow = 0.0;
    const std::vector<double> win = MakePeriodicHann(nfft, winPow);
    std::vector<double> re(static_cast<size_t>(nfft)), im(static_cast<size_t>(nfft));
    const int step = nfft / 2;

    for (const auto& seg : inAirSegs) {
      if (static_cast<int>(seg.size()) < nfft) continue;
      for (int st = 0; st + nfft <= static_cast<int>(seg.size()); st += step) {
        double mean = 0.0, thrSum = 0.0, hzSum = 0.0;
        int hzCnt = 0;
        for (int i = 0; i < nfft; ++i) {
          const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(st + i)]);
          mean += signal[idx];
          thrSum += log.mixerThrottle[idx];
          if (log.hasErpm) {
            const double h = 0.25 * (log.motor1PHz[0][idx] + log.motor1PHz[1][idx] +
                                     log.motor1PHz[2][idx] + log.motor1PHz[3][idx]);
            if (h > 5.0) {
              hzSum += h;
              ++hzCnt;
            }
          }
        }
        mean /= nfft;
        const double thrPct = std::max(0.0, std::min(99.9, thrSum / nfft));
        int tb = static_cast<int>(thrPct / (100.0 / thrBins));
        if (tb >= thrBins) tb = thrBins - 1;

        for (int i = 0; i < nfft; ++i) {
          const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(st + i)]);
          re[static_cast<size_t>(i)] = (static_cast<double>(signal[idx]) - mean) * win[static_cast<size_t>(i)];
          im[static_cast<size_t>(i)] = 0.0;
        }
        Fft(re.data(), im.data(), nfft, false);
        for (int k = 0; k < fBins; ++k) {
          double p = re[static_cast<size_t>(k)] * re[static_cast<size_t>(k)] +
                     im[static_cast<size_t>(k)] * im[static_cast<size_t>(k)];
          if (k > 0 && k < nfft / 2) p *= 2.0;
          acc[static_cast<size_t>(tb * fBins + k)] += p;
        }
        ++sg.countsByThr[static_cast<size_t>(tb)];
        if (hzCnt > 0) hzLists[tb].push_back(hzSum / hzCnt);
      }
    }

    std::vector<double> allDb;
    allDb.reserve(static_cast<size_t>(thrBins * fBins));
    for (int tb = 0; tb < thrBins; ++tb) {
      if (!hzLists[tb].empty()) {
        std::sort(hzLists[tb].begin(), hzLists[tb].end());
        sg.motor1PByThr[static_cast<size_t>(tb)] = Percentile(hzLists[tb], 50);
      }
      const int cnt = sg.countsByThr[static_cast<size_t>(tb)];
      if (cnt > 0) {
        const double scale = 1.0 / (static_cast<double>(cnt) * fs * winPow);
        for (int k = 0; k < fBins; ++k) {
          const double db = 10.0 * std::log10(std::max(acc[static_cast<size_t>(tb * fBins + k)] * scale, 1e-18));
          sg.gridDb[static_cast<size_t>(tb * fBins + k)] = db;
          if (sg.freqAxis[static_cast<size_t>(k)] >= 20.0) allDb.push_back(db);
        }
      }
    }

    if (allDb.size() > 20) {
      std::sort(allDb.begin(), allDb.end());
      sg.dbMin = Percentile(allDb, 5);
      sg.dbMax = std::max(sg.dbMin + 12.0, Percentile(allDb, 99));
    } else {
      sg.dbMin = -45.0;
      sg.dbMax = 12.0;
    }
    return sg;
  }

  static double Pearson(const std::vector<double>& xs, const std::vector<double>& ys) {
    const size_t n = std::min(xs.size(), ys.size());
    if (n < 3) return 0.0;
    double mx = 0.0, my = 0.0;
    for (size_t i = 0; i < n; ++i) {
      mx += xs[i];
      my += ys[i];
    }
    mx /= static_cast<double>(n);
    my /= static_cast<double>(n);
    double num = 0.0, dx2 = 0.0, dy2 = 0.0;
    for (size_t i = 0; i < n; ++i) {
      const double dx = xs[i] - mx;
      const double dy = ys[i] - my;
      num += dx * dy;
      dx2 += dx * dx;
      dy2 += dy * dy;
    }
    const double den = std::sqrt(dx2 * dy2);
    return (den > 1e-18) ? (num / den) : 0.0;
  }

  static VibrationSourceAnalysis ClassifyVibrationSource(
      const BblLogData& log,
      const std::vector<std::vector<int>>& activeSegs,
      double fs,
      double p10_1P,
      double p90_1P,
      const MotorStats* motors,
      bool isZhHant = false) {
    VibrationSourceAnalysis va;
    if (!log.hasGyroUnfilt || activeSegs.empty()) return va;

    const int nfft = std::max(256, std::min(1024, NextPow2(static_cast<int>(std::round(0.25 * fs)))));
    const int nBins = nfft / 2 + 1;
    const double df = fs / nfft;
    double winPow = 0.0;
    const std::vector<double> win = MakePeriodicHann(nfft, winPow);
    std::vector<double> re0(static_cast<size_t>(nfft)), im0(static_cast<size_t>(nfft));
    std::vector<double> re1(static_cast<size_t>(nfft)), im1(static_cast<size_t>(nfft));
    const int step = nfft / 2;

    double sumTotGt70 = 0.0, sum1P = 0.0, sum2P3P = 0.0;
    std::vector<double> trackF1, trackPeak;

    const int ridgeBins = std::max(1, nBins / 2);
    std::vector<int> ridgeWinCount(static_cast<size_t>(ridgeBins), 0);
    std::vector<double> ridgePower(static_cast<size_t>(ridgeBins), 0.0);
    std::vector<std::set<int>> ridgeThrBins(static_cast<size_t>(ridgeBins));
    std::vector<double> ridgeF1Min(static_cast<size_t>(ridgeBins), 1e9);
    std::vector<double> ridgeF1Max(static_cast<size_t>(ridgeBins), 0.0);

    double motorPromSum[4]{};
    int motorPromCnt[4]{};
    int totalWins = 0;
    const int halfLocal = std::max(3, static_cast<int>(std::round(40.0 / df)));
    std::vector<double> psdComb(static_cast<size_t>(nBins));
    std::vector<double> dbComb(static_cast<size_t>(nBins));
    std::vector<double> prom(static_cast<size_t>(nBins));
    std::vector<double> localBuf;
    localBuf.reserve(static_cast<size_t>(halfLocal * 2 + 1));

    for (const auto& seg : activeSegs) {
      if (static_cast<int>(seg.size()) < nfft) continue;
      for (int st = 0; st + nfft <= static_cast<int>(seg.size()); st += step) {
        double m0 = 0.0, m1 = 0.0, thrSum = 0.0;
        double mHzSum[4]{}, mHzSq[4]{};
        for (int i = 0; i < nfft; ++i) {
          const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(st + i)]);
          m0 += log.gyroUnfilt[0][idx];
          m1 += log.gyroUnfilt[1][idx];
          thrSum += log.mixerThrottle[idx];
          if (log.hasErpm) {
            for (int m = 0; m < 4; ++m) {
              const double h = log.motor1PHz[m][idx];
              mHzSum[m] += h;
              mHzSq[m] += h * h;
            }
          }
        }
        m0 /= nfft;
        m1 /= nfft;
        const int tb = std::max(0, std::min(19, static_cast<int>(thrSum / nfft / 5.0)));

        for (int i = 0; i < nfft; ++i) {
          const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(st + i)]);
          const double wv = win[static_cast<size_t>(i)];
          re0[static_cast<size_t>(i)] = (log.gyroUnfilt[0][idx] - m0) * wv; im0[static_cast<size_t>(i)] = 0.0;
          re1[static_cast<size_t>(i)] = (log.gyroUnfilt[1][idx] - m1) * wv; im1[static_cast<size_t>(i)] = 0.0;
        }
        Fft(re0.data(), im0.data(), nfft, false);
        Fft(re1.data(), im1.data(), nfft, false);

        const double scale = 1.0 / (fs * winPow);
        for (int k = 0; k < nBins; ++k) {
          const size_t uk = static_cast<size_t>(k);
          double p = (re0[uk] * re0[uk] + im0[uk] * im0[uk] + re1[uk] * re1[uk] + im1[uk] * im1[uk]) * scale;
          if (k > 0 && k < nfft / 2) p *= 2.0;
          psdComb[uk] = p;
          dbComb[uk] = 10.0 * std::log10(std::max(p, 1e-18));
        }

        for (int k = 0; k < nBins; ++k) {
          localBuf.clear();
          const int k0 = std::max(1, k - halfLocal);
          const int k1 = std::min(nBins - 1, k + halfLocal);
          for (int j = k0; j <= k1; ++j) localBuf.push_back(dbComb[static_cast<size_t>(j)]);
          std::sort(localBuf.begin(), localBuf.end());
          prom[static_cast<size_t>(k)] = dbComb[static_cast<size_t>(k)] - localBuf[localBuf.size() / 2];
        }

        double f1Avg = 0.0;
        double mMean[4]{}, mStd[4]{};
        if (log.hasErpm) {
          for (int m = 0; m < 4; ++m) {
            mMean[m] = mHzSum[m] / nfft;
            mStd[m] = std::sqrt(std::max(0.0, mHzSq[m] / nfft - mMean[m] * mMean[m]));
            f1Avg += mMean[m];
          }
          f1Avg *= 0.25;
        }

        const double fa1 = AliasFreq(f1Avg, fs);
        const double fa2 = AliasFreq(2.0 * f1Avg, fs);
        const double fa3 = AliasFreq(3.0 * f1Avg, fs);
        const double tol1 = std::max(2.0 * df, 0.06 * f1Avg);
        const double tol2 = std::max(2.0 * df, 0.06 * 2.0 * f1Avg);
        const double tol3 = std::max(2.0 * df, 0.06 * 3.0 * f1Avg);

        double bestProm = -1e9, bestFreq = 0.0;
        std::vector<uint8_t> ridgeHit(static_cast<size_t>(ridgeBins), 0);

        for (int k = 1; k < nBins; ++k) {
          const size_t uk = static_cast<size_t>(k);
          const double fk = k * df;
          if (fk < 70.0) continue;
          const double pk = psdComb[uk];
          sumTotGt70 += pk;

          const bool in1 = log.hasErpm && f1Avg > 20.0 && std::fabs(fk - fa1) <= tol1;
          const bool in2 = log.hasErpm && f1Avg > 20.0 && std::fabs(fk - fa2) <= tol2;
          const bool in3 = log.hasErpm && f1Avg > 20.0 && std::fabs(fk - fa3) <= tol3;

          if (in1) sum1P += pk;
          else if (in2 || in3) sum2P3P += pk;

          if (prom[uk] > bestProm) {
            bestProm = prom[uk];
            bestFreq = fk;
          }

          if (!in1 && !in2 && !in3 && prom[uk] >= 6.0) {
            const size_t rb = static_cast<size_t>(std::min(ridgeBins - 1, k / 2));
            ridgePower[rb] += pk;
            if (!ridgeHit[rb]) {
              ridgeHit[rb] = 1;
              ++ridgeWinCount[rb];
              ridgeThrBins[rb].insert(tb);
              if (f1Avg > 0.0) {
                if (f1Avg < ridgeF1Min[rb]) ridgeF1Min[rb] = f1Avg;
                if (f1Avg > ridgeF1Max[rb]) ridgeF1Max[rb] = f1Avg;
              }
            }
          }
        }

        if (log.hasErpm && f1Avg > 20.0 && bestProm >= 4.0) {
          trackF1.push_back(fa1);
          trackPeak.push_back(bestFreq);
        }

        if (log.hasErpm) {
          for (int m = 0; m < 4; ++m) {
            if (mMean[m] < 30.0 || mStd[m] > df) continue;
            const double fam = AliasFreq(mMean[m], fs);
            bool separated = true;
            for (int o = 0; o < 4; ++o) {
              if (o == m) continue;
              if (std::fabs(fam - AliasFreq(mMean[o], fs)) < 2.0 * df) {
                separated = false;
                break;
              }
            }
            if (separated) {
              const int bk = std::max(1, std::min(nBins - 1, static_cast<int>(std::round(fam / df))));
              motorPromSum[m] += prom[static_cast<size_t>(bk)];
              ++motorPromCnt[m];
            }
          }
        }
        ++totalWins;
      }
    }

    if (totalWins < 4 || sumTotGt70 <= 1e-18) return va;
    va.valid      = true;
    va.share1P    = sum1P / sumTotGt70;
    va.share2P3P  = sum2P3P / sumTotGt70;

    if (log.hasErpm && p10_1P > 10.0 && (p90_1P / p10_1P) >= 1.3 && trackF1.size() >= 8) {
      va.hasRTrack = true;
      va.rTrack    = Pearson(trackF1, trackPeak);
    }

    double bestRidgeShare = 0.0, bestRidgeHz = 0.0;
    int ridgeCount = 0;
    for (int rb = 0; rb < ridgeBins; ++rb) {
      const size_t urb = static_cast<size_t>(rb);
      const double winFrac = static_cast<double>(ridgeWinCount[urb]) / totalWins;
      const double pShare  = ridgePower[urb] / sumTotGt70;
      const bool f1SpanOk  = (!log.hasErpm) || (ridgeF1Min[urb] > 10.0 && (ridgeF1Max[urb] / ridgeF1Min[urb]) >= 1.3);
      if (winFrac >= 0.40 && ridgeThrBins[urb].size() >= 4 && f1SpanOk && pShare >= 0.15) {
        ++ridgeCount;
        if (pShare > bestRidgeShare) {
          bestRidgeShare = pShare;
          bestRidgeHz    = (rb * 2 + 0.5) * df;
        }
      }
    }
    va.fixedResonanceCount      = ridgeCount;
    va.fixedResonanceHz         = bestRidgeHz;
    va.fixedResonancePowerShare = bestRidgeShare;

    if (va.share1P >= 0.35 || (va.hasRTrack && va.rTrack >= 0.80)) {
      va.dominantSource = isZhHant
          ? "馬達／槳葉動平衡 (1P 斜帶)"
          : "Motor / Prop Balance (1P Diagonal)";
    } else if (va.share2P3P >= 0.35) {
      va.dominantSource = isZhHant
          ? "葉片通過諧波 (2P/3P 氣動／涵道或槳葉特徵)"
          : "Blade-Pass Harmonics (2P/3P Aero / Duct)";
    } else if (ridgeCount > 0) {
      char buf[96];
      std::snprintf(buf, sizeof(buf),
                    isZhHant ? "固定機架共振 (%.0f Hz 垂直帶)" : "Fixed Frame Resonance (%.0f Hz Vertical)",
                    bestRidgeHz);
      va.dominantSource = buf;
    } else {
      va.dominantSource = isZhHant
          ? "寬頻底噪／飛控減震"
          : "Broadband Noise / FC Mounting";
    }

    double aM[4];
    int validMotors = 0;
    for (int m = 0; m < 4; ++m) {
      if (motorPromCnt[m] >= 20) {
        aM[m] = motorPromSum[m] / motorPromCnt[m];
        ++validMotors;
      } else {
        aM[m] = std::numeric_limits<double>::quiet_NaN();
      }
    }
    if (validMotors >= 3) {
      int maxIdx = -1;
      double maxVal = -1e9;
      for (int m = 0; m < 4; ++m) {
        if (!std::isnan(aM[m]) && aM[m] > maxVal) {
          maxVal = aM[m];
          maxIdx = m;
        }
      }
      std::vector<double> others;
      for (int m = 0; m < 4; ++m) {
        if (m != maxIdx && !std::isnan(aM[m])) others.push_back(aM[m]);
      }
      std::sort(others.begin(), others.end());
      const double medOthers = Percentile(others, 50);
      if (maxIdx >= 0 && (maxVal - medOthers) >= 6.0) {
        va.suspectMotorIdx     = maxIdx;
        va.suspectMotorDeltaDb = maxVal - medOthers;
        char buf[180];
        std::snprintf(buf, sizeof(buf),
                      isZhHant
                          ? "單顆馬達定位嫌疑：%s 在其獨立 1P 轉頻顯著度高出其餘馬達 +%.1f dB"
                          : "Suspect Motor Isolated: %s 1P prominence is +%.1f dB above others",
                      motors[maxIdx].positionLabel.c_str(), va.suspectMotorDeltaDb);
        va.suspectMotorNote = buf;
      }
    }
    for (int m = 0; m < 4; ++m) {
      if (motors[m].kvRatio > 0.0 && std::fabs(motors[m].kvRatio - 1.0) >= 0.05) {
        char kvMsg[200];
        std::snprintf(kvMsg, sizeof(kvMsg),
                      isZhHant
                          ? "%s 實測轉速/指令比偏離 %+.1f%% (%s)"
                          : "%s RPM/Cmd ratio deviates by %+.1f%% (%s)",
                      motors[m].positionLabel.c_str(),
                      (motors[m].kvRatio - 1.0) * 100.0,
                      isZhHant
                          ? (motors[m].kvRatio > 1.0 ? "同指令轉更快→疑缺角/失推力槳" : "同指令轉更慢→疑軸承阻力/掃膛")
                          : (motors[m].kvRatio > 1.0 ? "Spins faster for cmd -> check chipped/bent prop" : "Spins slower for cmd -> check bearing drag/rubbing"));
        if (va.suspectMotorNote.empty()) va.suspectMotorNote = kvMsg;
        else va.suspectMotorNote += std::string(isZhHant ? "；" : "; ") + kvMsg;
      }
    }

    return va;
  }

  struct DecimatedSeg {
    std::vector<float> sp;
    std::vector<float> gy;
    std::vector<float> pi;
    std::vector<float> ff;
  };

  struct StepWindowRef {
    size_t segIdx  = 0;
    int    start   = 0;
    double rmsSlew = 0.0;
  };

  static void FftWindowHalf(
      const float* src,
      int st,
      const std::vector<double>& win,
      int nfft,
      double* bufR,
      double* bufI,
      double* outR,
      double* outI) {
    double mean = 0.0;
    for (int i = 0; i < nfft; ++i) mean += src[st + i];
    mean /= nfft;
    for (int i = 0; i < nfft; ++i) {
      bufR[i] = (static_cast<double>(src[st + i]) - mean) * win[static_cast<size_t>(i)];
      bufI[i] = 0.0;
    }
    Fft(bufR, bufI, nfft, false);
    const int nh = nfft / 2 + 1;
    std::memcpy(outR, bufR, sizeof(double) * static_cast<size_t>(nh));
    std::memcpy(outI, bufI, sizeof(double) * static_cast<size_t>(nh));
  }

  static void SolveTransferFunctions(
      const std::vector<std::vector<double>>& wXr,
      const std::vector<std::vector<double>>& wXi,
      const std::vector<std::vector<double>>& wYr,
      const std::vector<std::vector<double>>& wYi,
      const std::vector<std::vector<double>>& wPr,
      const std::vector<std::vector<double>>& wPi,
      const std::vector<std::vector<double>>& wFr,
      const std::vector<std::vector<double>>& wFi,
      const std::vector<uint8_t>& keep,
      int nh,
      double df,
      bool hasAxisF,
      std::vector<double>& tR,
      std::vector<double>& tI,
      std::vector<double>& zR,
      std::vector<double>& zI,
      std::vector<double>& coh,
      bool& ffOk) {
    const size_t unh = static_cast<size_t>(nh);
    std::vector<double> sxx(unh, 0.0), syy(unh, 0.0);
    std::vector<double> syxR(unh, 0.0), syxI(unh, 0.0);
    std::vector<double> spxR(unh, 0.0), spxI(unh, 0.0);
    std::vector<double> sfxR(unh, 0.0), sfxI(unh, 0.0);

    int n = 0;
    for (size_t w = 0; w < keep.size(); ++w) {
      if (!keep[w]) continue;
      ++n;
      for (size_t k = 0; k < unh; ++k) {
        const double xr = wXr[w][k], xi = wXi[w][k];
        const double yr = wYr[w][k], yi = wYi[w][k];
        const double pr = wPr[w][k], pi = wPi[w][k];
        sxx[k] += xr * xr + xi * xi;
        syy[k] += yr * yr + yi * yi;
        syxR[k] += yr * xr + yi * xi;
        syxI[k] += yi * xr - yr * xi;
        spxR[k] += pr * xr + pi * xi;
        spxI[k] += pi * xr - pr * xi;
        if (hasAxisF) {
          const double fr = wFr[w][k], fi = wFi[w][k];
          sfxR[k] += fr * xr + fi * xi;
          sfxI[k] += fi * xr - fr * xi;
        }
      }
    }

    tR.assign(unh, 0.0);
    tI.assign(unh, 0.0);
    zR.assign(unh, 0.0);
    zI.assign(unh, 0.0);
    coh.assign(unh, 0.0);
    ffOk = hasAxisF;
    if (n == 0) return;

    for (size_t k = 1; k < unh; ++k) {
      double c2 = (syxR[k] * syxR[k] + syxI[k] * syxI[k]) / std::max(1e-30, sxx[k] * syy[k]);
      if (c2 > 1.0) c2 = 1.0;
      coh[k] = c2;
      const double den = sxx[k] + syy[k] * (1.0 - c2) / n;
      if (den < 1e-30) continue;
      tR[k] = syxR[k] / den;
      tI[k] = syxI[k] / den;

      if (!hasAxisF) {
        zR[k] = tR[k];
        zI[k] = tI[k];
        continue;
      }

      const double aR = 1.0 - tR[k], aI = -tI[k];
      const double dR = spxR[k] + aR * sfxR[k] - aI * sfxI[k];
      const double dI = spxI[k] + aR * sfxI[k] + aI * sfxR[k];
      const double dMag2 = dR * dR + dI * dI;
      const double pMag2 = spxR[k] * spxR[k] + spxI[k] * spxI[k];
      if (dMag2 < 1e-30 || dMag2 < 0.0025 * pMag2) {
        zR[k] = tR[k];
        zI[k] = tI[k];
        if (static_cast<double>(k) * df <= 60.0) ffOk = false;
        continue;
      }
      const double qR = (spxR[k] * dR + spxI[k] * dI) / dMag2;
      const double qI = (spxI[k] * dR - spxR[k] * dI) / dMag2;
      zR[k] = tR[k] * qR - tI[k] * qI;
      zI[k] = tR[k] * qI + tI[k] * qR;
    }
    tR[0] = tR[1]; tI[0] = 0.0;
    zR[0] = zR[1]; zI[0] = 0.0;
  }

  static std::vector<double> ToStepGrid(
      const std::vector<double>& tR,
      const std::vector<double>& tI,
      double f2,
      double fs,
      int nfft,
      double& nonCausal) {
    const int nh = nfft / 2 + 1;
    const double df = fs / nfft;
    const double f1 = 0.6 * f2;
    std::vector<double> hR(static_cast<size_t>(nfft), 0.0);
    std::vector<double> hI(static_cast<size_t>(nfft), 0.0);

    for (int k = 0; k < nh; ++k) {
      const double f = k * df;
      double tp = 1.0;
      if (f >= f2) tp = 0.0;
      else if (f > f1) tp = 0.5 * (1.0 + std::cos(kPi * (f - f1) / (f2 - f1)));
      hR[static_cast<size_t>(k)] = tR[static_cast<size_t>(k)] * tp;
      hI[static_cast<size_t>(k)] = tI[static_cast<size_t>(k)] * tp;
      if (k > 0 && k < nfft / 2) {
        hR[static_cast<size_t>(nfft - k)] = hR[static_cast<size_t>(k)];
        hI[static_cast<size_t>(nfft - k)] = -hI[static_cast<size_t>(k)];
      }
    }
    Fft(hR.data(), hI.data(), nfft, true);

    const int nPre  = std::min(nfft / 4, static_cast<int>(std::round(0.030 * fs)));
    const int nPost = std::min(nfft / 2 - 1, static_cast<int>(std::round(0.400 * fs)));
    double ePre = 0.0, eAll = 0.0;
    for (int i = 1; i <= nPre; ++i) {
      const double v = hR[static_cast<size_t>(nfft - i)];
      ePre += v * v;
      eAll += v * v;
    }
    for (int i = 0; i <= nPost; ++i) {
      const double v = hR[static_cast<size_t>(i)];
      eAll += v * v;
    }
    nonCausal = (eAll > 0.0) ? (ePre / eAll) : 1.0;

    std::vector<double> cum(static_cast<size_t>(nPre + nPost + 1));
    double acc = 0.0;
    for (size_t j = 0; j < cum.size(); ++j) {
      const int lag = static_cast<int>(j) - nPre;
      acc += (lag < 0) ? hR[static_cast<size_t>(nfft + lag)] : hR[static_cast<size_t>(lag)];
      cum[j] = acc;
    }

    constexpr int nGrid = 216;
    std::vector<double> step(nGrid);
    for (int g = 0; g < nGrid; ++g) {
      double pos = (-30.0 + 2.0 * g) / 1000.0 * fs + nPre;
      if (pos < 0.0) pos = 0.0;
      if (pos > static_cast<double>(cum.size() - 1)) pos = static_cast<double>(cum.size() - 1);
      const size_t i0 = static_cast<size_t>(std::floor(pos));
      const size_t i1 = std::min(cum.size() - 1, i0 + 1);
      const double frac = pos - static_cast<double>(i0);
      step[static_cast<size_t>(g)] = cum[i0] * (1.0 - frac) + cum[i1] * frac;
    }
    return step;
  }

  static void ExtractStepMetrics(
      const std::vector<double>& timeMs,
      const std::vector<double>& y,
      double& latMs,
      double& peakVal,
      double& peakT,
      double& osPct,
      double& steadyGain,
      double& settlingMs) {
    const int n = static_cast<int>(y.size());
    const int g220 = std::min(n - 1, (220 + 30) / 2);
    const int g360 = std::min(n - 1, (360 + 30) / 2);
    double sgSum = 0.0;
    int sgCnt = 0;
    for (int g = g220; g <= g360; ++g) {
      sgSum += y[static_cast<size_t>(g)];
      ++sgCnt;
    }
    steadyGain = (sgCnt > 0) ? (sgSum / sgCnt) : 1.0;

    peakVal = -1e9;
    peakT = 0.0;
    for (int g = 0; g <= g220; ++g) {
      if (y[static_cast<size_t>(g)] > peakVal) {
        peakVal = y[static_cast<size_t>(g)];
        peakT   = timeMs[static_cast<size_t>(g)];
      }
    }

    const double refLevel = (steadyGain > 0.4) ? steadyGain : 1.0;
    const double halfTarget = 0.5 * std::max(0.5, std::min(1.3, refLevel));
    latMs = 0.0;
    for (int g = 1; g < n; ++g) {
      const double yg = y[static_cast<size_t>(g)];
      const double yp = y[static_cast<size_t>(g - 1)];
      if (yg >= halfTarget && yp < halfTarget) {
        const double frac = (halfTarget - yp) / std::max(1e-9, yg - yp);
        latMs = timeMs[static_cast<size_t>(g - 1)] + frac * 2.0;
        break;
      }
    }

    osPct = std::max(0.0, (peakVal - refLevel) / refLevel * 100.0);
    const double tol = 0.05 * refLevel;
    settlingMs = 0.0;
    for (int g = n - 1; g >= 0; --g) {
      if (std::fabs(y[static_cast<size_t>(g)] - refLevel) > tol) {
        settlingMs = std::min(400.0, std::max(0.0, timeMs[static_cast<size_t>(g)] + 2.0));
        break;
      }
    }
  }

  static StepResponseCurve ComputeStepResponseV2(
      const std::string& label,
      const BblLogData& log,
      int axis,
      const std::vector<std::vector<int>>& inAirSegs,
      double fs,
      double minThrPct,
      double maxThrPct,
      bool requireStrictThrottle) {
    constexpr int nfft = 1024;
    StepResponseCurve sr;
    sr.label = label;
    sr.grade = StepQualityGrade::Invalid;

    const int decM = std::max(1, static_cast<int>(std::floor(fs / 625.0)));
    const double fsDec = fs / decM;
    // 75% overlap ensures sharp stick snaps land near the center of a Hann window
    const int step = nfft / 4;

    std::vector<DecimatedSeg> decSegs;
    std::vector<StepWindowRef> windows;
    const float mLoLim = static_cast<float>(log.motorOutMin) + 0.02f * static_cast<float>(log.motorOutMax - log.motorOutMin);
    const float mHiLim = static_cast<float>(log.motorOutMax) - 0.03f * static_cast<float>(log.motorOutMax - log.motorOutMin);

    for (const auto& seg : inAirSegs) {
      const int nDec = static_cast<int>(seg.size()) / decM;
      if (nDec < nfft) continue;

      DecimatedSeg ds;
      ds.sp.resize(static_cast<size_t>(nDec));
      ds.gy.resize(static_cast<size_t>(nDec));
      ds.pi.resize(static_cast<size_t>(nDec));
      ds.ff.resize(static_cast<size_t>(nDec));
      std::vector<float> thrD(static_cast<size_t>(nDec));
      std::vector<uint8_t> badD(static_cast<size_t>(nDec), 0);

      for (int i = 0; i < nDec; ++i) {
        double sSp = 0.0, sGy = 0.0, sPi = 0.0, sFf = 0.0, sTh = 0.0;
        bool bad = false;
        const int b = i * decM;
        for (int j = 0; j < decM; ++j) {
          const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(b + j)]);
          sSp += log.setpoint[axis][idx];
          sGy += log.gyroAdc[axis][idx];
          sPi += log.axisP[axis][idx] + log.axisI[axis][idx];
          sFf += log.hasAxisF ? log.axisF[axis][idx] : 0.0;
          sTh += log.mixerThrottle[idx];
          if (log.hasFlightModes && (log.flightModeFlags[idx] & 0x06u) != 0u) bad = true;
          for (int m = 0; m < 4; ++m) {
            const float mv = log.motor[m][idx];
            if (mv >= mHiLim || mv <= mLoLim) {
              bad = true;
              break;
            }
          }
        }
        const double invM = 1.0 / decM;
        const size_t ui = static_cast<size_t>(i);
        ds.sp[ui] = static_cast<float>(sSp * invM);
        ds.gy[ui] = static_cast<float>(sGy * invM);
        ds.pi[ui] = static_cast<float>(sPi * invM);
        ds.ff[ui] = static_cast<float>(sFf * invM);
        thrD[ui]  = static_cast<float>(sTh * invM);
        badD[ui]  = bad ? 1u : 0u;
      }

      const size_t dsIdx = decSegs.size();
      bool usedThisSeg = false;
      std::vector<double> thWin;
      if (requireStrictThrottle) thWin.reserve(nfft);

      for (int st = 0; st + nfft <= nDec; st += step) {
        int badCnt = 0;
        double meanX = 0.0, thrMean = 0.0;
        if (requireStrictThrottle) thWin.clear();
        for (int i = 0; i < nfft; ++i) {
          const size_t ui = static_cast<size_t>(st + i);
          if (badD[ui]) ++badCnt;
          meanX += ds.sp[ui];
          thrMean += thrD[ui];
          if (requireStrictThrottle) thWin.push_back(thrD[ui]);
        }
        if (badCnt >= static_cast<int>(0.03 * nfft)) continue;

        if (requireStrictThrottle) {
          std::sort(thWin.begin(), thWin.end());
          if (Percentile(thWin, 10) < minThrPct || Percentile(thWin, 90) > maxThrPct) continue;
        } else {
          thrMean /= nfft;
          if (thrMean < minThrPct || thrMean > maxThrPct) continue;
        }

        meanX /= nfft;
        double maxAbsX = 0.0, sqX = 0.0, sqSlew = 0.0;
        for (int i = 0; i < nfft; ++i) {
          const size_t ui = static_cast<size_t>(st + i);
          const double dx = ds.sp[ui] - meanX;
          if (std::fabs(dx) > maxAbsX) maxAbsX = std::fabs(dx);
          sqX += dx * dx;
          if (i > 0) {
            const double sl = (static_cast<double>(ds.sp[ui]) - static_cast<double>(ds.sp[ui - 1])) * fsDec;
            sqSlew += sl * sl;
          }
        }
        if (maxAbsX < 35.0 || std::sqrt(sqX / nfft) < 12.0) continue;

        windows.push_back(StepWindowRef{dsIdx, st, std::sqrt(sqSlew / nfft)});
        usedThisSeg = true;
      }
      if (usedThisSeg) {
        decSegs.push_back(std::move(ds));
      } else {
        decSegs.emplace_back();
      }
    }

    // High-excitation window selection: avoid letting 100+ gentle cruise windows (zero >10Hz stick energy)
    // dilute high-frequency coherence of sharp freestyle maneuvers.
    if (windows.size() > 12) {
      std::vector<StepWindowRef> hiSlew;
      hiSlew.reserve(windows.size());
      for (const auto& w : windows) {
        if (w.rmsSlew >= 350.0) hiSlew.push_back(w);
      }
      if (hiSlew.size() >= 8) {
        windows = std::move(hiSlew);
      } else {
        std::sort(windows.begin(), windows.end(), [](const StepWindowRef& a, const StepWindowRef& b) {
          return a.rmsSlew > b.rmsSlew;
        });
        const size_t keepCount = std::min(windows.size(), std::max<size_t>(12, windows.size() / 4));
        windows.resize(keepCount);
      }
    }

    sr.windowCount = static_cast<int>(windows.size());
    if (windows.size() < 4) return sr;

    const int nh = nfft / 2 + 1;
    double wp = 0.0;
    const std::vector<double> win = MakePeriodicHann(nfft, wp);
    const double df = fsDec / nfft;

    const size_t nw = windows.size();
    const size_t unh = static_cast<size_t>(nh);
    std::vector<std::vector<double>> wXr(nw, std::vector<double>(unh)), wXi(nw, std::vector<double>(unh));
    std::vector<std::vector<double>> wYr(nw, std::vector<double>(unh)), wYi(nw, std::vector<double>(unh));
    std::vector<std::vector<double>> wPr(nw, std::vector<double>(unh)), wPi(nw, std::vector<double>(unh));
    std::vector<std::vector<double>> wFr(nw, std::vector<double>(unh)), wFi(nw, std::vector<double>(unh));

    std::vector<double> bufR(nfft), bufI(nfft);
    for (size_t w = 0; w < nw; ++w) {
      const auto& wd = decSegs[windows[w].segIdx];
      const int st = windows[w].start;
      FftWindowHalf(wd.sp.data(), st, win, nfft, bufR.data(), bufI.data(), wXr[w].data(), wXi[w].data());
      FftWindowHalf(wd.gy.data(), st, win, nfft, bufR.data(), bufI.data(), wYr[w].data(), wYi[w].data());
      FftWindowHalf(wd.pi.data(), st, win, nfft, bufR.data(), bufI.data(), wPr[w].data(), wPi[w].data());
      if (log.hasAxisF) {
        FftWindowHalf(wd.ff.data(), st, win, nfft, bufR.data(), bufI.data(), wFr[w].data(), wFi[w].data());
      }
    }

    std::vector<uint8_t> keep(nw, 1);
    std::vector<double> tR, tI, zR, zI, coh;
    bool ffOk = false;
    SolveTransferFunctions(wXr, wXi, wYr, wYi, wPr, wPi, wFr, wFi, keep, nh, df, log.hasAxisF,
                           tR, tI, zR, zI, coh, ffOk);

    const int kLo = std::max(1, static_cast<int>(std::ceil(2.0 / df)));
    const int kHi = std::min(nh - 1, static_cast<int>(std::floor(60.0 / df)));
    if (nw >= 8 && kHi > kLo) {
      std::vector<double> resid(nw);
      std::vector<double> sortedR(nw);
      for (size_t w = 0; w < nw; ++w) {
        double num = 0.0, den = 0.0;
        for (int k = kLo; k <= kHi; ++k) {
          const size_t uk = static_cast<size_t>(k);
          const double predR = tR[uk] * wXr[w][uk] - tI[uk] * wXi[w][uk];
          const double predI = tR[uk] * wXi[w][uk] + tI[uk] * wXr[w][uk];
          const double eR = wYr[w][uk] - predR, eI = wYi[w][uk] - predI;
          num += eR * eR + eI * eI;
          den += wYr[w][uk] * wYr[w][uk] + wYi[w][uk] * wYi[w][uk];
        }
        resid[w] = (den > 1e-18) ? (num / den) : 1.0;
        sortedR[w] = resid[w];
      }
      std::sort(sortedR.begin(), sortedR.end());
      const double medR = Percentile(sortedR, 50);
      std::vector<double> absDev(nw);
      for (size_t w = 0; w < nw; ++w) absDev[w] = std::fabs(resid[w] - medR);
      std::sort(absDev.begin(), absDev.end());
      const double mad = Percentile(absDev, 50);
      const double thresh = medR + 3.0 * 1.4826 * mad;

      std::vector<size_t> badIdx;
      for (size_t w = 0; w < nw; ++w) {
        if (resid[w] > thresh) badIdx.push_back(w);
      }
      std::sort(badIdx.begin(), badIdx.end(), [&](size_t a, size_t b) {
        return resid[a] > resid[b];
      });
      const size_t maxDrop = std::min(badIdx.size(), nw / 4);
      if (nw - maxDrop >= 4 && maxDrop > 0) {
        for (size_t i = 0; i < maxDrop; ++i) keep[badIdx[i]] = 0;
        sr.trimmedWindows = static_cast<int>(maxDrop);
        sr.windowCount    = static_cast<int>(nw - maxDrop);
        SolveTransferFunctions(wXr, wXi, wYr, wYi, wPr, wPi, wFr, wFi, keep, nh, df, log.hasAxisF,
                               tR, tI, zR, zI, coh, ffOk);
      }
    }

    double fTrust = 0.0;
    for (int k = std::max(2, static_cast<int>(std::ceil(2.0 / df))); k < nh - 1; ++k) {
      const size_t uk = static_cast<size_t>(k);
      if ((coh[uk - 1] + coh[uk] + coh[uk + 1]) / 3.0 < 0.5) break;
      fTrust = k * df;
    }
    double cSum = 0.0;
    int cCnt = 0;
    for (int k = 1; k < nh; ++k) {
      const double f = k * df;
      if (f >= 2.0 && f <= 40.0) {
        cSum += coh[static_cast<size_t>(k)];
        ++cCnt;
      }
    }
    const double meanCoh = (cCnt > 0) ? (cSum / cCnt) : 0.0;
    const double f2 = std::min(140.0, std::max(30.0, 1.5 * fTrust));
    double ncT = 0.0, ncZ = 0.0;
    sr.response     = ToStepGrid(tR, tI, f2, fsDec, nfft, ncT);
    sr.responseNoFf = ToStepGrid(zR, zI, f2, fsDec, nfft, ncZ);
    sr.timeMs.resize(sr.response.size());
    for (size_t g = 0; g < sr.timeMs.size(); ++g) {
      sr.timeMs[g] = -30.0 + 2.0 * static_cast<double>(g);
    }

    sr.fTrustHz    = fTrust;
    sr.meanCoh     = meanCoh;
    sr.nonCausal   = ncZ;
    sr.ffSeparated = ffOk && log.hasAxisF;

    ExtractStepMetrics(sr.timeMs, sr.response, sr.latencyMs, sr.peakValue, sr.peakTimeMs,
                       sr.overshootPct, sr.steadyGain, sr.settlingMs);
    ExtractStepMetrics(sr.timeMs, sr.responseNoFf, sr.latencyNoFfMs, sr.peakNoFfValue, sr.peakNoFfTimeMs,
                       sr.overshootNoFfPct, sr.steadyGainNoFf, sr.settlingNoFfMs);

    const bool physOk = (sr.steadyGain > 0.25 && sr.steadyGain < 2.2 && sr.peakValue > 0.3 && sr.peakValue < 3.0);
    sr.valid = physOk;
    // Quality grading calibrated against synthetic ground-truth overshoot accuracy and real logs:
    // Below fTrust ~22Hz / meanCoh ~0.50, low-coherence noise integrated up to f2>=30Hz produces
    // severe false overshoot (+10% to +30%) and MUST stay Grade C (reference curve only).
    // With high-excitation window selection above, true freestyle maneuvers cleanly reach Grade B/A.
    if (!physOk || sr.windowCount < 4) sr.grade = StepQualityGrade::Invalid;
    else if (sr.windowCount >= 16 && fTrust >= 45.0 && meanCoh >= 0.75 && ncZ <= 0.05) sr.grade = StepQualityGrade::A;
    else if (sr.windowCount >= 8 && fTrust >= 22.0 && meanCoh >= 0.50 && ncZ <= 0.12) sr.grade = StepQualityGrade::B;
    else sr.grade = StepQualityGrade::C;

    return sr;
  }

  static std::vector<double> BiquadBandpass(const std::vector<double>& xs, double fs, double f0, double q) {
    const double w0 = 2.0 * kPi * f0 / fs;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double a0 = 1.0 + alpha;
    const double b0 = alpha / a0;
    const double b2 = -alpha / a0;
    const double a1 = (-2.0 * std::cos(w0)) / a0;
    const double a2 = (1.0 - alpha) / a0;
    double z1 = 0.0, z2 = 0.0;
    std::vector<double> outArr(xs.size());
    for (size_t i = 0; i < xs.size(); ++i) {
      const double x = xs[i];
      const double y = b0 * x + z1;
      z1 = -a1 * y + z2;
      z2 = b2 * x - a2 * y;
      outArr[i] = y;
    }
    return outArr;
  }

  static std::vector<double> Pt1Lowpass(const std::vector<double>& xs, double fs, double fc) {
    const double rc = 1.0 / (2.0 * kPi * fc);
    const double dt = 1.0 / fs;
    const double alpha = dt / (rc + dt);
    std::vector<double> outArr(xs.size());
    double y = xs.empty() ? 0.0 : xs[0];
    for (size_t i = 0; i < xs.size(); ++i) {
      y += alpha * (xs[i] - y);
      outArr[i] = y;
    }
    return outArr;
  }

  static FfRcHealth ComputeFfRcHealth(
      const BblLogData& log,
      const std::vector<int>& inAirIdx,
      const std::vector<std::vector<int>>& activeSegs,
      double fs,
      CraftClass cls) {
    FfRcHealth h;
    h.activeSmoothCutoffs = log.getHeader("rc_smoothing_active_cutoffs_ff_sp_thr", "");

    std::map<int, int> hist;
    std::vector<double> intervals;
    int lastChangeK = -1;
    for (size_t k = 1; k < inAirIdx.size(); ++k) {
      const int i1 = inAirIdx[k], i0 = inAirIdx[k - 1];
      if (i1 != i0 + 1) {
        lastChangeK = -1;
        continue;
      }
      const size_t u1 = static_cast<size_t>(i1), u0 = static_cast<size_t>(i0);
      const bool stickMoving = std::fabs(log.setpoint[0][u1]) > 20.0f || std::fabs(log.setpoint[1][u1]) > 20.0f;
      if (!stickMoving) {
        lastChangeK = -1;
        continue;
      }
      const bool changed = (log.rcStick[0][u1] != log.rcStick[0][u0]) ||
                           (log.rcStick[1][u1] != log.rcStick[1][u0]) ||
                           (log.rcStick[2][u1] != log.rcStick[2][u0]);
      if (changed) {
        if (lastChangeK >= 0) {
          const int gap = static_cast<int>(k) - lastChangeK;
          if (gap >= 1 && gap <= static_cast<int>(0.05 * fs)) {
            ++hist[gap];
            intervals.push_back(gap);
          }
        }
        lastChangeK = static_cast<int>(k);
      }
    }
    if (intervals.size() >= 10) {
      int bestGap = 1, bestCnt = 0;
      for (const auto& kv : hist) {
        if (kv.second > bestCnt) {
          bestCnt = kv.second;
          bestGap = kv.first;
        }
      }
      if (bestGap <= 1) {
        h.rcUnresolvable = true;
        h.estimatedRcHz  = fs;
      } else {
        h.estimatedRcHz = fs / bestGap;
      }
      std::sort(intervals.begin(), intervals.end());
      const double med = Percentile(intervals, 50);
      const double iqr = Percentile(intervals, 75) - Percentile(intervals, 25);
      h.rcJitterIqrRatio = (med > 0.0) ? (iqr / med) : 0.0;
    }

    if (log.hasAxisF) {
      const double fc = (cls == CraftClass::Large) ? 60.0 : ((cls == CraftClass::Mid) ? 80.0 : 100.0);
      const int nfft = std::max(256, std::min(1024, NextPow2(static_cast<int>(std::round(0.25 * fs)))));
      const int nh = nfft / 2 + 1;
      const double df = fs / nfft;
      double wp = 0.0;
      const std::vector<double> win = MakePeriodicHann(nfft, wp);
      std::vector<double> re(static_cast<size_t>(nfft)), im(static_cast<size_t>(nfft));

      for (int a = 0; a < 2; ++a) {
        double pAll = 0.0, pHi = 0.0;
        for (const auto& seg : activeSegs) {
          if (static_cast<int>(seg.size()) < nfft) continue;
          for (int st = 0; st + nfft <= static_cast<int>(seg.size()); st += nfft / 2) {
            double spSq = 0.0, mf = 0.0;
            for (int i = 0; i < nfft; ++i) {
              const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(st + i)]);
              spSq += log.setpoint[a][idx] * log.setpoint[a][idx];
              mf += log.axisF[a][idx];
            }
            if (std::sqrt(spSq / nfft) < 25.0) continue;
            mf /= nfft;
            for (int i = 0; i < nfft; ++i) {
              const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(st + i)]);
              re[static_cast<size_t>(i)] = (log.axisF[a][idx] - mf) * win[static_cast<size_t>(i)];
              im[static_cast<size_t>(i)] = 0.0;
            }
            Fft(re.data(), im.data(), nfft, false);
            for (int k = 1; k < nh; ++k) {
              const double p = re[static_cast<size_t>(k)] * re[static_cast<size_t>(k)] +
                               im[static_cast<size_t>(k)] * im[static_cast<size_t>(k)];
              pAll += p;
              if (k * df > fc) pHi += p;
            }
          }
        }
        h.ffHfRatio[a] = (pAll > 1e-12) ? std::sqrt(pHi / pAll) : 0.0;
      }
    }
    return h;
  }

  static AntiGravityItermStats ComputeAntiGravityIterm(
      const BblLogData& log,
      const std::vector<std::vector<int>>& inAirSegs,
      double fs) {
    AntiGravityItermStats ag;
    const int w100 = std::max(4,  static_cast<int>(std::round(0.100 * fs)));
    const int w200 = std::max(8,  static_cast<int>(std::round(0.200 * fs)));
    const int w250 = std::max(10, static_cast<int>(std::round(0.250 * fs)));

    std::vector<double> peakAngles;
    int oscEvents = 0;
    const double dt = 1.0 / fs;

    for (const auto& seg : inAirSegs) {
      const int n = static_cast<int>(seg.size());
      if (n < w200 + w250 + 20) continue;

      for (int k = w200; k < n - w250; ++k) {
        const double dThr = std::fabs(
            log.mixerThrottle[static_cast<size_t>(seg[static_cast<size_t>(k + w100)])] -
            log.mixerThrottle[static_cast<size_t>(seg[static_cast<size_t>(k)])]);
        if (dThr < 25.0) continue;

        bool quiet = true;
        for (int m = k - w200; m <= k + w200 && m < n; ++m) {
          if (std::fabs(log.setpoint[1][static_cast<size_t>(seg[static_cast<size_t>(m)])]) >= 30.0f) {
            quiet = false;
            break;
          }
        }
        if (!quiet) continue;

        double theta = 0.0, maxPos = 0.0, maxNeg = 0.0, prevErr = 0.0;
        int zeroCross = 0;
        for (int m = 0; m < w250; ++m) {
          const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(k + m)]);
          const double err = static_cast<double>(log.gyroAdc[1][idx] - log.setpoint[1][idx]);
          theta += err * dt;
          if (theta > maxPos) maxPos = theta;
          if (-theta > maxNeg) maxNeg = -theta;
          if (m > 0 && ((prevErr <= 0.0 && err > 0.0) || (prevErr >= 0.0 && err < 0.0))) ++zeroCross;
          prevErr = err;
        }
        peakAngles.push_back(std::max(maxPos, maxNeg));
        if (maxPos > 0.6 && maxNeg > 0.6 && zeroCross >= 3) ++oscEvents;
        k += w250;
      }
    }

    ag.throttleEventCount = static_cast<int>(peakAngles.size());
    if (!peakAngles.empty()) {
      std::sort(peakAngles.begin(), peakAngles.end());
      ag.pitchPeakMedDeg  = Percentile(peakAngles, 50);
      ag.pitchOscillating = (static_cast<size_t>(oscEvents * 2) >= peakAngles.size());
    }

    const int wDrop  = std::max(8, static_cast<int>(0.080 * fs));
    const int w100b  = std::max(4, static_cast<int>(0.100 * fs));
    const int w400b  = std::max(w100b + 10, static_cast<int>(0.400 * fs));
    std::vector<double> deltaIRatios;

    for (const auto& seg : inAirSegs) {
      const int n = static_cast<int>(seg.size());
      if (n < wDrop + w400b + 10) continue;
      for (int a = 0; a < 2; ++a) {
        std::vector<double> gyRaw(static_cast<size_t>(n));
        for (int k = 0; k < n; ++k) {
          gyRaw[static_cast<size_t>(k)] = log.gyroAdc[a][static_cast<size_t>(seg[static_cast<size_t>(k)])];
        }
        const std::vector<double> gyLp = Pt1Lowpass(gyRaw, fs, 15.0);

        for (int k = wDrop; k < n - w400b; ++k) {
          const size_t ik = static_cast<size_t>(seg[static_cast<size_t>(k)]);
          const size_t ikPrev = static_cast<size_t>(seg[static_cast<size_t>(k - 1)]);
          if (std::fabs(log.setpoint[a][ik]) < 25.0f && std::fabs(log.setpoint[a][ikPrev]) >= 25.0f) {
            bool staysQ = true;
            for (int m = k; m < k + w100b; ++m) {
              if (std::fabs(log.setpoint[a][static_cast<size_t>(seg[static_cast<size_t>(m)])]) >= 35.0f) {
                staysQ = false;
                break;
              }
            }
            if (!staysQ) continue;

            double pkSp = 0.0, pkP = 0.0;
            for (int m = k - wDrop; m < k; ++m) {
              const size_t im = static_cast<size_t>(seg[static_cast<size_t>(m)]);
              const double spv = log.setpoint[a][im];
              if (std::fabs(spv) > std::fabs(pkSp)) pkSp = spv;
              const double pv = std::fabs(log.axisP[a][im]);
              if (pv > pkP) pkP = pv;
            }
            if (std::fabs(pkSp) < 150.0 || pkP < 20.0) continue;

            const double sgn = (pkSp > 0.0) ? 1.0 : -1.0;
            double bestSlow = 0.0, bestFast = 0.0;
            for (int m = k + 2; m < k + w400b; ++m) {
              const double b = -sgn * gyLp[static_cast<size_t>(m)];
              if (m < k + w100b) {
                if (b > bestFast) bestFast = b;
              } else {
                if (b > bestSlow) bestSlow = b;
              }
            }
            const double deltaI = std::fabs(
                log.axisI[a][ik] -
                log.axisI[a][static_cast<size_t>(seg[static_cast<size_t>(k - wDrop)])]);
            const double ratio = deltaI / pkP;
            if (bestSlow > 12.0 && bestSlow > bestFast && ratio >= 0.30) {
              ++ag.slowBounceCount;
              deltaIRatios.push_back(ratio);
            }
            k += w400b;
          }
        }
      }
    }
    if (!deltaIRatios.empty()) {
      std::sort(deltaIRatios.begin(), deltaIRatios.end());
      ag.slowBounceMedDeltaIRatio = Percentile(deltaIRatios, 50);
    }
    return ag;
  }

  static FilterDelayStats ComputeFilterDelay(const BblLogData& log, const DspResult& dsp, CraftClass cls) {
    FilterDelayStats fd;
    const double fEval = (cls == CraftClass::Large) ? 40.0 : ((cls == CraftClass::Mid) ? 55.0 : 70.0);
    fd.evalFreqHz = fEval;

    const std::vector<int> rollPid = log.getHeaderIntArray("rollPID");
    const std::vector<int> dMin    = log.getHeaderIntArray("d_min");
    const std::vector<int> dMax    = log.getHeaderIntArray("d_max");
    const bool dynByDMin = (dMin.size() >= 1 && rollPid.size() >= 3 && dMin[0] > 0 && dMin[0] < rollPid[2]);
    const bool dynByDMax = (dMax.size() >= 1 && rollPid.size() >= 3 && dMax[0] > rollPid[2]);
    fd.isDynamicD = dynByDMin || dynByDMax;

    const int g1Type = log.getHeaderInt("gyro_lpf1_type", 0);
    const int g1Stat = log.getHeaderInt("gyro_lpf1_static_hz", 0);
    const std::vector<int> g1Dyn = log.getHeaderIntArray("gyro_lpf1_dyn_hz");
    const int g1Expo = log.getHeaderInt("gyro_lpf1_dyn_expo", 5);
    const int g2Type = log.getHeaderInt("gyro_lpf2_type", 0);
    const int g2Stat = log.getHeaderInt("gyro_lpf2_static_hz", 0);

    const int d1Type = log.getHeaderInt("dterm_lpf1_type", 0);
    const int d1Stat = log.getHeaderInt("dterm_lpf1_static_hz", 0);
    const std::vector<int> d1Dyn = log.getHeaderIntArray("dterm_lpf1_dyn_hz");
    const int d1Expo = log.getHeaderInt("dterm_lpf1_dyn_expo", 5);
    const int d2Type = log.getHeaderInt("dterm_lpf2_type", 0);
    const int d2Stat = log.getHeaderInt("dterm_lpf2_static_hz", 0);

    const int dynCnt = log.getHeaderInt("dyn_notch_count", 0);
    const double dynQ = log.getHeaderInt("dyn_notch_q", 300) / 100.0;
    const double dynMin = log.getHeaderInt("dyn_notch_min_hz", 100);
    const double dynMax = log.getHeaderInt("dyn_notch_max_hz", 600);
    const double dynCenter = (dynMin > 0 && dynMax > dynMin) ? std::sqrt(dynMin * dynMax) : 200.0;

    const bool rpmOn = log.getHeaderInt("dshot_bidir", 0) != 0 && log.getHeaderInt("rpm_filter_harmonics", 0) > 0;
    const int rpmHarm = log.getHeaderInt("rpm_filter_harmonics", 3);
    const double rpmQ = log.getHeaderInt("rpm_filter_q", 500) / 100.0;
    const double rpmMin = log.getHeaderInt("rpm_filter_min_hz", 100);

    const double pidLoopUs = log.getHeaderInt("looptime", 125) * std::max(1, log.getHeaderInt("pid_process_denom", 1));
    const double halfPidMs = 0.5 * pidLoopUs / 1000.0;

    const double thrPts[3] = {0.15, 0.45, 0.85};
    const double f1Pts[3]  = {
        dsp.min1PP10Hz > 30.0 ? dsp.min1PP10Hz : std::max(rpmMin, 120.0),
        dsp.median1PHz > 30.0 ? dsp.median1PHz : 220.0,
        dsp.max1PP90Hz > 30.0 ? dsp.max1PP90Hz : 350.0};

    for (int t = 0; t < 3; ++t) {
      const double thr = thrPts[t];
      const double g1Fc = (g1Dyn.size() >= 2 && g1Dyn[0] > 0) ? DynLpfCutoff(thr, g1Dyn[0], g1Dyn[1], g1Expo) : g1Stat;
      const double d1Fc = (d1Dyn.size() >= 2 && d1Dyn[0] > 0) ? DynLpfCutoff(thr, d1Dyn[0], d1Dyn[1], d1Expo) : d1Stat;

      const double phiGyro  = LpfPhaseRad(g1Type, g1Fc, fEval) + LpfPhaseRad(g2Type, g2Stat, fEval);
      const double phiDterm = LpfPhaseRad(d1Type, d1Fc, fEval) + LpfPhaseRad(d2Type, d2Stat, fEval);
      const double phiDyn   = (dynCnt > 0) ? (dynCnt * NotchPhaseRad(dynCenter, dynQ, fEval)) : 0.0;
      double phiRpm = 0.0;
      if (rpmOn) {
        const double f1 = std::max(rpmMin, f1Pts[t]);
        for (int h = 1; h <= rpmHarm; ++h) {
          phiRpm += 4.0 * NotchPhaseRad(f1 * h, rpmQ, fEval);
        }
      }
      const double totMs = PhaseToDelayMs(phiGyro + phiDterm + phiDyn + phiRpm, fEval) + halfPidMs;
      if (t == 0) {
        fd.lowThrTotalMs    = totMs;
        fd.lowThrGyroMs     = PhaseToDelayMs(phiGyro, fEval);
        fd.lowThrDtermMs    = PhaseToDelayMs(phiDterm, fEval);
        fd.lowThrRpmNotchMs = PhaseToDelayMs(phiRpm, fEval);
        fd.lowThrDynNotchMs = PhaseToDelayMs(phiDyn, fEval);
      } else if (t == 1) {
        fd.midThrTotalMs = totMs;
      } else {
        fd.highThrTotalMs = totMs;
      }
    }
    return fd;
  }

  static double WindowBandPower(
      const std::vector<float>& sig,
      const std::vector<int>& seg,
      int st,
      int nfft,
      const std::vector<double>& win,
      double winPow,
      double fs,
      std::vector<double>& re,
      std::vector<double>& im,
      double flo,
      double fhi,
      double ex1,
      double ex2,
      bool excludeHarm) {
    double mean = 0.0;
    for (int i = 0; i < nfft; ++i) {
      mean += sig[static_cast<size_t>(seg[static_cast<size_t>(st + i)])];
    }
    mean /= nfft;
    for (int i = 0; i < nfft; ++i) {
      re[static_cast<size_t>(i)] =
          (static_cast<double>(sig[static_cast<size_t>(seg[static_cast<size_t>(st + i)])]) - mean) *
          win[static_cast<size_t>(i)];
      im[static_cast<size_t>(i)] = 0.0;
    }
    Fft(re.data(), im.data(), nfft, false);
    const int nh = nfft / 2 + 1;
    const double df = fs / nfft;
    const double scale = 1.0 / (fs * winPow);
    double pw = 0.0;
    for (int k = 1; k < nh; ++k) {
      const double f = k * df;
      if (f < flo || f >= fhi) continue;
      if (excludeHarm &&
          (std::fabs(f - ex1) < std::max(2.0 * df, 12.0) || std::fabs(f - ex2) < std::max(2.0 * df, 16.0))) {
        continue;
      }
      double p = (re[static_cast<size_t>(k)] * re[static_cast<size_t>(k)] +
                  im[static_cast<size_t>(k)] * im[static_cast<size_t>(k)]) * scale;
      if (k < nfft / 2) p *= 2.0;
      pw += p * df;
    }
    return pw;
  }

  static void ComputeTpaSegments(
      const BblLogData& log,
      DspResult& dsp,
      const std::vector<std::vector<int>>& inAirSegs,
      double fs) {
    const double bpPct = std::max(15.0, std::min(80.0, (log.getHeaderInt("tpa_breakpoint", 1350) - 1000) * 0.1));
    const double midHi = bpPct + 0.5 * (100.0 - bpPct);
    const char* names[3] = {"L (<BP)", "H1 (BP..Mid)", "H2 (>Mid)"};
    const double los[3]  = {5.0, bpPct, midHi};
    const double his[3]  = {std::max(8.0, bpPct - 3.0), midHi, 100.0};

    int winLen = std::max(64, NextPow2(static_cast<int>(std::round(0.5 * fs))));
    if (winLen > 1024) winLen = 1024;
    double wp = 0.0;
    const std::vector<double> win = MakePeriodicHann(winLen, wp);
    std::vector<double> re(static_cast<size_t>(winLen)), im(static_cast<size_t>(winLen));
    const double mSpan = std::max(1.0, static_cast<double>(log.motorOutMax - log.motorOutMin));
    std::vector<double> th;
    th.reserve(static_cast<size_t>(winLen));

    for (int a = 0; a < 2; ++a) {
      for (int segIdx = 0; segIdx < 3; ++segIdx) {
        TpaSegmentMetrics tm;
        tm.segmentName = names[segIdx];
        tm.thrLowPct   = los[segIdx];
        tm.thrHighPct  = his[segIdx];

        const StepResponseCurve sr = ComputeStepResponseV2(
            std::string(a == 0 ? "Roll " : "Pitch ") + names[segIdx],
            log, a, inAirSegs, fs, los[segIdx], his[segIdx], true);
        dsp.stepByThrottle[a][segIdx] = sr;
        tm.stepGrade        = sr.grade;
        tm.latencyNoFfMs    = sr.valid ? sr.latencyNoFfMs : 0.0;
        tm.overshootNoFfPct = sr.valid ? sr.overshootNoFfPct : 0.0;

        double oscPowSum = 0.0, dPowSum = 0.0, motPowSum = 0.0;
        int oscCnt = 0, totCnt = 0;
        for (const auto& seg : inAirSegs) {
          if (static_cast<int>(seg.size()) < winLen) continue;
          for (int st = 0; st + winLen <= static_cast<int>(seg.size()); st += winLen / 2) {
            th.clear();
            double spSq = 0.0, f1Sum = 0.0;
            for (int i = 0; i < winLen; ++i) {
              const size_t idx = static_cast<size_t>(seg[static_cast<size_t>(st + i)]);
              th.push_back(log.mixerThrottle[idx]);
              spSq += log.setpoint[a][idx] * log.setpoint[a][idx];
              if (log.hasErpm) {
                f1Sum += 0.25 * (log.motor1PHz[0][idx] + log.motor1PHz[1][idx] +
                                 log.motor1PHz[2][idx] + log.motor1PHz[3][idx]);
              }
            }
            std::sort(th.begin(), th.end());
            if (Percentile(th, 10) < los[segIdx] || Percentile(th, 90) > his[segIdx]) continue;
            ++totCnt;
            const double f1 = f1Sum / winLen;
            const double fa1 = AliasFreq(f1, fs), fa2 = AliasFreq(2.0 * f1, fs);

            if (log.hasAxisD) {
              dPowSum += WindowBandPower(log.axisD[a], seg, st, winLen, win, wp, fs, re, im,
                                         dsp.highFreqBandLoHz, dsp.highFreqBandHiHz, 0, 0, false);
            }
            double mP = 0.0;
            for (int m = 0; m < 4; ++m) {
              mP += WindowBandPower(log.motor[m], seg, st, winLen, win, wp, fs, re, im,
                                    dsp.highFreqBandLoHz, dsp.highFreqBandHiHz, 0, 0, false);
            }
            motPowSum += mP * 0.25;

            if (std::sqrt(spSq / winLen) < 35.0) {
              oscPowSum += WindowBandPower(log.gyroAdc[a], seg, st, winLen, win, wp, fs, re, im,
                                           70.0, 200.0, fa1, fa2, log.hasErpm && f1 > 20.0);
              ++oscCnt;
            }
          }
        }

        tm.windowCount   = totCnt;
        tm.oscRmsDps     = (oscCnt > 0) ? std::sqrt(oscPowSum / oscCnt) : 0.0;
        tm.axisDHfRms    = (totCnt > 0) ? std::sqrt(dPowSum / totCnt) : 0.0;
        tm.motorHfRmsPct = (totCnt > 0) ? (std::sqrt(motPowSum / totCnt) / mSpan * 100.0) : 0.0;
        dsp.tpaSegments[a][segIdx] = tm;
      }
    }
  }

  static std::vector<std::vector<int>> BuildSegments(
      const BblLogData& log,
      const std::vector<int>& indices,
      double maxGapUs) {
    std::vector<std::vector<int>> segs;
    if (indices.empty()) return segs;
    std::vector<int> cur;
    cur.push_back(indices[0]);
    for (size_t k = 1; k < indices.size(); ++k) {
      const int prevI = indices[k - 1];
      const int curI  = indices[k];
      const uint32_t dt = log.timeUs[static_cast<size_t>(curI)] - log.timeUs[static_cast<size_t>(prevI)];
      if (curI != prevI + 1 || dt > static_cast<uint32_t>(maxGapUs)) {
        segs.push_back(std::move(cur));
        cur.clear();
      }
      cur.push_back(curI);
    }
    if (!cur.empty()) segs.push_back(std::move(cur));
    return segs;
  }
};

} // namespace aeroscope
