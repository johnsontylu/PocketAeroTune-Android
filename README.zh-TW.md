[English](README.md) | [繁體中文](README.zh-TW.md)

# Pocket AeroTune (Android)

**Pocket AeroTune** 是一套專為 **Betaflight FPV 無人機** 打造的 **100% 純離線、零網路權限** Android 外場黑盒子分析與安全調參工具（Kotlin + Jetpack Compose + C++17 NDK）。

在外場飛完後，只需透過一條雙頭 Type-C OTG 線將手機直連飛控，即可高速備份黑盒子（`.BBL`）、在手機上直接檢視頻譜熱圖與階躍響應診斷，並結合主觀飛行體感與手摸馬達溫度安全鎖，將保守、安全的微調處方寫回飛控——不需背筆電出門，也不必擔心戶外沒有網路訊號。

---

## 外場五步調參流程

1. **黑盒子備份與五項快篩** — 透過 USB OTG 高速下載飛控黑盒子（自動以 `<機名>_0001.BBL` 流水號備份至手機 `Downloads/PocketAeroTune/`）或載入既有 `.BBL` 檔案，一眼掌握五項核心飛行快篩指標。
2. **深度物理診斷與互動圖表** — 檢視 `0–100` 機體健康分、分級問題根因定位（機械震動／濾波延遲／PID 阻尼），以及專為手機觸控設計的離線互動圖表（去 FF 階躍響應 `T` vs `T0`、Welch PSD 頻譜、2D 油門×頻率熱圖與四馬達平衡），並自動匯出獨立 `.html` 報告至 `Downloads/PocketAeroTune/`。
3. **飛行型態與主觀體感問答** — 選擇該趟飛行方式（*溫和巡航平飛* vs. *大動作花飛*）與最想改善的手感症狀（*急停回彈*、*跟手遲鈍軟腳*、*收油洗槳顫抖* 或 *手感鎖定良好*）。
4. **手摸馬達溫度安全鎖** — 降落後手摸確認馬達溫度；一旦馬達偏燙，系統將強制否決任何「加 D」或「放寬 D 濾波」處方，優先保護馬達免於過熱燒毀。
5. **融合處方預覽與安全寫入** — 區分「核心主處方」（嚴格限制於 ±11% 保守包絡線內）與可自由勾選的「選配正交優化項目」，完整預覽 PID／簡化滑桿前後差異與 CLI 指令，透過 MSP 或原子化 USB CLI 安全寫入飛控。

---

## 核心特色

### 1. 高速且不搶綁定的 USB OTG 黑盒子管理
- **廣泛飛控晶片支援**：支援 STM32 VCP (`0483:5740`)、AT32、GD32、CH340、CP210x、FTDI 與標準 CDC-ACM 飛控。
- **不搶系統 USB 預設啟動**：刻意不註冊 `USB_DEVICE_ATTACHED` 自動彈出攔截，僅在進入 App 點擊連線時才請求存取，與 SpeedyBee 等其他地面站工具和平共存。
- **MSPv2 4KB 高速讀取與抹除輪詢**：優先採用 **MSPv2 4096 Bytes** 高速區塊下載（不支援時自動降級 MSPv1 240 Bytes），並支援黑盒子 Flash 抹除與最長 60 秒完成度輪詢，避免提早拔線。

### 2. C++17 原生高速頻譜與階躍響應分析
- **手機端低記憶體高速運算**：解碼與數位訊號處理（DSP）核心皆以原生 C++17（Android NDK）實作，能快速處理大容量黑盒子並支援單檔多趟飛行（Multi-Log）按需切換，不佔用大量 Android JVM 記憶體。
- **相容新舊世代 Betaflight**：完整支援 **Betaflight 4.3–4.5 (`d_min`)** 與 **Betaflight 2025.12+ / 2026+ (`d_max`、CalVer 年份版號)**，自動裁切虛擬隨身碟尾端 `0x00` / `0xFF` 填充區，並排除未解鎖與撞擊異常區段。
- **完整進階物理指標**：
  - 濾波前後陀螺儀與 D-term **Welch PSD 功率頻譜密度** 與濾波相位延遲估算。
  - **2D 油門 × 頻率頻譜熱圖**（疊加考慮奈奎斯特混疊折回之 `1P / 2P / 3P` 馬達轉速諧波軌跡）與單顆異常馬達震源定位。
  - **去前饋維納反卷積階躍響應（`T` vs `T0`）**，將真實閉迴路 PID 阻尼響應（`T0`）與打桿前饋（Feedforward，`T`）分離評估。

### 3. 客觀數據 × 主觀體感單一融合調參與原子化寫入
- **消除雙重疊加風險**：單次融合計算黑盒子物理特徵、飛手體感與馬達溫度上限，避免傳統分項建議造成 P/D 重複疊加，或「放寬濾波＋大加 D」同時發生而燒馬達。
- **原生相容簡化調參滑桿（Simplified Sliders）**：若飛控開啟滑桿，自動換算 `simplified_*` 倍率並附加 `simplified_tuning apply`；若關閉滑桿，則直接調整三軸 PID 並等比同步 `d_min` / `d_max`。
- **雙軌安全寫入機制**：
  - **MSP 極速直寫**：僅變動基礎 PID 時直接透過 MSP 寫入並存入 EEPROM，免進 CLI 重啟。
  - **USB CLI 原子化安全交易**：先唯讀確認當前 Profile（避免觸發 STM32F405/F722 蜂鳴器長鳴）、逐行驗證飛控回顯無誤才送出 `save`、持續排空緩衝區等待慢速 Flash 寫入完成，若有任何參數被拒絕則立即 `exit` 安全回滾、絕不髒寫 EEPROM。

### 4. 100% 純離線與中英雙語支援
- **零網路權限**：未宣告 `INTERNET` 權限——不連雲端、不收遙測資料、免登入帳號，在深山或無訊號飛行場皆可完整運作。
- **中英雙語介面與報告**：完整支援 **繁體中文** 與 **英文** 介面，匯出的離線 `.html` 互動圖表報告亦會自動對應當前語系。

---

## 技術規格與相容性

- **Android 系統**：Android 8.0 以上（`minSdk = 26`, `targetSdk = 35`），自適應手機直橫向與平板／摺疊機雙欄排版（`>= 640dp`）
- **飛控韌體**：Betaflight `4.3.x` – `4.5.x`、`2025.12+`、`2026+`
- **應用程式層**：Kotlin `2.0.21`、Jetpack Compose Material 3、Coroutines
- **原生運算層**：Android NDK `28.2.13676358`、CMake `3.22.1`、C++17（支援 `arm64-v8a` / `armeabi-v7a` / `x86_64`，通過 Android 15/16+ **16 KB Page Size** 對齊驗證）

---

## 從原始碼建置

### Windows (PowerShell)
```powershell
# 編譯簽章版 Release APK（輸出至 release/PocketAeroTune-v2.0.4.apk）
powershell -ExecutionPolicy Bypass -File .\build.ps1

# 編譯並透過 ADB 直接安裝至已連線之 Android 手機
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Install
```

### Linux / macOS / 標準 Gradle
請先設定 `JAVA_HOME`（JDK 17 或 21）與 `ANDROID_HOME`（需安裝 Android SDK Platform 35、Build-Tools 35.0.0、NDK `28.2.13676358`、CMake `3.22.1`），或於專案根目錄建立 `local.properties` 指定 `sdk.dir`：
```bash
chmod +x ./gradlew
./gradlew assembleRelease
```

---

## 原生 C++17 單元與回歸測試（Host Tests）

黑盒子解碼與 DSP 演算法核心為獨立純 C++17 標頭檔，不依賴 Android SDK，可直接在電腦端以 `g++` 編譯測試：

```bash
tests/host/run_tests.sh                 # 合成階躍響應分級與過衝準確度斷言測試
tests/host/run_tests.sh flight.BBL ...  # 以真實黑盒子檔案執行回歸統計輸出
```

### Step Response v2 高激勵視窗篩選與品質分級

為避免大量溫和巡航視窗（高頻打桿激勵極低、易受氣流擾動主導）稀釋急停花飛動作的高頻相干性，階躍響應演算法採用 **75% 重疊 Hann 窗 ＋ 高打桿斜率 (`rmsSlew ≥ 350 deg/s²`) 優先篩選**，並嚴格控管可信度分級門檻，確保溫和巡航紀錄不會誤開出假過衝處方：

| 等級 | 視窗數 | fTrust | meanCoh | NonCausal |
|------|--------|--------|---------|-----------|
| **A** | ≥ 16 | ≥ 45 Hz | ≥ 0.75 | ≤ 0.05 |
| **B** | ≥ 8 | ≥ 22 Hz | ≥ 0.50 | ≤ 0.12 |
| **C** | 其餘（僅供圖表曲線參考，不納入過衝 CLI 處方判定） |

詳細測試案例與驗證數據請參閱 [tests/host/README.md](tests/host/README.md)。

---

## 安全警告與免責聲明（Safety & Disclaimer）

> **⚠️ 連接飛控進行任何操作前，請務必拆下所有螺旋槳（Props Off）！**
>
> - 本工具會直接透過 USB OTG 對飛控執行 **SPI Flash 抹除**、**PID / 濾波器參數寫入** 與 **CLI `save` 重啟**。任何不當的參數設定或機體硬體故障，皆可能導致馬達過熱冒煙燒毀或飛行失控（炸機）。
> - 寫入參數前請務必自行確認機體硬體健康狀態（槳葉、馬達軸承、機架螺絲）並仔細核對參數變更預覽；每次調參後請於空曠安全場地先以短暫低空懸停與手摸馬達測溫進行驗證。
> - 本軟體依據 GNU GPLv3 授權條款以「現況（AS IS）」提供，不附帶任何明示或默示擔保；使用本工具進行調參與飛行測試所生之一切風險與責任均由使用者自行承擔。

---

## 授權條款（License）

Copyright (C) 2026 [johnsontylu](https://github.com/johnsontylu)

本專案採用 **GNU General Public License v3.0 (GPLv3)** 開源授權，完整條款請參閱 [LICENSE](LICENSE)；第三方開源元件授權聲明請參閱 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
