#pragma once

#include "aeroscope_models.h"
#include <sstream>

namespace aeroscope {

class HtmlReportBuilder {
public:
  static std::string H(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
      if (c == '&') out += "&amp;";
      else if (c == '<') out += "&lt;";
      else if (c == '>') out += "&gt;";
      else if (c == '"') out += "&quot;";
      else out += c;
    }
    return out;
  }

  static std::string F(double v, int decimals) {
    if (std::isnan(v) || std::isinf(v)) return "0";
    char fmt[16], buf[48];
    std::snprintf(fmt, sizeof(fmt), "%%.%df", decimals);
    std::snprintf(buf, sizeof(buf), fmt, v);
    return std::string(buf);
  }

  static std::string JsArray(const std::vector<double>& arr, int decimals) {
    std::string sb;
    sb.reserve(arr.size() * 7 + 4);
    sb += '[';
    char fmt[16], buf[32];
    std::snprintf(fmt, sizeof(fmt), "%%.%df", decimals);
    for (size_t i = 0; i < arr.size(); ++i) {
      if (i > 0) sb += ',';
      if (std::isnan(arr[i]) || std::isinf(arr[i])) sb += "null";
      else {
        std::snprintf(buf, sizeof(buf), fmt, arr[i]);
        sb += buf;
      }
    }
    sb += ']';
    return sb;
  }

  static std::string JsEsc(const std::string& s) {
    std::string out;
    for (char c : s) {
      if (c == '\\') out += "\\\\";
      else if (c == '"') out += "\\\"";
      else out += c;
    }
    return out;
  }

  static std::string JsSpectrogram(const Spectrogram2D& sg, bool available) {
    std::ostringstream sb;
    sb << "{\"avail\":" << (available ? "true" : "false")
       << ",\"label\":\"" << JsEsc(sg.label) << "\""
       << ",\"maxF\":" << F(sg.maxFreqHz, 1)
       << ",\"dbMin\":" << F(sg.dbMin, 1)
       << ",\"dbMax\":" << F(sg.dbMax, 1)
       << ",\"f\":" << JsArray(sg.freqAxis, 1)
       << ",\"t\":" << JsArray(sg.throttleAxis, 1)
       << ",\"m1p\":" << JsArray(sg.motor1PByThr, 1)
       << ",\"g\":[";
    for (int tb = 0; tb < sg.throttleBins; ++tb) {
      if (tb > 0) sb << ',';
      sb << '[';
      for (int fb = 0; fb < sg.freqBins; ++fb) {
        if (fb > 0) sb << ',';
        const double v = sg.at(tb, fb);
        if (std::isnan(v) || std::isinf(v)) sb << "null";
        else sb << F(v, 1);
      }
      sb << ']';
    }
    sb << "]}";
    return sb.str();
  }

  static std::string JsStepCurve(const StepResponseCurve& sr) {
    if (!sr.valid || sr.grade == StepQualityGrade::Invalid) {
      return std::string("{\"valid\":false,\"label\":\"") + JsEsc(sr.label) + "\"}";
    }
    std::ostringstream sb;
    sb << "{\"valid\":true"
       << ",\"label\":\"" << JsEsc(sr.label) << "\""
       << ",\"grade\":\"" << StepGradeName(sr.grade) << "\""
       << ",\"n\":" << sr.windowCount
       << ",\"ft\":" << F(sr.fTrustHz, 0)
       << ",\"coh\":" << F(sr.meanCoh, 2)
       << ",\"nc\":" << F(sr.nonCausal, 2)
       << ",\"ffSep\":" << (sr.ffSeparated ? "true" : "false")
       << ",\"lat\":" << F(sr.latencyMs, 1)
       << ",\"os\":" << F(sr.overshootPct, 1)
       << ",\"lat0\":" << F(sr.latencyNoFfMs, 1)
       << ",\"os0\":" << F(sr.overshootNoFfPct, 1)
       << ",\"t\":" << JsArray(sr.timeMs, 0)
       << ",\"y\":" << JsArray(sr.response, 3)
       << ",\"y0\":" << JsArray(sr.responseNoFf, 3)
       << "}";
    return sb.str();
  }

  static std::string Build(
      const std::string& fileName,
      const BblLogData& log,
      const DspResult& dsp,
      const DiagnosticReport& diag,
      double elapsedMs,
      bool isZhHant = false) {
    auto L = [isZhHant](const char* en, const char* zh) -> const char* {
      return isZhHant ? zh : en;
    };
    std::ostringstream sb;
    const char* scoreColor = diag.healthScore >= 90 ? "#22c55e"
                           : (diag.healthScore >= 75 ? "#38bdf8"
                           : (diag.healthScore >= 60 ? "#f59e0b" : "#ef4444"));
    const int dynNotchMax = log.getHeaderInt("dyn_notch_max_hz", 0);
    const int dtermLpf2   = log.getHeaderInt("dterm_lpf2_static_hz", 0);

    sb << "<!DOCTYPE html><html lang='" << (isZhHant ? "zh-Hant" : "en") << "'><head><meta charset='UTF-8'>\n"
       << "<meta name='viewport' content='width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no'>\n"
       << "<title>" << L("AeroScope V2 Evaluation Report - ", "AeroScope V2 評估報告 - ") << H(log.craftName) << " (" << H(fileName) << ")</title>\n"
       << "<style>\n"
       << ":root{--bg:#090d14;--card:#121a26;--card2:#192434;--bd:#24344b;--txt:#f1f5f9;--mut:#94a3b8;--acc:#00e5ff;--ok:#22c55e;--warn:#f59e0b;--err:#ef4444;--pur:#a855f7}\n"
       << "*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}body{margin:0;background:var(--bg);color:var(--txt);font-family:system-ui,-apple-system,'Segoe UI','Microsoft JhengHei',sans-serif;line-height:1.5;font-size:13.5px}\n"
       << ".wrap{max-width:1400px;margin:0 auto;padding:12px}\n"
       << ".hdr{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:12px;background:linear-gradient(135deg,#0f172a,#172554);border:1px solid var(--bd);border-radius:12px;padding:14px 16px;margin-bottom:14px}\n"
       << ".hdr h1{margin:0;font-size:18px;letter-spacing:.2px}.hdr .sub{color:var(--mut);font-size:12px;margin-top:3px}\n"
       << ".score{display:flex;align-items:center;gap:12px}.score-ring{width:60px;height:60px;border-radius:50%;display:flex;flex-direction:column;align-items:center;justify-content:center;border:3.5px solid " << scoreColor << ";background:#090d14}\n"
       << ".score-ring b{font-size:20px;color:" << scoreColor << ";line-height:1}.score-ring span{font-size:10px;color:var(--mut)}\n"
       << ".kpis{display:grid;grid-template-columns:repeat(auto-fit,minmax(145px,1fr));gap:10px;margin-bottom:14px}\n"
       << ".kpi{background:var(--card);border:1px solid var(--bd);border-radius:10px;padding:10px 12px}.kpi .k{color:var(--mut);font-size:11px}.kpi .v{font-size:15.5px;font-weight:700;margin-top:2px;font-family:Consolas,monospace}.kpi .s{color:var(--mut);font-size:10.5px;margin-top:2px}\n"
       << ".grid2{display:grid;grid-template-columns:repeat(auto-fit,minmax(320px,1fr));gap:14px;margin-bottom:14px}\n"
       << ".card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:14px;margin-bottom:14px;overflow:hidden}\n"
       << ".card h2{margin:0 0 10px 0;font-size:14.5px;display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:8px;border-bottom:1px solid var(--bd);padding-bottom:8px}\n"
       << ".tabs{display:flex;flex-wrap:wrap;gap:6px}.btn{background:var(--card2);color:var(--txt);border:1px solid var(--bd);border-radius:7px;padding:6px 10px;cursor:pointer;font-size:12px}.btn.on{background:#0284c7;border-color:#00e5ff;color:#fff;font-weight:700}\n"
       << ".finding{border-left:4px solid var(--acc);background:var(--card2);border-radius:8px;padding:9px 12px;margin-bottom:9px}\n"
       << ".finding.Pass{border-color:var(--ok)}.finding.Info{border-color:var(--acc)}.finding.Warn{border-color:var(--warn)}.finding.Critical{border-color:var(--err)}\n"
       << ".badge{display:inline-block;padding:1px 7px;border-radius:99px;font-size:10.5px;font-weight:700;margin-right:6px}\n"
       << ".badge.Pass{background:#14532d;color:#86efac}.badge.Info{background:#0c4a6e;color:#7dd3fc}.badge.Warn{background:#78350f;color:#fde68a}.badge.Critical{background:#7f1d1d;color:#fca5a5}\n"
       << ".ev{color:#cbd5e1;font-size:12px;margin-top:4px;font-family:Consolas,monospace;word-break:break-word}.rec{color:#93c5fd;font-size:12.5px;margin-top:4px}\n"
       << "pre.cli{background:#070d19;border:1px solid var(--bd);border-radius:8px;padding:10px 12px;overflow-x:auto;font-family:Consolas,monospace;font-size:12px;color:#86efac;margin:8px 0 0 0}\n"
       << "canvas{width:100%;display:block;border-radius:8px;background:#080e1a;border:1px solid #1e293b;touch-action:pan-y}\n"
       << ".tbl-wrap{width:100%;overflow-x:auto}table{width:100%;border-collapse:collapse;font-size:11.5px;font-family:Consolas,monospace}th,td{padding:5px 6px;border-bottom:1px solid #1e293b;text-align:right;white-space:nowrap}th:first-child,td:first-child{text-align:left}th{color:var(--mut);font-weight:600;background:#0d1526}\n"
       << ".quad{display:grid;grid-template-columns:1fr 1fr;gap:10px;max-width:520px;margin:8px auto}.mcard{background:var(--card2);border:1px solid var(--bd);border-radius:10px;padding:9px 10px;text-align:center}.mcard .ml{font-size:11px;color:var(--mut)}.mcard .mv{font-size:15.5px;font-weight:700;color:var(--acc);font-family:Consolas,monospace}.mcard .ms{font-size:10.5px;color:#cbd5e1;margin-top:3px;font-family:Consolas,monospace}\n"
       << ".tip{font-size:11.5px;color:#7dd3fc;margin-top:6px;min-height:18px;font-family:Consolas,monospace;word-break:break-word}\n"
       << "details summary{cursor:pointer;color:var(--acc);font-weight:600;padding:4px 0}\n"
       << "</style></head><body><div class='wrap'>\n";

    // Header
    sb << "<div class='hdr'><div>"
       << "<h1>" << L("AeroScope V2 Diagnostic Report — ", "AeroScope V2 深度診斷報告 — ") << H(log.craftName) << "</h1>"
       << "<div class='sub'>" << L("File: ", "檔案：") << H(fileName) << " (Log #" << log.logIndex << ")"
       << L(" | FC: ", " ｜ 飛控：") << H(log.board)
       << L(" | Firmware: ", " ｜ 韌體：") << H(log.firmware)
       << L(" | Compute: ", " ｜ 運算：") << F(elapsedMs, 0) << " ms</div>"
       << "</div><div class='score'>"
       << "<div class='score-ring'><b>" << diag.healthScore << "</b><span>/ 100</span></div>"
       << "<div><div style='font-size:15px;font-weight:700'>" << H(diag.overallGrade) << "</div>"
       << "<div class='sub'>" << L("Class: ", "機型：") << CraftClassName(diag.craftClass)
       << (diag.craftClassLowConf ? L(" (Low Conf)", " (低信心)") : "") << "</div></div>"
       << "</div></div>\n";

    // Interactive Charts FIRST on mobile so Charts Tab renders Step / PSD / Spectrogram right away!
    sb << "<div class='grid2'>\n"
       << "<div class='card'><h2><span>" << L("Step Response v2 (Solid=w/ FF / Dashed=Feedback T0)", "階躍響應 v2 (實線=含FF / 虛線=去FF純回授)") << "</span><div class='tabs'>"
       << "<button class='btn on' onclick='setSrMode(\"all\",this)'>" << L("R/P/Y All", "R/P/Y 總覽") << "</button>"
       << "<button class='btn' onclick='setSrMode(\"rthr\",this)'>Roll TPA</button>"
       << "<button class='btn' onclick='setSrMode(\"pthr\",this)'>Pitch TPA</button>"
       << "</div></h2><canvas id='cvStep' data-h='275' height='275'></canvas>"
       << "<div class='tip' id='tipStep'>" << L("Swipe/hover horizontally to inspect T (w/ FF) & T0 (no FF) across -30..400 ms", "手指於圖表左右滑動可讀取 -30..400 ms 的含 FF (T) 與去 FF (T0) 數值") << "</div></div>\n";

    sb << "<div class='card'><h2><span>" << L("Welch PSD Spectrum (~3–4Hz/bin)", "Welch PSD 頻譜 (~3–4Hz/bin)") << "</span><div class='tabs'>"
       << "<button class='btn on' onclick='setPsdAxis(0,this)'>Roll</button>"
       << "<button class='btn' onclick='setPsdAxis(1,this)'>Pitch</button>"
       << "<button class='btn' onclick='setPsdAxis(2,this)'>Yaw</button>"
       << "</div></h2><canvas id='cvPsd' data-h='275' height='275'></canvas>"
       << "<div class='tip' id='tipPsd'>" << L("Swipe/hover horizontally to inspect frequency (Hz) & power density (dB)", "手指於頻譜左右滑動讀取頻率 (Hz) 與功率密度 (dB)") << "</div></div>\n"
       << "</div>\n";

    sb << "<div class='card'><h2><span>" << L("2D Throttle × Frequency Spectrogram (1P/2P/3P w/ Nyquist Aliasing)", "2D 混控油門 × 頻率熱圖 (1P/2P/3P 含混疊折回軌跡)") << "</span><div class='tabs'>"
       << "<button class='btn on' onclick='setSg(0,this)'>Roll Unfilt</button>"
       << "<button class='btn' onclick='setSg(1,this)'>Roll ADC</button>"
       << "<button class='btn' onclick='setSg(2,this)'>Roll axisD</button>"
       << "<button class='btn' onclick='setSg(3,this)'>Pitch Unfilt</button>"
       << "<button class='btn' onclick='setSg(4,this)'>Pitch ADC</button>"
       << "<button class='btn' onclick='setSg(5,this)'>Pitch axisD</button>"
       << "</div></h2><canvas id='cvSg' data-h='300' height='300'></canvas>"
       << "<div class='tip' id='tipSg'>" << L("White=1P Blue=2P Yellow=3P (Pink dotted=aliased past Nyquist) | Source: ", "白=1P 藍=2P 黃=3P（粉紅點線=超過 Nyquist 混疊段）｜ 震源：") << H(dsp.vibAnalysis.dominantSource) << "</div></div>\n";

    // Motors Quad-X + TPA Table
    sb << "<div class='grid2'>\n"
       << "<div class='card'><h2><span>" << L("Quad Motor Balance, HF Heat Metric & 1P RPM", "四顆馬達平衡、高頻熱指標與 1P 轉頻") << "</span><span class='sub'>"
       << (log.yawMotorsReversed ? "Props-Out" : "Props-In") << "</span></h2><div class='quad'>";
    AddMotorCard(sb, dsp.motors[3], log.hasErpm, isZhHant);
    AddMotorCard(sb, dsp.motors[1], log.hasErpm, isZhHant);
    AddMotorCard(sb, dsp.motors[2], log.hasErpm, isZhHant);
    AddMotorCard(sb, dsp.motors[0], log.hasErpm, isZhHant);
    sb << "</div><div class='ev' style='text-align:center;margin-top:6px'>" << L("L-R Diff: ", "左右差(L-R)：")
       << F(dsp.leftRightDiff, 1) << L(" | F-R Diff: ", " ｜ 前後差(F-R)：") << F(dsp.frontRearDiff, 1)
       << L(" | CW-CCW: ", " ｜ CW-CCW：") << F(dsp.cwCcwDiff, 1) << "</div>";
    if (!dsp.vibAnalysis.suspectMotorNote.empty()) {
      sb << "<div class='rec' style='text-align:center;margin-top:5px'>" << H(dsp.vibAnalysis.suspectMotorNote) << "</div>";
    }
    sb << "</div>\n";

    sb << "<div class='card'><h2><span>" << L("TPA Segment Check & D-Path Phase Delay", "TPA 分段檢驗與 D 路徑濾波延遲拆解") << "</span></h2><div class='tbl-wrap'>"
       << "<table><thead><tr><th>" << L("Axis/Thr", "軸/油門段") << "</th><th>" << L("Range%", "範圍%") << "</th><th>" << L("Win", "視窗") << "</th><th>"
       << L("Quiet Osc", "靜桿振盪") << "</th><th>axisD HF</th><th>" << L("Motor HF%", "馬達HF%") << "</th><th>Lat0</th><th>OS0%</th></tr></thead><tbody>";
    for (int a = 0; a < 2; ++a) {
      for (int s = 0; s < 3; ++s) {
        const auto& tm = dsp.tpaSegments[a][s];
        sb << "<tr><td>" << (a == 0 ? "R " : "P ") << H(tm.segmentName) << "</td>"
           << "<td>" << F(tm.thrLowPct, 0) << "-" << F(tm.thrHighPct, 0) << "</td>"
           << "<td>" << tm.windowCount << "</td>"
           << "<td>" << F(tm.oscRmsDps, 2) << "</td>"
           << "<td>" << F(tm.axisDHfRms, 2) << "</td>"
           << "<td>" << F(tm.motorHfRmsPct, 2) << "%</td>"
           << "<td>" << (tm.stepGrade != StepQualityGrade::Invalid ? F(tm.latencyNoFfMs, 1) : "-") << "</td>"
           << "<td>" << (tm.stepGrade != StepQualityGrade::Invalid ? F(tm.overshootNoFfPct, 1) : "-") << "</td></tr>\n";
      }
    }
    sb << "</tbody></table></div>"
       << "<div class='ev' style='margin-top:8px'>" << L("D Low-Thr Delay (@", "D 低油門延遲 (@") << F(dsp.filterDelay.evalFreqHz, 0) << L("Hz): Total ", "Hz)：總計 ")
       << F(dsp.filterDelay.lowThrTotalMs, 2) << (isZhHant ? "ms ＝ Gyro " : "ms = Gyro ") << F(dsp.filterDelay.lowThrGyroMs, 2)
       << " + D-LPF " << F(dsp.filterDelay.lowThrDtermMs, 2)
       << " + RPM " << F(dsp.filterDelay.lowThrRpmNotchMs, 2)
       << " + Dyn " << F(dsp.filterDelay.lowThrDynNotchMs, 2) << "</div>"
       << "<div class='ev' style='margin-top:4px'>" << L("Anti-Gravity Events: ", "Anti-Gravity 事件：") << dsp.agIterm.throttleEventCount
       << L(" (Pitch median ", " 次（Pitch 中位偏移 ") << F(dsp.agIterm.pitchPeakMedDeg, 2)
       << L("°) | Slow I-Term Bounce: ", "°）｜ 急停慢回彈(I-term)：") << dsp.agIterm.slowBounceCount << L("", " 次") << "</div></div></div>\n";

    // Band RMS + Propwash Timeline
    sb << "<div class='grid2'>\n"
       << "<div class='card'><h2><span>" << L("Band RMS Breakdown (HF upper ", "分頻段 RMS（高頻上限 ") << F(dsp.highFreqBandHiHz, 0) << L("Hz)", "Hz）") << "</span></h2><div class='tbl-wrap'>"
       << "<table><thead><tr><th>" << L("Signal", "訊號") << "</th><th>5-20Hz</th><th>" << L("Propwash", "洗槳帶") << "</th><th>"
       << L("Mid", "中頻") << "</th><th>150-400</th><th>&gt;400</th><th>" << L("HF Band", "高頻帶") << "</th></tr></thead><tbody>";
    if (log.hasGyroUnfilt) AddSpecRow(sb, "Roll gyroUnfilt", dsp.gyroUnfiltSpec[0]);
    AddSpecRow(sb, "Roll gyroADC", dsp.gyroAdcSpec[0]);
    if (log.hasAxisD) AddSpecRow(sb, "Roll axisD", dsp.axisDSpec[0]);
    AddSpecRow(sb, "Roll Err(g-sp)", dsp.errorSpec[0]);
    if (log.hasGyroUnfilt) AddSpecRow(sb, "Pitch gyroUnfilt", dsp.gyroUnfiltSpec[1]);
    AddSpecRow(sb, "Pitch gyroADC", dsp.gyroAdcSpec[1]);
    if (log.hasAxisD) AddSpecRow(sb, "Pitch axisD", dsp.axisDSpec[1]);
    AddSpecRow(sb, "Pitch Err(g-sp)", dsp.errorSpec[1]);
    sb << "</tbody></table></div></div>\n";

    sb << "<div class='card'><h2><span>" << L("Top Quiet-Stick Propwash Events", "Top 靜桿洗槳事件時間軸") << "</span></h2><div class='tbl-wrap'>"
       << "<table><thead><tr><th>" << L("Axis", "軸向") << "</th><th>" << L("Time", "時間") << "</th><th>" << L("PW RMS", "洗槳RMS")
       << "</th><th>" << L("Pk-Pk", "峰對峰") << "</th><th>" << L("Peak Hz", "主頻") << "</th><th>" << L("Thr%", "油門%") << "</th></tr></thead><tbody>";
    std::vector<PropwashEvent> merged = dsp.axisStats[0].topPropwashEvents;
    merged.insert(merged.end(), dsp.axisStats[1].topPropwashEvents.begin(), dsp.axisStats[1].topPropwashEvents.end());
    std::sort(merged.begin(), merged.end(), [](const PropwashEvent& x, const PropwashEvent& y) {
      return x.rmsDps > y.rmsDps;
    });
    const size_t maxEv = std::min<size_t>(8, merged.size());
    if (maxEv == 0) {
      sb << "<tr><td colspan='6' style='text-align:center;color:#94a3b8'>" << L("No notable quiet-stick propwash events", "無明顯靜桿洗槳事件") << "</td></tr>";
    }
    for (size_t i = 0; i < maxEv; ++i) {
      const auto& ev = merged[i];
      sb << "<tr><td>" << (ev.axis == 0 ? "Roll" : "Pitch") << "</td>"
         << "<td>" << F(ev.timeSec, 2) << "s</td>"
         << "<td style='color:#fbbf24'>" << F(ev.rmsDps, 1) << "</td>"
         << "<td>" << F(ev.peakToPeakDps, 1) << "</td>"
         << "<td>" << F(ev.dominantHz, 0) << "Hz</td>"
         << "<td>" << F(ev.meanThrottlePct, 0) << "%</td></tr>\n";
    }
    sb << "</tbody></table></div></div></div>\n";

    // Findings & CLI section in standalone exported HTML
    sb << "<div class='card'><h2><span>" << L("Automated Expert Findings (", "專家自動診斷結論 (") << diag.findings.size() << L(")", " 項)") << "</span></h2>";
    for (const auto& f : diag.findings) {
      const char* sev = SeverityName(f.severity);
      const char* sevDisp = sev;
      if (isZhHant) {
        if (f.severity == FindingSeverity::Pass) sevDisp = "通過";
        else if (f.severity == FindingSeverity::Info) sevDisp = "提示";
        else if (f.severity == FindingSeverity::Warn) sevDisp = "警告";
        else sevDisp = "嚴重";
      }
      sb << "<div class='finding " << sev << "'><div><span class='badge " << sev << "'>" << sevDisp
         << "</span><b>[" << H(f.category) << "] " << H(f.title) << "</b></div>"
         << "<div class='ev'>" << H(f.evidence) << "</div>"
         << "<div class='rec'>" << L("Recommendation: ", "建議：") << H(f.recommendation) << "</div></div>\n";
    }
    sb << "<pre id='cliBox' class='cli'>" << H(diag.cliScript) << "</pre></div>\n";

    // Collapsible BBL Header
    sb << "<div class='card'><details><summary>" << L("Show Full Blackbox Headers (PID / Filter / TPA / Sliders)", "展開完整 Blackbox 標頭參數（PID / Filter / TPA / Sliders）") << "</summary>"
       << "<div class='tbl-wrap'><table style='margin-top:8px'><thead><tr><th>Header Key</th><th>Value</th></tr></thead><tbody>";
    for (const auto& kv : log.headers) {
      if (kv.first.size() >= 6 &&
          (kv.first.compare(0, 6, "Field ") == 0 || kv.first.compare(0, 6, "field ") == 0)) {
        continue;
      }
      sb << "<tr><td>" << H(kv.first) << "</td><td style='text-align:left'>" << H(kv.second) << "</td></tr>\n";
    }
    sb << "</tbody></table></div></details></div>\n";

    // Embedded JS Data + Canvas Renderer with Touch & Mouse Support
    sb << "</div><script>\nconst D = {"
       << "zh:" << (isZhHant ? "true" : "false")
       << ",fs:" << F(log.sampleRateHz, 1)
       << ",hasUnf:" << (log.hasGyroUnfilt ? "true" : "false")
       << ",hasErpm:" << (log.hasErpm ? "true" : "false")
       << ",p10:" << F(dsp.min1PP10Hz, 1)
       << ",p90:" << F(dsp.max1PP90Hz, 1)
       << ",notchMax:" << dynNotchMax
       << ",dLpf2:" << dtermLpf2
       << ",srAll:[" << JsStepCurve(dsp.stepOverall[0]) << "," << JsStepCurve(dsp.stepOverall[1]) << "," << JsStepCurve(dsp.stepOverall[2]) << "]"
       << ",srR:[" << JsStepCurve(dsp.stepByThrottle[0][0]) << "," << JsStepCurve(dsp.stepByThrottle[0][1]) << "," << JsStepCurve(dsp.stepByThrottle[0][2]) << "]"
       << ",srP:[" << JsStepCurve(dsp.stepByThrottle[1][0]) << "," << JsStepCurve(dsp.stepByThrottle[1][1]) << "," << JsStepCurve(dsp.stepByThrottle[1][2]) << "]"
       << ",psd:[";
    for (int a = 0; a < 3; ++a) {
      if (a > 0) sb << ",";
      sb << "{f:" << JsArray(dsp.gyroUnfiltSpec[a].freqs, 1)
         << ",u:" << (log.hasGyroUnfilt ? JsArray(dsp.gyroUnfiltSpec[a].psdDb, 1) : "null")
         << ",a:" << JsArray(dsp.gyroAdcSpec[a].psdDb, 1)
         << ",e:" << JsArray(dsp.errorSpec[a].psdDb, 1)
         << ",d:" << ((a < 2 && log.hasAxisD) ? JsArray(dsp.axisDSpec[a].psdDb, 1) : "null")
         << "}";
    }
    sb << "],sg:["
       << JsSpectrogram(dsp.unfiltSpectrogram[0], log.hasGyroUnfilt) << ","
       << JsSpectrogram(dsp.adcSpectrogram[0], true) << ","
       << JsSpectrogram(dsp.axisDSpectrogram[0], log.hasAxisD) << ","
       << JsSpectrogram(dsp.unfiltSpectrogram[1], log.hasGyroUnfilt) << ","
       << JsSpectrogram(dsp.adcSpectrogram[1], true) << ","
       << JsSpectrogram(dsp.axisDSpectrogram[1], log.hasAxisD)
       << "]};\n";

    sb << R"JS(
function prepCanvas(id){
  const c=document.getElementById(id),dpr=window.devicePixelRatio||1,w=c.clientWidth||340;
  const h=parseInt(c.getAttribute('data-h')||'280',10);
  const pw=Math.round(w*dpr), ph=Math.round(h*dpr);
  if(c.width!==pw || c.height!==ph){c.width=pw;c.height=ph;c.style.height=h+'px';}
  const ctx=c.getContext('2d');ctx.setTransform(dpr,0,0,dpr,0,0);return {c,ctx,w,h};
}
let srMode='all', psdAxis=0, sgIdx=0;
function setSrMode(m,b){srMode=m;b.parentNode.querySelectorAll('.btn').forEach(x=>x.classList.remove('on'));b.classList.add('on');drawStep();}
function setPsdAxis(a,b){psdAxis=a;b.parentNode.querySelectorAll('.btn').forEach(x=>x.classList.remove('on'));b.classList.add('on');drawPsd();}
function setSg(i,b){sgIdx=i;b.parentNode.querySelectorAll('.btn').forEach(x=>x.classList.remove('on'));b.classList.add('on');drawSg();}
function aliasF(f,fs){return Math.abs(f-fs*Math.round(f/fs));}

function drawStep(mx){
  const {ctx,w,h}=prepCanvas('cvStep');
  const pad={l:40,r:12,t:36,b:26},pw=w-pad.l-pad.r,ph=h-pad.t-pad.b;
  ctx.fillStyle='#080e1a';ctx.fillRect(0,0,w,h);
  const curves=(srMode==='all')?D.srAll:(srMode==='rthr'?D.srR:D.srP);
  const cols=['#38bdf8','#f472b6','#fbbf24'];
  const tMin=-30,tMax=400,yMin=-0.1,yMax=1.45;
  const xOf=t=>pad.l+((t-tMin)/(tMax-tMin))*pw, yOf=v=>pad.t+(1-(v-yMin)/(yMax-yMin))*ph;
  ctx.strokeStyle='#1e293b';ctx.lineWidth=1;ctx.font='10.5px Consolas,monospace';ctx.fillStyle='#94a3b8';
  for(let y=0;y<=1.4;y+=0.2){const py=yOf(y);ctx.beginPath();ctx.moveTo(pad.l,py);ctx.lineTo(w-pad.r,py);ctx.stroke();ctx.fillText(y.toFixed(1),6,py+4);}
  for(let x=0;x<=400;x+=100){const px=xOf(x);ctx.beginPath();ctx.moveTo(px,pad.t);ctx.lineTo(px,h-pad.b);ctx.stroke();ctx.fillText(x+'ms',px-12,h-8);}
  ctx.strokeStyle='#64748b88';ctx.beginPath();ctx.moveTo(xOf(0),pad.t);ctx.lineTo(xOf(0),h-pad.b);ctx.stroke();
  ctx.strokeStyle='#22c55e88';ctx.setLineDash([5,4]);ctx.beginPath();ctx.moveTo(pad.l,yOf(1.0));ctx.lineTo(w-pad.r,yOf(1.0));ctx.stroke();ctx.setLineDash([]);
  let anyValid=false, legY=12;
  curves.forEach((cr,ci)=>{
    if(!cr||!cr.valid)return;
    anyValid=true;
    ctx.strokeStyle=cols[ci];ctx.lineWidth=2.0;ctx.setLineDash([]);ctx.beginPath();
    cr.t.forEach((tv,i)=>{const px=xOf(tv),py=yOf(cr.y[i]);if(i===0)ctx.moveTo(px,py);else ctx.lineTo(px,py);});
    ctx.stroke();
    if(cr.ffSep && cr.y0){
      ctx.strokeStyle=cols[ci];ctx.lineWidth=1.5;ctx.setLineDash([5,4]);ctx.beginPath();
      cr.t.forEach((tv,i)=>{const px=xOf(tv),py=yOf(cr.y0[i]);if(i===0)ctx.moveTo(px,py);else ctx.lineTo(px,py);});
      ctx.stroke();ctx.setLineDash([]);
    }
    ctx.fillStyle=cols[ci];
    const lbl=cr.label+' ['+cr.grade+'] OS='+cr.os+'% OS0='+cr.os0+'% Lat0='+cr.lat0+'ms';
    ctx.fillText(lbl,pad.l+2,legY);legY+=12;
  });
  if(!anyValid){ctx.fillStyle='#94a3b8';ctx.font='12px sans-serif';ctx.fillText(D.zh?'有效 Acro 打桿視窗不足 (<4)，無法計算階躍響應 v2':'Not enough valid Acro stick windows (<4) for Step Response v2',pad.l+8,h/2);}
  if(mx!==undefined && mx>=pad.l && mx<=w-pad.r && anyValid){
    const tMs=Math.max(tMin,Math.min(tMax,tMin+(mx-pad.l)/pw*(tMax-tMin)));
    const idx=Math.max(0,Math.min(215,Math.round((tMs-tMin)/2)));
    ctx.strokeStyle='#ffffff66';ctx.beginPath();ctx.moveTo(mx,pad.t);ctx.lineTo(mx,h-pad.b);ctx.stroke();
    let msg='t='+tMs.toFixed(0)+'ms';
    curves.forEach(cr=>{if(cr&&cr.valid&&idx<cr.y.length)msg+=' | '+cr.label+': T='+cr.y[idx].toFixed(2)+(cr.ffSep?(' T0='+cr.y0[idx].toFixed(2)):'');});
    document.getElementById('tipStep').innerText=msg;
  }
}

function drawPsd(mx){
  const {ctx,w,h}=prepCanvas('cvPsd');
  const pad={l:42,r:12,t:24,b:26},pw=w-pad.l-pad.r,ph=h-pad.t-pad.b;
  ctx.fillStyle='#080e1a';ctx.fillRect(0,0,w,h);
  const p=D.psd[psdAxis];if(!p||!p.f.length)return;
  const maxF=Math.min(1000,p.f[p.f.length-1]);
  const yMin=-55,yMax=25;
  const xOf=f=>pad.l+(f/maxF)*pw, yOf=db=>pad.t+(1-(Math.max(yMin,Math.min(yMax,db))-yMin)/(yMax-yMin))*ph;
  if(D.hasErpm && D.p90>D.p10){ctx.fillStyle='rgba(56,189,248,0.10)';ctx.fillRect(xOf(Math.min(maxF,D.p10)),pad.t,Math.max(2,xOf(Math.min(maxF,D.p90))-xOf(Math.min(maxF,D.p10))),ph);}
  ctx.strokeStyle='#1e293b';ctx.lineWidth=1;ctx.font='10.5px Consolas,monospace';ctx.fillStyle='#94a3b8';
  for(let db=-50;db<=20;db+=15){const py=yOf(db);ctx.beginPath();ctx.moveTo(pad.l,py);ctx.lineTo(w-pad.r,py);ctx.stroke();ctx.fillText(db+'dB',3,py+4);}
  for(let f=0;f<=maxF;f+=200){const px=xOf(f);ctx.beginPath();ctx.moveTo(px,pad.t);ctx.lineTo(px,h-pad.b);ctx.stroke();ctx.fillText(f+'Hz',px-12,h-8);}
  const series=[[p.u,'#ef4444','Unfilt'],[p.a,'#38bdf8','ADC'],[p.d,'#f59e0b','axisD'],[p.e,'#22c55e','Err']];
  let legX=pad.l+4;
  series.forEach(([arr,col,nm])=>{
    if(!arr)return;
    ctx.strokeStyle=col;ctx.lineWidth=1.6;ctx.beginPath();
    let started=false;
    for(let i=1;i<p.f.length;i++){if(p.f[i]>maxF)break;const px=xOf(p.f[i]),py=yOf(arr[i]);if(!started){ctx.moveTo(px,py);started=true;}else ctx.lineTo(px,py);}
    ctx.stroke();
    ctx.fillStyle=col;ctx.fillText(nm,legX,15);legX+=ctx.measureText(nm).width+12;
  });
  if(mx!==undefined && mx>=pad.l && mx<=w-pad.r){
    const fq=(mx-pad.l)/pw*maxF;
    let bi=1;while(bi<p.f.length-1 && p.f[bi]<fq)bi++;
    ctx.strokeStyle='#ffffff66';ctx.beginPath();ctx.moveTo(mx,pad.t);ctx.lineTo(mx,h-pad.b);ctx.stroke();
    let msg=p.f[bi].toFixed(1)+'Hz';
    if(p.u)msg+=' | Unf:'+p.u[bi].toFixed(1)+'dB';
    msg+=' | ADC:'+p.a[bi].toFixed(1)+'dB';
    if(p.d)msg+=' | D:'+p.d[bi].toFixed(1)+'dB';
    msg+=' | Err:'+p.e[bi].toFixed(1)+'dB';
    document.getElementById('tipPsd').innerText=msg;
  }
}

function inferno(t){
  t=Math.max(0,Math.min(1,t));
  const r=Math.round(255*Math.min(1,Math.max(0,1.5*t-0.1+0.35*Math.sin(t*3.14))));
  const g=Math.round(255*Math.min(1,Math.max(0,Math.pow(t,2.1))));
  const b=Math.round(255*Math.min(1,Math.max(0,0.65*Math.sin(t*3.6)*(1-0.6*t)+0.85*Math.pow(t,5))));
  return 'rgb('+r+','+g+','+b+')';
}

function drawSg(mx,my){
  const {ctx,w,h}=prepCanvas('cvSg');
  const pad={l:42,r:14,t:24,b:26},pw=w-pad.l-pad.r,ph=h-pad.t-pad.b;
  ctx.fillStyle='#080e1a';ctx.fillRect(0,0,w,h);
  const sg=D.sg[sgIdx];if(!sg||!sg.g.length)return;
  if(!sg.avail){ctx.fillStyle='#94a3b8';ctx.font='12.5px sans-serif';ctx.fillText(D.zh?('此 log 未記錄 '+sg.label+' 欄位'):(sg.label+' was not logged in this file'),pad.l+10,h/2);return;}
  const nT=sg.t.length,nF=sg.f.length,cellW=pw/nF,cellH=ph/nT;
  const dbMin=sg.dbMin,dbMax=sg.dbMax;
  for(let tb=0;tb<nT;tb++){
    const py=pad.t+(nT-1-tb)*cellH;
    for(let fb=0;fb<nF;fb++){
      const v=sg.g[tb][fb];
      ctx.fillStyle=(v===null)?'#0f172a':inferno((v-dbMin)/(dbMax-dbMin));
      ctx.fillRect(pad.l+fb*cellW,py,Math.ceil(cellW),Math.ceil(cellH));
    }
  }
  if(D.hasErpm){
    const hCols=['rgba(255,255,255,0.88)','rgba(125,211,252,0.68)','rgba(251,191,36,0.58)'];
    const nyq=D.fs*0.5;
    [1,2,3].forEach((hrm,hi)=>{
      let prevPt=null;
      for(let tb=0;tb<nT;tb++){
        const hz=sg.m1p[tb];if(hz===null){prevPt=null;continue;}
        const rawF=hz*hrm, folded=aliasF(rawF,D.fs);
        if(folded>sg.maxF){prevPt=null;continue;}
        const px=pad.l+(folded/sg.maxF)*pw, py=pad.t+(nT-0.5-tb)*cellH;
        const isAliased=(rawF>nyq);
        if(prevPt){
          ctx.strokeStyle=isAliased?'rgba(244,114,182,0.88)':hCols[hi];
          ctx.lineWidth=(hrm===1)?1.9:1.3;
          ctx.setLineDash(isAliased?[2,3]:[5,4]);
          ctx.beginPath();ctx.moveTo(prevPt[0],prevPt[1]);ctx.lineTo(px,py);ctx.stroke();
        }
        prevPt=[px,py];
      }
      ctx.setLineDash([]);
    });
  }
  ctx.font='10.5px Consolas,monospace';ctx.fillStyle='#cbd5e1';
  ctx.fillText(sg.label+' ['+dbMin.toFixed(0)+'..'+dbMax.toFixed(0)+' dB]',pad.l+4,15);
  for(let f=0;f<=sg.maxF;f+=200){const px=pad.l+(f/sg.maxF)*pw;ctx.fillText(f+'Hz',px-12,h-8);}
  for(let tp=0;tp<=100;tp+=25){const py=pad.t+(1-tp/100)*ph;ctx.fillText(tp+'%',6,py+4);}
  if(mx!==undefined && my!==undefined && mx>=pad.l && mx<=w-pad.r && my>=pad.t && my<=h-pad.b){
    const fb=Math.min(nF-1,Math.max(0,Math.floor((mx-pad.l)/cellW)));
    const tb=Math.min(nT-1,Math.max(0,nT-1-Math.floor((my-pad.t)/cellH)));
    const v=sg.g[tb][fb];
    ctx.strokeStyle='#ffffff66';ctx.beginPath();ctx.moveTo(mx,pad.t);ctx.lineTo(mx,h-pad.b);ctx.moveTo(pad.l,my);ctx.lineTo(w-pad.r,my);ctx.stroke();
    let info=(D.zh?'油門 ~':'Thr ~')+sg.t[tb].toFixed(0)+'% | '+sg.f[fb].toFixed(1)+'Hz | '+(v===null?(D.zh?'無樣本':'No data'):v.toFixed(1)+' dB');
    if(D.hasErpm && sg.m1p[tb]!==null){const f1=sg.m1p[tb];info+=' | 1P='+f1.toFixed(0)+'Hz';}
    document.getElementById('tipSg').innerText=info;
  }
}

function bindPointer(id, fn){
  const el=document.getElementById(id);
  el.addEventListener('mousemove',e=>{const r=el.getBoundingClientRect();fn(e.clientX-r.left,e.clientY-r.top);});
  let sx=0,sy=0,mode=null;
  el.addEventListener('touchstart',e=>{
    if(e.touches&&e.touches.length===1){
      sx=e.touches[0].clientX;sy=e.touches[0].clientY;mode=null;
      const r=el.getBoundingClientRect();fn(sx-r.left,sy-r.top);
    }
  },{passive:true});
  el.addEventListener('touchmove',e=>{
    if(!e.touches||e.touches.length!==1)return;
    const cx=e.touches[0].clientX,cy=e.touches[0].clientY;
    if(mode===null){
      const dx=Math.abs(cx-sx),dy=Math.abs(cy-sy);
      if(dx<6&&dy<6)return;
      mode=(dy>dx)?'scroll':'scrub';
    }
    if(mode==='scrub'){
      const r=el.getBoundingClientRect();fn(cx-r.left,cy-r.top);
    }
  },{passive:true});
}
bindPointer('cvStep',(x)=>drawStep(x));
bindPointer('cvPsd',(x)=>drawPsd(x));
bindPointer('cvSg',(x,y)=>drawSg(x,y));
window.addEventListener('resize',()=>{drawStep();drawPsd();drawSg();});
drawStep();drawPsd();drawSg();
)JS";
    sb << "</script></body></html>";
    return sb.str();
  }

private:
  static void AddMotorCard(std::ostringstream& sb, const MotorStats& m, bool hasErpm, bool isZhHant) {
    const std::string rpmLine = hasErpm
        ? ("1P " + F(m.hz1PMedian, 0) + "Hz (" + F(m.hz1PP10, 0) + "~" + F(m.hz1PP90, 0) + ")")
        : "1P: N/A";
    const std::string kvPart = (hasErpm && m.kvRatio > 0.0)
        ? ((isZhHant ? " ｜ Kv比 " : " | KvRatio ") + F(m.kvRatio, 2))
        : "";
    sb << "<div class='mcard'><div class='ml'>" << H(m.positionLabel) << "</div>"
       << "<div class='mv'>" << F(m.meanPct, 1) << "% <span style='font-size:11.5px;color:#fbbf24'>(HF " << F(m.hfRmsPct, 2) << "%)</span></div>"
       << "<div class='ms'>" << H(rpmLine) << "<br>Raw " << F(m.meanRaw, 0) << (isZhHant ? " ｜ 飽和 " : " | Sat ") << F(m.saturationPct, 2) << "%" << H(kvPart) << "</div></div>";
  }

  static void AddSpecRow(std::ostringstream& sb, const char* name, const SignalSpectrum& sp) {
    sb << "<tr><td>" << H(name) << "</td>";
    for (int b = 0; b < 6; ++b) {
      sb << "<td>" << F(sp.bands[b].rms, 2) << "</td>";
    }
    sb << "</tr>\n";
  }
};

} // namespace aeroscope
