#pragma once

#include "aeroscope_models.h"
#include <cstdarg>
#include <sstream>

namespace aeroscope {

class DiagnosticEngine {
public:
  struct Thresholds {
    double pwLoHz, pwHiHz;
    double unfWarn, unfCrit, adcWarn;
    double motWarnPct, motCritPct;
    double dWarn, dCrit, dHeadroom;
    double pwWarn, osWarn, latSlowMs;
    double agDegWarn;
  };

  struct ProposalGroup {
    int         priority = 7; // 1=Mech(block), 2=Filter, 3=D, 4=P, 5=FF, 6=TPA, 7=AG/Iterm
    std::string summary;
    bool        needsSliderApply = false;
    std::vector<CliChangeItem> items;
  };

  static Thresholds GetThresholds(CraftClass c) {
    Thresholds t{};
    if (c == CraftClass::Micro) {
      t.pwLoHz = 30; t.pwHiHz = 120; t.unfWarn = 45; t.unfCrit = 70; t.adcWarn = 8.0;
      t.motWarnPct = 3.5; t.motCritPct = 5.5; t.dWarn = 20.0; t.dCrit = 30.0; t.dHeadroom = 12.0;
      t.pwWarn = 25.0; t.osWarn = 15.0; t.latSlowMs = 28.0; t.agDegWarn = 3.0;
    } else if (c == CraftClass::Mid) {
      t.pwLoHz = 25; t.pwHiHz = 90; t.unfWarn = 28; t.unfCrit = 40; t.adcWarn = 5.0;
      t.motWarnPct = 2.5; t.motCritPct = 4.0; t.dWarn = 12.0; t.dCrit = 18.0; t.dHeadroom = 8.0;
      t.pwWarn = 18.0; t.osWarn = 12.0; t.latSlowMs = 22.0; t.agDegWarn = 2.0;
    } else {
      t.pwLoHz = 20; t.pwHiHz = 70; t.unfWarn = 18; t.unfCrit = 25; t.adcWarn = 3.5;
      t.motWarnPct = 1.5; t.motCritPct = 2.5; t.dWarn = 7.5; t.dCrit = 12.0; t.dHeadroom = 5.0;
      t.pwWarn = 12.0; t.osWarn = 10.0; t.latSlowMs = 18.0; t.agDegWarn = 1.5;
    }
    return t;
  }

  static int ClampInt(int v, int lo, int hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
  }

  static std::string Fmt(const char* fmt, ...) {
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return std::string(buf);
  }

  static bool CliAllowedByVersion(const BblLogData& log) {
    return log.isBetaflight && ((log.fwMajor == 4 && log.fwMinor >= 3) || (log.fwMajor >= 2025));
  }

  static int GetHeaderIntDual(const BblLogData& log, const char* k1, const char* k2, int defVal) {
    if (log.hasHeader(k1)) return log.getHeaderInt(k1, defVal);
    if (log.hasHeader(k2)) return log.getHeaderInt(k2, defVal);
    return defVal;
  }

  static std::string GetHeaderKeyDual(const BblLogData& log, const char* k1, const char* k2) {
    if (log.hasHeader(k1)) return k1;
    if (log.hasHeader(k2)) return k2;
    return k1;
  }

  static CliChangeItem MakeCli(
      const std::string& param,
      const std::string& cur,
      const std::string& sug,
      const std::string& reason,
      bool sliderApply = false,
      bool optionalOrtho = false) {
    CliChangeItem c;
    c.parameter            = param;
    c.currentValue         = cur;
    c.suggestedValue       = sug;
    c.reason               = reason;
    c.needsSliderApply     = sliderApply;
    c.isOptionalOrthogonal = optionalOrtho;
    return c;
  }

  static void AddFinding(
      DiagnosticReport& rep,
      const std::string& cat,
      FindingSeverity sev,
      const std::string& title,
      const std::string& ev,
      const std::string& rec) {
    DiagnosticFinding f;
    f.category       = cat;
    f.severity       = sev;
    f.title          = title;
    f.evidence       = ev;
    f.recommendation = rec;
    rep.findings.push_back(std::move(f));
  }

  static DiagnosticReport Evaluate(const BblLogData& log, const DspResult& dsp, bool isZhHant = false) {
    auto L = [isZhHant](const char* en, const char* zh) -> const char* {
      return isZhHant ? zh : en;
    };
    DiagnosticReport rep;
    rep.craftClass        = dsp.detectedClass;
    rep.craftClassLowConf = dsp.classLowConfidence;

    if (!log.scalingSanityOk) {
      rep.healthScore = 0;
      rep.overallGrade = L("E (Scaling Fault)", "E (縮放異常)");
      rep.cliSuppressedReason = L("Scaling sanity check failed; diagnostics and CLI prescription aborted.",
                                  "解碼縮放自檢失敗，已中止診斷與處方輸出。");
      AddFinding(rep, L("Data Integrity", "資料完整性"), FindingSeverity::Critical,
                 L("Scaling sanity check failed; results untrusted",
                   "解碼縮放自檢異常，結果不可採信"),
                 log.scalingSanityMessage,
                 L("Verify blackbox_high_resolution and gyro_scale definitions for this firmware; do not apply changes.",
                   "請檢查此韌體版本的 blackbox_high_resolution 與 gyro_scale 定義，勿據此修改飛控參數。"));
      rep.cliScript = "# Diagnostics aborted due to scaling sanity failure.\r\n";
      rep.summaryText = Fmt(L("%s | Scaling Fault (Aborted)", "%s | 縮放異常 (中止分析)"), log.craftName.c_str());
      rep.compactJson = BuildCompactJson(log, dsp, rep);
      return rep;
    }

    const Thresholds t = GetThresholds(dsp.detectedClass);
    std::vector<ProposalGroup> proposals;
    int score = 100;

    const std::vector<int> ffw = log.getHeaderIntArray("ff_weight");
    const int dynNotchMin   = log.getHeaderInt("dyn_notch_min_hz", 100);
    const int dynNotchMax   = log.getHeaderInt("dyn_notch_max_hz", 600);
    const int dynNotchCount = log.getHeaderInt("dyn_notch_count", 2);
    const int rpmHarmonics  = log.getHeaderInt("rpm_filter_harmonics", 3);
    const int dshotBidir    = log.getHeaderInt("dshot_bidir", 0);
    const bool rpmFilterOn  = (dshotBidir != 0 && rpmHarmonics > 0);
    const int tpaRate       = log.getHeaderInt("tpa_rate", 65);
    const int tpaBp         = log.getHeaderInt("tpa_breakpoint", 1350);
    const int tpaMode       = log.getHeaderInt("tpa_mode", 1);
    const int tpaLowRate    = log.getHeaderInt("tpa_low_rate", 0);
    const int tpaLowBp      = log.getHeaderInt("tpa_low_breakpoint", 1050);
    const int tpaLowAlways  = log.getHeaderInt("tpa_low_always", 0);
    const bool simpPidOn    = log.getHeaderInt("simplified_pids_mode", 0) != 0;
    const bool simpDFiltOn  = log.getHeaderInt("simplified_dterm_filter", 0) != 0;

    const std::string hfLabel = Fmt("150–%.0fHz%s", dsp.highFreqBandHiHz,
                                    dsp.isAliasedHighBand ? L(" (Aliased)", " (含混疊)") : "");

    // --- 1. Data Integrity & Craft Classification ---
    if (log.syncErrorPercent > 0.5) {
      score -= 10;
      AddFinding(rep, L("Data Integrity", "資料完整性"), FindingSeverity::Warn,
                 L("Elevated Blackbox decode sync error rate",
                   "黑盒子解碼同步錯誤偏高"),
                 Fmt(L("Skipped %d sync bytes (%.3f%%), effective sample rate %.1f Hz.",
                       "同步跳過 %d bytes (%.3f%%)，實際採樣率 %.1f Hz。"),
                     log.syncErrorBytes, log.syncErrorPercent, log.sampleRateHz),
                 L("Check FC Flash for write drops or lower blackbox_sample_rate; auto CLI is suppressed for safety.",
                   "請檢查飛控 Flash 是否寫入掉幀或降低 blackbox_sample_rate；為安全起見本次不輸出自動 CLI。"));
    } else {
      std::string gold;
      if (log.hasGoldenCheck) {
        const double gPct = 100.0 * log.goldenMatchCount / std::max(1, log.frameCount);
        gold = (gPct < 80.0)
            ? Fmt(L(", debug_mode=6 match %.1f%% (likely not GYRO_SCALED; not a decode error)",
                    "，debug_mode=6 吻合率僅 %.1f%%（此版本可能非 GYRO_SCALED，非解碼錯誤）"), gPct)
            : Fmt(L(", debug_mode=6 golden match %.2f%% (max_diff=%d)",
                    "，debug_mode=6 黃金驗證 %.2f%% 吻合 (max_diff=%d)"), gPct, log.goldenMaxDiff);
      }
      AddFinding(rep, L("Data Integrity", "資料完整性"), FindingSeverity::Pass,
                 Fmt(L("Clean decode with zero sync drift (Class: %s%s)",
                       "解碼精準零錯位（機型判定：%s%s）"),
                     CraftClassName(dsp.detectedClass),
                     dsp.classLowConfidence ? L(" · Low Conf", "・低信心") : ""),
                 Fmt(L("Decoded %d frames, sync error %.4f%%, sample rate %.1f Hz%s%s.",
                       "解碼 %d 幀，同步誤差 %.4f%%，採樣率 %.1f Hz%s%s。"),
                     log.frameCount, log.syncErrorPercent, log.sampleRateHz, gold.c_str(),
                     log.highResolution ? L(", High-Res=ON (/10 applied)", "，High-Res=ON(已還原/10)") : ""),
                 Fmt(L("Applied %s thresholds (Propwash %.0f–%.0fHz, HF band %s).",
                       "已自動套用 %s 機型門檻（洗槳帶 %.0f–%.0fHz，高頻評估帶 %s）。"),
                     CraftClassName(dsp.detectedClass), t.pwLoHz, t.pwHiHz, hfLabel.c_str()));
    }

    if (dsp.activeFlightSec < 0.5) {
      score -= 25;
      AddFinding(rep, L("Data Integrity", "資料完整性"), FindingSeverity::Critical,
                 L("No active flight segment detected (bench idle or truncated log)",
                   "無有效飛行區段（全程地面怠速或檔案過早截斷）"),
                 Fmt(L("Active flight only %.2fs (total span %.2fs).",
                       "有效飛行時間僅 %.2f 秒（總長 %.2f 秒）。"),
                     dsp.activeFlightSec, log.totalDurationSec),
                 L("Verify Blackbox flash was not full and record at least 30s of airborne flight.",
                   "請確認飛控 Flash 是否已滿，起飛後至少錄製 30 秒花飛再分析。"));
    } else if (dsp.activeFlightSec < 20.0) {
      score -= 8;
      AddFinding(rep, L("Data Integrity", "資料完整性"), FindingSeverity::Info,
                 L("Active flight under 20s (reference only; standalone CLI suppressed)",
                   "有效飛行時間不足 20 秒（僅供參考，不自動開立獨立 CLI）"),
                 Fmt(L("Active %.1fs, max setpoint Roll/Pitch %.0f/%.0f deg/s%s.",
                       "有效飛行 %.1f 秒，Roll/Pitch 最大打桿 %.0f/%.0f deg/s%s。"),
                     dsp.activeFlightSec, dsp.axisStats[0].maxSetpointDps, dsp.axisStats[1].maxSetpointDps,
                     dsp.angleModePct > 10.0 ? Fmt(L(", Angle/Horizon %.0f%%", "，Angle/Horizon 佔比 %.0f%%"), dsp.angleModePct).c_str() : ""),
                 L("Record >= 20s of Acro flight with sharp stops/turns to unlock objective CLI prescriptions.",
                   "需 ≥ 20 秒 Acro 飛行且包含急停／變向，才會放行純客觀 CLI 處方。"));
    } else if (dsp.angleModePct > 30.0) {
      AddFinding(rep, L("Data Integrity", "資料完整性"), FindingSeverity::Info,
                 L("Significant Angle/Horizon mode flight detected",
                   "本趟包含高比例 Angle/Horizon 模式飛行"),
                 Fmt(L("Angle/Horizon segments account for %.1f%% of in-air time (excluded from Step Response).",
                       "Angle/Horizon 區段佔空中時間 %.1f%%，階躍響應已自動剔除該區段。"),
                     dsp.angleModePct),
                 L("Use Acro mode for pure PID tuning logs.",
                   "純調 PID 建議使用 Acro 模式錄製。"));
    }

    if (dsp.impactEventCount > 0 || dsp.disarmedExcludedFrames > 0 || dsp.snapOutlierDroppedCount > 0) {
      AddFinding(rep, L("Data Integrity", "資料完整性"), FindingSeverity::Info,
                 Fmt(L("Auto-isolated physical impacts and disarmed frames (%d impact(s))",
                       "已自動隔離物理撞擊與未解鎖區段（撞擊 %d 次）"),
                     dsp.impactEventCount),
                 Fmt(L("Detected %d cross-axis impact(s) (250ms isolation excl. %d frames), Disarm=%d excl. %d frames, dropped %d outlier snap(s) (>85%%).",
                       "偵測跨軸撞擊 %d 次（250ms 隔離窗排除 %d 幀），未解鎖 (Disarm=%d) 排除 %d 幀，剔除極端離群急停事件 (>85%%) %d 次。"),
                     dsp.impactEventCount, dsp.impactExcludedFrames, log.disarmEventCount, dsp.disarmedExcludedFrames, dsp.snapOutlierDroppedCount),
                 L("Bumps, landing bounces, and disarmed segments were excluded from PSD, 2D spectrogram, Step v2, and propwash metrics.",
                   "擦撞、落地彈跳與未解鎖片段皆已從 PSD、熱圖、階躍響應與洗槳統計中排除。"));
    }

    if (!log.hasErpm) {
      AddFinding(rep, L("Data Integrity", "資料完整性"), FindingSeverity::Info,
                 L("Motor eRPM not logged (1P/2P/3P tracking unavailable)",
                   "未記錄馬達 eRPM（無法精準定位 1P/2P/3P 轉頻）"),
                 L("No eRPM[0..3] fields found in log (Bidirectional DShot or RPM debug/fields disabled).",
                   "log 中無 eRPM[0..3] 欄位（可能未開啟雙向 DShot 或關閉了 RPM 黑盒子欄位）。"),
                 L("Enable Bidirectional DShot and keep RPM logging enabled for harmonic tracking and single-motor fault isolation.",
                   "建議開啟 Bidirectional DShot 並保留 RPM 欄位以獲得完整諧波追蹤與單馬達定位。"));
    }

    // --- 2. Mechanical Vibration & Motor Health ---
    bool mechanicalSevere = false;
    const double rUnfHi   = dsp.gyroUnfiltSpec[0].bands[5].rms;
    const double pUnfHi   = dsp.gyroUnfiltSpec[1].bands[5].rms;
    const double maxUnfHi = std::max(rUnfHi, pUnfHi);

    if (!log.hasGyroUnfilt) {
      AddFinding(rep, L("Hardware & Vibration", "硬體與機械震動"), FindingSeverity::Info,
                 L("No unfiltered gyro logged; raw airframe vibration cannot be evaluated",
                   "無原始陀螺儀資料，無法評估機體原始震動"),
                 L("Log lacks both gyroUnfilt and debug_mode=6 (GYRO_SCALED).",
                   "此 log 無 gyroUnfilt 欄位，亦未開啟 debug_mode=6 (GYRO_SCALED)。"),
                 L("Keep Gyro (Unfiltered) enabled on BF 4.5 / 2025+; on BF 4.3/4.4 set debug_mode = GYRO_SCALED.",
                   "BF 4.5 / 2025+ 請保持開啟 Gyro (Unfiltered) 欄位；BF 4.3/4.4 請設 debug_mode = GYRO_SCALED 後重飛。"));
    } else {
      const char* srcDesc = log.usedDebugAsUnfilt ? L(" (via debug_mode=6 fallback)", "（來源：debug_mode=6 回退）") : "";
      if (maxUnfHi >= t.unfWarn) {
        const bool isCrit = (!dsp.isAliasedHighBand) && (maxUnfHi >= t.unfCrit);
        if (isCrit) mechanicalSevere = true;
        score -= isCrit ? 18 : 10;
        const std::string vibInfo = dsp.vibAnalysis.valid
            ? Fmt(L(" Dominant source: %s (1P %.0f%%, 2P/3P %.0f%%%s).",
                    " 主震源分類：%s（1P佔比 %.0f%%，2P/3P佔比 %.0f%%%s）。"),
                  dsp.vibAnalysis.dominantSource.c_str(),
                  dsp.vibAnalysis.share1P * 100.0,
                  dsp.vibAnalysis.share2P3P * 100.0,
                  dsp.vibAnalysis.hasRTrack ? Fmt(", r_track=%.2f", dsp.vibAnalysis.rTrack).c_str() : "")
            : "";
        const std::string motNote = !dsp.vibAnalysis.suspectMotorNote.empty()
            ? (" " + dsp.vibAnalysis.suspectMotorNote + ".")
            : "";
        AddFinding(rep, L("Hardware & Vibration", "硬體與機械震動"), isCrit ? FindingSeverity::Critical : FindingSeverity::Warn,
                   std::string(L("Elevated raw high-frequency airframe vibration", "原始高頻機體震動偏高")) + srcDesc,
                   Fmt(L("gyroUnfilt %s RMS: Roll=%.2f / Pitch=%.2f deg/s (%s limits Warn=%.0f/Crit=%.0f).%s%s",
                         "gyroUnfilt %s RMS：Roll=%.2f / Pitch=%.2f deg/s（%s 門檻 Warn=%.0f/Crit=%.0f）。%s%s"),
                       hfLabel.c_str(), rUnfHi, pUnfHi, CraftClassName(dsp.detectedClass),
                       t.unfWarn, t.unfCrit, vibInfo.c_str(), motNote.c_str()),
                   L("Inspect hardware vibration sources first (replace bent props, check motor bearings/bells, tighten arms & stack screws) before software PID tuning.",
                     "請先處理實體硬體震源（換新槳、檢查馬達軸承/鐘罩、鎖緊機臂與飛塔），勿先靠軟體調 PID 硬壓。"));
        if (isCrit) {
          ProposalGroup pg;
          pg.priority = 1;
          pg.summary  = L("Fix severe mechanical vibration first (PID tuning paused)",
                          "優先修復嚴重機械震動（暫停軟體 PID 調整）");
          proposals.push_back(pg);
        }
      } else {
        const std::string vibInfo = dsp.vibAnalysis.valid
            ? Fmt(L(" Breakdown: %s (1P=%.0f%%, 2P/3P=%.0f%%).",
                    " 主震源結構：%s（1P=%.0f%%，2P/3P=%.0f%%）。"),
                  dsp.vibAnalysis.dominantSource.c_str(),
                  dsp.vibAnalysis.share1P * 100.0,
                  dsp.vibAnalysis.share2P3P * 100.0)
            : "";
        AddFinding(rep, L("Hardware & Vibration", "硬體與機械震動"), FindingSeverity::Pass,
                   std::string(L("Raw airframe high-frequency vibration is clean", "機體原始高頻震動乾淨健康")) + srcDesc,
                   Fmt(L("gyroUnfilt %s RMS: Roll=%.2f / Pitch=%.2f deg/s (limit < %.0f).%s",
                         "gyroUnfilt %s RMS：Roll=%.2f / Pitch=%.2f deg/s（門檻 < %.0f）。%s"),
                       hfLabel.c_str(), rUnfHi, pUnfHi, t.unfWarn, vibInfo.c_str()),
                   L("Frame stiffness and prop/motor balance look healthy.",
                     "機架剛性與動平衡良好。"));
      }

      const double asym = (std::min(rUnfHi, pUnfHi) > 1.0) ? (maxUnfHi / std::min(rUnfHi, pUnfHi)) : 1.0;
      if (asym > 2.2) {
        AddFinding(rep, L("Hardware & Vibration", "硬體與機械震動"), FindingSeverity::Info,
                   Fmt(L("%s axis raw vibration is noticeably higher (inspection note)",
                         "%s 軸原始震動顯著高於另一軸（僅供檢修參考）"),
                       rUnfHi >= pUnfHi ? "Roll" : "Pitch"),
                   Fmt(L("Axis ratio %.2fx (Roll=%.2f, Pitch=%.2f deg/s); 1.5–2.5x asymmetry is normal on deadcat/stretched-X frames.",
                         "雙軸比值 %.2fx（Roll=%.2f, Pitch=%.2f deg/s）；部分機架因前後力臂慣量差異 1.5–2.5x 屬正常範圍。"),
                       asym, rUnfHi, pUnfHi),
                   !dsp.vibAnalysis.suspectMotorNote.empty()
                       ? dsp.vibAnalysis.suspectMotorNote
                       : L("Check screws and props along that axis if accompanied by jello or uneven tracking.",
                           "若伴隨畫面果凍或軸向異常，可重點檢查該軸向螺絲與槳葉。"));
      } else if (!dsp.vibAnalysis.suspectMotorNote.empty() && maxUnfHi < t.unfWarn) {
        AddFinding(rep, L("Hardware & Vibration", "硬體與機械震動"), FindingSeverity::Info,
                   L("Single-motor signature notice", "單顆馬達特徵異常提示"),
                   dsp.vibAnalysis.suspectMotorNote,
                   L("Inspect that motor and prop after landing for minor chips or bearing drag.",
                     "下次落地可順手檢查該顆馬達與對應槳葉是否有細微缺角或阻力偏大。"));
      }
    }
    rep.mechanicalSevere = mechanicalSevere;

    if (dsp.vibAnalysis.valid && dsp.vibAnalysis.fixedResonanceCount > 0) {
      const double fRes = dsp.vibAnalysis.fixedResonanceHz;
      const int sugMin = std::max(60, (static_cast<int>(std::floor(0.8 * fRes / 10.0))) * 10);
      const int sugMax = std::min(800, (static_cast<int>(std::ceil(1.25 * fRes / 10.0))) * 10);
      AddFinding(rep, L("Hardware & Vibration", "硬體與機械震動"), FindingSeverity::Warn,
                 Fmt(L("Fixed frame resonance detected (~%.0f Hz peak, %d ridge(s))",
                       "偵測到固定頻率機架共振（主峰約 %.0f Hz，共 %d 處）"),
                     fRes, dsp.vibAnalysis.fixedResonanceCount),
                 Fmt(L("Stationary ridge across throttle bins accounts for %.0f%% of power >70Hz.",
                       "該共振峰不隨油門／1P 移動，佔 >70Hz 總功率 %.0f%%。"),
                     dsp.vibAnalysis.fixedResonancePowerShare * 100.0),
                 Fmt(L("Check frame & camera mount rigidity; ensure dyn_notch covers %d–%d Hz with dyn_notch_count >= %d.",
                       "檢查機架與鏡頭座鎖固；確保 dyn_notch 範圍涵蓋 %d–%d Hz 且 dyn_notch_count ≥ %d。"),
                     sugMin, sugMax, dsp.vibAnalysis.fixedResonanceCount));
      if (dynNotchMax < sugMax || dynNotchMin > sugMin || dynNotchCount < dsp.vibAnalysis.fixedResonanceCount) {
        ProposalGroup pg;
        pg.priority = 2;
        pg.summary  = Fmt(L("Widen Dynamic Notch to cover %.0fHz frame resonance",
                            "擴大 Dynamic Notch 涵蓋 %.0fHz 機架共振"), fRes);
        if (dynNotchMin > sugMin)
          pg.items.push_back(MakeCli("dyn_notch_min_hz", std::to_string(dynNotchMin), std::to_string(sugMin),
                                     L("Cover lower bound of frame resonance", "涵蓋機架共振頻率下限")));
        if (dynNotchMax < sugMax)
          pg.items.push_back(MakeCli("dyn_notch_max_hz", std::to_string(dynNotchMax), std::to_string(sugMax),
                                     L("Cover upper bound of frame resonance", "涵蓋機架共振頻率上限")));
        if (dynNotchCount < dsp.vibAnalysis.fixedResonanceCount)
          pg.items.push_back(MakeCli("dyn_notch_count", std::to_string(dynNotchCount),
                                     std::to_string(std::min(5, dsp.vibAnalysis.fixedResonanceCount)),
                                     L("Match fixed resonance ridge count", "對應固定共振峰數量")));
        if (!pg.items.empty()) proposals.push_back(pg);
      }
    }

    const double mSpan = std::max(1.0, static_cast<double>(log.motorOutMax - log.motorOutMin));
    const double lrPct = std::fabs(dsp.leftRightDiff) / mSpan * 100.0;
    const double frPct = std::fabs(dsp.frontRearDiff) / mSpan * 100.0;
    double maxSat = 0.0;
    for (int m = 0; m < 4; ++m) {
      if (dsp.motors[m].saturationPct > maxSat) maxSat = dsp.motors[m].saturationPct;
    }

    if (dsp.activeFlightSec >= 0.5 && (lrPct > 6.0 || frPct > 7.0)) {
      score -= 5;
      const char* dir = (frPct >= lrPct)
          ? (dsp.frontRearDiff > 0 ? L("front motors working harder (nose-heavy CG)", "前排負擔較高（重心偏前）")
                                   : L("rear motors working harder (tail-heavy CG)", "後排負擔較高（重心偏後）"))
          : (dsp.leftRightDiff > 0 ? L("left motors working harder", "左側負擔較高")
                                   : L("right motors working harder", "右側負擔較高"));
      AddFinding(rep, L("Hardware & Vibration", "硬體與機械震動"), FindingSeverity::Info,
                 std::string(L("Motor output balance offset: ", "四顆馬達平均出力偏移：")) + dir,
                 Fmt(L("L-R diff %+.1f (%.1f%%), F-R diff %+.1f (%.1f%%), CW-CCW %+.1f.",
                       "左右差 %+.1f (%.1f%%)，前後差 %+.1f (%.1f%%)，CW-CCW 差 %+.1f。"),
                     dsp.leftRightDiff, lrPct, dsp.frontRearDiff, frPct, dsp.cwCcwDiff),
                 L("Shift battery position to center CG; for L-R offset inspect props and motors on that side.",
                   "可微調電池前後位置改善重心；若為左右偏移則檢查單側槳葉或馬達效率。"));
    }
    if (maxSat > 3.0) {
      score -= 5;
      AddFinding(rep, L("Hardware & Vibration", "硬體與機械震動"), FindingSeverity::Warn,
                 L("Motor saturation (>97%) observed in flight", "飛行中出現馬達出力飽和 (>97%)"),
                 Fmt(L("Peak single-motor saturation %.2f%% (engages D-gain safety lock).",
                       "最高單顆馬達飽和比例達 %.2f%%（會鎖定加 D 安全閥）。"), maxSat),
                 L("Check LiPo sag or prop load to prevent authority loss on full-throttle pulls.",
                   "確認電池放電能力或槳葉負載，避免極限拉升時失控。"));
    }

    // --- 3. Gyro Filter, Notch Coverage & Phase Delay ---
    const double rAdcHi   = dsp.gyroAdcSpec[0].bands[5].rms;
    const double pAdcHi   = dsp.gyroAdcSpec[1].bands[5].rms;
    const double maxAdcHi = std::max(rAdcHi, pAdcHi);
    const double rAttHi   = dsp.filterAttenDb[0][5];
    const double pAttHi   = dsp.filterAttenDb[1][5];

    if (dsp.activeFlightSec >= 0.5 && log.hasErpm && !rpmFilterOn && dynNotchMax > 0 && dsp.max1PP90Hz > dynNotchMax * 0.95) {
      const int sugMax = ClampInt((static_cast<int>(std::ceil((dsp.max1PP90Hz + 50.0) / 50.0))) * 50, 200, 1000);
      score -= 8;
      AddFinding(rep, L("Filters & Phase Delay", "濾波器與相位延遲"), FindingSeverity::Warn,
                 L("RPM filter disabled and Dynamic Notch max is below motor 1P",
                   "RPM 濾波未開啟，且 Dynamic Notch 上限低於 1P 轉頻"),
                 Fmt(L("Motor 1P p90 = %.1f Hz while dyn_notch_max_hz = %d Hz.",
                       "馬達 1P p90 = %.1f Hz，但 dyn_notch_max_hz = %d Hz。"), dsp.max1PP90Hz, dynNotchMax),
                 Fmt(L("Enable Bidirectional DShot RPM Filter, or raise dyn_notch_max_hz to %d Hz.",
                       "建議開啟 RPM Filter，或將 dyn_notch_max_hz 上調至 %d Hz。"), sugMax));
      ProposalGroup pg;
      pg.priority = 2;
      pg.summary  = L("Raise Dynamic Notch ceiling to cover motor 1P",
                      "調整 Dynamic Notch 上限以涵蓋 1P 轉頻");
      pg.items.push_back(MakeCli("dyn_notch_max_hz", std::to_string(dynNotchMax), std::to_string(sugMax),
                                 L("Cover motor 1P frequency without RPM filter", "RPM 未開時涵蓋馬達 1P 轉頻")));
      proposals.push_back(pg);
    }

    if (maxAdcHi >= t.adcWarn) {
      score -= 10;
      AddFinding(rep, L("Filters & Phase Delay", "濾波器與相位延遲"), FindingSeverity::Warn,
                 L("High residual HF noise on filtered gyro (gyroADC)",
                   "濾波後陀螺儀 (gyroADC) 高頻殘留偏高"),
                 Fmt(L("gyroADC %s RMS: Roll=%.2f / Pitch=%.2f deg/s (limit < %.1f)%s.",
                       "gyroADC %s RMS：Roll=%.2f / Pitch=%.2f deg/s（門檻 < %.1f）%s。"),
                     hfLabel.c_str(), rAdcHi, pAdcHi, t.adcWarn,
                     log.hasGyroUnfilt ? Fmt(L(", atten %+.1f/%+.1f dB", "，總衰減 %+.1f/%+.1f dB"), rAttHi, pAttHi).c_str() : ""),
                 L("Rule out mechanical damage first; if hardware is clean, tighten gyro filtering by 10–15%.",
                   "優先排查機械震源；若硬體已完好可適度收緊 Gyro 濾波 10–15%。"));
    } else {
      const char* filterDesc = rpmFilterOn ? "RPM Filter + Dynamic Notch" : "Gyro LPF + Dynamic Notch";
      const std::string attDesc = log.hasGyroUnfilt
          ? Fmt(L(" (HF atten Roll %+.1f dB / Pitch %+.1f dB)", "（高頻總衰減 Roll %+.1f dB / Pitch %+.1f dB）"), rAttHi, pAttHi)
          : "";
      AddFinding(rep, L("Filters & Phase Delay", "濾波器與相位延遲"), FindingSeverity::Pass,
                 L("Filtered gyro signal (gyroADC) is clean", "濾波後陀螺儀訊號乾淨"),
                 Fmt(L("gyroADC %s RMS: Roll=%.2f / Pitch=%.2f deg/s%s; Est. D-path phase delay (@%.0fHz): Low %.2fms (Gyro %.2f + D %.2f + RPM %.2f + Dyn %.2f) / Mid %.2fms / High %.2fms.",
                       "gyroADC %s RMS：Roll=%.2f / Pitch=%.2f deg/s%s；D 路徑估計相位延遲 (@%.0fHz)：低油門 %.2fms (Gyro %.2f + D %.2f + RPM %.2f + Dyn %.2f) / 中 %.2fms / 高 %.2fms。"),
                     hfLabel.c_str(), rAdcHi, pAdcHi, attDesc.c_str(), dsp.filterDelay.evalFreqHz,
                     dsp.filterDelay.lowThrTotalMs, dsp.filterDelay.lowThrGyroMs, dsp.filterDelay.lowThrDtermMs,
                     dsp.filterDelay.lowThrRpmNotchMs, dsp.filterDelay.lowThrDynNotchMs,
                     dsp.filterDelay.midThrTotalMs, dsp.filterDelay.highThrTotalMs),
                 Fmt(L("%s performing well; D mode: %s.", "%s 濾波表現良好；目前 D 模式：%s。"),
                     filterDesc, dsp.filterDelay.isDynamicD ? L("Dynamic D_max", "動態 D_max") : L("Fixed D", "固定 D")));
    }

    // --- 4. D-Term Noise & Motor HF Thermal Safety Valve ---
    const double rDHi   = dsp.axisDSpec[0].bands[5].rms;
    const double pDHi   = dsp.axisDSpec[1].bands[5].rms;
    const double maxDHi = std::max(rDHi, pDHi);
    const bool dHasHeadroom = log.hasAxisD && (maxDHi < t.dHeadroom) && (dsp.maxMotorHfRmsPct < t.motWarnPct);
    const bool dTermHigh    = log.hasAxisD && (maxDHi >= t.dWarn);
    const bool motorHfHigh  = (dsp.maxMotorHfRmsPct >= t.motWarnPct);

    if (!log.hasAxisD) {
      AddFinding(rep, L("D-Term & Motor Heat", "D-Term 與馬達溫升"), FindingSeverity::Info,
                 L("axisD not logged (D-gain safety valve locked)",
                   "未記錄 axisD 欄位（加 D 安全閥已自動鎖定）"),
                 Fmt(L("Motor HF output RMS = %.2f%% full scale (Warn limit = %.1f%%).",
                       "馬達高頻輸出 RMS = %.2f%% 量程（門檻 Warn=%.1f%%）。"), dsp.maxMotorHfRmsPct, t.motWarnPct),
                 L("Keep PID fields enabled in Blackbox settings to monitor D-term noise headroom.",
                   "請在黑盒子設定保持 PID 欄位開啟，以便完整監測 D-term 噪聲餘裕。"));
    } else if (dTermHigh || (motorHfHigh && !dsp.isAliasedHighBand)) {
      const bool isCrit = (!dsp.isAliasedHighBand) && (maxDHi >= t.dCrit || dsp.maxMotorHfRmsPct >= t.motCritPct);
      score -= isCrit ? 14 : 7;
      AddFinding(rep, L("D-Term & Motor Heat", "D-Term 與馬達溫升"), isCrit ? FindingSeverity::Critical : FindingSeverity::Warn,
                 isCrit ? L("Excessive D-Term / motor HF noise (motor overheat risk, D boost locked)",
                            "D-Term 與馬達高頻噪聲過高（燙馬達風險，已鎖死加 D）")
                        : L("Elevated D-Term or motor HF noise (finger-check motor temp after landing)",
                            "D-Term 或馬達高頻噪聲偏高（請落地摸馬達溫度）"),
                 Fmt(L("axisD %s RMS: Roll=%.2f / Pitch=%.2f (limits %.1f/%.1f); Max motor HF %.2f%% (limits %.1f/%.1f%%).",
                       "axisD %s RMS：Roll=%.2f / Pitch=%.2f（門檻 %.1f/%.1f）；馬達高頻輸出最高 %.2f%%（門檻 %.1f/%.1f%%）。"),
                     hfLabel.c_str(), rDHi, pDHi, t.dWarn, t.dCrit, dsp.maxMotorHfRmsPct, t.motWarnPct, t.motCritPct),
                 L("Check props and vibrations first; if motors run warm/hot, tighten D-term filtering by 10–15%.",
                   "先檢查槳葉與震源；若硬體正常且馬達微燙，建議收緊 D-term 濾波 10–15% 保護馬達。"));
      ProposalGroup pg;
      if (BuildDFilterProposal(log, simpDFiltOn, -12,
                               L("Tighten D-term filter to reduce motor heat & HF noise",
                                 "收緊 D-term 濾波降低馬達發熱與高頻噪聲"),
                               pg, isZhHant)) {
        proposals.push_back(pg);
      }
    } else if (motorHfHigh && dsp.isAliasedHighBand) {
      AddFinding(rep, L("D-Term & Motor Heat", "D-Term 與馬達溫升"), FindingSeverity::Info,
                 L("axisD is safe; motor HF ripple slightly elevated (includes low-rate aliasing)",
                   "axisD 處於安全範圍，僅馬達高頻紋波略高（含低採樣混疊）"),
                 Fmt(L("axisD %s RMS: Roll=%.2f / Pitch=%.2f (< %.1f limit); motor HF %.2f%% (%.1f%% limit; contains aliased energy at %.0fHz logging).",
                       "axisD %s RMS：Roll=%.2f / Pitch=%.2f（低於門檻 %.1f）；馬達高頻輸出 %.2f%%（門檻 %.1f%%，因採樣 %.0fHz 含混疊能量）。"),
                     hfLabel.c_str(), rDHi, pDHi, t.dWarn, dsp.maxMotorHfRmsPct, t.motWarnPct, log.sampleRateHz),
                 L("No tighter filter needed if motors are cool to touch; log at 2 kHz for clearer separation.",
                   "若落地手摸馬達不燙則無需收緊濾波；若需更精準診斷可改用 2 kHz 採樣錄製。"));
    } else {
      AddFinding(rep, L("D-Term & Motor Heat", "D-Term 與馬達溫升"), FindingSeverity::Pass,
                 dHasHeadroom
                     ? L("D-Term & motor HF output very clean (headroom available to relax filters or tune D)",
                         "D-Term 與馬達高頻輸出極乾淨（具備放鬆濾波或微調 D 的餘裕）")
                     : L("D-Term & motor HF output within healthy limits",
                         "D-Term 與馬達高頻輸出處於安全健康區間"),
                 Fmt(L("axisD %s RMS: Roll=%.2f / Pitch=%.2f (headroom < %.1f); max motor HF %.2f%% (limit < %.1f%%).",
                       "axisD %s RMS：Roll=%.2f / Pitch=%.2f（餘裕線 < %.1f）；馬達高頻輸出最高 %.2f%%（門檻 < %.1f%%）。"),
                     hfLabel.c_str(), rDHi, pDHi, t.dHeadroom, dsp.maxMotorHfRmsPct, t.motWarnPct),
                 dHasHeadroom
                     ? L("Plenty of thermal headroom; D-filter can be relaxed slightly to reduce propwash delay.",
                         "馬達冷卻餘裕充沛，若遇洗槳可安全微放 D 濾波降低相位延遲。")
                     : L("Noise and thermal levels are well controlled.", "噪聲與溫升控制良好。"));
    }

    const bool dSafetyBaseOk = log.hasAxisD && dHasHeadroom && (maxAdcHi < t.adcWarn) && (maxSat < 3.0) && !mechanicalSevere;

    // --- 5. Step Response v2 & FF Separation ---
    if (dsp.activeFlightSec >= 5.0) {
      bool rollUnderDamped = false, pitchUnderDamped = false;
      bool rollSoft = false, pitchSoft = false;
      bool ffBoostTooHigh = false;

      for (int a = 0; a < 2; ++a) {
        const StepResponseCurve& sr = dsp.stepOverall[a];
        const char* ax = (a == 0) ? "Roll" : "Pitch";
        if (!sr.valid || sr.grade == StepQualityGrade::Invalid) {
          AddFinding(rep, L("PID Step Response (v2)", "PID 階躍響應 (Step v2)"), FindingSeverity::Info,
                     Fmt(L("Insufficient %s stick excitation for step response",
                           "%s 軸有效激勵不足，未產生階躍響應"), ax),
                     Fmt(L("Valid windows: %d (need >= 4 non-saturated Acro windows); cross-corr delay %.1f ms.",
                           "有效視窗 %d（至少需 4 個非飽和 Acro 激勵視窗），交叉相關延遲 %.1f ms。"),
                         sr.windowCount, dsp.axisStats[a].trackingDelayMs),
                     L("Perform a few crisp snap rolls/flips with sudden stops on your next flight.",
                       "下次試飛多做幾次俐落的翻滾／急停即可建立完整階躍曲線。"));
          continue;
        }

        const std::string qualStr = Fmt(L("Grade %s (n=%d, trim %d, f_trust=%.0fHz, coh=%.2f, NonCausal=%.2f)",
                                          "等級 %s（n=%d，修剪 %d，f_trust=%.0fHz，γ²=%.2f，NonCausal=%.2f）"),
                                        StepGradeName(sr.grade), sr.windowCount, sr.trimmedWindows,
                                        sr.fTrustHz, sr.meanCoh, sr.nonCausal);
        if (sr.grade == StepQualityGrade::C) {
          AddFinding(rep, L("PID Step Response (v2)", "PID 階躍響應 (Step v2)"), FindingSeverity::Info,
                     Fmt(L("%s step response is Grade C (plot reference only; excluded from overshoot judgment)",
                           "%s 軸階躍曲線僅達等級 C（僅供曲線參考，不作過衝判定）"), ax),
                     Fmt(L("%s; insufficient HF stick energy/coherence (need f_trust >= 22Hz & coh >= 0.50); OS=%.1f%% / OS0=%.1f%% may include truncation ringing.",
                           "%s；高頻激勵或可信頻寬不足（需達 f_trust ≥ 22Hz 且 γ² ≥ 0.50），T/T0 峰值（OS=%.1f%% / OS0=%.1f%%）可能含低相干截斷振鈴。"),
                         qualStr.c_str(), sr.overshootPct, sr.overshootNoFfPct),
                     L("Fly sharp Acro snap rolls/flips or resolve heavy propwash so step quality reaches Grade B+ before tuning overshoot.",
                       "若需精準評估 PID 阻尼，請飛一趟包含俐落翻滾／急停（Snap Roll / Flip）的 Acro 測試，或先排除洗槳擾動使品質達等級 B 以上。"));
          continue;
        }

        const bool canPrescribeAxis = (sr.grade >= StepQualityGrade::B);
        if (sr.ffSeparated) {
          const double os   = sr.overshootPct;
          const double os0  = sr.overshootNoFfPct;
          const double lat0 = sr.latencyNoFfMs;

          if (os0 > t.osWarn) {
            score -= 7;
            if (a == 0) rollUnderDamped = canPrescribeAxis;
            else pitchUnderDamped = canPrescribeAxis;
            AddFinding(rep, L("PID Step Response (v2)", "PID 階躍響應 (Step v2)"), FindingSeverity::Warn,
                       Fmt(L("%s feedback-only step (T0) shows true underdamped overshoot",
                             "%s 軸純回授 (去 FF) 呈現真欠阻尼過衝"), ax),
                       Fmt(L("T0 (no FF): Peak=%.2f (OS0=%.1f%% > %.0f%%), Lat0=%.1fms; T (w/ FF): OS=%.1f%%. %s.",
                             "T0(去FF)：Peak=%.2f (OS0=%.1f%% > %.0f%%)，Lat0=%.1fms；T(含FF)：OS=%.1f%%。%s。"),
                           sr.peakNoFfValue, os0, t.osWarn, lat0, os, qualStr.c_str()),
                       dSafetyBaseOk
                           ? L("D-noise and motor safety gates pass; raise D gain (+6–8%) for stronger damping.",
                               "馬達與 D 噪聲安全閥通過，可適度提高 D 增益 (+6~8%) 增強阻尼。")
                           : L("Blocked by noise/saturation safety valve; slightly lower P gain (-7%) to curb overshoot.",
                               "受限噪聲/飽和安全閥，建議改微降 P 增益 (-7%) 抑制過衝。"));
          } else if (os > t.osWarn && os0 <= t.osWarn && (os - os0) >= 5.0) {
            score -= 4;
            if (canPrescribeAxis) ffBoostTooHigh = true;
            AddFinding(rep, L("PID Step Response (v2)", "PID 階躍響應 (Step v2)"), FindingSeverity::Info,
                       Fmt(L("%s overshoot comes from Feedforward kick (not P/D underdamping)",
                             "%s 軸過衝來自 Feedforward 前衝（非 P/D 欠阻尼）"), ax),
                       Fmt(L("T (w/ FF) OS=%.1f%%, but stripped feedback T0 OS0=%.1f%% (normal <= %.0f%%), delta %.1f%%. %s.",
                             "T(含FF) OS=%.1f%%，但剝離 FF 後 T0 OS0=%.1f%%（正常 ≤ %.0f%%），差值 %.1f%%。%s。"),
                           os, os0, t.osWarn, os - os0, qualStr.c_str()),
                       L("Leave P/D alone (avoid unnecessary D heat); reduce feedforward_boost (-5) if initial kick feels twitchy.",
                         "無需動 P/D（避免誤加 D 燙馬達）；若覺得起手太衝可微降 feedforward_boost (-5) 或 FF 增益。"));
          } else if (os0 < 2.0 && lat0 > t.latSlowMs) {
            score -= 5;
            if (a == 0) rollSoft = canPrescribeAxis;
            else pitchSoft = canPrescribeAxis;
            AddFinding(rep, L("PID Step Response (v2)", "PID 階躍響應 (Step v2)"), FindingSeverity::Info,
                       Fmt(L("%s feedback response is soft / slightly overdamped",
                             "%s 軸純回授響應偏軟／略慢（過阻尼）"), ax),
                       Fmt(L("T0 (no FF): OS0=%.1f%%, Lat0=%.1fms (limit > %.0fms), Steady=%.2f. %s.",
                             "T0(去FF)：OS0=%.1f%%，Lat0=%.1fms（門檻 > %.0fms），Steady=%.2f。%s。"),
                           os0, lat0, t.latSlowMs, sr.steadyGainNoFf, qualStr.c_str()),
                       L("Raise P gain (+6–8%) to sharpen tracking responsiveness.",
                         "可適度提高 P 增益 (+6~8%) 提升跟手俐落度。"));
          } else {
            AddFinding(rep, L("PID Step Response (v2)", "PID 階躍響應 (Step v2)"), FindingSeverity::Pass,
                       Fmt(L("%s step response is crisp and well damped",
                             "%s 軸階躍響應跟手且阻尼平衡佳"), ax),
                       Fmt(L("T0 (no FF): Peak=%.2f (OS0=%.1f%%), Lat0=%.1fms, Settling=%.0fms; T (w/ FF): OS=%.1f%%. %s.",
                             "T0(去FF)：Peak=%.2f (OS0=%.1f%%)，Lat0=%.1fms，Settling=%.0fms；T(含FF)：OS=%.1f%%。%s。"),
                           sr.peakNoFfValue, os0, lat0, sr.settlingNoFfMs, os, qualStr.c_str()),
                       L("P/D and Feedforward balance looks spot-on; keep current settings.",
                         "P/D 與 Feedforward 搭配良好，維持現狀即可。"));
          }
        } else {
          const bool ffActive = (static_cast<int>(ffw.size()) > a && ffw[static_cast<size_t>(a)] > 0) ||
                                (dsp.axisStats[a].fRms > 0.25 * dsp.axisStats[a].pRms);
          if (sr.overshootPct > t.osWarn && ffActive) {
            AddFinding(rep, L("PID Step Response (v2)", "PID 階躍響應 (Step v2)"), FindingSeverity::Info,
                       Fmt(L("%s shows overshoot but FF could not be separated (objective P/D prescription withheld)",
                             "%s 軸出現過衝但無法剝離 FF（不開立客觀 P/D 處方）"), ax),
                       Fmt(L("T (w/ FF) OS=%.1f%%, FF/P RMS ratio = %.2f. %s.",
                             "T(含FF) OS=%.1f%%，FF/P RMS 比 = %.2f。%s。"),
                           sr.overshootPct, dsp.axisStats[a].fRms / std::max(1e-6, dsp.axisStats[a].pRms), qualStr.c_str()),
                       L("Keep axisF enabled in Blackbox logs so FF kick isn't misdiagnosed as D shortage.",
                         "為避免誤將 FF 前衝當成欠阻尼而誤加 D，請保留 axisF 欄位。"));
          } else {
            AddFinding(rep, L("PID Step Response (v2)", "PID 階躍響應 (Step v2)"), FindingSeverity::Pass,
                       Fmt(L("%s step response is smooth (FF not separated)",
                             "%s 軸階躍響應平穩（未分離 FF）"), ax),
                       Fmt(L("Peak=%.2f (OS=%.1f%%), Lat=%.1fms. %s.",
                             "Peak=%.2f (OS=%.1f%%)，Lat=%.1fms。%s。"),
                           sr.peakValue, sr.overshootPct, sr.latencyMs, qualStr.c_str()),
                       L("Overall tracking looks steady.", "整體追蹤穩定。"));
          }
        }
      }

      if (rollUnderDamped || pitchUnderDamped) {
        ProposalGroup pg;
        if (dSafetyBaseOk) {
          if (BuildDGainProposal(log, simpPidOn, rollUnderDamped, pitchUnderDamped, 7, pg, isZhHant)) proposals.push_back(pg);
        } else {
          if (BuildPGainProposal(log, simpPidOn, rollUnderDamped, pitchUnderDamped, -7, pg, isZhHant)) proposals.push_back(pg);
        }
      } else if (rollSoft || pitchSoft) {
        ProposalGroup pg;
        if (BuildPGainProposal(log, simpPidOn, rollSoft, pitchSoft, 7, pg, isZhHant)) proposals.push_back(pg);
      }

      if (ffBoostTooHigh) {
        const std::string boostKey = GetHeaderKeyDual(log, "feedforward_boost", "ff_boost");
        const int curBoost = GetHeaderIntDual(log, "feedforward_boost", "ff_boost", 15);
        if (curBoost >= 5) {
          ProposalGroup pg;
          pg.priority = 5;
          pg.summary  = L("Reduce Feedforward Boost to tame initial kick overshoot",
                          "降低 Feedforward Boost 以消除起手前衝");
          pg.items.push_back(MakeCli(boostKey, std::to_string(curBoost),
                                     std::to_string(ClampInt(curBoost - 5, 0, 50)),
                                     L("Reduce FF-induced initial overshoot", "降低 FF 造成的起手過衝")));
          proposals.push_back(pg);
        }
      }
    }

    // --- 6. Quiet-Stick Propwash & TPA Segment Analysis ---
    if (dsp.activeFlightSec >= 5.0) {
      const double maxPwP90 = std::max(dsp.axisStats[0].propwashP90Dps, dsp.axisStats[1].propwashP90Dps);
      const int minQWin = std::min(dsp.axisStats[0].quietPropwashWinCount, dsp.axisStats[1].quietPropwashWinCount);
      if (minQWin >= 4 && maxPwP90 > t.pwWarn) {
        score -= 9;
        std::string rec = L("Inspect D-filter phase delay and dynamic damping settings.",
                            "優先檢查 D 濾波相位延遲與動態阻尼設定。");
        if (dHasHeadroom && dsp.filterDelay.lowThrDtermMs >= 2.0) {
          rec = Fmt(L("D noise has ample headroom and low-throttle D-filter delay is %.2f ms (@%.0fHz); relaxing D filter +10%% reduces phase lag and improves propwash.",
                      "目前 D 噪聲有充沛餘裕且低油門 D 濾波延遲達 %.2f ms (@%.0fHz)，建議將 D 濾波放寬 +10%% 縮短相位延遲，可顯著改善洗槳。"),
                    dsp.filterDelay.lowThrDtermMs, dsp.filterDelay.evalFreqHz);
          ProposalGroup pg;
          if (BuildDFilterProposal(log, simpDFiltOn, 10,
                                   L("Relax D-term filter +10% to reduce phase delay on propwash",
                                     "放寬 D-term 濾波 +10% 縮短相位延遲改善洗槳"),
                                   pg, isZhHant)) {
            proposals.push_back(pg);
          }
        } else if (!dsp.filterDelay.isDynamicD && dSafetyBaseOk) {
          rec += L(" Currently using fixed D (no D_max); modest D_max boost can sharpen descent damping.",
                   " 目前為固定 D（無 D_max），亦可考慮開啟小幅 D_max 強化下切瞬間阻尼。");
        }
        AddFinding(rep, L("Propwash", "洗槳 (Propwash)"), FindingSeverity::Warn,
                   Fmt(L("Notable quiet-stick propwash oscillation (%.0f–%.0fHz)",
                         "靜桿洗槳帶 (%.0f–%.0fHz) 出現可感震盪"), t.pwLoHz, t.pwHiHz),
                   Fmt(L("Quiet-stick p90: Roll=%.1f / Pitch=%.1f deg/s (limit > %.0f); Low/Mid/High thr p90: R=%.1f/%.1f/%.1f, P=%.1f/%.1f/%.1f.",
                         "靜桿視窗洗槳 p90：Roll=%.1f / Pitch=%.1f deg/s（門檻 > %.0f）；低/中/高油門 p90：R=%.1f/%.1f/%.1f，P=%.1f/%.1f/%.1f。"),
                       dsp.axisStats[0].propwashP90Dps, dsp.axisStats[1].propwashP90Dps, t.pwWarn,
                       dsp.axisStats[0].propwashLowThrP90, dsp.axisStats[0].propwashMidThrP90, dsp.axisStats[0].propwashHighThrP90,
                       dsp.axisStats[1].propwashLowThrP90, dsp.axisStats[1].propwashMidThrP90, dsp.axisStats[1].propwashHighThrP90),
                   rec);
      } else if (minQWin >= 4) {
        AddFinding(rep, L("Propwash", "洗槳 (Propwash)"), FindingSeverity::Pass,
                   Fmt(L("Quiet-stick propwash band (%.0f–%.0fHz) is clean",
                         "靜桿洗槳帶 (%.0f–%.0fHz) 控制乾淨穩定"), t.pwLoHz, t.pwHiHz),
                   Fmt(L("Quiet-stick p90: Roll=%.1f / Pitch=%.1f deg/s (limit <= %.0f across %d/%d windows).",
                         "靜桿視窗洗槳 p90：Roll=%.1f / Pitch=%.1f deg/s（門檻 ≤ %.0f，共 %d/%d 個靜桿視窗）。"),
                       dsp.axisStats[0].propwashP90Dps, dsp.axisStats[1].propwashP90Dps, t.pwWarn,
                       dsp.axisStats[0].quietPropwashWinCount, dsp.axisStats[1].quietPropwashWinCount),
                   L("Propwash damping and filter phase delay look great.",
                     "洗槳阻尼與相位延遲表現優秀。"));
      }

      const std::string tpaLowInfo = (tpaLowRate > 0)
          ? Fmt(L(" (also observed tpa_low_rate=%d, bp=%d, always=%d — info only)",
                  "（另偵測到 tpa_low_rate=%d, bp=%d, always=%d，僅供檢視不自動調整）"),
                tpaLowRate, tpaLowBp, tpaLowAlways)
          : "";
      bool tpaInsufficient = false, tpaExcessive = false;
      std::string tpaEv;
      for (int a = 0; a < 2; ++a) {
        const TpaSegmentMetrics& segL  = dsp.tpaSegments[a][0];
        const TpaSegmentMetrics& segH2 = dsp.tpaSegments[a][2];
        if (segL.windowCount < 3 || segH2.windowCount < 3) continue;

        if ((segL.oscRmsDps > 0.5 && segH2.oscRmsDps / segL.oscRmsDps >= 2.5) || segH2.axisDHfRms >= t.dWarn) {
          tpaInsufficient = true;
          tpaEv = Fmt(L("%s high-throttle H2 oscillation/D-noise elevated (Osc H2=%.1f vs L=%.1f, H2 axisD=%.1f).",
                        "%s 高油門 H2 振盪/D噪聲偏高（Osc H2=%.1f vs L=%.1f，H2 axisD=%.1f）。"),
                      a == 0 ? "Roll" : "Pitch", segH2.oscRmsDps, segL.oscRmsDps, segH2.axisDHfRms);
        } else if (segL.stepGrade >= StepQualityGrade::B && segH2.stepGrade >= StepQualityGrade::B &&
                   segL.latencyNoFfMs > 2.0 && (segH2.latencyNoFfMs / segL.latencyNoFfMs) >= 1.25 &&
                   segH2.axisDHfRms < t.dHeadroom && segH2.motorHfRmsPct < t.motWarnPct) {
          tpaExcessive = true;
          tpaEv = Fmt(L("%s high-throttle H2 noticeably sluggish (Lat0 H2=%.1fms vs L=%.1fms) while HF noise is clean.",
                        "%s 高油門 H2 明顯變鈍（Lat0 H2=%.1fms vs L=%.1fms）且高油門噪聲乾淨。"),
                      a == 0 ? "Roll" : "Pitch", segH2.latencyNoFfMs, segL.latencyNoFfMs);
        }
      }
      if (tpaInsufficient) {
        score -= 6;
        AddFinding(rep, L("TPA High-Throttle Attenuation", "TPA 高油門衰減"), FindingSeverity::Warn,
                   L("Insufficient high-throttle TPA attenuation", "高油門區段 TPA 衰減不足"),
                   tpaEv + Fmt(L(" Current tpa_rate=%d, tpa_breakpoint=%d.", " 目前 tpa_rate=%d, tpa_breakpoint=%d。"), tpaRate, tpaBp) + tpaLowInfo,
                   L("Raise tpa_rate +10 (max 80) or lower tpa_breakpoint by 50 (min 1250).",
                     "建議提高 tpa_rate +10（上限 80）或將 tpa_breakpoint 提前 50（下限 1250）。"));
        ProposalGroup pg;
        pg.priority = 6;
        pg.summary  = L("Increase TPA to suppress high-throttle oscillation",
                        "增強高油門 TPA 壓制高油門發抖");
        pg.items.push_back(MakeCli("tpa_rate", std::to_string(tpaRate),
                                   std::to_string(ClampInt(tpaRate + 10, 0, 80)),
                                   L("Increase high-throttle TPA attenuation to stop shudder",
                                     "提高高油門 TPA 衰減抑制發抖")));
        proposals.push_back(pg);
      } else if (tpaExcessive) {
        AddFinding(rep, L("TPA High-Throttle Attenuation", "TPA 高油門衰減"), FindingSeverity::Info,
                   L("Excessive high-throttle TPA attenuation", "高油門區段 TPA 衰減偏過度"),
                   tpaEv + Fmt(L(" Current tpa_mode=%s, tpa_rate=%d, tpa_breakpoint=%d.",
                                 " 目前 tpa_mode=%s, tpa_rate=%d, tpa_breakpoint=%d。"),
                               tpaMode == 0 ? "PD" : "D", tpaRate, tpaBp) + tpaLowInfo,
                   std::string(L("Lower tpa_rate -10 or raise tpa_breakpoint +50",
                                 "可微降 tpa_rate -10 或延後 tpa_breakpoint +50")) +
                       (tpaMode == 0
                            ? L(" (or switch tpa_mode from PD to D to preserve P authority at full throttle).",
                                "（或將 tpa_mode 從 PD 改為 D 保留高油門跟手度）。")
                            : L(".", "。")));
        ProposalGroup pg;
        pg.priority = 6;
        pg.summary  = L("Relax high-throttle TPA to restore full-throttle authority",
                        "適度放寬高油門 TPA 改善高油門響應");
        pg.items.push_back(MakeCli("tpa_rate", std::to_string(tpaRate),
                                   std::to_string(ClampInt(tpaRate - 10, 0, 80)),
                                   L("Reduce excessive high-throttle TPA attenuation",
                                     "降低過度的 TPA 高油門衰減")));
        proposals.push_back(pg);
      } else if (tpaLowRate > 0) {
        AddFinding(rep, L("TPA High-Throttle Attenuation", "TPA 高油門衰減"), FindingSeverity::Info,
                   L("TPA Configuration Check", "TPA 參數檢視"),
                   Fmt(L("Current tpa_mode=%s, tpa_rate=%d, tpa_breakpoint=%d",
                         "目前 tpa_mode=%s, tpa_rate=%d, tpa_breakpoint=%d"),
                       tpaMode == 0 ? "PD" : "D", tpaRate, tpaBp) + tpaLowInfo,
                   L("No high-throttle oscillation or over-attenuation detected.",
                     "高油門分段未偵測到明顯發抖或過度衰減。"));
      }
    }

    // --- 7. Feedforward / RC Smoothing & Anti-Gravity / I-Term ---
    if (dsp.activeFlightSec >= 5.0 && log.hasAxisF) {
      const double maxFfHf = std::max(dsp.ffRc.ffHfRatio[0], dsp.ffRc.ffHfRatio[1]);
      const std::string rcStr = dsp.ffRc.rcUnresolvable
          ? Fmt(L(">= %.0f Hz (unresolvable)", "≥ %.0f Hz (無法解析)"), log.sampleRateHz)
          : (dsp.ffRc.estimatedRcHz > 10.0
                 ? Fmt(L("%.0f Hz (jitter IQR=%.2f)", "%.0f Hz (抖動IQR=%.2f)"), dsp.ffRc.estimatedRcHz, dsp.ffRc.rcJitterIqrRatio)
                 : L("too few samples", "樣本不足"));
      if (maxFfHf > 0.40) {
        score -= 6;
        const std::string smKey  = GetHeaderKeyDual(log, "feedforward_smooth_factor", "ff_smooth_factor");
        const int smCur          = GetHeaderIntDual(log, "feedforward_smooth_factor", "ff_smooth_factor", 25);
        const std::string jitKey = GetHeaderKeyDual(log, "feedforward_jitter_factor", "ff_jitter_factor");
        const int jitCur         = GetHeaderIntDual(log, "feedforward_jitter_factor", "ff_jitter_factor", 7);
        AddFinding(rep, L("Feedforward & RC Smoothing", "Feedforward 與 RC 平滑"), FindingSeverity::Warn,
                   L("Noticeable Feedforward HF stair-stepping / noise",
                     "Feedforward 出現明顯階梯狀高頻抖動"),
                   Fmt(L("FF HF ratio FFHf: Roll=%.2f / Pitch=%.2f (>0.40); Est. RC link %s, cutoffs=%s.",
                         "FF 高頻能量比 FFHf：Roll=%.2f / Pitch=%.2f (>0.40)；實測 RC 更新率 %s，cutoffs=%s。"),
                       dsp.ffRc.ffHfRatio[0], dsp.ffRc.ffHfRatio[1], rcStr.c_str(), dsp.ffRc.activeSmoothCutoffs.c_str()),
                   L("Raise feedforward_smooth_factor +20 and feedforward_jitter_factor +3.",
                     "建議調高 feedforward_smooth_factor +20 與 feedforward_jitter_factor +3。"));
        ProposalGroup pg;
        pg.priority = 5;
        pg.summary  = L("Smooth Feedforward HF stair-stepping", "平滑 Feedforward 階梯高頻抖動");
        pg.items.push_back(MakeCli(smKey, std::to_string(smCur), std::to_string(ClampInt(smCur + 20, 0, 95)),
                                   L("Smooth FF high-frequency stair-steps", "平滑 FF 高頻階梯抖動")));
        pg.items.push_back(MakeCli(jitKey, std::to_string(jitCur), std::to_string(ClampInt(jitCur + 3, 0, 20)),
                                   L("Reduce micro RC jitter sensitivity", "降低 RC 細微抖動敏感度")));
        proposals.push_back(pg);
      } else if (maxFfHf >= 0.25) {
        const std::string smKey = GetHeaderKeyDual(log, "feedforward_smooth_factor", "ff_smooth_factor");
        const int smCur         = GetHeaderIntDual(log, "feedforward_smooth_factor", "ff_smooth_factor", 25);
        AddFinding(rep, L("Feedforward & RC Smoothing", "Feedforward 與 RC 平滑"), FindingSeverity::Info,
                   L("Mild Feedforward high-frequency stair-stepping", "Feedforward 有輕微高頻階梯"),
                   Fmt(L("FFHf: Roll=%.2f / Pitch=%.2f (0.25–0.40); RC link %s.",
                         "FFHf：Roll=%.2f / Pitch=%.2f (0.25–0.40)；RC 更新率 %s。"),
                       dsp.ffRc.ffHfRatio[0], dsp.ffRc.ffHfRatio[1], rcStr.c_str()),
                   L("Raise feedforward_smooth_factor +10 for smoother HD flow and quieter motors.",
                     "若追求更滑順的畫面與更低馬達底噪，可微調 feedforward_smooth_factor +10。"));
        ProposalGroup pg;
        pg.priority = 5;
        pg.summary  = L("Slightly increase FF smoothing to reduce stair-steps", "微增 FF 平滑係數減少階梯");
        pg.items.push_back(MakeCli(smKey, std::to_string(smCur), std::to_string(ClampInt(smCur + 10, 0, 95)),
                                   L("Mildly smooth FF steps", "輕度平滑 FF 階梯")));
        proposals.push_back(pg);
      } else {
        AddFinding(rep, L("Feedforward & RC Smoothing", "Feedforward 與 RC 平滑"), FindingSeverity::Pass,
                   L("Feedforward curve is smooth without stair-step noise",
                     "Feedforward 曲線滑順無明顯階梯噪聲"),
                   Fmt(L("FFHf: Roll=%.2f / Pitch=%.2f (<0.25); Est. RC link %s, cutoffs=%s.",
                         "FFHf：Roll=%.2f / Pitch=%.2f (<0.25)；實測 RC 更新率 %s，cutoffs=%s。"),
                       dsp.ffRc.ffHfRatio[0], dsp.ffRc.ffHfRatio[1], rcStr.c_str(), dsp.ffRc.activeSmoothCutoffs.c_str()),
                   L("RC Smoothing and Feedforward filtering match well.",
                     "RC Smoothing 與 Feedforward 平滑搭配良好。"));
      }
    }

    if (dsp.agIterm.throttleEventCount >= 3) {
      if (dsp.agIterm.pitchPeakMedDeg >= t.agDegWarn) {
        const int agCur = log.getHeaderInt("anti_gravity_gain", 80);
        const int agNew = dsp.agIterm.pitchOscillating ? ClampInt(agCur - 20, 0, 250) : ClampInt(agCur + 20, 0, 250);
        AddFinding(rep, L("Anti-Gravity & I-Term", "Anti-Gravity 與 I-Term"), FindingSeverity::Warn,
                   dsp.agIterm.pitchOscillating
                       ? L("Excessive Anti-Gravity oscillation on throttle punches", "急油門時出現 Anti-Gravity 過強振盪")
                       : L("Pitch dip/rise on throttle punches (insufficient Anti-Gravity)", "急油門時出現 Pitch 下垂／抬頭 (Anti-Gravity 不足)"),
                   Fmt(L("Across %d throttle punches, median Pitch deflection = %.2f° (limit %.1f°), oscillating=%s.",
                         "擷取 %d 次急油門事件，Pitch 偏移中位數 = %.2f°（門檻 %.1f°），振盪=%s。"),
                       dsp.agIterm.throttleEventCount, dsp.agIterm.pitchPeakMedDeg, t.agDegWarn,
                       dsp.agIterm.pitchOscillating ? L("Yes", "是") : L("No", "否")),
                   Fmt(L("Adjust anti_gravity_gain from %d to %d.", "建議將 anti_gravity_gain 從 %d 調整至 %d。"), agCur, agNew));
        ProposalGroup pg;
        pg.priority = 7;
        pg.summary  = dsp.agIterm.pitchOscillating
            ? L("Lower Anti-Gravity to stop throttle-punch oscillation", "降低 Anti-Gravity 消除急油門振盪")
            : L("Raise Anti-Gravity to stabilize Pitch on throttle punches", "提高 Anti-Gravity 抑制急油門 Pitch 偏移");
        pg.items.push_back(MakeCli("anti_gravity_gain", std::to_string(agCur), std::to_string(agNew),
                                   L("Stabilize Pitch attitude on rapid throttle changes", "穩定急油門 Pitch 姿態")));
        proposals.push_back(pg);
      } else {
        AddFinding(rep, L("Anti-Gravity & I-Term", "Anti-Gravity 與 I-Term"), FindingSeverity::Pass,
                   L("Pitch attitude stays locked on throttle punches", "急油門俯仰姿態鎖定良好"),
                   Fmt(L("Across %d throttle punches, median Pitch deflection is only %.2f° (limit < %.1f°).",
                         "擷取 %d 次急油門事件，Pitch 偏移中位數僅 %.2f°（門檻 < %.1f°）。"),
                       dsp.agIterm.throttleEventCount, dsp.agIterm.pitchPeakMedDeg, t.agDegWarn),
                   L("Anti-Gravity gain is well tuned.", "Anti-Gravity 設定恰當。"));
      }
    }

    if (dsp.agIterm.slowBounceCount >= 2) {
      const int irCut = log.getHeaderInt("iterm_relax_cutoff", 15);
      const int irNew = ClampInt(irCut - 4, 5, 45);
      AddFinding(rep, L("Anti-Gravity & I-Term", "Anti-Gravity 與 I-Term"), FindingSeverity::Warn,
                 L("Slow 100–400ms post-stop bounceback detected (I-term windup)",
                   "急停後出現 100–400ms 慢速回彈（I-term 累積特徵）"),
                 Fmt(L("Detected %d slow bounce event(s), median |DeltaI|/P_peak = %.2f, current iterm_relax_cutoff=%d.",
                       "偵測到 %d 次慢回彈事件，|ΔI|/P_peak 中位比 = %.2f，目前 iterm_relax_cutoff=%d。"),
                     dsp.agIterm.slowBounceCount, dsp.agIterm.slowBounceMedDeltaIRatio, irCut),
                 Fmt(L("Verify iterm_relax = RP and lower iterm_relax_cutoff to %d.",
                       "確認 iterm_relax = RP，並建議將 iterm_relax_cutoff 下調至 %d。"), irNew));
      ProposalGroup pg;
      pg.priority = 7;
      pg.summary  = L("Lower iterm_relax_cutoff to cure slow stop bounce",
                      "下調 iterm_relax_cutoff 抑制急停慢回彈");
      pg.items.push_back(MakeCli("iterm_relax_cutoff", std::to_string(irCut), std::to_string(irNew),
                                 L("Prevent slow I-term windup bounceback", "抑制 I-term 累積慢速回彈")));
      proposals.push_back(pg);
    }

    // --- 8. Final Score & Single-Priority CLI ---
    rep.healthScore = ClampInt(score, 0, 100);
    if (rep.healthScore >= 90) rep.overallGrade = L("A (Excellent)", "A (極佳)");
    else if (rep.healthScore >= 78) rep.overallGrade = L("B (Good)", "B (良好)");
    else if (rep.healthScore >= 62) rep.overallGrade = L("C (Tunable)", "C (可優化)");
    else rep.overallGrade = L("D (Needs Service)", "D (需檢修)");

    const bool dataQualityOk = (log.syncErrorPercent <= 0.5) && (dsp.activeFlightSec >= 20.0);
    if (!CliAllowedByVersion(log)) {
      rep.cliSuppressedReason = Fmt(L("Firmware is not Betaflight 4.3+ / 2025+ (%s); advisory notes only, no objective CLI.",
                                      "韌體非 Betaflight 4.3+ / 2025+ (%s)，僅提供文字建議不輸出客觀 CLI。"),
                                    log.firmware.c_str());
    } else if (!dataQualityOk) {
      rep.cliSuppressedReason = Fmt(L("Data quality gate unmet (active %.1fs needs >=20s, sync error %.3f%% needs <=0.5%%); objective CLI withheld.",
                                      "資料品質門檻未達標（有效飛行 %.1fs 需 ≥20s，同步誤差 %.3f%% 需 ≤0.5%%），暫不自動輸出客觀 CLI。"),
                                    dsp.activeFlightSec, log.syncErrorPercent);
    }

    std::stable_sort(proposals.begin(), proposals.end(), [](const ProposalGroup& a, const ProposalGroup& b) {
      return a.priority < b.priority;
    });

    if (rep.cliSuppressedReason.empty() && !proposals.empty()) {
      const ProposalGroup& top = proposals[0];
      if (top.priority == 1) {
        rep.cliSuppressedReason = L("Severe mechanical vibration detected; inspect physical hardware (props/motors/frame) before applying software CLI.",
                                    "偵測到嚴重機械震動，請優先檢修實體硬體（槳葉／馬達／機架），本次暫不輸出軟體 CLI。");
      } else {
        rep.cliChanges       = top.items;
        rep.needsSliderApply = top.needsSliderApply;
      }
      for (size_t i = 1; i < proposals.size(); ++i) {
        rep.nextRoundItems.push_back(Fmt("[P%d] %s", proposals[i].priority, proposals[i].summary.c_str()));
      }
    } else {
      for (const auto& pg : proposals) {
        rep.nextRoundItems.push_back(Fmt("[P%d] %s", pg.priority, pg.summary.c_str()));
      }
    }

    std::ostringstream cli;
    if (!rep.cliChanges.empty()) {
      cli << "# AeroScope V2 single-priority prescription. Verify active PID profile first.\r\n";
      for (const auto& c : rep.cliChanges) {
        cli << "set " << c.parameter << " = " << c.suggestedValue << "\r\n";
      }
      if (rep.needsSliderApply) cli << "simplified_tuning apply\r\n";
      cli << "save\r\n";
    } else if (!rep.cliSuppressedReason.empty()) {
      cli << "# CLI suppressed: check diagnostic summary in report above.\r\n";
    } else {
      cli << "# No parameter change suggested. Current tune is healthy.\r\n";
    }
    rep.cliScript = cli.str();

    rep.summaryText = Fmt(L("%s [%s] | Health %d/100 (%s) | Active %.1fs | Rate %.0fHz",
                            "%s [%s] | 健康分 %d/100 (%s) | 有效飛行 %.1fs | 採樣 %.0fHz"),
                          log.craftName.c_str(), CraftClassName(dsp.detectedClass),
                          rep.healthScore, rep.overallGrade.c_str(),
                          dsp.activeFlightSec, log.sampleRateHz);
    rep.compactJson = BuildCompactJson(log, dsp, rep);
    return rep;
  }

  // ===========================================================================
  // UNIFIED FUSION ENGINE: AeroScope V2 Physics x Pocket AeroTune Pilot Inputs
  // ===========================================================================
  static FusedPrescriptionResult ComputeFusedPrescription(
      bool hasFullAeroScope,
      const BblLogData* logPtr,
      const DspResult* dspPtr,
      const DiagnosticReport* diagPtr,
      float fallbackStreamNoiseDb,
      float fallbackStreamOvershootPct,
      int flightStyle, // 0 = Gentle Cruise, 1 = Hard Freestyle
      int pilotFeel,   // 0 = Bounceback, 1 = Sloppy/Delay, 2 = Bad Propwash, 3 = Locked-In OK
      int motorTemp,   // 0 = Cool/Warm OK, 1 = HOT! Lock D
      const int liveRollPid[3],
      const int livePitchPid[3],
      const int liveYawPid[3],
      bool isFcConnected,
      bool isZhHant = false) {
    auto L = [isZhHant](const char* en, const char* zh) -> const char* {
      return isZhHant ? zh : en;
    };
    FusedPrescriptionResult out;
    const bool isCruise = (flightStyle == 0);
    const bool motorHot = (motorTemp != 0);

    // Baseline PIDs: prefer live USB FC PIDs when connected; otherwise BBL header PIDs if available
    for (int i = 0; i < 3; ++i) {
      out.curRollPid[i]  = liveRollPid[i];
      out.curPitchPid[i] = livePitchPid[i];
      out.curYawPid[i]   = liveYawPid[i];
    }

    if (!isFcConnected && hasFullAeroScope && logPtr != nullptr) {
      const auto rH = logPtr->getHeaderIntArray("rollPID");
      const auto pH = logPtr->getHeaderIntArray("pitchPID");
      const auto yH = logPtr->getHeaderIntArray("yawPID");
      if (rH.size() >= 3) { out.curRollPid[0] = rH[0]; out.curRollPid[1] = rH[1]; out.curRollPid[2] = rH[2]; }
      if (pH.size() >= 3) { out.curPitchPid[0] = pH[0]; out.curPitchPid[1] = pH[1]; out.curPitchPid[2] = pH[2]; }
      if (yH.size() >= 3) { out.curYawPid[0] = yH[0]; out.curYawPid[1] = yH[1]; out.curYawPid[2] = yH[2]; }
    }

    for (int i = 0; i < 3; ++i) {
      out.newRollPid[i]  = out.curRollPid[i];
      out.newPitchPid[i] = out.curPitchPid[i];
      out.newYawPid[i]   = out.curYawPid[i];
    }

    if (hasFullAeroScope && logPtr != nullptr) {
      const bool hasDMaxHdr = logPtr->hasHeader("d_max") && !logPtr->hasHeader("d_min");
      out.usesDMax = hasDMaxHdr;
      const auto dm = logPtr->getHeaderIntArray(hasDMaxHdr ? "d_max" : "d_min");
      if (dm.size() >= 2) {
        out.curDMin[0] = out.newDMin[0] = dm[0];
        out.curDMin[1] = out.newDMin[1] = dm[1];
      }
      out.slidersEnabled = (logPtr->getHeaderInt("simplified_pids_mode", 0) != 0);
    }

    // Fallback path when no AeroScope BBL session is loaded yet
    if (!hasFullAeroScope || logPtr == nullptr || dspPtr == nullptr || diagPtr == nullptr) {
      out.pilotFeelHint = L(
          "No Blackbox evaluation loaded yet; preview uses conservative fallback tuning (±11% cap).",
          "尚未載入黑盒子深度報告，目前以基礎保守模式 (±11% 限制) 計算 PID 預覽。");
      const bool allowBoostD = (!motorHot) && (fallbackStreamNoiseDb < 45.0f);
      if (motorHot) {
        out.safetyBanners.push_back(SafetyBanner{
            L("[Motor Thermal Lock] Motors felt hot: D-gain boost & filter relaxation locked out; cooling via lower P/D.",
              "【馬達溫度安全鎖】手摸馬達燙手：已強制鎖死禁止上調 D 與放寬濾波，改以降 P/D 降溫！"),
            true});
      } else if (fallbackStreamNoiseDb >= 45.0f) {
        out.safetyBanners.push_back(SafetyBanner{
            Fmt(L("[HF Noise Lock] Motor HF noise >= 45 dB (%.1f dB): D-gain boost locked out.",
                  "【高頻噪聲安全鎖】馬達高頻噪聲 ≥ 45dB (%.1f dB)：已自動鎖死禁止上調 D！"),
                fallbackStreamNoiseDb),
            true});
      }

      if (pilotFeel == 3) {
        out.rootCauseTitle  = L("Locked-In Confirmed by Pilot", "飛手確認手感鎖定良好 (Locked-In)");
        out.rootCauseDetail = L("Keep all flight controller parameters unchanged.", "維持目前飛控所有參數不變。");
        out.canUsePureMspPid = true;
        return out;
      }

      double pF = 1.0, iF = 1.0, dF = 1.0;
      if (isCruise) {
        if (pilotFeel == 0) {
          if (allowBoostD) {
            dF = (fallbackStreamOvershootPct < 4.0f) ? 1.03 : 1.06;
            pF = (fallbackStreamOvershootPct < 4.0f) ? 0.98 : 0.96;
          } else {
            pF = 0.93;
            if (motorHot) dF = 0.96;
          }
        } else if (pilotFeel == 1) {
          pF = 1.05; iF = 1.08;
        } else if (pilotFeel == 2) {
          if (allowBoostD) dF = 1.06;
          else { pF = 0.94; if (motorHot) dF = 0.96; }
        }
      } else {
        if (pilotFeel == 0) {
          if (allowBoostD) {
            if (fallbackStreamOvershootPct < 4.0f) { dF = 1.04; pF = 0.98; }
            else if (fallbackStreamOvershootPct > 12.0f) { dF = 1.09; pF = 0.96; }
            else { dF = 1.07; pF = 0.97; }
          } else {
            pF = 0.91; dF = 0.95;
          }
        } else if (pilotFeel == 1) {
          pF = 1.09; iF = 1.06;
          if (allowBoostD) dF = 1.05;
        } else if (pilotFeel == 2) {
          if (allowBoostD) { dF = 1.10; pF = 1.04; }
          else { pF = 0.92; dF = motorHot ? 0.92 : 0.96; }
        }
      }
      if (!allowBoostD && dF > 1.0) dF = 1.0;

      ApplyRawPidFactors(out, pF, iF, dF, false, isZhHant);
      out.rootCauseTitle  = L("Baseline Feel Adjustment (±11% Cap)", "基礎體感保守微調 (±11% 上限)");
      out.rootCauseDetail = L("Computed conservative Roll/Pitch PID step from style, feel, and motor thermal lock.",
                              "已依飛行型態、體感與馬達溫度安全閥計算 Roll/Pitch PID。");
      out.canUsePureMspPid = true;
      return out;
    }

    // =========================================================================
    // FULL AEROSCOPE V2 x AEROTUNE FUSION LOGIC
    // =========================================================================
    const BblLogData& log       = *logPtr;
    const DspResult& dsp        = *dspPtr;
    const DiagnosticReport& rep = *diagPtr;
    const Thresholds t          = GetThresholds(dsp.detectedClass);

    const bool simpPidOn   = (log.getHeaderInt("simplified_pids_mode", 0) != 0);
    const bool simpDFiltOn = (log.getHeaderInt("simplified_dterm_filter", 0) != 0);
    const double rAdcHi    = dsp.gyroAdcSpec[0].bands[5].rms;
    const double pAdcHi    = dsp.gyroAdcSpec[1].bands[5].rms;
    const double maxAdcHi  = std::max(rAdcHi, pAdcHi);
    const double rDHi      = dsp.axisDSpec[0].bands[5].rms;
    const double pDHi      = dsp.axisDSpec[1].bands[5].rms;
    const double maxDHi    = std::max(rDHi, pDHi);
    double maxSat = 0.0;
    for (int m = 0; m < 4; ++m) maxSat = std::max(maxSat, dsp.motors[m].saturationPct);

    const bool dHasHeadroom = log.hasAxisD && (maxDHi < t.dHeadroom) && (dsp.maxMotorHfRmsPct < t.motWarnPct);
    const bool dTermHigh    = log.hasAxisD && (maxDHi >= t.dWarn);
    const bool motorHfHigh  = (dsp.maxMotorHfRmsPct >= t.motWarnPct) && !dsp.isAliasedHighBand;
    const bool dTermCrit    = (!dsp.isAliasedHighBand) && log.hasAxisD &&
                              (maxDHi >= t.dCrit || dsp.maxMotorHfRmsPct >= t.motCritPct);

    // Inspect Step v2 & root-cause flags
    bool anyTrueUnderDamped = false;
    bool anyFfInducedOvershoot = false;
    bool anyOverDampedSoft = false;
    for (int a = 0; a < 2; ++a) {
      const auto& sr = dsp.stepOverall[a];
      if (sr.valid && sr.grade >= StepQualityGrade::B && sr.ffSeparated) {
        if (sr.overshootNoFfPct > t.osWarn) anyTrueUnderDamped = true;
        else if (sr.overshootPct > t.osWarn && (sr.overshootPct - sr.overshootNoFfPct) >= 5.0) {
          anyFfInducedOvershoot = true;
        }
        if (sr.overshootNoFfPct < 2.0 && sr.latencyNoFfMs > t.latSlowMs) anyOverDampedSoft = true;
      }
    }
    const bool hasSlowItermBounce = (dsp.agIterm.slowBounceCount >= 2);
    const double maxPwP90 = std::max(dsp.axisStats[0].propwashP90Dps, dsp.axisStats[1].propwashP90Dps);
    const bool hasObjPropwash = (maxPwP90 > t.pwWarn);

    bool tpaInsufficient = false, tpaExcessive = false;
    for (int a = 0; a < 2; ++a) {
      const auto& segL  = dsp.tpaSegments[a][0];
      const auto& segH2 = dsp.tpaSegments[a][2];
      if (segL.windowCount < 3 || segH2.windowCount < 3) continue;
      if ((segL.oscRmsDps > 0.5 && segH2.oscRmsDps / segL.oscRmsDps >= 2.5) || segH2.axisDHfRms >= t.dWarn) {
        tpaInsufficient = true;
      } else if (segL.stepGrade >= StepQualityGrade::B && segH2.stepGrade >= StepQualityGrade::B &&
                 segL.latencyNoFfMs > 2.0 && (segH2.latencyNoFfMs / segL.latencyNoFfMs) >= 1.25 &&
                 segH2.axisDHfRms < t.dHeadroom && segH2.motorHfRmsPct < t.motWarnPct) {
        tpaExcessive = true;
      }
    }

    // Build Step 3 objective hint for the pilot
    {
      std::vector<std::string> hints;
      if (rep.mechanicalSevere) {
        hints.push_back(L("⚠️ Severe raw mechanical vibration detected — inspect props/hardware first!",
                          "⚠️ 偵測到嚴重原始機械震動，強烈建議先換槳／檢查硬體！"));
      }
      if (anyTrueUnderDamped) {
        hints.push_back(L("Feedback-only T0 shows true underdamping (choose \"1. Bounceback\")",
                          "純回授 T0 呈現真欠阻尼過衝（可選「急停回彈」）"));
      } else if (anyFfInducedOvershoot) {
        hints.push_back(L("Overshoot comes from FF kick while feedback T0 is clean (choosing \"1. Bounceback\" lowers FF Boost instead of adding D)",
                          "過衝來自 FF 起手前衝，去 FF 純回授 T0 正常（若覺得衝可選「急停回彈」，系統將自動微降 FF Boost 而非誤加 D）"));
      }
      if (hasSlowItermBounce) {
        hints.push_back(Fmt(L("Detected %d slow 100–400ms I-term bounce(s)", "偵測到 %d 次 100–400ms I-term 慢回彈"),
                            dsp.agIterm.slowBounceCount));
      }
      if (hasObjPropwash) {
        hints.push_back(Fmt(L("Quiet-stick propwash elevated (p90=%.1f deg/s; choose \"3. Bad Propwash\")",
                              "靜桿洗槳帶偏高 (p90=%.1f deg/s，可選「下墜洗槳」)"), maxPwP90));
      }
      if (anyOverDampedSoft || tpaExcessive) {
        hints.push_back(L("Soft feedback response or sluggish high-throttle TPA (choose \"2. Sloppy\")",
                          "回授響應偏軟或高油門 TPA 偏鈍（若覺得慢可選「不跟手」）"));
      }
      if (hints.empty()) {
        out.pilotFeelHint = Fmt(L("AeroScope metrics look healthy (%d/100): pick \"4. Locked-In OK\" if footage feels good!",
                                  "AeroScope 客觀指標健康 (%d/100)：若飛行畫面滿意可直接選「4. 畫面鎖定穩定」！"),
                                rep.healthScore);
      } else {
        std::string joined = L("AeroScope Objective Reference: ", "AeroScope 客觀參照：");
        for (size_t i = 0; i < hints.size(); ++i) {
          if (i > 0) joined += L(" | ", " ｜ ");
          joined += hints[i];
        }
        out.pilotFeelHint = joined;
      }
    }

    // Gate 1: Scaling failure or severe mechanical vibration
    if (!log.scalingSanityOk) {
      out.hardwareGateBlocked = true;
      out.hardwareGateMessage = L("Blackbox scaling sanity check failed; prescription output locked for FC safety.",
                                  "黑盒子解碼縮放自檢失敗，為保護飛控已鎖定處方輸出。");
      out.safetyBanners.push_back(SafetyBanner{out.hardwareGateMessage, true});
      return out;
    }
    if (rep.mechanicalSevere) {
      out.hardwareGateBlocked = true;
      out.hardwareGateMessage = L("[Hardware Safety Gate] Critical raw mechanical vibration detected. Replace damaged props, check motor bearings & frame screws first — software tuning locked to avoid masking hardware faults!",
                                  "【硬體安全閘門】AeroScope 偵測到嚴重原始機械震動（Crit），請先更換受損槳葉、檢查馬達與機臂螺絲，本次已鎖定軟體調參避免掩蓋故障！");
      out.safetyBanners.push_back(SafetyBanner{out.hardwareGateMessage, true});
      out.rootCauseTitle  = L("Excessive Mechanical Vibration — Tuning Paused", "硬體機械震動過高 — 暫停軟體調參");
      out.rootCauseDetail = !dsp.vibAnalysis.suspectMotorNote.empty()
          ? dsp.vibAnalysis.suspectMotorNote
          : L("Resolve physical vibration sources and record a clean Blackbox flight first.",
              "請排除實體震源後再重飛一趟錄製黑盒子。");
      return out;
    }

    // Dual Safety Valve: Human Finger-Touch Temp VETOES objective headroom!
    const bool allowBoostD = (!motorHot) && !dTermHigh && !motorHfHigh &&
                             (maxAdcHi < t.adcWarn) && (maxSat < 3.0) &&
                             (log.hasAxisD || fallbackStreamNoiseDb < 45.0f);
    const bool allowRelaxDFilter = allowBoostD && dHasHeadroom && (dsp.filterDelay.lowThrDtermMs >= 2.0);

    if (motorHot) {
      out.safetyBanners.push_back(SafetyBanner{
          L("[Motor Thermal Veto Lock] Motors felt hot: D-gain increases and filter relaxation locked out to cool motors first!",
            "【手摸馬達燙手 — 一票否決鎖】已強制鎖死禁止上調 D 與禁止放寬 D 濾波，優先降溫保護馬達！"),
          true});
    } else if (!allowBoostD) {
      out.safetyBanners.push_back(SafetyBanner{
          L("[HF Noise / Saturation Lock] D-term, motor HF ripple, or saturation is at limit: D-gain increase locked out.",
            "【客觀高頻噪聲／飽和安全鎖】D-term 或馬達高頻紋波／飽和度已達警戒線，已自動禁止上調 D！"),
          true});
    }

    if (simpPidOn) {
      out.safetyBanners.push_back(SafetyBanner{
          L("[Simplified Sliders Sync] Simplified PID Sliders are active: prescription mapped to slider gains + simplified_tuning apply so Configurator sliders stay intact!",
            "【簡化滑桿同步模式】偵測到飛控開啟 Simplified Sliders：處方已自動轉換為滑桿參數並附帶 simplified_tuning apply，不會破壞 Betaflight Configurator 滑桿！"),
          false});
    }

    bool touchedDFilterInPrimary = false;
    bool touchedTpaInPrimary     = false;
    bool touchedItermInPrimary   = false;

    // Primary Prescription Decision Tree (Fused, Zero Double-Stacking)
    if (pilotFeel == 3) {
      // FEEL_LOCKED_IN
      if (motorHot || dTermCrit) {
        ProposalGroup pg;
        if (BuildDFilterProposal(log, simpDFiltOn, -12,
                                 L("Motor temp / HF noise elevated; tighten D-term filter to cool motors",
                                   "馬達溫度/高頻噪聲偏高，收緊 D 濾波降溫保護馬達"),
                                 pg, isZhHant)) {
          out.primaryItems = pg.items;
          if (pg.needsSliderApply) out.needsSliderApply = true;
          touchedDFilterInPrimary = true;
          out.rootCauseTitle  = L("Feel Locked-In, Thermal Filter Protection Engaged", "手感穩定，但啟動馬達降溫保護");
          out.rootCauseDetail = L("PID feel left untouched; tightened D-term filtering -12% to lower HF motor heating.",
                                  "維持 PID 手感不變，僅收緊 D-term 濾波 -12% 降低馬達高頻發熱。");
        }
      } else {
        out.rootCauseTitle  = L("Locked-In OK", "畫面鎖定穩定 (Locked-In OK)");
        out.rootCauseDetail = L("Primary PIDs and Feedforward kept unchanged; optional orthogonal optimizations below can be checked as desired.",
                                "主迴路 PID 與 Feedforward 保持不動；下方若有獨立正交優化項可自由選擇是否套用。");
      }
    } else if (pilotFeel == 0) {
      // FEEL_BOUNCE_BACK: Disambiguate FF overshoot vs Slow I-term bounce vs True P/D underdamping
      const std::string boostKey = GetHeaderKeyDual(log, "feedforward_boost", "ff_boost");
      const int curBoost         = GetHeaderIntDual(log, "feedforward_boost", "ff_boost", 15);

      if (anyFfInducedOvershoot && !anyTrueUnderDamped && curBoost >= 5) {
        const int newBoost = ClampInt(curBoost - 5, 0, 50);
        out.primaryItems.push_back(MakeCli(
            boostKey, std::to_string(curBoost), std::to_string(newBoost),
            L("FF-separated T0 is clean; lower FF Boost to stop initial kick without adding motor heat",
              "AeroScope 分離確認過衝來自 FF 前衝（純回授 T0 正常），調降 FF Boost 消除回彈且不增加馬達發熱")));
        out.rootCauseTitle  = L("Root Cause: Feedforward Initial Kick (Not P/D Underdamping)",
                                "成因判定：Feedforward 起手前衝（非 P/D 欠阻尼）");
        out.rootCauseDetail = L("Feedback-only curve T0 shows zero overshoot, so P/D are kept unchanged and feedforward_boost is trimmed instead.",
                                "去 FF 純回授曲線 T0 並無過衝，因此不動 P/D（避免誤加 D 燙馬達），精準調降 feedforward_boost。");
      } else if (hasSlowItermBounce && !anyTrueUnderDamped) {
        const int irCut = log.getHeaderInt("iterm_relax_cutoff", 15);
        const int irNew = ClampInt(irCut - 4, 5, 45);
        if (irNew != irCut) {
          out.primaryItems.push_back(MakeCli(
              "iterm_relax_cutoff", std::to_string(irCut), std::to_string(irNew),
              L("Suppress slow 100–400ms I-term windup bounce after snap stops",
                "抑制急停後 100–400ms I-term 積分累積造成的慢速回彈")));
          touchedItermInPrimary = true;
          out.rootCauseTitle  = L("Root Cause: 100–400ms Slow I-Term Windup Bounce",
                                  "成因判定：100–400ms I-Term 累積慢速回彈");
          out.rootCauseDetail = Fmt(L("AeroScope caught %d slow bounce(s) with clean T0 ringing; lowered iterm_relax_cutoff at the source.",
                                      "AeroScope 抓到 %d 次急停慢回彈且純回授 T0 無快振鈴，改下調 iterm_relax_cutoff 治本。"),
                                    dsp.agIterm.slowBounceCount);
        }
      }

      if (out.primaryItems.empty()) {
        // True P/D damping adjustment (single unified step, <= +-10%)
        if (allowBoostD) {
          const int dPct = isCruise ? 5 : 8;
          const int pPct = isCruise ? -2 : -3;
          ApplyUnifiedPidAdjustment(log, simpPidOn, pPct, 0, dPct,
                                    L("Increase damping against snap bounceback and trim P slightly",
                                      "提高阻尼壓制急停回彈，並微收 P 增益避免過衝"),
                                    out, isZhHant);
          out.rootCauseTitle  = L("Root Cause: True P/D Underdamped Bounceback (Safety Passes)",
                                  "成因判定：P/D 欠阻尼快回彈（安全閥通過）");
          out.rootCauseDetail = Fmt(L("Motor temp & HF noise are clear; applied unified D (+%d%%) and P (%d%%) with zero stacking.",
                                      "馬達溫度與高頻噪聲皆在安全範圍，已單次提升 D (+%d%%) 並微收 P (%d%%)，無雙重疊加。"), dPct, pPct);
        } else {
          const int pPct = isCruise ? -7 : -9;
          const int dPct = motorHot ? -5 : 0;
          ApplyUnifiedPidAdjustment(log, simpPidOn, pPct, 0, dPct,
                                    L("Thermal/noise safety lock active; lower P to suppress snap overshoot",
                                      "受限馬達溫度/高頻噪聲安全鎖，改由調降 P 消除急停過衝"),
                                    out, isZhHant);
          out.rootCauseTitle  = L("Root Cause: Snap Overshoot (Safety P-Reduction)",
                                  "成因判定：急停過衝（啟動降 P 安全處方）");
          out.rootCauseDetail = L("Hot motors or tight HF headroom prohibit adding D; P gain is conservatively lowered to reduce bounceback & motor load.",
                                  "因馬達燙手或高頻噪聲無餘裕，禁止加 D，改由保守調降 P 增益消除回彈並減輕馬達負擔。");
        }
      }
    } else if (pilotFeel == 2) {
      // FEEL_PROPWASH_BAD: Prioritize D-filter phase delay reduction when safe (NEVER stack filter relax + big D boost!)
      if (allowRelaxDFilter) {
        ProposalGroup pg;
        if (BuildDFilterProposal(log, simpDFiltOn, 10,
                                 L("D noise headroom ample & low-thr phase lag >=2ms; relax D filter +10% for cleaner propwash",
                                   "D 噪聲餘裕充沛且低油門相位延遲 ≥2ms，優先放寬 D 濾波 +10% 縮短延遲改善洗槳"),
                                 pg, isZhHant)) {
          out.primaryItems = pg.items;
          if (pg.needsSliderApply) out.needsSliderApply = true;
          touchedDFilterInPrimary = true;
          out.rootCauseTitle  = L("Root Cause: D-Path Phase Delay Too High (Relax Filter First)",
                                  "成因判定：D 路徑濾波相位延遲偏高（優先放寬濾波治本）");
          out.rootCauseDetail = Fmt(L("Low-throttle D-filter lag is %.2f ms with clean motor headroom; relaxing D filter +10%% alone without stacking big D gains.",
                                      "低油門 D 濾波延遲達 %.2f ms 且馬達冷卻餘裕充沛；本趟僅放寬 D 濾波 +10%%（不同時疊加大加 D 增益，防止熱耦合超限）。"),
                                    dsp.filterDelay.lowThrDtermMs);
        }
      }

      if (out.primaryItems.empty()) {
        if (allowBoostD) {
          const int dPct = isCruise ? 6 : 9;
          const int pPct = isCruise ? 0 : 3;
          ApplyUnifiedPidAdjustment(log, simpPidOn, pPct, 0, dPct,
                                    L("Boost descent damping to suppress propwash shudder",
                                      "提升下切亂流區阻尼以抑制洗槳震盪"),
                                    out, isZhHant);
          out.rootCauseTitle  = L("Root Cause: Insufficient Propwash Damping (D-Filter Already Fast)",
                                  "成因判定：洗槳阻尼不足（D 濾波延遲已最佳化）");
          out.rootCauseDetail = Fmt(L("D-filter lag is already low (%.2f ms) and safety checks pass; raising D gain (+%d%%) to damp dirty-air wobbles.",
                                      "D 濾波相位延遲已低 (%.2f ms) 且噪聲安全閥通過，直接提升 D 增益 (+%d%%) 壓制洗槳。"),
                                    dsp.filterDelay.lowThrDtermMs, dPct);
        } else if (motorHot || dTermHigh) {
          ProposalGroup pg;
          if (dTermHigh && BuildDFilterProposal(log, simpDFiltOn, -12,
                                                L("High HF D noise causing heat & buzz; tighten D filter -12%",
                                                  "高頻 D 噪聲偏高導致馬達發熱與高頻抖動，收緊 D 濾波 -12%"),
                                                pg, isZhHant)) {
            out.primaryItems = pg.items;
            if (pg.needsSliderApply) out.needsSliderApply = true;
            touchedDFilterInPrimary = true;
            out.rootCauseTitle  = L("Root Cause: Excess D HF Noise Driving Motor Heat & Wash Shudder",
                                    "成因判定：D 高頻噪聲過高引發洗槳抖動／發熱");
            out.rootCauseDetail = L("D boost blocked; tightening D-term filters -12% to strip HF noise and cool motors.",
                                    "禁止加 D，優先收緊 D-term 濾波 -12% 濾除高頻雜訊保護馬達。");
          } else {
            ApplyUnifiedPidAdjustment(log, simpPidOn, -8, 0, -6,
                                      L("Motor overheat lock active; reduce P & D together to lower heat & oscillation",
                                        "馬達過熱安全鎖觸發，同步微降 P/D 減輕震盪與溫升"),
                                      out, isZhHant);
            out.rootCauseTitle  = L("Root Cause: Overheated / Overdriven Motors",
                                    "成因判定：馬達過熱／過驅動震盪");
            out.rootCauseDetail = L("Motors felt hot; lowered P (-8%) and D (-6%) to shed thermal load.",
                                    "手摸馬達燙手，已調降 P (-8%) 與 D (-6%) 降低馬達熱負載。");
          }
        } else {
          ApplyUnifiedPidAdjustment(log, simpPidOn, -6, 0, 0,
                                    L("HF headroom capped; trim P slightly to improve propwash stability",
                                      "高頻餘裕受限無法加 D，微降 P 減輕洗槳收斂震盪"),
                                    out, isZhHant);
          out.rootCauseTitle  = L("Root Cause: HF Headroom Constrained Propwash Trim",
                                  "成因判定：高頻餘裕受限之洗槳微調");
          out.rootCauseDetail = L("Noise or saturation limits prohibit boosting D; lowering P (-6%) slightly improves phase margin.",
                                  "因噪聲或馬達飽和門檻限制無法加 D，改微降 P (-6%) 改善相位穩定裕度。");
        }
      }
    } else if (pilotFeel == 1) {
      // FEEL_SLOPPY_DELAY
      const int tpaRate = log.getHeaderInt("tpa_rate", 65);
      if (tpaExcessive && !anyOverDampedSoft) {
        const int newTpa = ClampInt(tpaRate - 10, 0, 80);
        if (newTpa != tpaRate) {
          out.primaryItems.push_back(MakeCli(
              "tpa_rate", std::to_string(tpaRate), std::to_string(newTpa),
              L("High-throttle H2 lag increases sharply while HF noise is clean; relax excessive TPA",
                "AeroScope 偵測高油門 H2 延遲顯著變鈍且噪聲乾淨，放寬過度的 TPA 衰減")));
          touchedTpaInPrimary = true;
          out.rootCauseTitle  = L("Root Cause: Excessive High-Throttle TPA Attenuation",
                                  "成因判定：高油門 TPA 衰減過度導致大油門變鈍");
          out.rootCauseDetail = L("Low-throttle response is crisp, but TPA softens high throttle; reduced tpa_rate by 10.",
                                  "低油門跟手正常，但高油門段被 TPA 壓得過軟，因此直接調降 tpa_rate -10。");
        }
      }

      if (out.primaryItems.empty()) {
        const int pPct = isCruise ? 5 : 8;
        const int iPct = isCruise ? 7 : 6;
        const int dPct = (!isCruise && allowBoostD) ? 4 : 0;
        ApplyUnifiedPidAdjustment(log, simpPidOn, pPct, iPct, dPct,
                                  L("Increase overall tracking stiffness and stick crispness",
                                    "提升整體角速度追蹤剛性與跟手俐落度"),
                                  out, isZhHant);
        out.rootCauseTitle  = L("Root Cause: Soft / Overdamped Loop Gain",
                                "成因判定：整體回授增益偏軟 (Overdamped / Low Gain)");
        out.rootCauseDetail = Fmt(L("Single unified P boost (+%d%%)%s to sharpen stick tracking.",
                                    "單次提升 P (+%d%%)%s，強化打桿跟手度。"),
                                  pPct, dPct > 0
                                            ? Fmt(L(" with modest D (+%d%%) to preserve damping", " 並微補 D (+%d%%) 維持阻尼比"), dPct).c_str()
                                            : "");
      }
    }

    // =========================================================================
    // ORTHOGONAL SECONDARY ITEMS (Independent Checkboxes, Zero Loop Conflict)
    // =========================================================================
    // 1. Dynamic Notch coverage (frame resonance or uncovered 1P when RPM filter is OFF)
    const int dynNotchMin   = log.getHeaderInt("dyn_notch_min_hz", 100);
    const int dynNotchMax   = log.getHeaderInt("dyn_notch_max_hz", 600);
    const int dynNotchCount = log.getHeaderInt("dyn_notch_count", 2);
    const bool rpmFilterOn  = (log.getHeaderInt("dshot_bidir", 0) != 0 && log.getHeaderInt("rpm_filter_harmonics", 3) > 0);

    if (dsp.vibAnalysis.valid && dsp.vibAnalysis.fixedResonanceCount > 0) {
      const double fRes = dsp.vibAnalysis.fixedResonanceHz;
      const int sugMin = std::max(60, (static_cast<int>(std::floor(0.8 * fRes / 10.0))) * 10);
      const int sugMax = std::min(800, (static_cast<int>(std::ceil(1.25 * fRes / 10.0))) * 10);
      if (dynNotchMin > sugMin) {
        out.optionalItems.push_back(MakeCli("dyn_notch_min_hz", std::to_string(dynNotchMin), std::to_string(sugMin),
                                            Fmt(L("Optional: cover %.0fHz frame resonance lower bound",
                                                  "正交優化：涵蓋 %.0fHz 固定機架共振下限"), fRes),
                                            false, true));
      }
      if (dynNotchMax < sugMax) {
        out.optionalItems.push_back(MakeCli("dyn_notch_max_hz", std::to_string(dynNotchMax), std::to_string(sugMax),
                                            Fmt(L("Optional: cover %.0fHz frame resonance upper bound",
                                                  "正交優化：涵蓋 %.0fHz 固定機架共振上限"), fRes),
                                            false, true));
      }
      if (dynNotchCount < dsp.vibAnalysis.fixedResonanceCount) {
        out.optionalItems.push_back(MakeCli("dyn_notch_count", std::to_string(dynNotchCount),
                                            std::to_string(std::min(5, dsp.vibAnalysis.fixedResonanceCount)),
                                            L("Optional: match detected fixed resonance ridge count",
                                              "正交優化：對應固定機架共振峰數量"),
                                            false, true));
      }
    } else if (dsp.activeFlightSec >= 0.5 && log.hasErpm && !rpmFilterOn && dynNotchMax > 0 && dsp.max1PP90Hz > dynNotchMax * 0.95) {
      const int sugMax = ClampInt((static_cast<int>(std::ceil((dsp.max1PP90Hz + 50.0) / 50.0))) * 50, 200, 1000);
      out.optionalItems.push_back(MakeCli("dyn_notch_max_hz", std::to_string(dynNotchMax), std::to_string(sugMax),
                                          L("Optional: cover motor 1P peak frequency when RPM filter is OFF",
                                            "正交優化：RPM 濾波未開時涵蓋馬達 1P 最高轉頻"),
                                          false, true));
    }

    // 2. TPA orthogonal adjustment (if primary didn't touch TPA)
    if (!touchedTpaInPrimary && dsp.activeFlightSec >= 5.0) {
      const int tpaRate = log.getHeaderInt("tpa_rate", 65);
      if (tpaInsufficient) {
        const int sug = ClampInt(tpaRate + 10, 0, 80);
        if (sug != tpaRate) {
          out.optionalItems.push_back(MakeCli("tpa_rate", std::to_string(tpaRate), std::to_string(sug),
                                              L("Optional: strengthen high-throttle TPA to stop full-throttle buzz",
                                                "正交優化：增強高油門段 TPA 衰減壓制滿油門發抖"),
                                              false, true));
        }
      } else if (tpaExcessive && !motorHot) {
        const int sug = ClampInt(tpaRate - 10, 0, 80);
        if (sug != tpaRate) {
          out.optionalItems.push_back(MakeCli("tpa_rate", std::to_string(tpaRate), std::to_string(sug),
                                              L("Optional: relax excessive high-throttle TPA for sharper pulls",
                                                "正交優化：放寬過度的 TPA 提升高油門段跟手度"),
                                              false, true));
        }
      }
    }

    // 3. Feedforward Stair-Step Smoothing (orthogonal to closed-loop P/I/D poles)
    if (dsp.activeFlightSec >= 5.0 && log.hasAxisF) {
      const double maxFfHf = std::max(dsp.ffRc.ffHfRatio[0], dsp.ffRc.ffHfRatio[1]);
      if (maxFfHf > 0.40) {
        const std::string smKey  = GetHeaderKeyDual(log, "feedforward_smooth_factor", "ff_smooth_factor");
        const int smCur          = GetHeaderIntDual(log, "feedforward_smooth_factor", "ff_smooth_factor", 25);
        const std::string jitKey = GetHeaderKeyDual(log, "feedforward_jitter_factor", "ff_jitter_factor");
        const int jitCur         = GetHeaderIntDual(log, "feedforward_jitter_factor", "ff_jitter_factor", 7);
        out.optionalItems.push_back(MakeCli(smKey, std::to_string(smCur), std::to_string(ClampInt(smCur + 20, 0, 95)),
                                            L("Optional: smooth heavy Feedforward HF stair-stepping",
                                              "正交優化：平滑明顯的 Feedforward 階梯高頻抖動"),
                                            false, true));
        out.optionalItems.push_back(MakeCli(jitKey, std::to_string(jitCur), std::to_string(ClampInt(jitCur + 3, 0, 20)),
                                            L("Optional: reduce micro RC stick-jitter amplification",
                                              "正交優化：降低 RC 微幅抖動放大"),
                                            false, true));
      } else if (maxFfHf >= 0.25) {
        const std::string smKey = GetHeaderKeyDual(log, "feedforward_smooth_factor", "ff_smooth_factor");
        const int smCur         = GetHeaderIntDual(log, "feedforward_smooth_factor", "ff_smooth_factor", 25);
        out.optionalItems.push_back(MakeCli(smKey, std::to_string(smCur), std::to_string(ClampInt(smCur + 10, 0, 95)),
                                            L("Optional: lightly smooth Feedforward stair-step floor noise",
                                              "正交優化：輕度平滑 Feedforward 階梯底噪"),
                                            false, true));
      }
    }

    // 4. Anti-Gravity & Slow I-Term Relax (if not already in primary)
    if (dsp.agIterm.throttleEventCount >= 3 && dsp.agIterm.pitchPeakMedDeg >= t.agDegWarn) {
      const int agCur = log.getHeaderInt("anti_gravity_gain", 80);
      const int agNew = dsp.agIterm.pitchOscillating ? ClampInt(agCur - 20, 0, 250) : ClampInt(agCur + 20, 0, 250);
      if (agNew != agCur) {
        out.optionalItems.push_back(MakeCli("anti_gravity_gain", std::to_string(agCur), std::to_string(agNew),
                                            L("Optional: curb Pitch kick/dip during rapid throttle changes",
                                              "正交優化：抑制急推收油門時的 Pitch 抬頭／下垂偏移"),
                                            false, true));
      }
    }
    if (!touchedItermInPrimary && hasSlowItermBounce) {
      const int irCut = log.getHeaderInt("iterm_relax_cutoff", 15);
      const int irNew = ClampInt(irCut - 4, 5, 45);
      if (irNew != irCut) {
        out.optionalItems.push_back(MakeCli("iterm_relax_cutoff", std::to_string(irCut), std::to_string(irNew),
                                            L("Optional: reduce slow 100–400ms I-term bounce after snap stops",
                                              "正交優化：抑制急停後 100–400ms I-term 慢速回彈"),
                                            false, true));
      }
    }

    // Determine whether pure MSP PID is sufficient when no optional items are checked
    (void)touchedDFilterInPrimary;
    out.canUsePureMspPid = (!simpPidOn) && (!out.needsSliderApply) && IsPureRawPidOnly(out.primaryItems);
    return out;
  }

private:
  static bool IsPureRawPidOnly(const std::vector<CliChangeItem>& items) {
    if (items.empty()) return false;
    for (const auto& c : items) {
      const std::string& p = c.parameter;
      if (p != "p_roll" && p != "i_roll" && p != "d_roll" &&
          p != "p_pitch" && p != "i_pitch" && p != "d_pitch") {
        return false;
      }
    }
    return true;
  }

  static void ApplyRawPidFactors(
      FusedPrescriptionResult& out,
      double pF,
      double iF,
      double dF,
      bool scaleDMin,
      bool isZhHant = false) {
    auto L = [isZhHant](const char* en, const char* zh) -> const char* {
      return isZhHant ? zh : en;
    };
    auto adj = [](int cur, double factor) -> int {
      const double f = std::max(0.89, std::min(1.11, factor));
      return ClampInt(static_cast<int>(std::lround(cur * f)), 10, 140);
    };
    out.newRollPid[0]  = adj(out.curRollPid[0],  pF);
    out.newRollPid[1]  = adj(out.curRollPid[1],  iF);
    out.newRollPid[2]  = adj(out.curRollPid[2],  dF);
    out.newPitchPid[0] = adj(out.curPitchPid[0], pF);
    out.newPitchPid[1] = adj(out.curPitchPid[1], iF);
    out.newPitchPid[2] = adj(out.curPitchPid[2], dF);

    if (out.newRollPid[0] != out.curRollPid[0])
      out.primaryItems.push_back(MakeCli("p_roll", std::to_string(out.curRollPid[0]), std::to_string(out.newRollPid[0]), L("Adjust Roll P gain", "調整 Roll P 增益")));
    if (out.newRollPid[1] != out.curRollPid[1])
      out.primaryItems.push_back(MakeCli("i_roll", std::to_string(out.curRollPid[1]), std::to_string(out.newRollPid[1]), L("Adjust Roll I gain", "調整 Roll I 增益")));
    if (out.newRollPid[2] != out.curRollPid[2])
      out.primaryItems.push_back(MakeCli("d_roll", std::to_string(out.curRollPid[2]), std::to_string(out.newRollPid[2]), L("Adjust Roll D gain", "調整 Roll D 增益")));

    if (out.newPitchPid[0] != out.curPitchPid[0])
      out.primaryItems.push_back(MakeCli("p_pitch", std::to_string(out.curPitchPid[0]), std::to_string(out.newPitchPid[0]), L("Adjust Pitch P gain", "調整 Pitch P 增益")));
    if (out.newPitchPid[1] != out.curPitchPid[1])
      out.primaryItems.push_back(MakeCli("i_pitch", std::to_string(out.curPitchPid[1]), std::to_string(out.newPitchPid[1]), L("Adjust Pitch I gain", "調整 Pitch I 增益")));
    if (out.newPitchPid[2] != out.curPitchPid[2])
      out.primaryItems.push_back(MakeCli("d_pitch", std::to_string(out.curPitchPid[2]), std::to_string(out.newPitchPid[2]), L("Adjust Pitch D gain", "調整 Pitch D 增益")));

    if (scaleDMin && std::fabs(dF - 1.0) > 1e-4) {
      if (out.usesDMax) {
        // Betaflight 2025.12+: d_max >= D (when > 0, scale proportionally so d_max never drops below D or loses ratio)
        if (out.curDMin[0] > 0) {
          out.newDMin[0] = ClampInt(static_cast<int>(std::lround(out.curDMin[0] * dF)), out.newRollPid[2], 250);
          if (out.newDMin[0] != out.curDMin[0]) {
            out.primaryItems.push_back(MakeCli("d_max_roll", std::to_string(out.curDMin[0]),
                                               std::to_string(out.newDMin[0]),
                                               L("Scale d_max_roll proportionally to keep dynamic damping cap",
                                                 "等比同步縮放 d_max_roll 維持動態阻尼上限")));
          }
        }
        if (out.curDMin[1] > 0) {
          out.newDMin[1] = ClampInt(static_cast<int>(std::lround(out.curDMin[1] * dF)), out.newPitchPid[2], 250);
          if (out.newDMin[1] != out.curDMin[1]) {
            out.primaryItems.push_back(MakeCli("d_max_pitch", std::to_string(out.curDMin[1]),
                                               std::to_string(out.newDMin[1]),
                                               L("Scale d_max_pitch proportionally to keep dynamic damping cap",
                                                 "等比同步縮放 d_max_pitch 維持動態阻尼上限")));
          }
        }
      } else {
        // Betaflight 4.3 ~ 4.5: d_min < D
        if (out.curDMin[0] > 0 && out.curDMin[0] < out.curRollPid[2]) {
          out.newDMin[0] = ClampInt(static_cast<int>(std::lround(out.curDMin[0] * dF)), 0, out.newRollPid[2]);
          if (out.newDMin[0] != out.curDMin[0]) {
            out.primaryItems.push_back(MakeCli("d_min_roll", std::to_string(out.curDMin[0]),
                                               std::to_string(out.newDMin[0]),
                                               L("Scale d_min_roll proportionally to preserve D_max ratio",
                                                 "等比同步縮放 d_min_roll 維持 D_max 動態比例")));
          }
        }
        if (out.curDMin[1] > 0 && out.curDMin[1] < out.curPitchPid[2]) {
          out.newDMin[1] = ClampInt(static_cast<int>(std::lround(out.curDMin[1] * dF)), 0, out.newPitchPid[2]);
          if (out.newDMin[1] != out.curDMin[1]) {
            out.primaryItems.push_back(MakeCli("d_min_pitch", std::to_string(out.curDMin[1]),
                                               std::to_string(out.newDMin[1]),
                                               L("Scale d_min_pitch proportionally to preserve D_max ratio",
                                                 "等比同步縮放 d_min_pitch 維持 D_max 動態比例")));
          }
        }
      }
    }
  }

  static void ApplyUnifiedPidAdjustment(
      const BblLogData& log,
      bool simpPidOn,
      int pPct,
      int iPct,
      int dPct,
      const std::string& reason,
      FusedPrescriptionResult& out,
      bool isZhHant = false) {
    auto L = [isZhHant](const char* en, const char* zh) -> const char* {
      return isZhHant ? zh : en;
    };
    pPct = ClampInt(pPct, -11, 11);
    iPct = ClampInt(iPct, -11, 11);
    dPct = ClampInt(dPct, -11, 11);

    const double pF = (100.0 + pPct) / 100.0;
    const double iF = (100.0 + iPct) / 100.0;
    const double dF = (100.0 + dPct) / 100.0;

    if (simpPidOn) {
      // Simplified Sliders ON: adjust simplified_pi_gain / simplified_d_gain and estimate resulting PID table
      if (pPct != 0) {
        const int curPi = log.getHeaderInt("simplified_pi_gain", 100);
        const int newPi = ClampInt(static_cast<int>(std::lround(curPi * pF)), 0, 200);
        if (newPi != curPi) {
          out.primaryItems.push_back(MakeCli("simplified_pi_gain", std::to_string(curPi),
                                             std::to_string(newPi),
                                             reason + L(" (via Simplified PI slider)", " (透過簡化 PI 滑桿)"),
                                             true, false));
          out.needsSliderApply = true;
        }
      }
      if (dPct != 0) {
        const int curD = log.getHeaderInt("simplified_d_gain", 100);
        const int newD = ClampInt(static_cast<int>(std::lround(curD * dF)), 0, 200);
        if (newD != curD) {
          out.primaryItems.push_back(MakeCli("simplified_d_gain", std::to_string(curD),
                                             std::to_string(newD),
                                             reason + L(" (via Simplified D slider, incl. d_min/d_max)", " (透過簡化 D 滑桿，同步涵蓋 d_min)"),
                                             true, false));
          out.needsSliderApply = true;
        }
      }
      // Update visual preview PIDs proportionally
      out.newRollPid[0]  = ClampInt(static_cast<int>(std::lround(out.curRollPid[0] * pF)), 10, 140);
      out.newRollPid[1]  = ClampInt(static_cast<int>(std::lround(out.curRollPid[1] * pF)), 10, 140);
      out.newRollPid[2]  = ClampInt(static_cast<int>(std::lround(out.curRollPid[2] * dF)), 10, 140);
      out.newPitchPid[0] = ClampInt(static_cast<int>(std::lround(out.curPitchPid[0] * pF)), 10, 140);
      out.newPitchPid[1] = ClampInt(static_cast<int>(std::lround(out.curPitchPid[1] * pF)), 10, 140);
      out.newPitchPid[2] = ClampInt(static_cast<int>(std::lround(out.curPitchPid[2] * dF)), 10, 140);
      if (out.usesDMax) {
        out.newDMin[0] = (out.curDMin[0] > 0) ? ClampInt(static_cast<int>(std::lround(out.curDMin[0] * dF)), out.newRollPid[2], 250) : 0;
        out.newDMin[1] = (out.curDMin[1] > 0) ? ClampInt(static_cast<int>(std::lround(out.curDMin[1] * dF)), out.newPitchPid[2], 250) : 0;
      } else {
        out.newDMin[0] = ClampInt(static_cast<int>(std::lround(out.curDMin[0] * dF)), 0, out.newRollPid[2]);
        out.newDMin[1] = ClampInt(static_cast<int>(std::lround(out.curDMin[1] * dF)), 0, out.newPitchPid[2]);
      }
    } else {
      ApplyRawPidFactors(out, pF, iF, dF, true, isZhHant);
    }
  }

  static bool BuildDGainProposal(
      const BblLogData& log,
      bool simpPidOn,
      bool rollNeed,
      bool pitchNeed,
      int pct,
      ProposalGroup& pg,
      bool isZhHant = false) {
    auto L = [isZhHant](const char* en, const char* zh) -> const char* {
      return isZhHant ? zh : en;
    };
    pct = ClampInt(pct, -10, 8);
    pg = ProposalGroup{};
    pg.priority = 3;
    if (simpPidOn) {
      if (!rollNeed && pitchNeed) {
        const int cur = log.getHeaderInt("simplified_pitch_d_gain", 100);
        const int sug = ClampInt(static_cast<int>(std::lround(cur * (100 + pct) / 100.0)), 0, 200);
        if (sug == cur) return false;
        pg.summary = Fmt(L("Adjust Pitch D slider (%d -> %d)", "調升 Pitch D 滑桿 (%d -> %d)"), cur, sug);
        pg.items.push_back(MakeCli("simplified_pitch_d_gain", std::to_string(cur), std::to_string(sug),
                                   L("Adjust Pitch D via slider", "透過滑桿調整 Pitch D"), true));
      } else {
        const int cur = log.getHeaderInt("simplified_d_gain", 100);
        const int sug = ClampInt(static_cast<int>(std::lround(cur * (100 + pct) / 100.0)), 0, 200);
        if (sug == cur) return false;
        pg.summary = Fmt(L("Adjust D-gain slider (%d -> %d, Roll/Pitch synced)",
                           "調升 D 增益滑桿 (%d -> %d，Roll/Pitch 同步)"), cur, sug);
        pg.items.push_back(MakeCli("simplified_d_gain", std::to_string(cur), std::to_string(sug),
                                   L("Adjust D gain via Simplified slider", "透過簡化滑桿調整 D 增益"), true));
      }
      pg.needsSliderApply = true;
      return true;
    }

    const auto r  = log.getHeaderIntArray("rollPID");
    const auto p  = log.getHeaderIntArray("pitchPID");
    const bool hasDMaxHdr = log.hasHeader("d_max") && !log.hasHeader("d_min");
    const auto dm = log.getHeaderIntArray(hasDMaxHdr ? "d_max" : "d_min");
    if (r.size() < 3 || p.size() < 3) return false;
    pg.summary = L("Adjust per-axis D gain", "調整獨立軸 D 增益");
    if (rollNeed) {
      const int dNew = ClampInt(static_cast<int>(std::lround(r[2] * (100 + pct) / 100.0)), 0, 250);
      pg.items.push_back(MakeCli("d_roll", std::to_string(r[2]), std::to_string(dNew),
                                 L("Increase Roll underdamped suppression", "增強 Roll 欠阻尼抑制")));
      if (hasDMaxHdr) {
        if (dm.size() >= 1 && dm[0] > 0) {
          pg.items.push_back(MakeCli("d_max_roll", std::to_string(dm[0]),
                                     std::to_string(ClampInt(static_cast<int>(std::lround(dm[0] * (100 + pct) / 100.0)), dNew, 250)),
                                     L("Scale d_max_roll proportionally", "等比縮放 d_max_roll")));
        }
      } else if (dm.size() >= 1 && dm[0] > 0 && dm[0] < r[2]) {
        pg.items.push_back(MakeCli("d_min_roll", std::to_string(dm[0]),
                                   std::to_string(ClampInt(static_cast<int>(std::lround(dm[0] * (100 + pct) / 100.0)), 0, dNew)),
                                   L("Scale d_min_roll proportionally", "等比縮放 d_min_roll")));
      }
    }
    if (pitchNeed) {
      const int dNew = ClampInt(static_cast<int>(std::lround(p[2] * (100 + pct) / 100.0)), 0, 250);
      pg.items.push_back(MakeCli("d_pitch", std::to_string(p[2]), std::to_string(dNew),
                                 L("Increase Pitch underdamped suppression", "增強 Pitch 欠阻尼抑制")));
      if (hasDMaxHdr) {
        if (dm.size() >= 2 && dm[1] > 0) {
          pg.items.push_back(MakeCli("d_max_pitch", std::to_string(dm[1]),
                                     std::to_string(ClampInt(static_cast<int>(std::lround(dm[1] * (100 + pct) / 100.0)), dNew, 250)),
                                     L("Scale d_max_pitch proportionally", "等比縮放 d_max_pitch")));
        }
      } else if (dm.size() >= 2 && dm[1] > 0 && dm[1] < p[2]) {
        pg.items.push_back(MakeCli("d_min_pitch", std::to_string(dm[1]),
                                   std::to_string(ClampInt(static_cast<int>(std::lround(dm[1] * (100 + pct) / 100.0)), 0, dNew)),
                                   L("Scale d_min_pitch proportionally", "等比縮放 d_min_pitch")));
      }
    }
    return !pg.items.empty();
  }

  static bool BuildPGainProposal(
      const BblLogData& log,
      bool simpPidOn,
      bool rollNeed,
      bool pitchNeed,
      int pct,
      ProposalGroup& pg,
      bool isZhHant = false) {
    auto L = [isZhHant](const char* en, const char* zh) -> const char* {
      return isZhHant ? zh : en;
    };
    pct = ClampInt(pct, -10, 10);
    pg = ProposalGroup{};
    pg.priority = 4;
    if (simpPidOn) {
      if (!rollNeed && pitchNeed) {
        const int cur = log.getHeaderInt("simplified_pitch_pi_gain", 100);
        const int sug = ClampInt(static_cast<int>(std::lround(cur * (100 + pct) / 100.0)), 0, 200);
        if (sug == cur) return false;
        pg.summary = Fmt(L("Adjust Pitch PI slider (%d -> %d)", "調整 Pitch PI 滑桿 (%d -> %d)"), cur, sug);
        pg.items.push_back(MakeCli("simplified_pitch_pi_gain", std::to_string(cur), std::to_string(sug),
                                   L("Adjust Pitch PI via slider", "透過滑桿調整 Pitch PI"), true));
      } else {
        const int cur = log.getHeaderInt("simplified_pi_gain", 100);
        const int sug = ClampInt(static_cast<int>(std::lround(cur * (100 + pct) / 100.0)), 0, 200);
        if (sug == cur) return false;
        pg.summary = Fmt(L("Adjust PI-gain slider (%d -> %d, Roll/Pitch synced)",
                           "調整 PI 增益滑桿 (%d -> %d，Roll/Pitch 同步)"), cur, sug);
        pg.items.push_back(MakeCli("simplified_pi_gain", std::to_string(cur), std::to_string(sug),
                                   L("Adjust PI gain via Simplified slider", "透過簡化滑桿調整 PI 增益"), true));
      }
      pg.needsSliderApply = true;
      return true;
    }

    const auto r = log.getHeaderIntArray("rollPID");
    const auto p = log.getHeaderIntArray("pitchPID");
    if (r.size() < 3 || p.size() < 3) return false;
    pg.summary = (pct > 0)
        ? L("Nudge P gain up for sharper tracking", "微增 P 增益改善跟手度")
        : L("Conservatively trim P gain to reduce overshoot", "保守微降 P 增益抑制過衝");
    if (rollNeed) {
      pg.items.push_back(MakeCli("p_roll", std::to_string(r[0]),
                                 std::to_string(ClampInt(static_cast<int>(std::lround(r[0] * (100 + pct) / 100.0)), 10, 250)),
                                 L("Adjust Roll P gain", "調整 Roll P 增益")));
    }
    if (pitchNeed) {
      pg.items.push_back(MakeCli("p_pitch", std::to_string(p[0]),
                                 std::to_string(ClampInt(static_cast<int>(std::lround(p[0] * (100 + pct) / 100.0)), 10, 250)),
                                 L("Adjust Pitch P gain", "調整 Pitch P 增益")));
    }
    return !pg.items.empty();
  }

  static bool BuildDFilterProposal(
      const BblLogData& log,
      bool simpDFiltOn,
      int pct,
      const std::string& reason,
      ProposalGroup& pg,
      bool isZhHant = false) {
    auto L = [isZhHant](const char* en, const char* zh) -> const char* {
      return isZhHant ? zh : en;
    };
    pct = ClampInt(pct, -15, 15);
    pg = ProposalGroup{};
    pg.priority = 2;
    pg.summary  = (pct > 0)
        ? L("Relax D-term filtering slightly to cut phase lag", "適度放鬆 D-term 濾波縮短相位延遲")
        : L("Tighten D-term filtering to lower motor heat", "收緊 D-term 濾波降低馬達發熱風險");

    if (simpDFiltOn) {
      const int cur = log.getHeaderInt("simplified_dterm_filter_multiplier", 100);
      const int sug = ClampInt(static_cast<int>(std::lround(cur * (100 + pct) / 100.0)), 10, 200);
      if (sug == cur) return false;
      pg.items.push_back(MakeCli("simplified_dterm_filter_multiplier", std::to_string(cur), std::to_string(sug), reason, true));
      pg.needsSliderApply = true;
      return true;
    }

    const int lpf2     = log.getHeaderInt("dterm_lpf2_static_hz", 0);
    const auto lpf1Dyn = log.getHeaderIntArray("dterm_lpf1_dyn_hz");
    const int lpf1Stat = log.getHeaderInt("dterm_lpf1_static_hz", 0);

    if (lpf2 > 0) {
      const int sug2 = ClampInt(static_cast<int>(std::lround(lpf2 * (100 + pct) / 100.0)), 60, 300);
      if (sug2 != lpf2) {
        pg.items.push_back(MakeCli("dterm_lpf2_static_hz", std::to_string(lpf2), std::to_string(sug2), reason));
      }
    }
    if (lpf1Dyn.size() >= 2 && lpf1Dyn[0] > 0) {
      const int mnNew = ClampInt(static_cast<int>(std::lround(lpf1Dyn[0] * (100 + pct) / 100.0)), 40, 200);
      const int mxNew = ClampInt(static_cast<int>(std::lround(lpf1Dyn[1] * (100 + pct) / 100.0)), mnNew + 20, 350);
      pg.items.push_back(MakeCli("dterm_lpf1_dyn_min_hz", std::to_string(lpf1Dyn[0]), std::to_string(mnNew), reason));
      pg.items.push_back(MakeCli("dterm_lpf1_dyn_max_hz", std::to_string(lpf1Dyn[1]), std::to_string(mxNew), reason));
    } else if (lpf1Stat > 0) {
      const int sNew = ClampInt(static_cast<int>(std::lround(lpf1Stat * (100 + pct) / 100.0)), 50, 300);
      if (sNew != lpf1Stat) {
        pg.items.push_back(MakeCli("dterm_lpf1_static_hz", std::to_string(lpf1Stat), std::to_string(sNew), reason));
      }
    }
    return !pg.items.empty();
  }

public:
  static std::string EscJson(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
      if (c == '\\') out += "\\\\";
      else if (c == '"') out += "\\\"";
      else if (c == '\n') out += "\\n";
      else if (c == '\r') {}
      else out += c;
    }
    return out;
  }

  static std::string FNum(double v) {
    if (std::isnan(v) || std::isinf(v)) return "0";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    // Trim trailing zeros
    std::string s(buf);
    if (s.find('.') != std::string::npos) {
      while (!s.empty() && s.back() == '0') s.pop_back();
      if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s.empty() ? "0" : s;
  }

private:

  static std::string BuildCompactJson(const BblLogData& log, const DspResult& dsp, const DiagnosticReport& rep) {
    std::ostringstream sb;
    sb << "{\n";
    sb << "  \"craft\": \"" << EscJson(log.craftName) << "\",\n";
    sb << "  \"craft_class\": \"" << CraftClassName(dsp.detectedClass) << "\",\n";
    sb << "  \"firmware\": \"" << EscJson(log.firmware) << "\",\n";
    sb << "  \"board\": \"" << EscJson(log.board) << "\",\n";
    sb << "  \"sample_rate_hz\": " << FNum(log.sampleRateHz) << ",\n";
    sb << "  \"frames\": " << log.frameCount << ",\n";
    sb << "  \"sync_error_pct\": " << FNum(log.syncErrorPercent) << ",\n";
    sb << "  \"active_flight_sec\": " << FNum(dsp.activeFlightSec) << ",\n";
    sb << "  \"health_score\": " << rep.healthScore << ",\n";
    sb << "  \"grade\": \"" << EscJson(rep.overallGrade) << "\",\n";
    sb << "  \"filter_delay_ms\": {\"eval_hz\":" << FNum(dsp.filterDelay.evalFreqHz)
       << ",\"low\":" << FNum(dsp.filterDelay.lowThrTotalMs)
       << ",\"mid\":" << FNum(dsp.filterDelay.midThrTotalMs)
       << ",\"high\":" << FNum(dsp.filterDelay.highThrTotalMs)
       << ",\"low_dterm\":" << FNum(dsp.filterDelay.lowThrDtermMs) << "},\n";
    sb << "  \"motors\": {\"has_erpm\":" << (log.hasErpm ? "true" : "false")
       << ",\"med_1p\":" << FNum(dsp.median1PHz)
       << ",\"max_hf_pct\":" << FNum(dsp.maxMotorHfRmsPct) << "},\n";
    sb << "  \"step_v2\": {";
    for (int a = 0; a < 2; ++a) {
      const auto& sr = dsp.stepOverall[a];
      sb << "\"" << (a == 0 ? "roll" : "pitch") << "\":{"
         << "\"grade\":\"" << StepGradeName(sr.grade) << "\","
         << "\"os\":" << FNum(sr.overshootPct) << ","
         << "\"os0\":" << FNum(sr.overshootNoFfPct) << ","
         << "\"lat0\":" << FNum(sr.latencyNoFfMs) << ","
         << "\"ff_sep\":" << (sr.ffSeparated ? "true" : "false") << "}"
         << (a == 0 ? "," : "");
    }
    sb << "},\n  \"findings\": [";
    for (size_t i = 0; i < rep.findings.size(); ++i) {
      const auto& f = rep.findings[i];
      sb << "{\"sev\":\"" << SeverityName(f.severity) << "\","
         << "\"cat\":\"" << EscJson(f.category) << "\","
         << "\"title\":\"" << EscJson(f.title) << "\"}"
         << (i + 1 < rep.findings.size() ? "," : "");
    }
    sb << "]\n}\n";
    return sb.str();
  }
};

} // namespace aeroscope
