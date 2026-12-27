[English](README.md) | [繁體中文](README.zh-TW.md)

# Pocket AeroTune (Android)

> **Pocket AeroTune** is a 100% offline Android native companion app (Kotlin + Jetpack Compose + C++17 NDK) for Betaflight FPV flight controllers. Connected via a single USB-C OTG cable, it performs high-speed MSPv2 4KB Blackbox backup, runs an integrated **AeroScope V2** digital signal processing evaluation (Welch PSD, 2D throttle-frequency spectrogram with aliased 1P/2P/3P motor harmonics, and feedforward-separated Wiener step response `T` vs `T0`), and combines objective flight metrics with guided pilot feedback and motor-temperature safety locks to generate conservative (±11%) prescriptions applied atomically over MSP or Betaflight USB CLI.

---

## Key Features (v2.0.4)

1. **High-Speed USB Host Blackbox Backup & Flash Erase (`FcUsbSerialManager.kt`)**
   - Supports STM32 VCP (`0483:5740`), AT32, GD32, CH340, CP210x, FTDI, and standard CDC-ACM flight controllers; connects manually inside the app without hijacking system USB device intents.
   - Prioritizes **MSPv2 `MSP_DATAFLASH_READ` 4096B** (`allowCompression=0`) high-speed streaming (auto-fallback to MSPv1 240B on first packet failure) and automatically saves sequential `<craft_name>_0001.BBL` backups to `Downloads/PocketAeroTune/`.
   - Supports `MSP_DATAFLASH_ERASE` with up to 60s `MSP_DATAFLASH_SUMMARY` ready polling to prevent premature cable unplugs.

2. **NDK C++17 Native `AeroScope V2` Evaluation Engine (`app/src/main/cpp/aeroscope/`)**
   - Compatible with **Betaflight 4.3–4.5** and **Betaflight 2025.12+ / 2026+ (CalVer & `d_max`)**; automatically trims USB Mass Storage trailing `0x00` / `0xFF` padding and excludes impact / disarmed segments.
   - On-demand Multi-Log scanning and switching within a single `.BBL` file without stressing the JVM heap.
   - Dual-tab report UI: **Native Diagnostic Overview** (`0–100` health score, categorized findings) and **Touch-Optimized Offline Interactive Charts** (Step Response v2 `T/T0`, Welch PSD, 2D throttle × frequency spectrogram, Quad-X motor balance), plus standalone `<name>_AeroScope.html` export to `Downloads/PocketAeroTune/`.

3. **AeroScope × Pilot-Feel Unified Tuning Engine (`aeroscope_diag_fusion.h`)**
   - Fuses objective physical telemetry with **Flight Style / Pilot Feel / Finger-Touch Motor Temp Safety Lock**, eliminating P/D double-stacking and "relaxed D-filter + heavy D gain" thermal coupling.
   - Native support for Betaflight **Simplified Sliders** (updates `simplified_*` and appends `simplified_tuning apply`) as well as proportional **`d_min` / `d_max`** scaling when sliders are disabled.
   - Step 5 separates **Primary Prescription** from orthogonal **Optional Adjustments (Checkboxes)** and commits changes via **atomic Betaflight USB CLI transactions** (read-only `profile` verification to avoid STM32F405/F722 buzzer lock, line-by-line echo verification without `###ERROR###`, Bulk IN draining across slow flash writes on `save`, and `exit` rollback on any error).

---

## Architecture & Compatibility

- **Android SDK**: `minSdk = 26` (Android 8.0+) / `compileSdk = 35` / `targetSdk = 35`
- **Language & UI**: Kotlin `2.0.21`, Jetpack Compose Material 3, Coroutines (`values/` English default, `values-b+zh+Hant/` Traditional Chinese)
- **Native Layer**: Android NDK `28.2.13676358`, CMake `3.22.1`, C++17 (`arm64-v8a` / `armeabi-v7a` / `x86_64`, **16 KB Page Size** aligned)
- **Privacy & Offline Guarantee**: Zero network permissions (`INTERNET` is intentionally omitted), 100% offline DSP and tuning.

---

## Building

### Windows (PowerShell)
```powershell
# Build signed Release APK (outputs to release/PocketAeroTune-v2.0.4.apk)
powershell -ExecutionPolicy Bypass -File .\build.ps1

# Build and install directly to a connected Android device via ADB
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Install
```

### Linux / macOS / Standard Gradle
Set `JAVA_HOME` (JDK 17 or 21) and `ANDROID_HOME` (Platform 35, Build-Tools 35.0.0, NDK `28.2.13676358`, CMake `3.22.1`), or configure `sdk.dir` in `local.properties`:
```bash
chmod +x ./gradlew
./gradlew assembleRelease
```

---

## Host Tests (Native C++17 Engine, No Android SDK Required)

`app/src/main/cpp/aeroscope/` consists of standalone C++17 headers testable directly with `g++`:

```bash
tests/host/run_tests.sh                 # Synthetic step-response grading assertions
tests/host/run_tests.sh flight.BBL ...  # Regression run on real flight logs
```

### Step Response v2 High-Excitation Window Selection & Quality Grading

To keep 100+ gentle cruising windows (low >10 Hz stick energy, aerodynamic disturbances) from diluting high-frequency coherence of sharp freestyle snaps, `ComputeStepResponseV2` applies **75% overlapping Hann windows + high stick-slew (`rmsSlew ≥ 350 deg/s²`) preference** and gates overshoot confidence strictly:

| Grade | Windows | fTrust | meanCoh | NonCausal |
|-------|---------|--------|---------|-----------|
| A | ≥16 | ≥45 Hz | ≥0.75 | ≤0.05 |
| B | ≥8 | ≥22 Hz | ≥0.50 | ≤0.12 |
| C | Others (plot reference only; excluded from overshoot CLI prescriptions) |

See [tests/host/README.md](tests/host/README.md) for benchmark results and accuracy assertions.

---

## Safety & Disclaimer

> **⚠️ ALWAYS REMOVE ALL PROPELLERS (PROPS OFF) BEFORE CONNECTING TO A FLIGHT CONTROLLER!**
>
> - This tool directly performs **SPI Flash erases**, **PID / filter writes**, and **CLI `save` reboots** over USB OTG. Improper tuning values or underlying hardware faults can cause motor overheating, burnout, or loss of control (crash).
> - Users are solely responsible for verifying airframe hardware integrity (propellers, motor bearings, frame screws) and reviewing the parameter preview before writing, followed by low-altitude hover and motor-temperature finger checks in a safe, open area.
> - This software is provided **"AS IS"** under the GNU GPLv3 without warranty of any kind; all risks and liabilities from tuning and flight testing rest solely with the user.

---

## License

Copyright (C) 2026 [johnsontylu](https://github.com/johnsontylu)

This project is open source under the **GNU General Public License v3.0 (GPLv3)**. See [LICENSE](LICENSE) for the full license text and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for third-party component notices.
