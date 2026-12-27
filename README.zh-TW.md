[English](README.md) | [繁體中文](README.zh-TW.md)

# Pocket AeroTune (Android)

> **Pocket AeroTune** 是一套 **100% 純離線、無網路權限** 的 Betaflight FPV 無人機外場 Android 原生工具（Kotlin + Jetpack Compose + C++17 NDK）。透過雙頭 Type-C OTG 線直連飛控，即可執行高速 MSPv2 4KB 黑盒子備份、原生 C++17 **AeroScope V2** 深度評估（Welch PSD、含混疊折回 1P/2P/3P 馬達諧波軌跡的 2D 油門×頻率熱圖、去 FF 維納反卷積階躍響應 `T` vs `T0`），並結合飛手主觀體感與手摸馬達溫度安全鎖，產生保守（±11% 包絡）且可原子化寫入飛控的調參處方。

---

## 核心功能（v2.0.4）

1. **高速 USB Host 黑盒子備份與抹除 (`FcUsbSerialManager.kt`)**
   - 支援 STM32 VCP (`0483:5740`)、AT32、GD32、CH340、CP210x、FTDI 與標準 CDC-ACM 飛控，手動進入 App 觸發連線不搶佔系統 USB 綁定。
   - 優先以 **MSPv2 `MSP_DATAFLASH_READ` 4096B**（`allowCompression=0`）高速串流下載（首包失敗自動降級 MSPv1 240B），自動依 `<craft_name>_0001.BBL` 遞增流水號備份至手機 `Downloads/PocketAeroTune/`。
   - 支援 `MSP_DATAFLASH_ERASE` 抹除與最長 60 秒 `MSP_DATAFLASH_SUMMARY` 就緒輪詢（防中途拔線）。

2. **NDK C++17 原生移植 `AeroScope V2` 深度評估引擎 (`app/src/main/cpp/aeroscope/`)**
   - 支援 **Betaflight 4.3～4.5** 與 **Betaflight 2025.12+ / 2026+（CalVer 與 `d_max`）**，自動排除 USB Mass Storage 虛擬檔尾端 `0x00` / `0xFF` 填充區與撞擊／未解鎖區段。
   - 支援單檔多趟飛行（Multi-Log）按需解碼與切換，避免行動端 JVM Heap 記憶體壓力。
   - 內建雙分頁評估報告：**原生診斷總覽卡片**（`0~100` 健康分、分級專家結論）與 **觸控優化版離線互動圖表**（Step Response v2 `T/T0`、Welch PSD、2D 油門×頻率熱圖與四馬達平衡），並同步匯出獨立 `<檔名>_AeroScope.html` 至 `Downloads/PocketAeroTune/`。

3. **AeroScope × 飛手體感單一融合調參引擎 (`aeroscope_diag_fusion.h`)**
   - 結合客觀物理特徵與 **飛行型態 / 飛手體感 / 手摸馬達溫度安全鎖**，消除 P/D 雙重疊加與「放寬濾波＋大加 D」熱耦合風險。
   - 原生支援 Betaflight **Simplified Sliders**（調整 `simplified_*` 並自動執行 `simplified_tuning apply`）以及關閉滑桿時的 **`d_min` / `d_max` 等比同步**。
   - 步驟 5 區分「核心主處方」與互不干擾的「選配正交優化項目（Checkbox）」，並透過 **Betaflight USB CLI 原子化安全交易**（唯讀確認當前 Active Profile、逐行驗證回顯無 `###ERROR###` 才執行 `save`、持續排空 USB Bulk IN 相容 STM32F405/F722 慢速 Flash 抹寫，異常立即 `exit` 回滾）寫入飛控。

---

## 技術架構與相容性

- **Android SDK**：`minSdk = 26` (Android 8.0+) / `compileSdk = 35` / `targetSdk = 35`
- **語言與框架**：Kotlin `2.0.21`、Jetpack Compose Material 3、Coroutines（`values/` 預設英文、`values-b+zh+Hant/` 繁體中文）
- **原生層**：Android NDK `28.2.13676358`、CMake `3.22.1`、C++17（多架構 `arm64-v8a` / `armeabi-v7a` / `x86_64`，通過 **16 KB Page Size** 對齊驗證）
- **隱私與離線設計**：零網路權限（未宣告 `INTERNET`）、純離線運算、全介面字串集中於資源檔 `strings.xml`。

---

## 建置方式

### Windows (PowerShell)
```powershell
# 編譯簽章版 Release APK（輸出至 release/PocketAeroTune-v2.0.4.apk）
powershell -ExecutionPolicy Bypass -File .\build.ps1

# 編譯並透過 ADB 直接安裝至已連線之 Android 手機
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Install
```

### Linux / macOS / 標準 Gradle
請先設定 `JAVA_HOME`（JDK 17 或 21）與 `ANDROID_HOME`（需安裝 Platform 35、Build-Tools 35.0.0、NDK `28.2.13676358`、CMake `3.22.1`），或於專案根目錄建立 `local.properties` 指定 `sdk.dir`：
```bash
chmod +x ./gradlew
./gradlew assembleRelease
```

---

## Host 測試（原生引擎，不需 Android SDK）

`app/src/main/cpp/aeroscope/` 為純 C++17 header，可在 host 以 g++ 直接測試：

```bash
tests/host/run_tests.sh                 # 合成分級測試（assertion）
tests/host/run_tests.sh flight.BBL ...  # 加跑真實 log 回歸輸出
```

### Step Response v2 高激勵視窗篩選與品質分級

為避免 100+ 個溫和巡航視窗（>10Hz 幾乎無打桿激勵、但含氣動擾動）稀釋急停花飛視窗的高頻相干性，`ComputeStepResponseV2` 採用 **75% 重疊 Hann 窗 ＋ 高打桿斜率 (`rmsSlew ≥ 350 deg/s²`) 視窗優先篩選**，並將品質分級校準於過衝估計誤差受控的安全範圍：

| 等級 | 視窗數 | fTrust | meanCoh | NonCausal |
|------|--------|--------|---------|-----------|
| A | ≥16 | ≥45 Hz | ≥0.75 | ≤0.05 |
| B | ≥8 | ≥22 Hz | ≥0.50 | ≤0.12 |
| C | 其餘（僅供曲線參考，不作過衝 CLI 處方判定） |

實測驗證與準確度斷言見 [tests/host/README.md](tests/host/README.md)。

---

## 安全警告與免責聲明（Safety & Disclaimer）

> **⚠️ 操作飛控前請務必拆下所有槳葉（Props Off）！**
>
> - 本工具會直接透過 USB OTG 對飛控執行 **SPI Flash 抹除**、**PID / 濾波器參數寫入** 與 **CLI `save` 重啟**。任何不當的調參設定或硬體異常皆可能導致馬達過熱燒毀或飛行失控（炸機）。
> - 使用者應自行確認機體硬體狀況（槳葉、馬達軸承、機臂鎖固）與調參預覽內容，並於每次寫入後在空曠安全場地進行低空懸停與馬達手摸測溫驗證。
> - 本軟體依據 GPLv3 授權條款以「現況（AS IS）」提供，不附帶任何明示或默示之擔保；使用本工具進行調參與試飛所產生之一切風險與責任均由使用者自行承擔。

---

## 授權條款（License）

Copyright (C) 2026 [johnsontylu](https://github.com/johnsontylu)

本專案採用 **GNU General Public License v3.0 (GPLv3)** 授權開源，完整條款請見 [LICENSE](LICENSE)。
第三方相依套件授權資訊請見 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
