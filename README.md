[English](README.md) | [繁體中文](README.zh-TW.md)

# Pocket AeroTune (Android)

**Pocket AeroTune** is a **100% offline, zero-network-permission** Android field tool for **Betaflight FPV drones** (Kotlin + Jetpack Compose + Native C++17).

Plug your phone directly into a flight controller over a USB-C OTG cable to back up Blackbox logs at high speed, run on-device spectral and step-response diagnostics, and apply conservative, motor-temperature-gated tuning adjustments — without carrying a laptop to the field.

---

## Field Workflow

1. **Blackbox Backup & Quick Screen** — Stream Blackbox flash over USB OTG (auto-saved as sequential `<craft>_0001.BBL` backups to `Downloads/PocketAeroTune/`) or open any `.BBL` file on your device to inspect 5 quick-screen flight metrics.
2. **Deep Flight Diagnostics & Interactive Charts** — Review a `0–100` airframe health score, categorized mechanical / filter / PID findings, and touch-friendly interactive plots (Step Response `T` vs `T0`, Welch PSD, 2D Throttle × Frequency Spectrogram, and Quad-X motor balance), with an offline `.html` report automatically exported to `Downloads/PocketAeroTune/`.
3. **Flight Style & Pilot Feel** — Select how the pack was flown (*Gentle Cruise* vs. *Hard Freestyle*) and the main handling symptom you want to improve (*Bounceback*, *Loose / Sloppy*, *Propwash Wobble*, or *Locked-In*).
4. **Finger-Touch Motor Temp Safety Lock** — Confirm motor temperature right after landing. Hot motors strictly veto any D-gain increase or D-filter relaxation to protect against thermal runaway.
5. **Unified Prescription & Safe Write** — Review primary closed-loop adjustments (capped within a conservative ±11% envelope) alongside optional orthogonal checkboxes, preview the exact PID / Slider diff, and commit safely over MSP or an atomic USB CLI transaction.

---

## Key Features

### 1. Fast, Non-Intrusive USB OTG Blackbox Management
- **Broad FC Serial Support**: Works with STM32 VCP (`0483:5740`), AT32, GD32, CH340, CP210x, FTDI, and standard CDC-ACM flight controllers.
- **No USB Auto-Hijack**: Intentionally omits `USB_DEVICE_ATTACHED` auto-launch filters — connects only when you tap inside the app, coexisting cleanly with other mobile configurators (such as SpeedyBee).
- **High-Speed Streaming & Erase Polling**: Prioritizes **MSPv2 4 KB** `MSP_DATAFLASH_READ` streaming (with automatic fallback to MSPv1 240 B) and monitors `MSP_DATAFLASH_ERASE` up to 60 seconds so you know exactly when flash erase finishes.

### 2. Native C++17 Blackbox Spectral & Step-Response Engine
- **Fast On-Device DSP**: Implemented in native C++17 via Android NDK to process multi-flight `.BBL` logs quickly with minimal JVM heap usage, supporting on-demand Multi-Log switching.
- **Modern Betaflight Compatibility**: Supports **Betaflight 4.3–4.5 (`d_min`)** as well as **Betaflight 2025.12+ / 2026+ (`d_max`, CalVer)**, automatically trimming USB Mass Storage `0x00` / `0xFF` tail padding and excluding disarmed or crash segments.
- **Rich Physical Telemetry**:
  - Pre/post-filter Gyro & D-term **Welch PSD** and filter phase-lag estimation.
  - **2D Throttle × Frequency Spectrogram** with Nyquist-aliased `1P / 2P / 3P` motor harmonic tracking and single-motor vibration isolation.
  - **Feedforward-Separated Wiener Step Response (`T` vs `T0`)** isolating true closed-loop PID damping (`T0`) from stick feedforward (`T`).

### 3. Telemetry × Pilot-Feel Unified Tuning & Atomic Writes
- **Zero Double-Stacking**: Combines objective Blackbox diagnostics, pilot feel, and motor thermal limits in a single pass — preventing overlapping P/D boosts or risky "looser D-filter + higher D-gain" thermal coupling.
- **Simplified Sliders & Raw PID Aware**: Automatically targets Betaflight **Simplified Tuning Sliders** (`simplified_*` + `simplified_tuning apply`) when enabled, or scales raw PIDs alongside proportional `d_min` / `d_max` when sliders are turned off.
- **Safe FC Commit Modes**:
  - **Direct MSP Write**: Instant PID + EEPROM save without rebooting when only raw PID values change.
  - **Atomic USB CLI Transaction**: Read-only active profile check (preventing STM32F405/F722 buzzer lockups), line-by-line command echo verification before `save`, USB output draining across slow flash sector writes, and automatic `exit` rollback if any parameter is rejected.

### 4. 100% Offline & Bilingual
- **Zero Network Access**: Does not declare the `INTERNET` permission — no cloud dependencies, no accounts, no telemetry tracking, fully functional in remote flying spots.
- **Bilingual UI & Reports**: Full **English** and **Traditional Chinese (`繁體中文`)** support across the app UI and exported `.html` chart reports.

---

## Compatibility & Tech Stack

- **Android**: Android 8.0+ (`minSdk = 26`, `targetSdk = 35`), responsive layouts for phones and split-pane tablets (`>= 640dp`)
- **Betaflight**: `4.3.x` – `4.5.x`, `2025.12+`, and `2026+`
- **UI & App Layer**: Kotlin `2.0.21`, Jetpack Compose Material 3, Coroutines
- **Native DSP Layer**: Android NDK `28.2.13676358`, CMake `3.22.1`, C++17 (`arm64-v8a`, `armeabi-v7a`, `x86_64` — **16 KB page-size aligned** for Android 15/16+ devices)

---

## Building from Source

### Windows (PowerShell)
```powershell
# Build signed Release APK (outputs to release/PocketAeroTune-v2.0.4.apk)
powershell -ExecutionPolicy Bypass -File .\build.ps1

# Build and install directly to a connected Android device via ADB
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Install
```

### Linux / macOS / Standard Gradle
Set `JAVA_HOME` (JDK 17 or 21) and `ANDROID_HOME` (Android SDK Platform 35, Build-Tools 35.0.0, NDK `28.2.13676358`, CMake `3.22.1`), or specify `sdk.dir` in `local.properties`:
```bash
chmod +x ./gradlew
./gradlew assembleRelease
```

---

## Native C++17 Host Tests

The core Blackbox decoder and DSP headers (`app/src/main/cpp/aeroscope/`) are pure C++17 with zero Android SDK dependencies and can be tested directly on a desktop host with `g++`:

```bash
tests/host/run_tests.sh                 # Synthetic step-response grading & overshoot accuracy assertions
tests/host/run_tests.sh flight.BBL ...  # Regression summary on real Blackbox logs
```

### Step Response v2 Window Selection & Quality Grading

To prevent gentle cruising segments (low high-frequency stick excitation mixed with aerodynamic turbulence) from diluting the coherence of sharp freestyle snaps, `ComputeStepResponseV2` uses **75% overlapping Hann windows with high stick-slew (`rmsSlew ≥ 350 deg/s²`) prioritization** and enforces strict confidence grades before allowing overshoot-based PID prescriptions:

| Grade | Windows | fTrust | meanCoh | NonCausal |
|-------|---------|--------|---------|-----------|
| **A** | ≥ 16 | ≥ 45 Hz | ≥ 0.75 | ≤ 0.05 |
| **B** | ≥ 8 | ≥ 22 Hz | ≥ 0.50 | ≤ 0.12 |
| **C** | Others (for visual curve reference only; excluded from overshoot CLI prescriptions) |

See [tests/host/README.md](tests/host/README.md) for detailed test cases and validation notes.

---

## Safety & Disclaimer

> **⚠️ ALWAYS REMOVE ALL PROPELLERS (PROPS OFF) BEFORE CONNECTING TO A FLIGHT CONTROLLER!**
>
> - This app performs **SPI Flash erases**, **PID / filter parameter writes**, and **CLI `save` reboots** directly over USB OTG. Improper tuning parameters or mechanical defects can cause motor overheating, smoke/burnout, or loss of control.
> - Always inspect airframe hardware (propellers, motor bearings, frame bolts) and review the parameter diff before writing to your flight controller. Test every tune change cautiously with a brief hover and finger-touch motor temperature check in a safe, open area.
> - This software is provided **"AS IS"** under the GNU GPLv3 without warranty of any kind. All risks and liabilities arising from tuning and flight operations rest solely with the user.

---

## License

Copyright (C) 2026 [johnsontylu](https://github.com/johnsontylu)

Released under the **GNU General Public License v3.0 (GPLv3)**. See [LICENSE](LICENSE) for full terms and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for third-party open-source attributions.
