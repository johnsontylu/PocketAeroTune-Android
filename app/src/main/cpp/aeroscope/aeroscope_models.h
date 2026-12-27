#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace aeroscope {

enum class CraftClass : int {
  Micro = 0,
  Mid   = 1,
  Large = 2
};

inline const char* CraftClassName(CraftClass c) {
  switch (c) {
    case CraftClass::Micro: return "Micro";
    case CraftClass::Mid:   return "Mid";
    default:                return "Large";
  }
}

enum class StepQualityGrade : int {
  Invalid = 0,
  C       = 1,
  B       = 2,
  A       = 3
};

inline const char* StepGradeName(StepQualityGrade g) {
  switch (g) {
    case StepQualityGrade::A: return "A";
    case StepQualityGrade::B: return "B";
    case StepQualityGrade::C: return "C";
    default:                  return "Invalid";
  }
}

enum class FindingSeverity : int {
  Pass     = 0,
  Info     = 1,
  Warn     = 2,
  Critical = 3
};

inline const char* SeverityName(FindingSeverity s) {
  switch (s) {
    case FindingSeverity::Pass:     return "Pass";
    case FindingSeverity::Info:     return "Info";
    case FindingSeverity::Warn:     return "Warn";
    default:                        return "Critical";
  }
}

struct CaseInsensitiveLess {
  bool operator()(const std::string& a, const std::string& b) const {
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
      const unsigned char ca = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a[i])));
      const unsigned char cb = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(b[i])));
      if (ca != cb) return ca < cb;
    }
    return a.size() < b.size();
  }
};

inline std::string TrimStr(const std::string& s) {
  size_t b = 0;
  while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  size_t e = s.size();
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return s.substr(b, e - b);
}

struct BblLogSummary {
  int         logIndex        = 1;
  size_t      startOffset     = 0;
  size_t      byteLength      = 0;
  std::string craftName       = "Unknown";
  int         frameCount      = 0;
  int         activeFrames    = 0;
  double      durationSec     = 0.0;
  double      sampleRateHz    = 0.0;
  bool        valid           = false;
  std::string skipReason;
};

struct BblLogData {
  int    logIndex    = 1;
  size_t startOffset = 0;
  size_t byteLength  = 0;
  std::map<std::string, std::string, CaseInsensitiveLess> headers;

  std::string craftName     = "Unknown";
  std::string firmware      = "";
  bool        isBetaflight  = false;
  int         fwMajor       = 0;
  int         fwMinor       = 0;
  std::string board         = "";
  std::string startDateTime = "";

  int    frameCount         = 0;
  int    iFrameCount        = 0;
  int    pFrameCount        = 0;
  int    sFrameCount        = 0;
  int    gFrameCount        = 0;
  int    hFrameCount        = 0;
  int    eFrameCount        = 0;
  int    syncErrorBytes     = 0;
  double syncErrorPercent   = 0.0;
  double sampleRateHz       = 1000.0;
  double medianDtUs         = 1000.0;
  double totalDurationSec   = 0.0;
  float  gyroScaleToDps     = 1.0f;
  bool   highResolution     = false;
  int    motorPoles         = 14;
  int    motorOutMin        = 48;
  int    motorOutMax        = 2047;
  bool   yawMotorsReversed  = false;
  int    debugMode          = -1;
  int    goldenMatchCount   = 0;
  int    goldenMaxDiff      = 0;
  bool   hasGoldenCheck     = false;
  bool   hasGyroUnfiltField = false;
  bool   usedDebugAsUnfilt  = false;
  bool   scalingSanityOk    = true;
  std::string scalingSanityMessage;
  std::vector<std::string> events;

  // Structure-of-Arrays (SoA)
  std::vector<uint32_t> loopIteration;
  std::vector<uint32_t> timeUs;
  std::vector<uint32_t> flightModeFlags;
  std::vector<uint8_t>  isArmedFrame;
  int                   disarmEventCount = 0;

  std::vector<float> gyroUnfilt[3];
  std::vector<float> gyroAdc[3];
  std::vector<float> setpoint[3];
  std::vector<float> mixerThrottle;
  std::vector<float> axisP[3];
  std::vector<float> axisI[3];
  std::vector<float> axisD[2];
  std::vector<float> axisF[3];
  std::vector<float> rcThrottle;
  std::vector<float> rcStick[3];
  std::vector<float> motor[4];
  std::vector<float> motor1PHz[4];
  std::vector<float> accZ;
  std::vector<float> vbatV;
  std::vector<float> currentA;

  bool hasGyroUnfilt    = false;
  bool hasMixerThrottle = false;
  bool hasRcThrottle    = false;
  bool hasAxisD         = false;
  bool hasAxisF         = false;
  bool hasErpm          = false;
  bool hasAccZ          = false;
  bool hasVbat          = false;
  bool hasCurrent       = false;
  bool hasFlightModes   = false;

  void clearHeavyArrays() {
    std::vector<uint32_t>().swap(loopIteration);
    std::vector<uint32_t>().swap(timeUs);
    std::vector<uint32_t>().swap(flightModeFlags);
    std::vector<uint8_t>().swap(isArmedFrame);
    for (int a = 0; a < 3; ++a) {
      std::vector<float>().swap(gyroUnfilt[a]);
      std::vector<float>().swap(gyroAdc[a]);
      std::vector<float>().swap(setpoint[a]);
      std::vector<float>().swap(axisP[a]);
      std::vector<float>().swap(axisI[a]);
      std::vector<float>().swap(axisF[a]);
      std::vector<float>().swap(rcStick[a]);
    }
    for (int a = 0; a < 2; ++a) std::vector<float>().swap(axisD[a]);
    for (int m = 0; m < 4; ++m) {
      std::vector<float>().swap(motor[m]);
      std::vector<float>().swap(motor1PHz[m]);
    }
    std::vector<float>().swap(mixerThrottle);
    std::vector<float>().swap(rcThrottle);
    std::vector<float>().swap(accZ);
    std::vector<float>().swap(vbatV);
    std::vector<float>().swap(currentA);
  }

  bool hasHeader(const std::string& key) const {
    return headers.find(key) != headers.end();
  }

  std::string getHeader(const std::string& key, const std::string& defVal = "") const {
    auto it = headers.find(key);
    return (it != headers.end()) ? it->second : defVal;
  }

  int getHeaderInt(const std::string& key, int defVal) const {
    auto it = headers.find(key);
    if (it == headers.end()) return defVal;
    const std::string s = TrimStr(it->second);
    if (s.empty()) return defVal;
    char* endPtr = nullptr;
    const long v = std::strtol(s.c_str(), &endPtr, 10);
    if (endPtr == s.c_str()) return defVal;
    return static_cast<int>(v);
  }

  std::vector<int> getHeaderIntArray(const std::string& key) const {
    std::vector<int> out;
    auto it = headers.find(key);
    if (it == headers.end() || it->second.empty()) return out;
    const std::string& s = it->second;
    size_t start = 0;
    while (start <= s.size()) {
      size_t comma = s.find(',', start);
      if (comma == std::string::npos) comma = s.size();
      const std::string tok = TrimStr(s.substr(start, comma - start));
      if (!tok.empty()) {
        char* endPtr = nullptr;
        const long v = std::strtol(tok.c_str(), &endPtr, 10);
        if (endPtr != tok.c_str()) out.push_back(static_cast<int>(v));
      }
      if (comma == s.size()) break;
      start = comma + 1;
    }
    return out;
  }
};

struct SpectralPeak {
  double freqHz  = 0.0;
  double powerDb = 0.0;
  double psd     = 0.0;
};

struct BandEnergy {
  std::string name;
  double lowHz   = 0.0;
  double highHz  = 0.0;
  double rms     = 0.0;
  double power   = 0.0;
  double powerDb = -120.0;
};

struct SignalSpectrum {
  std::string label;
  int nfft = 0;
  std::vector<double> freqs;
  std::vector<double> psd;
  std::vector<double> psdDb;
  int windowCount = 0;
  BandEnergy bands[6];
  std::vector<SpectralPeak> topPeaks;
};

struct Spectrogram2D {
  std::string label;
  int throttleBins = 0;
  int freqBins     = 0;
  double maxFreqHz = 0.0;
  double dbMin     = -45.0;
  double dbMax     = 12.0;
  std::vector<double> freqAxis;
  std::vector<double> throttleAxis;
  std::vector<double> gridDb; // [tb * freqBins + fb]
  std::vector<double> motor1PByThr;
  std::vector<int>    countsByThr;

  double at(int tb, int fb) const {
    return gridDb[static_cast<size_t>(tb) * static_cast<size_t>(freqBins) + static_cast<size_t>(fb)];
  }
};

struct VibrationSourceAnalysis {
  bool   valid                    = false;
  double share1P                  = 0.0;
  double share2P3P                = 0.0;
  bool   hasRTrack                = false;
  double rTrack                   = 0.0;
  double fixedResonanceHz         = 0.0;
  double fixedResonancePowerShare = 0.0;
  int    fixedResonanceCount      = 0;
  std::string dominantSource      = "N/A";
  int    suspectMotorIdx          = -1;
  double suspectMotorDeltaDb      = 0.0;
  std::string suspectMotorNote;
};

struct StepResponseCurve {
  std::string      label;
  bool             valid            = false;
  StepQualityGrade grade            = StepQualityGrade::Invalid;
  int              windowCount      = 0;
  int              trimmedWindows   = 0;
  double           fTrustHz         = 0.0;
  double           meanCoh          = 0.0;
  double           nonCausal        = 1.0;
  bool             ffSeparated      = false;
  std::vector<double> timeMs;
  std::vector<double> response;     // T  (with FF)
  std::vector<double> responseNoFf; // T0 (FF removed)

  double latencyMs        = 0.0;
  double peakValue        = 0.0;
  double peakTimeMs       = 0.0;
  double overshootPct     = 0.0;
  double steadyGain       = 1.0;
  double settlingMs       = 0.0;

  double latencyNoFfMs    = 0.0;
  double peakNoFfValue    = 0.0;
  double peakNoFfTimeMs   = 0.0;
  double overshootNoFfPct = 0.0;
  double steadyGainNoFf   = 1.0;
  double settlingNoFfMs   = 0.0;
};

struct MotorStats {
  int         index         = 0;
  std::string positionLabel;
  double      meanRaw       = 0.0;
  double      meanPct       = 0.0;
  double      p90Raw        = 0.0;
  double      saturationPct = 0.0;
  double      hfRmsPct      = 0.0;
  double      kvRatio       = 0.0;
  double      hz1PP10       = 0.0;
  double      hz1PMedian    = 0.0;
  double      hz1PP90       = 0.0;
  double      hz1PMax       = 0.0;
};

struct PropwashEvent {
  int    axis            = 0;
  double timeSec         = 0.0;
  double rmsDps          = 0.0;
  double peakToPeakDps   = 0.0;
  double dominantHz      = 0.0;
  double meanThrottlePct = 0.0;
  double stickRmsDps     = 0.0;
  double pRms            = 0.0;
  double dRms            = 0.0;
  bool   isQuietStick    = true;
};

struct TpaSegmentMetrics {
  std::string      segmentName;
  double           thrLowPct        = 0.0;
  double           thrHighPct       = 0.0;
  int              windowCount      = 0;
  double           oscRmsDps        = 0.0;
  double           axisDHfRms       = 0.0;
  double           motorHfRmsPct    = 0.0;
  double           latencyNoFfMs    = 0.0;
  double           overshootNoFfPct = 0.0;
  StepQualityGrade stepGrade        = StepQualityGrade::Invalid;
};

struct FfRcHealth {
  double      estimatedRcHz       = 0.0;
  bool        rcUnresolvable      = false;
  double      rcJitterIqrRatio    = 0.0;
  double      ffHfRatio[2]        = {0.0, 0.0};
  std::string activeSmoothCutoffs;
};

struct AntiGravityItermStats {
  int    throttleEventCount       = 0;
  double pitchPeakMedDeg          = 0.0;
  bool   pitchOscillating         = false;
  int    slowBounceCount          = 0;
  double slowBounceMedDeltaIRatio = 0.0;
};

struct FilterDelayStats {
  double evalFreqHz       = 40.0;
  double lowThrTotalMs    = 0.0;
  double midThrTotalMs    = 0.0;
  double highThrTotalMs   = 0.0;
  double lowThrDtermMs    = 0.0;
  double lowThrGyroMs     = 0.0;
  double lowThrRpmNotchMs = 0.0;
  double lowThrDynNotchMs = 0.0;
  bool   isDynamicD       = false;
};

struct AxisTrackingStats {
  std::string axisName;
  double maxSetpointDps        = 0.0;
  double p99SetpointDps        = 0.0;
  double maxGyroDps            = 0.0;
  double p99GyroDps            = 0.0;
  double trackingDelayMs       = 0.0;
  double rawErrorRmsDps        = 0.0;
  double alignedErrorRmsDps    = 0.0;
  double activeGainRatio       = 0.0;
  int    snapStopCount         = 0;
  double snapBounceMedDps      = 0.0;
  double snapBounceP90Dps      = 0.0;
  double snapOvershootMedPct   = 0.0;
  double snapOvershootP90Pct   = 0.0;
  int    quietPropwashWinCount = 0;
  double propwashMedDps        = 0.0;
  double propwashP90Dps        = 0.0;
  double propwashMaxDps        = 0.0;
  double propwashLowThrP90     = 0.0;
  double propwashMidThrP90     = 0.0;
  double propwashHighThrP90    = 0.0;
  double pRms = 0.0, iRms = 0.0, dRms = 0.0, fRms = 0.0;
  double quietGyroUnfiltRms    = 0.0;
  double quietGyroAdcRms       = 0.0;
  double quietAxisDRms         = 0.0;
  std::vector<PropwashEvent> topPropwashEvents;
};

struct DspResult {
  CraftClass detectedClass      = CraftClass::Large;
  bool       classLowConfidence = false;
  double     highFreqBandLoHz   = 150.0;
  double     highFreqBandHiHz   = 1000.0;
  bool       isAliasedHighBand  = false;
  double     propwashBandLoHz   = 20.0;
  double     propwashBandHiHz   = 70.0;

  double inAirSpanSec           = 0.0;
  double activeFlightSec        = 0.0;
  double lowThrottleSec         = 0.0;
  double activeRatioPct         = 0.0;
  double angleModePct           = 0.0;
  int    impactEventCount       = 0;
  int    impactExcludedFrames   = 0;
  int    disarmedExcludedFrames = 0;
  int    snapOutlierDroppedCount = 0;

  double thrP10 = 0.0, thrP25 = 0.0, thrMedian = 0.0, thrP75 = 0.0, thrP90 = 0.0, thrMax = 0.0;
  double throttleZonePct[5] = {0.0, 0.0, 0.0, 0.0, 0.0};
  double vbatStart = 0.0, vbatMedian = 0.0, vbatMin = 0.0, vbatEnd = 0.0;
  double currentMean = 0.0, currentP90 = 0.0, currentMax = 0.0;

  MotorStats motors[4];
  double maxMotorHfRmsPct = 0.0;
  double leftRightDiff    = 0.0;
  double frontRearDiff    = 0.0;
  double cwCcwDiff        = 0.0;
  double min1PP10Hz       = 0.0;
  double max1PP90Hz       = 0.0;
  double median1PHz       = 0.0;

  SignalSpectrum gyroUnfiltSpec[3];
  SignalSpectrum gyroAdcSpec[3];
  SignalSpectrum axisDSpec[2];
  SignalSpectrum errorSpec[3];
  SignalSpectrum accZSpec;
  double filterAttenDb[3][6]{};

  Spectrogram2D unfiltSpectrogram[2];
  Spectrogram2D adcSpectrogram[2];
  Spectrogram2D axisDSpectrogram[2];
  VibrationSourceAnalysis vibAnalysis;

  StepResponseCurve stepOverall[3];
  StepResponseCurve stepByThrottle[2][3];
  TpaSegmentMetrics tpaSegments[2][3];

  FfRcHealth            ffRc;
  AntiGravityItermStats agIterm;
  FilterDelayStats      filterDelay;
  AxisTrackingStats     axisStats[3];
};

struct DiagnosticFinding {
  std::string     category;
  FindingSeverity severity = FindingSeverity::Info;
  std::string     title;
  std::string     evidence;
  std::string     recommendation;
};

struct CliChangeItem {
  std::string parameter;
  std::string currentValue;
  std::string suggestedValue;
  std::string reason;
  bool        needsSliderApply = false;
  bool        isOptionalOrthogonal = false;
};

struct DiagnosticReport {
  int         healthScore         = 0;
  std::string overallGrade;
  CraftClass  craftClass          = CraftClass::Large;
  bool        craftClassLowConf   = false;
  bool        needsSliderApply    = false;
  bool        mechanicalSevere    = false;
  std::string cliSuppressedReason;
  std::string summaryText;
  std::vector<DiagnosticFinding> findings;
  std::vector<CliChangeItem>     cliChanges;
  std::vector<std::string>       nextRoundItems;
  std::string cliScript;
  std::string compactJson;
};

struct SafetyBanner {
  std::string text;
  bool        isDanger = false;
};

// Unified AeroScope V2 x Pocket AeroTune Fusion Result
struct FusedPrescriptionResult {
  bool        hardwareGateBlocked  = false;
  std::string hardwareGateMessage;
  bool        slidersEnabled       = false;
  bool        needsSliderApply     = false;
  bool        canUsePureMspPid     = false; // True only if Sliders OFF and only Roll/Pitch P/I/D changed
  std::string rootCauseTitle;
  std::string rootCauseDetail;
  std::string pilotFeelHint;       // Objective hint shown in Step 3

  // Preview Roll/Pitch/Yaw P/I/D (either direct target or estimated post-slider PID)
  int curRollPid[3]  = {45, 80, 40};
  int curPitchPid[3] = {47, 84, 46};
  int curYawPid[3]   = {45, 80, 0};
  int newRollPid[3]  = {45, 80, 40};
  int newPitchPid[3] = {47, 84, 46};
  int newYawPid[3]   = {45, 80, 0};
  bool        usesDMax            = false;
  int curDMin[2]     = {0, 0};
  int newDMin[2]     = {0, 0};

  std::vector<CliChangeItem> primaryItems;
  std::vector<CliChangeItem> optionalItems;
  std::vector<SafetyBanner>  safetyBanners;
};

} // namespace aeroscope
