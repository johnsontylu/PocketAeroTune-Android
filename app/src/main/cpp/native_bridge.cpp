#include <jni.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "msp_protocol.h"
#include "bbl_stream_analyzer.h"
#include "aerotune_engine.h"

#include "aeroscope_models.h"
#include "aeroscope_decoder.h"
#include "aeroscope_dsp.h"
#include "aeroscope_diag_fusion.h"
#include "aeroscope_html.h"

namespace {

struct NativeSession {
  BblStreamAnalyzer streamAnalyzer;
  bool              hasAeroScope = false;
  aeroscope::BblDecoder::MultiLogScanResult scan;
  aeroscope::BblLogData       logMeta;
  aeroscope::DspResult        dsp;
  aeroscope::DiagnosticReport diag;
};

std::string JStringToStdString(JNIEnv* env, jstring jstr) {
  if (jstr == nullptr) return "";
  const char* chars = env->GetStringUTFChars(jstr, nullptr);
  if (chars == nullptr) return "";
  std::string out(chars);
  env->ReleaseStringUTFChars(jstr, chars);
  return out;
}

// Safe standard UTF-8 byte array return (avoids Modified-UTF8 JNI restrictions on 4-byte symbols)
jbyteArray StdStringToUtf8Bytes(JNIEnv* env, const std::string& s) {
  jbyteArray arr = env->NewByteArray(static_cast<jsize>(s.size()));
  if (arr != nullptr && !s.empty()) {
    env->SetByteArrayRegion(arr, 0, static_cast<jsize>(s.size()),
                            reinterpret_cast<const jbyte*>(s.data()));
  }
  return arr;
}

std::string BaseNameOf(const std::string& path) {
  const size_t p1 = path.find_last_of('/');
  const size_t p2 = path.find_last_of('\\');
  size_t pos = std::string::npos;
  if (p1 != std::string::npos && p2 != std::string::npos) pos = std::max(p1, p2);
  else if (p1 != std::string::npos) pos = p1;
  else pos = p2;
  return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeCreateAnalyzer(JNIEnv* /*env*/, jobject /*thiz*/) {
  auto* session = new NativeSession();
  return reinterpret_cast<jlong>(session);
}

JNIEXPORT void JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeDestroyAnalyzer(JNIEnv* /*env*/, jobject /*thiz*/, jlong handle) {
  if (handle != 0) {
    auto* session = reinterpret_cast<NativeSession*>(handle);
    delete session;
  }
}

JNIEXPORT void JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeResetAnalyzer(JNIEnv* /*env*/, jobject /*thiz*/, jlong handle) {
  if (handle != 0) {
    auto* session = reinterpret_cast<NativeSession*>(handle);
    session->streamAnalyzer.reset();
    session->hasAeroScope = false;
    session->scan = aeroscope::BblDecoder::MultiLogScanResult{};
    session->logMeta = aeroscope::BblLogData{};
    session->dsp = aeroscope::DspResult{};
    session->diag = aeroscope::DiagnosticReport{};
  }
}

JNIEXPORT void JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeFeedChunk(
    JNIEnv* env,
    jobject /*thiz*/,
    jlong handle,
    jbyteArray data,
    jint offset,
    jint length) {
  if (handle == 0 || data == nullptr || length <= 0 || offset < 0) return;
  const jsize arrayLen = env->GetArrayLength(data);
  if (offset >= arrayLen) return;
  const jint safeLen = std::min<jint>(length, arrayLen - offset);

  auto* session = reinterpret_cast<NativeSession*>(handle);
  uint8_t stackBuf[8192];
  jint pos = 0;
  while (pos < safeLen) {
    const jint chunk = std::min<jint>(static_cast<jint>(sizeof(stackBuf)), safeLen - pos);
    env->GetByteArrayRegion(data, offset + pos, chunk, reinterpret_cast<jbyte*>(stackBuf));
    session->streamAnalyzer.feedChunk(stackBuf, static_cast<size_t>(chunk));
    pos += chunk;
  }
}

JNIEXPORT jint JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeGetValidFrameCount(
    JNIEnv* /*env*/,
    jobject /*thiz*/,
    jlong handle) {
  if (handle == 0) return 0;
  auto* session = reinterpret_cast<NativeSession*>(handle);
  return static_cast<jint>(session->streamAnalyzer.getValidFrameCount());
}

JNIEXPORT void JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeFinalizeAndGetMetrics(
    JNIEnv* env,
    jobject /*thiz*/,
    jlong handle,
    jfloatArray outFloats,
    jintArray outInts) {
  if (handle == 0 || outFloats == nullptr || outInts == nullptr) return;
  auto* session = reinterpret_cast<NativeSession*>(handle);
  auto& analyzer = session->streamAnalyzer;
  const BlackboxMetrics m = analyzer.finalizeAndGetMetrics();
  const auto& r = analyzer.getRollMetrics();
  const auto& p = analyzer.getPitchMetrics();

  jfloat fBuf[16]{};
  fBuf[0]  = m.maxRateDegSec;
  fBuf[1]  = m.stepOvershootPct;
  fBuf[2]  = m.trackingDelayMs;
  fBuf[3]  = m.propwashEnergyDb;
  fBuf[4]  = m.motorNoiseHighDb;

  fBuf[5]  = r.maxRateDegSec;
  fBuf[6]  = r.stepOvershootPct;
  fBuf[7]  = r.trackingDelayMs;
  fBuf[8]  = r.propwashEnergyDb;
  fBuf[9]  = r.motorNoiseHighDb;

  fBuf[10] = p.maxRateDegSec;
  fBuf[11] = p.stepOvershootPct;
  fBuf[12] = p.trackingDelayMs;
  fBuf[13] = p.propwashEnergyDb;
  fBuf[14] = p.motorNoiseHighDb;

  fBuf[15] = analyzer.getDetectedSampleRateHz();

  jint iBuf[9]{};
  iBuf[0] = static_cast<jint>(analyzer.getValidFrameCount());
  iBuf[1] = static_cast<jint>(analyzer.getCorruptFrameDrops());
  iBuf[2] = static_cast<jint>(analyzer.getImpactEventCount());
  iBuf[3] = analyzer.isHeaderParsed() ? 1 : 0;
  iBuf[4] = static_cast<jint>(analyzer.getSimplifiedPidsMode());
  iBuf[5] = static_cast<jint>(analyzer.getDMinRoll());
  iBuf[6] = static_cast<jint>(analyzer.getDMinPitch());
  iBuf[7] = static_cast<jint>(r.stepEventCount);
  iBuf[8] = static_cast<jint>(p.stepEventCount);

  if (env->GetArrayLength(outFloats) >= 16) {
    env->SetFloatArrayRegion(outFloats, 0, 16, fBuf);
  }
  if (env->GetArrayLength(outInts) >= 9) {
    env->SetIntArrayRegion(outInts, 0, 9, iBuf);
  }
}

/**
 * Runs full AeroScope V2 multi-log scan, DSP (FFT, Welch PSD, 2D Spectrogram, Step v2 T/T0, TPA),
 * DiagnosticEngine evaluation, writes offline touch-enabled HTML report to htmlOutPath,
 * frees heavy SoA float vectors immediately, and returns structured UTF-8 JSON summary.
 */
JNIEXPORT jbyteArray JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeRunAeroScopeAnalysis(
    JNIEnv* env,
    jobject /*thiz*/,
    jlong handle,
    jstring jBblPath,
    jstring jDisplayName,
    jint requestedLogIndex,
    jstring jHtmlOutPath,
    jboolean jIsZhHant) {
  const bool isZhHant = (jIsZhHant == JNI_TRUE);
  if (handle == 0 || jBblPath == nullptr) {
    return StdStringToUtf8Bytes(
        env,
        isZhHant
            ? "{\"ok\":false,\"error\":\"無效的分析控制代碼\"}"
            : "{\"ok\":false,\"error\":\"Invalid analyzer handle\"}");
  }
  auto* session = reinterpret_cast<NativeSession*>(handle);
  const std::string bblPath     = JStringToStdString(env, jBblPath);
  std::string displayName       = JStringToStdString(env, jDisplayName);
  const std::string htmlOutPath = JStringToStdString(env, jHtmlOutPath);
  if (displayName.empty()) displayName = BaseNameOf(bblPath);

  const auto t0 = std::chrono::steady_clock::now();

  aeroscope::BblDecoder::MultiLogScanResult scan;
  aeroscope::BblLogData targetLog;
  const bool decodedOk = aeroscope::BblDecoder::DecodeBestOrTargetLog(
      bblPath, static_cast<int>(requestedLogIndex), scan, targetLog, isZhHant);

  if (!decodedOk) {
    session->hasAeroScope = false;
    return StdStringToUtf8Bytes(
        env,
        isZhHant
            ? "{\"ok\":false,\"error\":\"找不到合法的 Betaflight Blackbox 標頭或無有效資料幀\"}"
            : "{\"ok\":false,\"error\":\"No valid Betaflight Blackbox header or data frames found\"}");
  }

  aeroscope::DspResult dsp = aeroscope::DspEngine::Analyze(targetLog, isZhHant);
  aeroscope::DiagnosticReport diag = aeroscope::DiagnosticEngine::Evaluate(targetLog, dsp, isZhHant);

  const auto t1 = std::chrono::steady_clock::now();
  const double elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

  bool htmlWritten = false;
  if (!htmlOutPath.empty()) {
    const std::string html = aeroscope::HtmlReportBuilder::Build(
        displayName, targetLog, dsp, diag, elapsedMs, isZhHant);
    FILE* hf = std::fopen(htmlOutPath.c_str(), "wb");
    if (hf != nullptr) {
      std::fwrite(html.data(), 1, html.size(), hf);
      std::fclose(hf);
      htmlWritten = true;
    }
  }

  // Release heavy float vectors immediately while keeping headers + scalar metadata for instant Step 2-5 Fusion!
  targetLog.clearHeavyArrays();

  session->scan         = std::move(scan);
  session->logMeta      = std::move(targetLog);
  session->dsp          = std::move(dsp);
  session->diag         = std::move(diag);
  session->hasAeroScope = true;

  const auto& L = session->logMeta;
  const auto& D = session->dsp;
  const auto& R = session->diag;
  using E = aeroscope::DiagnosticEngine;

  std::ostringstream js;
  js << "{"
     << "\"ok\":true,"
     << "\"elapsedMs\":" << E::FNum(elapsedMs) << ","
     << "\"htmlWritten\":" << (htmlWritten ? "true" : "false") << ","
     << "\"selectedLogIndex\":" << L.logIndex << ","
     << "\"bestLogIndex\":" << session->scan.bestLogIndex << ","
     << "\"craftName\":\"" << E::EscJson(L.craftName) << "\","
     << "\"firmware\":\"" << E::EscJson(L.firmware) << "\","
     << "\"board\":\"" << E::EscJson(L.board) << "\","
     << "\"craftClass\":\"" << aeroscope::CraftClassName(D.detectedClass) << "\","
     << "\"craftClassLowConf\":" << (D.classLowConfidence ? "true" : "false") << ","
     << "\"sampleRateHz\":" << E::FNum(L.sampleRateHz) << ","
     << "\"frameCount\":" << L.frameCount << ","
     << "\"syncErrorPct\":" << E::FNum(L.syncErrorPercent) << ","
     << "\"activeFlightSec\":" << E::FNum(D.activeFlightSec) << ","
     << "\"inAirSpanSec\":" << E::FNum(D.inAirSpanSec) << ","
     << "\"totalDurationSec\":" << E::FNum(L.totalDurationSec) << ","
     << "\"impactCount\":" << D.impactEventCount << ","
     << "\"healthScore\":" << R.healthScore << ","
     << "\"overallGrade\":\"" << E::EscJson(R.overallGrade) << "\","
     << "\"mechanicalSevere\":" << (R.mechanicalSevere ? "true" : "false") << ","
     << "\"needsSliderApply\":" << (R.needsSliderApply ? "true" : "false") << ","
     << "\"cliSuppressedReason\":\"" << E::EscJson(R.cliSuppressedReason) << "\","
     << "\"summaryText\":\"" << E::EscJson(R.summaryText) << "\","
     << "\"cliScript\":\"" << E::EscJson(R.cliScript) << "\","
     << "\"compactJson\":\"" << E::EscJson(R.compactJson) << "\","
     << "\"hasErpm\":" << (L.hasErpm ? "true" : "false") << ","
     << "\"median1PHz\":" << E::FNum(D.median1PHz) << ","
     << "\"min1PP10Hz\":" << E::FNum(D.min1PP10Hz) << ","
     << "\"max1PP90Hz\":" << E::FNum(D.max1PP90Hz) << ","
     << "\"evalFreqHz\":" << E::FNum(D.filterDelay.evalFreqHz) << ","
     << "\"lowThrDelayMs\":" << E::FNum(D.filterDelay.lowThrTotalMs) << ","
     << "\"midThrDelayMs\":" << E::FNum(D.filterDelay.midThrTotalMs) << ","
     << "\"highThrDelayMs\":" << E::FNum(D.filterDelay.highThrTotalMs) << ","
     << "\"lowThrDtermMs\":" << E::FNum(D.filterDelay.lowThrDtermMs) << ","
     << "\"maxMotorHfPct\":" << E::FNum(D.maxMotorHfRmsPct) << ","
     << "\"dominantVibSource\":\"" << E::EscJson(D.vibAnalysis.dominantSource) << "\","
     << "\"suspectMotorNote\":\"" << E::EscJson(D.vibAnalysis.suspectMotorNote) << "\","
     << "\"rollStepGrade\":\"" << aeroscope::StepGradeName(D.stepOverall[0].grade) << "\","
     << "\"pitchStepGrade\":\"" << aeroscope::StepGradeName(D.stepOverall[1].grade) << "\","
     << "\"rollOsPct\":" << E::FNum(D.stepOverall[0].overshootPct) << ","
     << "\"rollOs0Pct\":" << E::FNum(D.stepOverall[0].overshootNoFfPct) << ","
     << "\"pitchOsPct\":" << E::FNum(D.stepOverall[1].overshootPct) << ","
     << "\"pitchOs0Pct\":" << E::FNum(D.stepOverall[1].overshootNoFfPct) << ","
     << "\"logs\":[";

  for (size_t i = 0; i < session->scan.summaries.size(); ++i) {
    const auto& s = session->scan.summaries[i];
    if (i > 0) js << ",";
    js << "{"
       << "\"logIndex\":" << s.logIndex << ","
       << "\"valid\":" << (s.valid ? "true" : "false") << ","
       << "\"craftName\":\"" << E::EscJson(s.craftName) << "\","
       << "\"frameCount\":" << s.frameCount << ","
       << "\"activeFrames\":" << s.activeFrames << ","
       << "\"durationSec\":" << E::FNum(s.durationSec) << ","
       << "\"sampleRateHz\":" << E::FNum(s.sampleRateHz) << ","
       << "\"skipReason\":\"" << E::EscJson(s.skipReason) << "\""
       << "}";
  }
  js << "],\"findings\":[";
  for (size_t i = 0; i < R.findings.size(); ++i) {
    const auto& f = R.findings[i];
    if (i > 0) js << ",";
    js << "{"
       << "\"category\":\"" << E::EscJson(f.category) << "\","
       << "\"severity\":\"" << aeroscope::SeverityName(f.severity) << "\","
       << "\"title\":\"" << E::EscJson(f.title) << "\","
       << "\"evidence\":\"" << E::EscJson(f.evidence) << "\","
       << "\"recommendation\":\"" << E::EscJson(f.recommendation) << "\""
       << "}";
  }
  js << "],\"cliChanges\":[";
  for (size_t i = 0; i < R.cliChanges.size(); ++i) {
    const auto& c = R.cliChanges[i];
    if (i > 0) js << ",";
    js << "{"
       << "\"parameter\":\"" << E::EscJson(c.parameter) << "\","
       << "\"currentValue\":\"" << E::EscJson(c.currentValue) << "\","
       << "\"suggestedValue\":\"" << E::EscJson(c.suggestedValue) << "\","
       << "\"reason\":\"" << E::EscJson(c.reason) << "\""
       << "}";
  }
  js << "],\"nextRoundItems\":[";
  for (size_t i = 0; i < R.nextRoundItems.size(); ++i) {
    if (i > 0) js << ",";
    js << "\"" << E::EscJson(R.nextRoundItems[i]) << "\"";
  }
  js << "]}";

  return StdStringToUtf8Bytes(env, js.str());
}

/**
 * Computes Unified Fused Prescription combining cached AeroScope V2 physics + Pilot Step 2-4 inputs + live FC PIDs.
 */
JNIEXPORT jbyteArray JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeComputeFusedPrescription(
    JNIEnv* env,
    jobject /*thiz*/,
    jlong handle,
    jfloat fallbackNoiseDb,
    jfloat fallbackOvershootPct,
    jint flightStyle,
    jint pilotFeel,
    jint motorTemp,
    jintArray livePids,
    jboolean isFcConnected,
    jboolean jIsZhHant) {
  const bool isZhHant = (jIsZhHant == JNI_TRUE);
  jint pidBuf[9]{45, 80, 40, 47, 84, 46, 45, 80, 0};
  if (livePids != nullptr && env->GetArrayLength(livePids) >= 9) {
    env->GetIntArrayRegion(livePids, 0, 9, pidBuf);
  }
  const int rPid[3] = {pidBuf[0], pidBuf[1], pidBuf[2]};
  const int pPid[3] = {pidBuf[3], pidBuf[4], pidBuf[5]};
  const int yPid[3] = {pidBuf[6], pidBuf[7], pidBuf[8]};

  auto* session = (handle != 0) ? reinterpret_cast<NativeSession*>(handle) : nullptr;
  const bool hasAs = (session != nullptr && session->hasAeroScope);

  const aeroscope::FusedPrescriptionResult res = aeroscope::DiagnosticEngine::ComputeFusedPrescription(
      hasAs,
      hasAs ? &session->logMeta : nullptr,
      hasAs ? &session->dsp : nullptr,
      hasAs ? &session->diag : nullptr,
      fallbackNoiseDb,
      fallbackOvershootPct,
      static_cast<int>(flightStyle),
      static_cast<int>(pilotFeel),
      static_cast<int>(motorTemp),
      rPid,
      pPid,
      yPid,
      isFcConnected == JNI_TRUE,
      isZhHant);

  using E = aeroscope::DiagnosticEngine;
  std::ostringstream js;
  js << "{"
     << "\"hardwareGateBlocked\":" << (res.hardwareGateBlocked ? "true" : "false") << ","
     << "\"hardwareGateMessage\":\"" << E::EscJson(res.hardwareGateMessage) << "\","
     << "\"slidersEnabled\":" << (res.slidersEnabled ? "true" : "false") << ","
     << "\"usesDMax\":" << (res.usesDMax ? "true" : "false") << ","
     << "\"needsSliderApply\":" << (res.needsSliderApply ? "true" : "false") << ","
     << "\"canUsePureMspPid\":" << (res.canUsePureMspPid ? "true" : "false") << ","
     << "\"rootCauseTitle\":\"" << E::EscJson(res.rootCauseTitle) << "\","
     << "\"rootCauseDetail\":\"" << E::EscJson(res.rootCauseDetail) << "\","
     << "\"pilotFeelHint\":\"" << E::EscJson(res.pilotFeelHint) << "\","
     << "\"curRoll\":[" << res.curRollPid[0] << "," << res.curRollPid[1] << "," << res.curRollPid[2] << "],"
     << "\"curPitch\":[" << res.curPitchPid[0] << "," << res.curPitchPid[1] << "," << res.curPitchPid[2] << "],"
     << "\"curYaw\":[" << res.curYawPid[0] << "," << res.curYawPid[1] << "," << res.curYawPid[2] << "],"
     << "\"newRoll\":[" << res.newRollPid[0] << "," << res.newRollPid[1] << "," << res.newRollPid[2] << "],"
     << "\"newPitch\":[" << res.newPitchPid[0] << "," << res.newPitchPid[1] << "," << res.newPitchPid[2] << "],"
     << "\"newYaw\":[" << res.newYawPid[0] << "," << res.newYawPid[1] << "," << res.newYawPid[2] << "],"
     << "\"curDMin\":[" << res.curDMin[0] << "," << res.curDMin[1] << "],"
     << "\"newDMin\":[" << res.newDMin[0] << "," << res.newDMin[1] << "],"
     << "\"primaryItems\":[";

  for (size_t i = 0; i < res.primaryItems.size(); ++i) {
    const auto& c = res.primaryItems[i];
    if (i > 0) js << ",";
    js << "{"
       << "\"parameter\":\"" << E::EscJson(c.parameter) << "\","
       << "\"currentValue\":\"" << E::EscJson(c.currentValue) << "\","
       << "\"suggestedValue\":\"" << E::EscJson(c.suggestedValue) << "\","
       << "\"reason\":\"" << E::EscJson(c.reason) << "\","
       << "\"needsSliderApply\":" << (c.needsSliderApply ? "true" : "false")
       << "}";
  }
  js << "],\"optionalItems\":[";
  for (size_t i = 0; i < res.optionalItems.size(); ++i) {
    const auto& c = res.optionalItems[i];
    if (i > 0) js << ",";
    js << "{"
       << "\"parameter\":\"" << E::EscJson(c.parameter) << "\","
       << "\"currentValue\":\"" << E::EscJson(c.currentValue) << "\","
       << "\"suggestedValue\":\"" << E::EscJson(c.suggestedValue) << "\","
       << "\"reason\":\"" << E::EscJson(c.reason) << "\","
       << "\"needsSliderApply\":" << (c.needsSliderApply ? "true" : "false")
       << "}";
  }
  js << "],\"safetyBanners\":[";
  for (size_t i = 0; i < res.safetyBanners.size(); ++i) {
    const auto& b = res.safetyBanners[i];
    if (i > 0) js << ",";
    js << "{"
       << "\"text\":\"" << E::EscJson(b.text) << "\","
       << "\"isDanger\":" << (b.isDanger ? "true" : "false")
       << "}";
  }
  js << "]}";

  return StdStringToUtf8Bytes(env, js.str());
}

// Legacy direct AeroTuneEngine entry kept intact
JNIEXPORT void JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeComputePrescription(
    JNIEnv* env,
    jobject /*thiz*/,
    jfloatArray metricsFloats,
    jint flightStyle,
    jint pilotFeel,
    jint motorTemp,
    jintArray currentPids,
    jintArray outProposedPids) {
  if (metricsFloats == nullptr || currentPids == nullptr || outProposedPids == nullptr) return;
  if (env->GetArrayLength(metricsFloats) < 5 ||
      env->GetArrayLength(currentPids) < 9 ||
      env->GetArrayLength(outProposedPids) < 9) {
    return;
  }

  jfloat mBuf[5]{};
  env->GetFloatArrayRegion(metricsFloats, 0, 5, mBuf);

  jint curBuf[9]{};
  env->GetIntArrayRegion(currentPids, 0, 9, curBuf);

  BlackboxMetrics m{};
  m.maxRateDegSec    = mBuf[0];
  m.stepOvershootPct = mBuf[1];
  m.trackingDelayMs  = mBuf[2];
  m.propwashEnergyDb = mBuf[3];
  m.motorNoiseHighDb = mBuf[4];

  FlightControllerState cur{};
  cur.roll.P  = static_cast<uint8_t>(curBuf[0] & 0xFF);
  cur.roll.I  = static_cast<uint8_t>(curBuf[1] & 0xFF);
  cur.roll.D  = static_cast<uint8_t>(curBuf[2] & 0xFF);
  cur.pitch.P = static_cast<uint8_t>(curBuf[3] & 0xFF);
  cur.pitch.I = static_cast<uint8_t>(curBuf[4] & 0xFF);
  cur.pitch.D = static_cast<uint8_t>(curBuf[5] & 0xFF);
  cur.yaw.P   = static_cast<uint8_t>(curBuf[6] & 0xFF);
  cur.yaw.I   = static_cast<uint8_t>(curBuf[7] & 0xFF);
  cur.yaw.D   = static_cast<uint8_t>(curBuf[8] & 0xFF);

  FlightControllerState next{};
  const auto style = (flightStyle == 0) ? STYLE_CRUISE_GENTLE : STYLE_FREESTYLE_HARD;
  PilotFeel feel = FEEL_LOCKED_IN;
  if (pilotFeel >= 0 && pilotFeel <= 3) {
    feel = static_cast<PilotFeel>(pilotFeel);
  }
  const auto temp = (motorTemp == 0) ? TEMP_COOL_WARM : TEMP_HOT_LOCKED;

  AeroTuneEngine::computePrescription(m, style, feel, temp, cur, next);

  jint outBuf[9]{
      next.roll.P,  next.roll.I,  next.roll.D,
      next.pitch.P, next.pitch.I, next.pitch.D,
      next.yaw.P,   next.yaw.I,   next.yaw.D
  };
  env->SetIntArrayRegion(outProposedPids, 0, 9, outBuf);
}

JNIEXPORT jbyteArray JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeBuildMspV1Packet(
    JNIEnv* env,
    jobject /*thiz*/,
    jint cmd,
    jbyteArray payload) {
  uint8_t inBuf[256]{};
  uint8_t size = 0;
  if (payload != nullptr) {
    const jsize len = env->GetArrayLength(payload);
    size = static_cast<uint8_t>(std::min<jsize>(len, 250));
    if (size > 0) {
      env->GetByteArrayRegion(payload, 0, size, reinterpret_cast<jbyte*>(inBuf));
    }
  }
  uint8_t outBuf[264]{};
  const size_t pktLen = MSPProtocol::buildPacket(static_cast<uint8_t>(cmd & 0xFF), inBuf, size, outBuf);
  jbyteArray result = env->NewByteArray(static_cast<jsize>(pktLen));
  if (result != nullptr) {
    env->SetByteArrayRegion(result, 0, static_cast<jsize>(pktLen), reinterpret_cast<const jbyte*>(outBuf));
  }
  return result;
}

JNIEXPORT jbyteArray JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeBuildMspV2Packet(
    JNIEnv* env,
    jobject /*thiz*/,
    jint cmd,
    jbyteArray payload) {
  std::vector<uint8_t> inBuf;
  uint16_t size = 0;
  if (payload != nullptr) {
    const jsize len = env->GetArrayLength(payload);
    size = static_cast<uint16_t>(std::min<jsize>(len, 4096));
    if (size > 0) {
      inBuf.resize(size);
      env->GetByteArrayRegion(payload, 0, size, reinterpret_cast<jbyte*>(inBuf.data()));
    }
  }
  std::vector<uint8_t> outBuf(9 + size);
  const size_t pktLen = MSPProtocol::buildPacketV2(
      static_cast<uint16_t>(cmd & 0xFFFF),
      size > 0 ? inBuf.data() : nullptr,
      size,
      outBuf.data());
  jbyteArray result = env->NewByteArray(static_cast<jsize>(pktLen));
  if (result != nullptr) {
    env->SetByteArrayRegion(result, 0, static_cast<jsize>(pktLen), reinterpret_cast<const jbyte*>(outBuf.data()));
  }
  return result;
}

JNIEXPORT jint JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeCrc8DvbS2(
    JNIEnv* /*env*/,
    jobject /*thiz*/,
    jint crc,
    jint value) {
  return static_cast<jint>(MSPProtocol::crc8DvbS2(
      static_cast<uint8_t>(crc & 0xFF),
      static_cast<uint8_t>(value & 0xFF)));
}

JNIEXPORT jstring JNICALL
Java_com_aerotune_pocket_jni_AeroTuneNative_nativeSanitizeCraftName(
    JNIEnv* env,
    jobject /*thiz*/,
    jbyteArray payload) {
  FlightControllerState fc{};
  if (payload != nullptr) {
    uint8_t buf[32]{};
    const jsize len = std::min<jsize>(env->GetArrayLength(payload), 32);
    if (len > 0) {
      env->GetByteArrayRegion(payload, 0, len, reinterpret_cast<jbyte*>(buf));
    }
    MSPProtocol::parseNamePayload(buf, static_cast<uint8_t>(len), fc);
  } else {
    MSPProtocol::parseNamePayload(nullptr, 0, fc);
  }
  return env->NewStringUTF(fc.craftName);
}

} // extern "C"
