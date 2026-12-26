#pragma once
#ifdef ARDUINO
#include <Arduino.h>
#else
#include <algorithm>
#include <cmath>
#include <cstdint>
template <typename T, typename L, typename H>
static inline T constrain(T val, L low, H high) {
  const T lo = static_cast<T>(low);
  const T hi = static_cast<T>(high);
  return (val < lo) ? lo : ((val > hi) ? hi : val);
}
#endif

#include "msp_protocol.h"

// Step 1 提取之黑盒子 5 大客觀特徵
#ifndef BLACKBOX_METRICS_DEFINED
#define BLACKBOX_METRICS_DEFINED
struct BlackboxMetrics {
  float maxRateDegSec     = 680.0f; // 1. 最大打桿角速度 (deg/s)
  float stepOvershootPct  = 18.5f;  // 2. 急停超調率 (%)
  float trackingDelayMs   = 11.2f;  // 3. 追蹤延遲 (ms)
  float propwashEnergyDb  = 42.0f;  // 4. 20-70Hz 洗槳能量指標
  float motorNoiseHighDb  = 28.0f;  // 5. 100Hz+ 馬達高頻噪聲指標
};
#endif

// Step 2: 飛行型態
enum FlightStyle : uint8_t {
  STYLE_CRUISE_GENTLE = 0, // 溫和巡航平飛 (僅調 I / 濾波)
  STYLE_FREESTYLE_HARD = 1 // 大動作花飛
};

// Step 3: 飛手主觀體感
enum PilotFeel : uint8_t {
  FEEL_BOUNCE_BACK   = 0, // 急停確實有回彈 (Bounceback)
  FEEL_SLOPPY_DELAY  = 1, // 飛機不跟手 / 軟綿綿
  FEEL_PROPWASH_BAD  = 2, // 下墜洗槳明顯抖動
  FEEL_LOCKED_IN     = 3  // 畫面很穩不用動
};

// Step 4: 馬達溫度安全閥
enum MotorTempState : uint8_t {
  TEMP_COOL_WARM     = 0, // 微溫正常 (允許上調 D)
  TEMP_HOT_LOCKED    = 1  // 燙手警告 (強制鎖死禁止上調 D，改降 P)
};

class AeroTuneEngine {
public:
  // 單次安全調整上限 ±11%
  static uint8_t clampAdjust(uint8_t currentVal, float factor) {
    factor = constrain(factor, 0.89f, 1.11f);
    int nextVal = (int)roundf(currentVal * factor);
    return (uint8_t)constrain(nextVal, 10, 120);
  }

  static void computePrescription(
    const BlackboxMetrics &m,
    FlightStyle style,
    PilotFeel feel,
    MotorTempState motorTemp,
    const FlightControllerState &cur,
    FlightControllerState &next
  ) {
    next = cur;
    if (feel == FEEL_LOCKED_IN) return;

    // 統一高頻噪聲與馬達溫度雙重安全閥：只有「馬達微溫正常」且「高頻噪聲 < 45 dB」才允許上調 D
    const bool allowBoostD = (motorTemp == TEMP_COOL_WARM) && (m.motorNoiseHighDb < 45.0f);

    // 溫和巡航模式：以較溫和幅度 (±4% ~ ±8%) 微調 PID 兼顧手感與續航
    if (style == STYLE_CRUISE_GENTLE) {
      float pF = 1.0f, iF = 1.0f, dF = 1.0f;
      switch (feel) {
        case FEEL_BOUNCE_BACK:
          if (allowBoostD) {
            if (m.stepOvershootPct < 4.0f) {
              // 客觀超調極低 (<4%) 時減半幅度，避免把高 FF 前衝誤認成欠阻尼
              dF = 1.03f;
              pF = 0.98f;
            } else {
              dF = 1.06f;
              pF = 0.96f;
            }
          } else {
            pF = 0.93f;
            if (motorTemp == TEMP_HOT_LOCKED) dF = 0.96f;
          }
          break;
        case FEEL_SLOPPY_DELAY:
          pF = 1.05f;
          iF = 1.08f;
          break;
        case FEEL_PROPWASH_BAD:
          if (allowBoostD) {
            dF = 1.06f;
          } else {
            pF = 0.94f;
            if (motorTemp == TEMP_HOT_LOCKED) dF = 0.96f;
          }
          break;
        default:
          break;
      }
      if (!allowBoostD && dF > 1.0f) dF = 1.0f;
      next.roll.P  = clampAdjust(cur.roll.P,  pF);
      next.roll.I  = clampAdjust(cur.roll.I,  iF);
      next.roll.D  = clampAdjust(cur.roll.D,  dF);
      next.pitch.P = clampAdjust(cur.pitch.P, pF);
      next.pitch.I = clampAdjust(cur.pitch.I, iF);
      next.pitch.D = clampAdjust(cur.pitch.D, dF);
      return;
    }

    // 花飛模式決策樹 (結合客觀超調率/高頻噪聲門檻 + 主觀體感 + 馬達溫度安全閥)
    float pFactor = 1.0f;
    float iFactor = 1.0f;
    float dFactor = 1.0f;

    switch (feel) {
      case FEEL_BOUNCE_BACK:
        if (allowBoostD) {
          if (m.stepOvershootPct < 4.0f) {
            // 客觀急停超調極低 (<4%)：保守減半調幅，防止過度加 D
            dFactor = 1.04f;
            pFactor = 0.98f;
          } else if (m.stepOvershootPct > 12.0f) {
            // 客觀超調 > 12% 確認為欠阻尼：正常幅度提升 D 壓制回彈並微降 P
            dFactor = 1.09f;
            pFactor = 0.96f;
          } else {
            // 中度超調 (4% ~ 12%)
            dFactor = 1.07f;
            pFactor = 0.97f;
          }
        } else {
          // 馬達燙手或高頻噪聲 >= 45dB：禁止加 D，改由調降 P 消除回彈
          pFactor = 0.91f;
          dFactor = 0.95f;
        }
        break;

      case FEEL_SLOPPY_DELAY:
        // 不跟手：提升 P 與 I；僅在低噪聲且馬達未過熱時才微補 D
        pFactor = 1.09f;
        iFactor = 1.06f;
        if (allowBoostD) dFactor = 1.05f;
        break;

      case FEEL_PROPWASH_BAD:
        // 洗槳明顯：若低噪聲且馬達不燙才補 D +10% 並微調 P；否則改降 P/D 減輕震盪與發熱
        if (allowBoostD) {
          dFactor = 1.10f;
          pFactor = 1.04f;
        } else {
          pFactor = 0.92f;
          dFactor = (motorTemp == TEMP_HOT_LOCKED) ? 0.92f : 0.96f;
        }
        break;

      default:
        break;
    }

    // 強制執行高溫與高噪聲雙重安全鎖：不可上調 D 值
    if (!allowBoostD && dFactor > 1.0f) {
      dFactor = 1.0f;
    }

    next.roll.P  = clampAdjust(cur.roll.P,  pFactor);
    next.roll.I  = clampAdjust(cur.roll.I,  iFactor);
    next.roll.D  = clampAdjust(cur.roll.D,  dFactor);

    next.pitch.P = clampAdjust(cur.pitch.P, pFactor);
    next.pitch.I = clampAdjust(cur.pitch.I, iFactor);
    next.pitch.D = clampAdjust(cur.pitch.D, dFactor);
  }
};
