#pragma once
#ifndef BBL_STREAM_ANALYZER_H_
#define BBL_STREAM_ANALYZER_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#ifndef BLACKBOX_METRICS_DEFINED
#define BLACKBOX_METRICS_DEFINED
struct BlackboxMetrics {
  float maxRateDegSec     = 0.0f; // 1. Peak absolute angular velocity or setpoint (deg/s, max of Roll & Pitch)
  float stepOvershootPct  = 0.0f; // 2. Mean step-response / snap-stop overshoot percentage (0% ~ 100%)
  float trackingDelayMs   = 0.0f; // 3. Mean Setpoint-to-Gyro tracking phase delay in milliseconds (ms)
  float propwashEnergyDb  = 0.0f; // 4. 20Hz ~ 70Hz propwash band gyro oscillation energy metric (dB scale, e.g. 0 ~ 80 dB)
  float motorNoiseHighDb  = 0.0f; // 5. >100Hz high-frequency motor/frame gyro noise energy metric (dB scale, e.g. 0 ~ 80 dB)
};
#endif

class BblStreamAnalyzer {
public:
  struct AxisDetailedMetrics {
    float maxRateDegSec     = 0.0f;
    float stepOvershootPct  = 0.0f;
    float trackingDelayMs   = 0.0f;
    float propwashEnergyDb  = 0.0f;
    float motorNoiseHighDb  = 0.0f;
    uint32_t stepEventCount = 0;
  };

  AxisDetailedMetrics rollMetrics;
  AxisDetailedMetrics pitchMetrics;

  BblStreamAnalyzer() { reset(); }

  void reset() {
    rollMetrics        = AxisDetailedMetrics{};
    pitchMetrics       = AxisDetailedMetrics{};
    binPos_            = 0;
    binLen_            = 0;
    validFrameCount_   = 0;
    corruptFrameDrops_ = 0;
    sampleRateHz_      = 1000.0f;
    sampleRateLocked_  = false;
    dtAccumUs_         = 0.0;
    dtSampleCount_     = 0;
    impactEventCount_  = 0;
    simplifiedPidsMode_ = 0;
    dMin_[0] = dMin_[1] = 0;
    resetSessionState();
    axes_[0].reset(sampleRateHz_);
    axes_[1].reset(sampleRateHz_);
  }

  // Feed arbitrary-sized chunks (e.g., 128B to 4096B from MSP or SD Card)
  void feedChunk(const uint8_t* data, size_t len) {
    if (data == nullptr || len == 0) return;

    size_t offset = 0;
    while (offset < len || (!inBinaryMode_ && binPos_ < binLen_)) {
      if (!inBinaryMode_) {
        const bool fromBinBuf = (binPos_ < binLen_);
        const uint8_t b       = fromBinBuf ? binBuf_[binPos_] : data[offset];
        auto consumeByte      = [&]() {
          if (fromBinBuf) {
            if (++binPos_ >= binLen_) {
              binPos_ = 0;
              binLen_ = 0;
            }
          } else {
            ++offset;
          }
        };

        // Every ASCII header line begins with "H " (0x48, 0x20). Note that GPS Home
        // binary frames also start with 'H' (0x48), followed by binary VB bytes rather than ' '.
        if (headerLineLen_ == 0) {
          if (b == '\r' || b == '\n' || b == 0x00 || b == 0xFF) {
            consumeByte();
            continue;
          }
          if (b != 'H') {
            if (isFrameDefReady()) {
              finalizeHeaders();
              inBinaryMode_ = true;
              continue;
            }
            consumeByte();
            continue;
          }
        } else if (headerLineLen_ == 1 && headerLineBuf_[0] == 'H') {
          if (b != ' ') {
            headerLineLen_ = 0;
            if (isFrameDefReady()) {
              finalizeHeaders();
              inBinaryMode_ = true;
              if (fromBinBuf && binPos_ > 0) {
                --binPos_;
              } else {
                appendBinaryByte(static_cast<uint8_t>('H'));
              }
              continue;
            }
            continue;
          }
        }

        consumeByte();
        if (b == '\n' || b == '\0') {
          if (headerLineLen_ > 0 && headerLineBuf_[headerLineLen_ - 1] == '\r') {
            --headerLineLen_;
          }
          headerLineBuf_[headerLineLen_] = '\0';
          parseHeaderLine(headerLineBuf_, headerLineLen_);
          headerLineLen_ = 0;
        } else if (headerLineLen_ + 1 < kHeaderLineCap) {
          headerLineBuf_[headerLineLen_++] = static_cast<char>(b);
        }
      } else {
        compactBinaryBuffer();
        if (offset < len) {
          const size_t toCopy = std::min(kBinBufCap - binLen_, len - offset);
          std::memcpy(binBuf_ + binLen_, data + offset, toCopy);
          binLen_ += toCopy;
          offset += toCopy;
        }

        const size_t prevPos = binPos_;
        processBinaryBuffer(false);
        if (inBinaryMode_ && offset >= len) break;
        if (inBinaryMode_ && binLen_ == kBinBufCap && binPos_ == prevPos) {
          ++binPos_;
        }
      }
    }
  }

  // Finalize statistical aggregations and return the combined BlackboxMetrics
  BlackboxMetrics finalizeAndGetMetrics() {
    if (inBinaryMode_) {
      processBinaryBuffer(true);
    }

    rollMetrics  = axes_[0].computeMetrics();
    pitchMetrics = axes_[1].computeMetrics();

    BlackboxMetrics out{};
    out.maxRateDegSec = std::max(rollMetrics.maxRateDegSec, pitchMetrics.maxRateDegSec);

    const uint32_t totalSteps = axes_[0].stepEventCount + axes_[1].stepEventCount;
    out.stepOvershootPct = (totalSteps > 0)
        ? clampf(static_cast<float>((axes_[0].stepOvershootSum + axes_[1].stepOvershootSum) /
                                    static_cast<double>(totalSteps)), 0.0f, 100.0f)
        : 0.0f;

    const uint32_t totalDelayWins = axes_[0].delayWindowCount + axes_[1].delayWindowCount;
    out.trackingDelayMs = (totalDelayWins > 0)
        ? static_cast<float>((axes_[0].delaySumMs + axes_[1].delaySumMs) /
                             static_cast<double>(totalDelayWins))
        : 0.0f;

    const double meanPw = 0.5 * (axes_[0].getMeanPropwashEnergy() + axes_[1].getMeanPropwashEnergy());
    const double meanMn = 0.5 * (axes_[0].getMeanMotorNoiseEnergy() + axes_[1].getMeanMotorNoiseEnergy());
    out.propwashEnergyDb = energyMeanSquareToDb(meanPw);
    out.motorNoiseHighDb = energyMeanSquareToDb(meanMn);
    return out;
  }

  // Accessors for diagnostics & UI progress display
  uint32_t getValidFrameCount() const { return validFrameCount_; }
  uint32_t getCorruptFrameDrops() const { return corruptFrameDrops_; }
  uint32_t getImpactEventCount() const { return impactEventCount_; }
  float getDetectedSampleRateHz() const { return sampleRateHz_; }
  bool isHeaderParsed() const { return headerParsed_; }
  int getSimplifiedPidsMode() const { return simplifiedPidsMode_; }
  bool isSimplifiedPidsEnabled() const { return simplifiedPidsMode_ != 0; }
  uint8_t getDMinRoll() const { return dMin_[0]; }
  uint8_t getDMinPitch() const { return dMin_[1]; }
  const AxisDetailedMetrics& getRollMetrics() const { return rollMetrics; }
  const AxisDetailedMetrics& getPitchMetrics() const { return pitchMetrics; }

private:
  static constexpr size_t kHeaderLineCap     = 1024;
  static constexpr size_t kBinBufCap         = 1024;
  static constexpr size_t kMinLookaheadBytes = 288;
  static constexpr size_t kMaxFields         = 64;
  static constexpr size_t kMaxAuxFields      = 24;
  static constexpr size_t kMaxFrameBytes     = 280;
  static constexpr float  kPi                = 3.14159265358979323846f;

  enum EncodingId : uint8_t {
    ENC_SIGNED_VB       = 0,
    ENC_UNSIGNED_VB     = 1,
    ENC_NEG_14BIT       = 3,
    ENC_TAG8_8SVB       = 6,
    ENC_TAG2_3S32       = 7,
    ENC_TAG8_4S16_V1    = 8,
    ENC_TAG8_4S16_V2    = 9,
    ENC_NULL            = 10,
    ENC_TAG2_3SVARIABLE = 11
  };

  enum PredictorId : uint8_t {
    PRED_0                    = 0,
    PRED_PREVIOUS             = 1,
    PRED_STRAIGHT_LINE        = 2,
    PRED_AVERAGE_2            = 3,
    PRED_MINTHROTTLE          = 4,
    PRED_MOTOR_0              = 5,
    PRED_INC                  = 6,
    PRED_HOME_COORD           = 7,
    PRED_1500                 = 8,
    PRED_VBATREF              = 9,
    PRED_LAST_MAIN_FRAME_TIME = 10,
    PRED_MINMOTOR             = 11,
    PRED_HOME_COORD_1         = 12
  };

  enum FlightLogEventId : uint8_t {
    EVT_SYNC_BEEP             = 0,
    EVT_AUTOTUNE_CYCLE_START  = 10,
    EVT_AUTOTUNE_CYCLE_RESULT = 11,
    EVT_AUTOTUNE_TARGETS      = 12,
    EVT_INFLIGHT_ADJUSTMENT   = 13,
    EVT_LOGGING_RESUME        = 14,
    EVT_DISARM                = 15,
    EVT_GTUNE_CYCLE_RESULT    = 20,
    EVT_FLIGHT_MODE           = 30,
    EVT_TWITCH_TEST           = 40,
    EVT_LOG_END               = 255
  };

  template <size_t N>
  struct FrameDef {
    uint8_t count       = 0;
    uint8_t predCount   = 0;
    uint8_t encCount    = 0;
    uint8_t signedFlag[N]{};
    uint8_t predictor[N]{};
    uint8_t rawEncoding[N]{};
    uint8_t encoding[N]{};

    void clear() { *this = FrameDef<N>{}; }
  };

  // Bounds-checked byte & variable-bit reader over lookahead buffer
  struct BitByteReader {
    const uint8_t* buf;
    size_t pos;
    size_t end;
    bool overflow;

    BitByteReader(const uint8_t* b, size_t p, size_t e)
        : buf(b), pos(p), end(e), overflow(false) {}

    uint8_t readByte() {
      if (pos >= end) {
        overflow = true;
        return 0;
      }
      return buf[pos++];
    }

    int8_t readS8() { return static_cast<int8_t>(readByte()); }

    int16_t readS16LE() {
      const uint16_t lo = readByte();
      const uint16_t hi = readByte();
      return static_cast<int16_t>(lo | (hi << 8));
    }

    uint32_t readU32LE() {
      const uint32_t b0 = readByte();
      const uint32_t b1 = readByte();
      const uint32_t b2 = readByte();
      const uint32_t b3 = readByte();
      return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
    }

    uint32_t readUnsignedVB() {
      uint32_t result = 0;
      uint32_t shift  = 0;
      for (int i = 0; i < 5; ++i) {
        const uint8_t b = readByte();
        if (overflow) return 0;
        result |= static_cast<uint32_t>(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0) return result;
        shift += 7;
      }
      overflow = true;
      return 0;
    }

    int32_t readSignedVB() {
      const uint32_t u = readUnsignedVB();
      return static_cast<int32_t>((u >> 1) ^ (~(u & 1u) + 1u));
    }

    int32_t readNeg14Bit() {
      return -signExtend<14>(readUnsignedVB() & 0x3FFFu);
    }

    void readTag8_8SVB(int32_t* out, uint8_t groupCount) {
      if (groupCount == 0) return;
      if (groupCount == 1) {
        out[0] = readSignedVB();
        return;
      }
      uint8_t header = readByte();
      for (uint8_t i = 0; i < groupCount; ++i, header >>= 1) {
        out[i] = (header & 0x01u) ? readSignedVB() : 0;
      }
    }

    void readVarByteTriple(uint8_t lead, int32_t* out) {
      // Lower 6 bits: 3 pairs of 2-bit byte-width selectors (bits [1:0]=f0, [3:2]=f1, [5:4]=f2)
      for (int i = 0; i < 3; ++i, lead >>= 2) {
        switch (lead & 0x03u) {
          case 0: out[i] = readS8(); break;
          case 1: out[i] = readS16LE(); break;
          case 2: {
            const uint32_t b0 = readByte();
            const uint32_t b1 = readByte();
            const uint32_t b2 = readByte();
            out[i] = signExtend<24>(b0 | (b1 << 8) | (b2 << 16));
            break;
          }
          case 3: out[i] = static_cast<int32_t>(readU32LE()); break;
        }
      }
    }

    void readTag2_3S32(int32_t* out) {
      const uint8_t lead = readByte();
      switch (lead >> 6) {
        case 0:
          out[0] = signExtend<2>((lead >> 4) & 0x03u);
          out[1] = signExtend<2>((lead >> 2) & 0x03u);
          out[2] = signExtend<2>(lead & 0x03u);
          break;
        case 1: {
          out[0] = signExtend<4>(lead & 0x0Fu);
          const uint8_t b2 = readByte();
          out[1] = signExtend<4>((b2 >> 4) & 0x0Fu);
          out[2] = signExtend<4>(b2 & 0x0Fu);
          break;
        }
        case 2: {
          out[0] = signExtend<6>(lead & 0x3Fu);
          const uint8_t b2 = readByte();
          const uint8_t b3 = readByte();
          out[1] = signExtend<6>(b2 & 0x3Fu);
          out[2] = signExtend<6>(b3 & 0x3Fu);
          break;
        }
        case 3:
          readVarByteTriple(lead, out);
          break;
      }
    }

    void readTag2_3SVariable(int32_t* out) {
      const uint8_t lead = readByte();
      switch (lead >> 6) {
        case 0:
          out[0] = signExtend<2>((lead >> 4) & 0x03u);
          out[1] = signExtend<2>((lead >> 2) & 0x03u);
          out[2] = signExtend<2>(lead & 0x03u);
          break;
        case 1: {
          const uint8_t b2 = readByte();
          out[0] = signExtend<5>((lead & 0x3Eu) >> 1);
          out[1] = signExtend<5>(((lead & 0x01u) << 4) | ((b2 & 0xF0u) >> 4));
          out[2] = signExtend<4>(b2 & 0x0Fu);
          break;
        }
        case 2: {
          const uint8_t b2 = readByte();
          const uint8_t b3 = readByte();
          out[0] = signExtend<8>(((lead & 0x3Fu) << 2) | ((b2 & 0xC0u) >> 6));
          out[1] = signExtend<7>(((b2 & 0x3Fu) << 1) | ((b3 & 0x80u) >> 7));
          out[2] = signExtend<7>(b3 & 0x7Fu);
          break;
        }
        case 3:
          readVarByteTriple(lead, out);
          break;
      }
    }

    void readTag8_4S16_V1(int32_t* out) {
      uint8_t selector = readByte();
      for (int i = 0; i < 4; ++i, selector >>= 2) {
        switch (selector & 0x03u) {
          case 0: out[i] = 0; break;
          case 1: {
            const uint8_t combined = readByte();
            out[i] = signExtend<4>(combined & 0x0Fu);
            ++i;
            selector >>= 2;
            if (i < 4) out[i] = signExtend<4>((combined >> 4) & 0x0Fu);
            break;
          }
          case 2: out[i] = readS8(); break;
          case 3: out[i] = readS16LE(); break;
        }
      }
    }

    void readTag8_4S16_V2(int32_t* out, bool selector3UsesSignedVb = false) {
      uint8_t selector = readByte();
      int nibbleIndex  = 0;
      uint8_t buffer   = 0;
      for (int i = 0; i < 4; ++i, selector >>= 2) {
        switch (selector & 0x03u) {
          case 0:
            out[i] = 0;
            break;
          case 1:
            if (nibbleIndex == 0) {
              buffer      = readByte();
              out[i]      = signExtend<4>((buffer >> 4) & 0x0Fu);
              nibbleIndex = 1;
            } else {
              out[i]      = signExtend<4>(buffer & 0x0Fu);
              nibbleIndex = 0;
            }
            break;
          case 2:
            if (nibbleIndex == 0) {
              out[i] = readS8();
            } else {
              uint8_t c = static_cast<uint8_t>((buffer & 0x0Fu) << 4);
              buffer    = readByte();
              c |= static_cast<uint8_t>((buffer >> 4) & 0x0Fu);
              out[i] = static_cast<int8_t>(c);
            }
            break;
          case 3:
            if (selector3UsesSignedVb) {
              nibbleIndex = 0;
              out[i]      = readSignedVB();
            } else if (nibbleIndex == 0) {
              const uint32_t hi = readByte();
              const uint32_t lo = readByte();
              out[i] = static_cast<int16_t>((hi << 8) | lo);
            } else {
              const uint32_t c1 = readByte();
              const uint32_t c2 = readByte();
              out[i] = static_cast<int16_t>(
                  (static_cast<uint32_t>(buffer & 0x0Fu) << 12) | (c1 << 4) | ((c2 >> 4) & 0x0Fu));
              buffer = static_cast<uint8_t>(c2);
            }
            break;
        }
      }
    }
  };

  // Second-order RBJ Audio EQ Cookbook Biquad Filter (Direct Form II Transposed)
  struct BiquadFilter {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void resetState() { z1 = z2 = 0.0f; }

    void configureBandpass(float fsHz, float f0Hz, float q) {
      const double fs    = (fsHz > 0.0f) ? static_cast<double>(fsHz) : 1000.0;
      const double f0    = std::min(static_cast<double>(f0Hz), 0.42 * fs);
      const double w0    = 2.0 * static_cast<double>(kPi) * f0 / fs;
      const double alpha = std::sin(w0) / (2.0 * static_cast<double>(q));
      const double a0    = 1.0 + alpha;
      b0 = static_cast<float>(alpha / a0);
      b1 = 0.0f;
      b2 = static_cast<float>(-alpha / a0);
      a1 = static_cast<float>((-2.0 * std::cos(w0)) / a0);
      a2 = static_cast<float>((1.0 - alpha) / a0);
    }

    void configureHighpass(float fsHz, float fcHz, float q) {
      const double fs    = (fsHz > 0.0f) ? static_cast<double>(fsHz) : 1000.0;
      const double fc    = std::min(static_cast<double>(fcHz), 0.44 * fs);
      const double w0    = 2.0 * static_cast<double>(kPi) * fc / fs;
      const double cosW0 = std::cos(w0);
      const double alpha = std::sin(w0) / (2.0 * static_cast<double>(q));
      const double a0    = 1.0 + alpha;
      const double half  = 0.5 * (1.0 + cosW0);
      b0 = static_cast<float>(half / a0);
      b1 = static_cast<float>(-(1.0 + cosW0) / a0);
      b2 = static_cast<float>(half / a0);
      a1 = static_cast<float>((-2.0 * cosW0) / a0);
      a2 = static_cast<float>((1.0 - alpha) / a0);
    }

    float process(float x) {
      const float y = b0 * x + z1;
      z1 = b1 * x - a1 * y + z2;
      z2 = b2 * x - a2 * y;
      return y;
    }
  };

  // Per-axis streaming DSP analyzer (Roll = 0, Pitch = 1)
  struct AxisDspState {
    static constexpr size_t kXcorrBufCap = 128; // Power-of-two >= 64 + 25
    static constexpr size_t kXcorrWinLen = 64;
    static constexpr size_t kXcorrMaxLag = 25;
    static constexpr size_t kXcorrStride = 32;

    enum StopPhase : uint8_t { STOP_IDLE = 0, STOP_HIGH_RATE, STOP_DECEL, STOP_OBSERVE };
    enum StepUpPhase : uint8_t { UP_WAIT_LOW = 0, UP_ARMED_LOW, UP_RISING, UP_PLATEAU };

    float maxRateDegSec        = 0.0f;
    StopPhase stopPhase        = STOP_IDLE;
    float stopSign             = 1.0f;
    float highDurMs            = 0.0f;
    float peakRateBeforeStop   = 0.0f;
    float decelStartRate       = 0.0f;
    float decelElapsedMs       = 0.0f;
    float obsElapsedMs         = 0.0f;
    float minSignedResidual    = 0.0f;
    float maxStopExcursion     = 0.0f;
    bool  crossedOrRebounded   = false;
    float prevSetpoint         = 0.0f;
    float prevGyro             = 0.0f;
    bool  hasPrevSample        = false;
    float stepCooldownMs       = 0.0f;

    StepUpPhase upPhase        = UP_WAIT_LOW;
    float lowHoldMs            = 0.0f;
    float riseElapsedMs        = 0.0f;
    float upSign               = 1.0f;
    float plateauRef           = 0.0f;
    float plateauDurMs         = 0.0f;
    double plateauSpSum        = 0.0;
    uint32_t plateauSamples    = 0;
    float maxUpExcursion       = 0.0f;
    bool  upGyroCrossedSp      = false;

    double   stepOvershootSum  = 0.0;
    uint32_t stepEventCount    = 0;

    int      dsFactor          = 1;
    int      dsCount           = 0;
    float    dsSpAccum         = 0.0f;
    float    dsGyAccum         = 0.0f;
    float    dsDtMs            = 1.0f;
    float    spRing[kXcorrBufCap]{};
    float    gyRing[kXcorrBufCap]{};
    uint32_t ringWriteIdx      = 0;
    uint32_t ringTotalWritten  = 0;
    uint32_t samplesSinceEval  = 0;
    double   delaySumMs        = 0.0;
    uint32_t delayWindowCount  = 0;

    // Paired gyro & setpoint filters isolate uncommanded oscillation from delayed stick edges
    BiquadFilter propwashGyroBpf, propwashSpBpf;
    BiquadFilter motorNoiseGyroHpf, motorNoiseSpHpf;
    uint32_t filterWarmupSamples = 0;
    uint32_t settleThreshold     = 20;

    double   pwGyroActiveSum = 0.0, pwSpActiveSum = 0.0;
    uint64_t pwActiveCount   = 0;
    double   pwGyroAllSum    = 0.0, pwSpAllSum    = 0.0;
    uint64_t pwAllCount      = 0;

    double   mnGyroActiveSum = 0.0, mnSpActiveSum = 0.0;
    uint64_t mnActiveCount   = 0;
    double   mnGyroAllSum    = 0.0, mnSpAllSum    = 0.0;
    uint64_t mnAllCount      = 0;

    void configureSampleRate(float fsHz, bool resetStates) {
      if (fsHz < 100.0f) fsHz = 100.0f;
      propwashGyroBpf.configureBandpass(fsHz, 42.0f, 0.85f);
      propwashSpBpf.configureBandpass(fsHz, 42.0f, 0.85f);
      motorNoiseGyroHpf.configureHighpass(fsHz, 110.0f, 0.70710678f);
      motorNoiseSpHpf.configureHighpass(fsHz, 110.0f, 0.70710678f);

      dsFactor = (fsHz > 1500.0f) ? std::max(1, static_cast<int>(std::lround(fsHz / 1000.0f))) : 1;
      dsDtMs   = 1000.0f * static_cast<float>(dsFactor) / fsHz;
      settleThreshold = static_cast<uint32_t>(std::max(8.0f, 0.020f * fsHz));

      if (resetStates) {
        propwashGyroBpf.resetState();
        propwashSpBpf.resetState();
        motorNoiseGyroHpf.resetState();
        motorNoiseSpHpf.resetState();
        dsCount = 0;
        dsSpAccum = dsGyAccum = 0.0f;
        ringWriteIdx = ringTotalWritten = samplesSinceEval = 0;
      }
    }

    void reset(float fsHz) {
      *this = AxisDspState{};
      configureSampleRate(fsHz, true);
    }

    void abortActiveDetectors(bool resetWarmup = false) {
      stopPhase        = STOP_IDLE;
      upPhase          = UP_WAIT_LOW;
      dsCount          = 0;
      dsSpAccum        = dsGyAccum = 0.0f;
      ringTotalWritten = 0;
      samplesSinceEval = 0;
      if (resetWarmup) {
        filterWarmupSamples = 0;
      }
    }

    void processSample(float setpointDegSec,
                       float gyroDegSec,
                       float noiseGyroDegSec,
                       float dtMs,
                       bool isActiveFlight,
                       bool allowStepAndDelay,
                       bool isArmedAndClean) {
      if (dtMs <= 0.0f || dtMs > 100.0f) dtMs = 1.0f;

      const float absGyro = std::fabs(gyroDegSec);
      const float absSp   = std::fabs(setpointDegSec);
      if (isArmedAndClean) {
        if (absGyro <= 2500.0f && absGyro <= absSp + 300.0f && absGyro > maxRateDegSec) {
          maxRateDegSec = absGyro;
        }
        if (absSp <= 2500.0f && absSp > maxRateDegSec) {
          maxRateDegSec = absSp;
        }
      }

      if (isArmedAndClean && allowStepAndDelay) {
        if (stepCooldownMs > 0.0f) stepCooldownMs = std::max(0.0f, stepCooldownMs - dtMs);
        updateSnapStopDetector(setpointDegSec, gyroDegSec, dtMs);
        updateStepUpDetector(setpointDegSec, gyroDegSec, dtMs);

        dsSpAccum += setpointDegSec;
        dsGyAccum += gyroDegSec;
        if (++dsCount >= dsFactor) {
          const float inv = 1.0f / static_cast<float>(dsCount);
          pushDownsampledPair(dsSpAccum * inv, dsGyAccum * inv);
          dsCount   = 0;
          dsSpAccum = dsGyAccum = 0.0f;
        }
      } else {
        // Angle / Horizon 自穩模式、Disarm 或碰撞隔離窗：略過 StepOvershoot 與 TrackingDelay 累積並重置狀態避免切換假邊緣
        abortActiveDetectors(false);
      }
      prevSetpoint  = setpointDegSec;
      prevGyro      = gyroDegSec;
      hasPrevSample = true;

      const float yBpGy = propwashGyroBpf.process(gyroDegSec);
      const float yBpSp = propwashSpBpf.process(setpointDegSec);
      const float yHpGy = motorNoiseGyroHpf.process(noiseGyroDegSec);
      const float yHpSp = motorNoiseSpHpf.process(setpointDegSec);

      if (++filterWarmupSamples > settleThreshold && isArmedAndClean) {
        const double eBpGy = static_cast<double>(yBpGy) * static_cast<double>(yBpGy);
        const double eBpSp = static_cast<double>(yBpSp) * static_cast<double>(yBpSp);
        const double eHpGy = static_cast<double>(yHpGy) * static_cast<double>(yHpGy);
        const double eHpSp = static_cast<double>(yHpSp) * static_cast<double>(yHpSp);

        pwGyroAllSum += eBpGy; pwSpAllSum += eBpSp; ++pwAllCount;
        mnGyroAllSum += eHpGy; mnSpAllSum += eHpSp; ++mnAllCount;
        // 靜桿洗槳篩選：僅在有效飛行且打桿速度 < 60 deg/s 時累加洗槳能量，避免把大打桿追隨誤差誤判為洗槳
        if (isActiveFlight && absSp < 60.0f) {
          pwGyroActiveSum += eBpGy; pwSpActiveSum += eBpSp; ++pwActiveCount;
        }
        if (isActiveFlight || absGyro > 15.0f) {
          mnGyroActiveSum += eHpGy; mnSpActiveSum += eHpSp; ++mnActiveCount;
        }
      }
    }

    double getMeanPropwashEnergy() const {
      if (pwActiveCount >= 32) {
        return std::max(0.0, (pwGyroActiveSum - pwSpActiveSum) / static_cast<double>(pwActiveCount));
      }
      return (pwAllCount > 0)
          ? std::max(0.0, (pwGyroAllSum - pwSpAllSum) / static_cast<double>(pwAllCount)) : 0.0;
    }

    double getMeanMotorNoiseEnergy() const {
      if (mnActiveCount >= 32) {
        return std::max(0.0, (mnGyroActiveSum - mnSpActiveSum) / static_cast<double>(mnActiveCount));
      }
      return (mnAllCount > 0)
          ? std::max(0.0, (mnGyroAllSum - mnSpAllSum) / static_cast<double>(mnAllCount)) : 0.0;
    }

    AxisDetailedMetrics computeMetrics() {
      if (upPhase == UP_PLATEAU && plateauDurMs >= 25.0f && plateauSamples > 0 && stepCooldownMs <= 0.0f) {
        const float meanPlat = static_cast<float>(plateauSpSum / static_cast<double>(plateauSamples));
        if (meanPlat > 180.0f) {
          recordStepEvent((maxUpExcursion / meanPlat) * 100.0f);
          upPhase = UP_WAIT_LOW;
        }
      }
      if (stopPhase == STOP_OBSERVE && obsElapsedMs >= 35.0f && peakRateBeforeStop > 250.0f &&
          stepCooldownMs <= 0.0f) {
        recordStepEvent((maxStopExcursion / peakRateBeforeStop) * 100.0f);
        stopPhase = STOP_IDLE;
      }

      AxisDetailedMetrics m{};
      m.maxRateDegSec    = maxRateDegSec;
      m.stepEventCount   = stepEventCount;
      m.stepOvershootPct = (stepEventCount > 0)
          ? clampf(static_cast<float>(stepOvershootSum / static_cast<double>(stepEventCount)), 0.0f, 100.0f)
          : 0.0f;
      m.trackingDelayMs  = (delayWindowCount > 0)
          ? static_cast<float>(delaySumMs / static_cast<double>(delayWindowCount))
          : 0.0f;
      m.propwashEnergyDb = energyMeanSquareToDb(getMeanPropwashEnergy());
      m.motorNoiseHighDb = energyMeanSquareToDb(getMeanMotorNoiseEnergy());
      return m;
    }

  private:
    void recordStepEvent(float overshootPct) {
      if (stepCooldownMs > 0.0f) return;
      // 物理上 PID 正常超調極少超過 85%；若單筆事件 > 85% 屬擦撞/干擾離群值，直接剔除不污染全場均值
      if (!std::isfinite(overshootPct) || overshootPct > 85.0f) return;
      stepOvershootSum += static_cast<double>(clampf(overshootPct, 0.0f, 85.0f));
      ++stepEventCount;
      stepCooldownMs = 25.0f;
    }

    void enterStopObserve(float sp, float gy) {
      stopPhase          = STOP_OBSERVE;
      obsElapsedMs       = 0.0f;
      const float res    = (gy - sp) * stopSign;
      minSignedResidual  = res;
      crossedOrRebounded = (res <= 0.0f);
      maxStopExcursion   = crossedOrRebounded ? -res : 0.0f;
    }

    void updateSnapStopDetector(float sp, float gy, float dtMs) {
      const float absSp  = std::fabs(sp);
      const float spSign = (sp >= 0.0f) ? 1.0f : -1.0f;

      switch (stopPhase) {
        case STOP_IDLE:
          if (absSp > 250.0f) {
            stopPhase          = STOP_HIGH_RATE;
            stopSign           = spSign;
            highDurMs          = dtMs;
            peakRateBeforeStop = absSp;
          }
          break;
        case STOP_HIGH_RATE:
          if (sp * stopSign > 250.0f) {
            highDurMs += dtMs;
            if (absSp > peakRateBeforeStop) peakRateBeforeStop = absSp;
          } else if (highDurMs >= 15.0f) {
            const float prevAbs   = hasPrevSample ? std::fabs(prevSetpoint) : peakRateBeforeStop;
            const float instDecel = (prevAbs - absSp) / (dtMs * 1e-3f);
            if (absSp < 35.0f && instDecel > 4000.0f) {
              enterStopObserve(sp, gy);
            } else {
              stopPhase      = STOP_DECEL;
              decelStartRate = prevAbs;
              decelElapsedMs = dtMs;
            }
          } else {
            stopPhase = STOP_IDLE;
          }
          break;
        case STOP_DECEL:
          decelElapsedMs += dtMs;
          if (decelElapsedMs > 75.0f || sp * stopSign < -50.0f || absSp > decelStartRate + 30.0f) {
            stopPhase = (absSp > 250.0f) ? STOP_HIGH_RATE : STOP_IDLE;
            if (stopPhase == STOP_HIGH_RATE) {
              stopSign = spSign; highDurMs = dtMs; peakRateBeforeStop = absSp;
            }
            break;
          }
          if (absSp < 35.0f) {
            const float avgDecel  = (decelStartRate - absSp) / (decelElapsedMs * 1e-3f);
            const float prevAbs   = hasPrevSample ? std::fabs(prevSetpoint) : decelStartRate;
            const float instDecel = (prevAbs - absSp) / (dtMs * 1e-3f);
            if (avgDecel > 4000.0f || instDecel > 4000.0f) enterStopObserve(sp, gy);
            else stopPhase = STOP_IDLE;
          }
          break;
        case STOP_OBSERVE: {
          obsElapsedMs += dtMs;
          if (absSp >= 50.0f) {
            if (obsElapsedMs >= 35.0f) recordStepEvent((maxStopExcursion / peakRateBeforeStop) * 100.0f);
            stopPhase = (absSp > 250.0f) ? STOP_HIGH_RATE : STOP_IDLE;
            if (stopPhase == STOP_HIGH_RATE) {
              stopSign = spSign; highDurMs = dtMs; peakRateBeforeStop = absSp;
            }
            break;
          }
          const float signedRes = (gy - sp) * stopSign;
          if (!crossedOrRebounded) {
            if (signedRes <= 0.0f) {
              crossedOrRebounded = true;
              maxStopExcursion   = std::max(maxStopExcursion, -signedRes);
            } else if (signedRes < minSignedResidual) {
              minSignedResidual = signedRes;
            } else if (minSignedResidual < 0.35f * peakRateBeforeStop &&
                       signedRes > minSignedResidual + 8.0f) {
              crossedOrRebounded = true;
              maxStopExcursion   = std::max(maxStopExcursion, signedRes);
            }
          } else {
            maxStopExcursion = std::max(maxStopExcursion, std::fabs(gy - sp));
          }
          if (obsElapsedMs >= 90.0f) {
            recordStepEvent((maxStopExcursion / peakRateBeforeStop) * 100.0f);
            stopPhase = STOP_IDLE;
          }
          break;
        }
      }
    }

    void enterPlateau(float absSp, float signedGy) {
      upPhase         = UP_PLATEAU;
      plateauRef      = absSp;
      plateauDurMs    = 0.0f;
      plateauSpSum    = static_cast<double>(absSp);
      plateauSamples  = 1;
      upGyroCrossedSp = (signedGy >= absSp);
      maxUpExcursion  = upGyroCrossedSp ? (signedGy - absSp) : 0.0f;
    }

    void updateStepUpDetector(float sp, float gy, float dtMs) {
      const float absSp  = std::fabs(sp);
      const float spSign = (sp >= 0.0f) ? 1.0f : -1.0f;

      switch (upPhase) {
        case UP_WAIT_LOW:
          if (absSp < 30.0f) { lowHoldMs = dtMs; upPhase = UP_ARMED_LOW; }
          break;
        case UP_ARMED_LOW:
          if (absSp < 30.0f) {
            lowHoldMs += dtMs;
          } else if (lowHoldMs >= 3.0f) {
            upPhase = UP_RISING; upSign = spSign; riseElapsedMs = dtMs;
            if (absSp > 180.0f) enterPlateau(absSp, gy * upSign);
          } else {
            upPhase = UP_WAIT_LOW;
          }
          break;
        case UP_RISING:
          riseElapsedMs += dtMs;
          if (sp * upSign < 0.0f || riseElapsedMs > 25.0f) {
            upPhase   = (absSp < 30.0f) ? UP_ARMED_LOW : UP_WAIT_LOW;
            lowHoldMs = (absSp < 30.0f) ? dtMs : 0.0f;
            break;
          }
          if (absSp > 180.0f) {
            const float prevAbs   = hasPrevSample ? std::fabs(prevSetpoint) : 0.0f;
            const float instSlope = std::fabs(absSp - prevAbs) / (dtMs * 1e-3f);
            const float avgSlope  = (absSp - 30.0f) / (riseElapsedMs * 1e-3f);
            if (instSlope < 1200.0f && avgSlope > 5000.0f) enterPlateau(absSp, gy * upSign);
          }
          break;
        case UP_PLATEAU: {
          const float signedSp = sp * upSign;
          const bool inBand = (signedSp > 180.0f) &&
                              (signedSp >= 0.85f * plateauRef) &&
                              (signedSp <= 1.15f * plateauRef);
          if (inBand && plateauDurMs < 90.0f) {
            plateauDurMs += dtMs;
            plateauSpSum += static_cast<double>(signedSp);
            ++plateauSamples;
            if (plateauDurMs <= 5.0f) {
              plateauRef = static_cast<float>(plateauSpSum / static_cast<double>(plateauSamples));
            }
            const float signedGy = gy * upSign;
            if (signedGy >= signedSp) {
              upGyroCrossedSp = true;
              maxUpExcursion  = std::max(maxUpExcursion, signedGy - signedSp);
            }
          } else {
            if (plateauDurMs >= 25.0f && plateauSamples > 0) {
              const float meanPlat = static_cast<float>(plateauSpSum / static_cast<double>(plateauSamples));
              if (meanPlat > 180.0f) recordStepEvent((maxUpExcursion / meanPlat) * 100.0f);
            }
            upPhase   = (absSp < 30.0f) ? UP_ARMED_LOW : UP_WAIT_LOW;
            lowHoldMs = (absSp < 30.0f) ? dtMs : 0.0f;
          }
          break;
        }
      }
    }

    void pushDownsampledPair(float sp, float gy) {
      const uint32_t idx = ringWriteIdx & (kXcorrBufCap - 1u);
      spRing[idx] = sp;
      gyRing[idx] = gy;
      ++ringWriteIdx;
      ++ringTotalWritten;
      if (++samplesSinceEval >= kXcorrStride && ringTotalWritten >= (kXcorrWinLen + kXcorrMaxLag)) {
        samplesSinceEval = 0;
        evaluateCrossCorrelation();
      }
    }

    void evaluateCrossCorrelation() {
      const uint32_t winStart = ringWriteIdx - kXcorrWinLen;
      double spSqSum = 0.0, spMean = 0.0, gySqSum = 0.0;
      for (size_t n = 0; n < kXcorrWinLen; ++n) {
        const uint32_t p = (winStart + static_cast<uint32_t>(n)) & (kXcorrBufCap - 1u);
        const double s = static_cast<double>(spRing[p]);
        const double g = static_cast<double>(gyRing[p]);
        spSqSum += s * s;
        spMean  += s;
        gySqSum += g * g;
      }

      const double spRms = std::sqrt(spSqSum / static_cast<double>(kXcorrWinLen));
      if (spRms <= 80.0 || gySqSum < 1e-3) return;
      spMean /= static_cast<double>(kXcorrWinLen);
      if ((spSqSum / static_cast<double>(kXcorrWinLen)) - (spMean * spMean) < 100.0) return;

      double corr[kXcorrMaxLag + 1]{};
      size_t bestK    = 0;
      double bestCorr = -1e30;

      for (size_t k = 0; k <= kXcorrMaxLag; ++k) {
        double dot = 0.0, lagSpSq = 0.0;
        for (size_t n = 0; n < kXcorrWinLen; ++n) {
          const uint32_t tIdx    = (winStart + static_cast<uint32_t>(n)) & (kXcorrBufCap - 1u);
          const uint32_t tLagIdx = (winStart + static_cast<uint32_t>(n) - static_cast<uint32_t>(k)) &
                                   (kXcorrBufCap - 1u);
          const double s = static_cast<double>(spRing[tLagIdx]);
          const double g = static_cast<double>(gyRing[tIdx]);
          dot     += s * g;
          lagSpSq += s * s;
        }
        corr[k] = dot / (std::sqrt(lagSpSq * gySqSum) + 1e-9);
        if (corr[k] > bestCorr) {
          bestCorr = corr[k];
          bestK    = k;
        }
      }
      if (bestCorr < 0.5) return;

      double kFrac = static_cast<double>(bestK);
      if (bestK > 0 && bestK < kXcorrMaxLag) {
        const double denom = corr[bestK - 1] - 2.0 * corr[bestK] + corr[bestK + 1];
        if (denom < -1e-9) {
          const double delta = 0.5 * (corr[bestK - 1] - corr[bestK + 1]) / denom;
          kFrac += (delta < -0.5) ? -0.5 : ((delta > 0.5) ? 0.5 : delta);
        }
      }
      delaySumMs += std::max(0.0, kFrac * static_cast<double>(dsDtMs));
      ++delayWindowCount;
    }
  };

  template <unsigned Bits>
  static constexpr int32_t signExtend(uint32_t val) {
    static_assert(Bits >= 2 && Bits < 32, "Invalid bit width");
    const uint32_t mask = (1u << Bits) - 1u;
    const uint32_t sign = 1u << (Bits - 1u);
    return static_cast<int32_t>(((val & mask) ^ sign) - sign);
  }

  static float clampf(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
  }

  static float energyMeanSquareToDb(double meanSquare) {
    if (meanSquare <= 0.0 || !std::isfinite(meanSquare)) return 0.0f;
    const float rms = static_cast<float>(std::sqrt(meanSquare));
    return clampf(20.0f * std::log10(rms + 1.0f) * 2.2f, 0.0f, 80.0f);
  }

  static float uint32BitsToFloat(uint32_t bits) {
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(float));
    return f;
  }

  static bool isValidFrameMarker(uint8_t b) {
    return b == 'I' || b == 'P' || b == 'S' || b == 'E' || b == 'G' || b == 'H';
  }

  void resetSessionState() {
    inBinaryMode_       = false;
    headerParsed_       = false;
    headerLineLen_      = 0;
    dataVersion_        = 2;
    hasExplicitDataVer_ = false;
    tag8V2UsesSignedVb_ = false;

    looptimeUs_         = 0;
    gyroSyncDenom_      = 1;
    pidProcessDenom_    = 1;
    frameIntervalI_     = 32;
    frameIntervalPNum_  = 1;
    frameIntervalPDen_  = 1;
    hasPInterval_       = false;
    pRatio_             = 0;

    minThrottle_        = 1070;
    motorOutputLow_     = 1070;
    hasMotorOutputLow_  = false;
    vbatRef_            = 0;
    rawGyroScale_       = 1.0f;
    highResScale_       = 1.0f;
    gyroScaleToDegSec_  = 1.0f;

    frameI_.clear();
    frameP_.clear();
    frameS_.clear();
    frameG_.clear();
    frameH_.clear();

    idxLoopIter_ = idxTime_ = idxMotor0_ = -1;
    idxSFlightModeFlags_ = -1;
    currentFlightModeFlags_ = 0;
    disarmEventSeen_ = false;
    impactCooldownMs_ = 0.0f;
    debugMode_ = -1;
    idxGpsHome_[0] = idxGpsHome_[1] = -1;
    for (int i = 0; i < 2; ++i) {
      idxAxisP_[i] = idxAxisD_[i] = idxGyro_[i] = idxGyroUnfilt_[i] = idxDebug_[i] = -1;
      pidPGain_[i] = 45.0f;
    }
    for (int i = 0; i < 4; ++i) {
      idxRcCommand_[i] = idxSetpoint_[i] = -1;
    }

    std::memset(history_, 0, sizeof(history_));
    std::memset(lastIframe_, 0, sizeof(lastIframe_));
    std::memset(gpsHomeHistory_, 0, sizeof(gpsHomeHistory_));
    hasPrevMainFrame_ = false;
    inSync_           = true;
    lastMainIter_     = 0;
    lastMainTimeUs_   = 0;
    ringPrevIdx_      = 0;
    ringPrev2Idx_     = 0;
  }

  bool isFrameDefReady() const {
    return frameI_.count > 0 &&
           frameI_.encCount >= frameI_.count &&
           frameI_.predCount >= frameI_.count &&
           frameP_.encCount >= frameI_.count &&
           frameP_.predCount >= frameI_.count;
  }

  static void trimSpan(const char*& begin, const char*& end) {
    while (begin < end && (*begin == ' ' || *begin == '\t')) ++begin;
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) --end;
  }

  static bool spanEquals(const char* b, const char* e, const char* lit) {
    const size_t n = static_cast<size_t>(e - b);
    return std::strlen(lit) == n && std::memcmp(b, lit, n) == 0;
  }

  template <size_t N>
  static uint8_t parseUint8Csv(const char* val, uint8_t (&dst)[N]) {
    uint8_t count = 0;
    const char* p = val;
    while (*p != '\0' && count < N) {
      while (*p == ' ' || *p == '\t') ++p;
      if (*p == '\0') break;
      char* endPtr = nullptr;
      const long v = std::strtol(p, &endPtr, 10);
      if (endPtr != p) {
        dst[count++] = static_cast<uint8_t>(v & 0xFF);
        p = endPtr;
      }
      while (*p != '\0' && *p != ',') ++p;
      if (*p == ',') ++p;
    }
    return count;
  }

  static uint8_t countCsvColumns(const char* csv, size_t maxCols) {
    if (*csv == '\0') return 0;
    uint8_t count = 1;
    for (const char* p = csv; *p != '\0'; ++p) {
      if (*p == ',' && count < maxCols) ++count;
    }
    return count;
  }

  void parseHeaderLine(const char* line, size_t len) {
    if (len < 4 || line[0] != 'H' || line[1] != ' ') return;
    const char* colon = static_cast<const char*>(std::memchr(line + 2, ':', len - 2));
    if (colon == nullptr) return;

    const char* keyB = line + 2;
    const char* keyE = colon;
    const char* valB = colon + 1;
    const char* valE = line + len;
    trimSpan(keyB, keyE);
    trimSpan(valB, valE);

    if (keyE - keyB > 8 && std::memcmp(keyB, "Field ", 6) == 0 && keyB[7] == ' ') {
      const char* propB = keyB + 8;
      const char* propE = keyE;
      trimSpan(propB, propE);
      parseFieldHeader(keyB[6], propB, propE, valB);
      return;
    }

    if (spanEquals(keyB, keyE, "Data version")) {
      dataVersion_        = static_cast<int>(std::strtol(valB, nullptr, 10));
      hasExplicitDataVer_ = true;
    } else if (spanEquals(keyB, keyE, "looptime")) {
      looptimeUs_ = static_cast<uint32_t>(std::strtoul(valB, nullptr, 10));
    } else if (spanEquals(keyB, keyE, "gyro_sync_denom")) {
      const long v = std::strtol(valB, nullptr, 10);
      if (v > 0) gyroSyncDenom_ = static_cast<uint32_t>(v);
    } else if (spanEquals(keyB, keyE, "pid_process_denom")) {
      const long v = std::strtol(valB, nullptr, 10);
      if (v > 0) pidProcessDenom_ = static_cast<uint32_t>(v);
    } else if (spanEquals(keyB, keyE, "I interval")) {
      const long v = std::strtol(valB, nullptr, 10);
      frameIntervalI_ = (v >= 1) ? static_cast<uint32_t>(v) : 1u;
    } else if (spanEquals(keyB, keyE, "P interval")) {
      hasPInterval_ = true;
      const char* slash = static_cast<const char*>(
          std::memchr(valB, '/', static_cast<size_t>(valE - valB)));
      if (slash != nullptr) {
        const long num = std::strtol(valB, nullptr, 10);
        const long den = std::strtol(slash + 1, nullptr, 10);
        frameIntervalPNum_ = (num >= 0) ? static_cast<uint32_t>(num) : 1u;
        frameIntervalPDen_ = (den >= 1) ? static_cast<uint32_t>(den) : 1u;
      } else {
        const long den = std::strtol(valB, nullptr, 10);
        frameIntervalPNum_ = (den <= 0) ? 0u : 1u;
        frameIntervalPDen_ = (den <= 0) ? 1u : static_cast<uint32_t>(den);
      }
    } else if (spanEquals(keyB, keyE, "P ratio")) {
      const long v = std::strtol(valB, nullptr, 10);
      if (v > 0) pRatio_ = static_cast<uint32_t>(v);
    } else if (spanEquals(keyB, keyE, "minthrottle")) {
      minThrottle_ = static_cast<int32_t>(std::strtol(valB, nullptr, 10));
      if (!hasMotorOutputLow_) motorOutputLow_ = minThrottle_;
    } else if (spanEquals(keyB, keyE, "motorOutput")) {
      motorOutputLow_    = static_cast<int32_t>(std::strtol(valB, nullptr, 10));
      hasMotorOutputLow_ = true;
    } else if (spanEquals(keyB, keyE, "vbatref")) {
      vbatRef_ = static_cast<int32_t>(std::strtol(valB, nullptr, 10));
    } else if (spanEquals(keyB, keyE, "blackbox_high_resolution")) {
      highResScale_ = (std::strtol(valB, nullptr, 10) != 0) ? 0.1f : 1.0f;
    } else if (spanEquals(keyB, keyE, "gyro_scale") || spanEquals(keyB, keyE, "gyro.scale")) {
      if (valE - valB > 2 && valB[0] == '0' && (valB[1] == 'x' || valB[1] == 'X')) {
        rawGyroScale_ = uint32BitsToFloat(static_cast<uint32_t>(std::strtoul(valB, nullptr, 16)));
      } else {
        rawGyroScale_ = std::strtof(valB, nullptr);
      }
    } else if (spanEquals(keyB, keyE, "rollPID")) {
      const long p = std::strtol(valB, nullptr, 10);
      if (p > 0) pidPGain_[0] = static_cast<float>(p);
    } else if (spanEquals(keyB, keyE, "pitchPID")) {
      const long p = std::strtol(valB, nullptr, 10);
      if (p > 0) pidPGain_[1] = static_cast<float>(p);
    } else if (spanEquals(keyB, keyE, "simplified_pids_mode")) {
      simplifiedPidsMode_ = static_cast<int>(std::strtol(valB, nullptr, 10));
    } else if (spanEquals(keyB, keyE, "d_min")) {
      uint8_t dm[3]{};
      const uint8_t cnt = parseUint8Csv(valB, dm);
      if (cnt >= 1) dMin_[0] = dm[0];
      if (cnt >= 2) dMin_[1] = dm[1];
    } else if (spanEquals(keyB, keyE, "debug_mode")) {
      debugMode_ = static_cast<int>(std::strtol(valB, nullptr, 10));
    }
  }

  template <size_t N>
  static void parseAuxFieldHeader(FrameDef<N>& def, const char* propB, const char* propE, const char* valB) {
    if (spanEquals(propB, propE, "name")) {
      def.count = countCsvColumns(valB, N);
    } else if (spanEquals(propB, propE, "signed")) {
      parseUint8Csv(valB, def.signedFlag);
    } else if (spanEquals(propB, propE, "predictor")) {
      def.predCount = parseUint8Csv(valB, def.predictor);
    } else if (spanEquals(propB, propE, "encoding")) {
      def.encCount = parseUint8Csv(valB, def.rawEncoding);
      if (def.count == 0) def.count = def.encCount;
    }
  }

  void parseFieldHeader(char frameChar, const char* propB, const char* propE, const char* valB) {
    if (frameChar == 'I') {
      if (spanEquals(propB, propE, "name")) parseMainFieldNames(valB);
      else parseAuxFieldHeader(frameI_, propB, propE, valB);
    } else if (frameChar == 'P') {
      if (spanEquals(propB, propE, "predictor")) frameP_.predCount = parseUint8Csv(valB, frameP_.predictor);
      else if (spanEquals(propB, propE, "encoding")) frameP_.encCount = parseUint8Csv(valB, frameP_.rawEncoding);
    } else if (frameChar == 'S') {
      if (spanEquals(propB, propE, "name")) parseSlowFieldNames(valB);
      else parseAuxFieldHeader(frameS_, propB, propE, valB);
    } else if (frameChar == 'G') {
      parseAuxFieldHeader(frameG_, propB, propE, valB);
    } else if (frameChar == 'H') {
      if (spanEquals(propB, propE, "name")) parseGpsHomeFieldNames(valB);
      else parseAuxFieldHeader(frameH_, propB, propE, valB);
    }
  }

  void parseMainFieldNames(const char* csv) {
    uint8_t idx   = 0;
    const char* p = csv;
    while (*p != '\0' && idx < kMaxFields) {
      const char* comma = std::strchr(p, ',');
      const char* b     = p;
      const char* e     = (comma != nullptr) ? comma : (p + std::strlen(p));
      trimSpan(b, e);

      const int col = static_cast<int>(idx);
      if (spanEquals(b, e, "loopIteration"))                                      idxLoopIter_      = col;
      else if (spanEquals(b, e, "time"))                                          idxTime_          = col;
      else if (spanEquals(b, e, "axisP[0]"))                                      idxAxisP_[0]      = col;
      else if (spanEquals(b, e, "axisP[1]"))                                      idxAxisP_[1]      = col;
      else if (spanEquals(b, e, "axisD[0]"))                                      idxAxisD_[0]      = col;
      else if (spanEquals(b, e, "axisD[1]"))                                      idxAxisD_[1]      = col;
      else if (spanEquals(b, e, "rcCommand[0]"))                                  idxRcCommand_[0]  = col;
      else if (spanEquals(b, e, "rcCommand[1]"))                                  idxRcCommand_[1]  = col;
      else if (spanEquals(b, e, "rcCommand[2]"))                                  idxRcCommand_[2]  = col;
      else if (spanEquals(b, e, "rcCommand[3]"))                                  idxRcCommand_[3]  = col;
      else if (spanEquals(b, e, "setpoint[0]"))                                   idxSetpoint_[0]   = col;
      else if (spanEquals(b, e, "setpoint[1]"))                                   idxSetpoint_[1]   = col;
      else if (spanEquals(b, e, "setpoint[2]"))                                   idxSetpoint_[2]   = col;
      else if (spanEquals(b, e, "setpoint[3]"))                                   idxSetpoint_[3]   = col;
      else if (spanEquals(b, e, "gyroADC[0]") || spanEquals(b, e, "gyroData[0]")) idxGyro_[0]       = col;
      else if (spanEquals(b, e, "gyroADC[1]") || spanEquals(b, e, "gyroData[1]")) idxGyro_[1]       = col;
      else if (spanEquals(b, e, "gyroUnfilt[0]"))                                 idxGyroUnfilt_[0] = col;
      else if (spanEquals(b, e, "gyroUnfilt[1]"))                                 idxGyroUnfilt_[1] = col;
      else if (spanEquals(b, e, "debug[0]"))                                      idxDebug_[0]      = col;
      else if (spanEquals(b, e, "debug[1]"))                                      idxDebug_[1]      = col;
      else if (spanEquals(b, e, "motor[0]"))                                      idxMotor0_        = col;

      ++idx;
      if (comma == nullptr) break;
      p = comma + 1;
    }
    frameI_.count = idx;
  }

  void parseSlowFieldNames(const char* csv) {
    uint8_t idx   = 0;
    const char* p = csv;
    while (*p != '\0' && idx < kMaxAuxFields) {
      const char* comma = std::strchr(p, ',');
      const char* b     = p;
      const char* e     = (comma != nullptr) ? comma : (p + std::strlen(p));
      trimSpan(b, e);
      if (spanEquals(b, e, "flightModeFlags")) idxSFlightModeFlags_ = static_cast<int>(idx);
      ++idx;
      if (comma == nullptr) break;
      p = comma + 1;
    }
    frameS_.count = idx;
  }

  void parseGpsHomeFieldNames(const char* csv) {
    uint8_t idx   = 0;
    const char* p = csv;
    while (*p != '\0' && idx < kMaxAuxFields) {
      const char* comma = std::strchr(p, ',');
      const char* b     = p;
      const char* e     = (comma != nullptr) ? comma : (p + std::strlen(p));
      trimSpan(b, e);
      if (spanEquals(b, e, "GPS_home[0]"))      idxGpsHome_[0] = static_cast<int>(idx);
      else if (spanEquals(b, e, "GPS_home[1]")) idxGpsHome_[1] = static_cast<int>(idx);
      ++idx;
      if (comma == nullptr) break;
      p = comma + 1;
    }
    frameH_.count = idx;
  }

  // Normalize wire encoding IDs to internal canonical EncodingId, supporting both authentic
  // Betaflight wire headers (8 = TAG8_4S16 switched by Data version, 9 = NULL, 10 = TAG2_3SVAR)
  // and `blackbox_decode` internal enum conventions (8 = V1, 9x4 = V2, 10 = NULL).
  template <size_t N>
  void normalizeFrameEncodings(FrameDef<N>& def, bool detectPromptEnumMode) {
    bool hasQuadNine = false;
    if (detectPromptEnumMode && def.count >= 4) {
      for (uint8_t i = 0; i + 3 < def.count; ++i) {
        if (def.rawEncoding[i] == 9 && def.rawEncoding[i + 1] == 9 &&
            def.rawEncoding[i + 2] == 9 && def.rawEncoding[i + 3] == 9 &&
            def.predictor[i] != PRED_INC) {
          hasQuadNine = true;
          break;
        }
      }
    }
    if (hasQuadNine && !hasExplicitDataVer_) tag8V2UsesSignedVb_ = true;

    uint8_t i = 0;
    while (i < def.count) {
      const uint8_t raw = def.rawEncoding[i];
      if (raw == 8) {
        def.encoding[i++] = (hasQuadNine || dataVersion_ < 2) ? ENC_TAG8_4S16_V1 : ENC_TAG8_4S16_V2;
      } else if (raw == 9) {
        if (i + 3 < def.count && def.rawEncoding[i + 1] == 9 &&
            def.rawEncoding[i + 2] == 9 && def.rawEncoding[i + 3] == 9 &&
            def.predictor[i] != PRED_INC) {
          for (int k = 0; k < 4; ++k) def.encoding[i++] = ENC_TAG8_4S16_V2;
        } else {
          def.encoding[i++] = ENC_NULL;
        }
      } else if (raw == 10) {
        if (!hasQuadNine && hasExplicitDataVer_ &&
            i + 2 < def.count && def.rawEncoding[i + 1] == 10 && def.rawEncoding[i + 2] == 10 &&
            def.predictor[i] != PRED_INC) {
          for (int k = 0; k < 3; ++k) def.encoding[i++] = ENC_TAG2_3SVARIABLE;
        } else {
          def.encoding[i++] = ENC_NULL;
        }
      } else {
        def.encoding[i++] = raw;
      }
    }
  }

  void finalizeHeaders() {
    frameP_.count = frameI_.count;
    std::memcpy(frameP_.signedFlag, frameI_.signedFlag, sizeof(frameI_.signedFlag));
    for (int a = 0; a < 2; ++a) {
      if (idxGyro_[a] < 0 && idxGyroUnfilt_[a] >= 0) idxGyro_[a] = idxGyroUnfilt_[a];
    }

    normalizeFrameEncodings(frameI_, true);
    normalizeFrameEncodings(frameP_, true);
    if (frameS_.count > 0) normalizeFrameEncodings(frameS_, false);
    if (frameH_.count > 0) normalizeFrameEncodings(frameH_, false);
    if (frameG_.count > 0) {
      normalizeFrameEncodings(frameG_, false);
      for (uint8_t i = 1; i < frameG_.count; ++i) {
        if (frameG_.predictor[i - 1] == PRED_HOME_COORD && frameG_.predictor[i] == PRED_HOME_COORD) {
          frameG_.predictor[i] = PRED_HOME_COORD_1;
        }
      }
    }

    if (rawGyroScale_ > 0.0f && rawGyroScale_ < 0.01f) {
      gyroScaleToDegSec_ = rawGyroScale_ * (180.0f / kPi) * highResScale_;
    } else if (rawGyroScale_ >= 0.01f) {
      gyroScaleToDegSec_ = rawGyroScale_ * highResScale_;
    } else {
      gyroScaleToDegSec_ = highResScale_;
    }

    if (!hasPInterval_ && pRatio_ > 0) {
      frameIntervalPNum_ = 1;
      frameIntervalPDen_ = std::max<uint32_t>(1u, frameIntervalI_ / pRatio_);
    }

    if (looptimeUs_ > 0 && !sampleRateLocked_) {
      const float pidLoopUs = static_cast<float>(looptimeUs_ * gyroSyncDenom_ * pidProcessDenom_);
      const float factor = (frameIntervalPNum_ > 0)
          ? (static_cast<float>(frameIntervalPDen_) / static_cast<float>(frameIntervalPNum_))
          : static_cast<float>(frameIntervalI_);
      const float frameDtUs = pidLoopUs * factor;
      if (frameDtUs > 0.0f) {
        sampleRateHz_ = clampf(1000000.0f / frameDtUs, 100.0f, 16000.0f);
        axes_[0].configureSampleRate(sampleRateHz_, validFrameCount_ == 0);
        axes_[1].configureSampleRate(sampleRateHz_, validFrameCount_ == 0);
      }
    }
    headerParsed_ = true;
  }

  void compactBinaryBuffer() {
    if (binPos_ > 0) {
      const size_t rem = binLen_ - binPos_;
      if (rem > 0) std::memmove(binBuf_, binBuf_ + binPos_, rem);
      binLen_ = rem;
      binPos_ = 0;
    }
  }

  void appendBinaryByte(uint8_t b) {
    if (binLen_ >= kBinBufCap) compactBinaryBuffer();
    if (binLen_ < kBinBufCap) binBuf_[binLen_++] = b;
  }

  bool shouldHaveFrame(uint32_t iterIdx) const {
    if (frameIntervalPNum_ == 0) return (iterIdx % frameIntervalI_) == 0;
    return (((iterIdx % frameIntervalI_) + frameIntervalPNum_ - 1u) % frameIntervalPDen_) <
           frameIntervalPNum_;
  }

  uint32_t countSkippedIterations() const {
    if (!hasPrevMainFrame_) return 0;
    uint32_t skipped = 0;
    uint32_t idx     = lastMainIter_ + 1u;
    for (uint32_t g = 0; g < 256u && !shouldHaveFrame(idx); ++idx, ++g) ++skipped;
    return skipped;
  }

  template <size_t N>
  bool decodeGenericFrame(BitByteReader& reader,
                          const FrameDef<N>& def,
                          int32_t* current,
                          const int32_t* prev,
                          const int32_t* prev2,
                          uint32_t skippedFrames) const {
    int32_t groupVals[8]{};
    uint8_t i = 0;

    while (i < def.count && !reader.overflow) {
      if (def.predictor[i] == PRED_INC) {
        const uint32_t base = (prev != nullptr) ? static_cast<uint32_t>(prev[i]) : 0u;
        current[i] = static_cast<int32_t>(base + skippedFrames + 1u);
        ++i;
        continue;
      }

      switch (def.encoding[i]) {
        case ENC_SIGNED_VB:
          current[i] = applyPredictor(i, def.predictor[i], reader.readSignedVB(), current, prev, prev2);
          ++i;
          break;
        case ENC_UNSIGNED_VB:
          current[i] = applyPredictor(i, def.predictor[i], static_cast<int32_t>(reader.readUnsignedVB()), current, prev, prev2);
          ++i;
          break;
        case ENC_NEG_14BIT:
          current[i] = applyPredictor(i, def.predictor[i], reader.readNeg14Bit(), current, prev, prev2);
          ++i;
          break;
        case ENC_TAG8_8SVB: {
          uint8_t j = static_cast<uint8_t>(i + 1u);
          while (j < def.count && (j - i) < 8 && def.encoding[j] == ENC_TAG8_8SVB &&
                 def.predictor[j] != PRED_INC) {
            ++j;
          }
          const uint8_t groupCount = static_cast<uint8_t>(j - i);
          reader.readTag8_8SVB(groupVals, groupCount);
          for (uint8_t k = 0; k < groupCount && i < def.count; ++k, ++i) {
            current[i] = applyPredictor(i, def.predictor[i], groupVals[k], current, prev, prev2);
          }
          break;
        }
        case ENC_TAG2_3S32:
          reader.readTag2_3S32(groupVals);
          for (uint8_t k = 0; k < 3u && i < def.count; ++k, ++i) {
            current[i] = applyPredictor(i, def.predictor[i], groupVals[k], current, prev, prev2);
          }
          break;
        case ENC_TAG2_3SVARIABLE:
          reader.readTag2_3SVariable(groupVals);
          for (uint8_t k = 0; k < 3u && i < def.count; ++k, ++i) {
            current[i] = applyPredictor(i, def.predictor[i], groupVals[k], current, prev, prev2);
          }
          break;
        case ENC_TAG8_4S16_V1:
          reader.readTag8_4S16_V1(groupVals);
          for (uint8_t k = 0; k < 4u && i < def.count; ++k, ++i) {
            current[i] = applyPredictor(i, def.predictor[i], groupVals[k], current, prev, prev2);
          }
          break;
        case ENC_TAG8_4S16_V2:
          reader.readTag8_4S16_V2(groupVals, tag8V2UsesSignedVb_);
          for (uint8_t k = 0; k < 4u && i < def.count; ++k, ++i) {
            current[i] = applyPredictor(i, def.predictor[i], groupVals[k], current, prev, prev2);
          }
          break;
        case ENC_NULL:
          current[i] = applyPredictor(i, def.predictor[i], 0, current, prev, prev2);
          ++i;
          break;
        default:
          return false;
      }
    }
    return !reader.overflow;
  }

  int32_t applyPredictor(uint8_t fieldIdx,
                         uint8_t pred,
                         int32_t delta,
                         const int32_t* current,
                         const int32_t* prev,
                         const int32_t* prev2) const {
    int64_t base = 0;
    switch (pred) {
      case PRED_0:      break;
      case PRED_PREVIOUS: base = (prev != nullptr) ? prev[fieldIdx] : 0; break;
      case PRED_STRAIGHT_LINE:
        base = (prev != nullptr && prev2 != nullptr)
            ? (2LL * static_cast<int64_t>(prev[fieldIdx]) - static_cast<int64_t>(prev2[fieldIdx]))
            : ((prev != nullptr) ? prev[fieldIdx] : 0);
        break;
      case PRED_AVERAGE_2:
        base = (prev != nullptr && prev2 != nullptr)
            ? ((static_cast<int64_t>(prev[fieldIdx]) + static_cast<int64_t>(prev2[fieldIdx])) / 2)
            : ((prev != nullptr) ? prev[fieldIdx] : 0);
        break;
      case PRED_MINTHROTTLE: base = minThrottle_; break;
      case PRED_MOTOR_0:
        if (idxMotor0_ >= 0 && static_cast<uint8_t>(idxMotor0_) < fieldIdx) base = current[idxMotor0_];
        break;
      case PRED_INC: base = (prev != nullptr) ? (static_cast<int64_t>(prev[fieldIdx]) + 1) : 1; break;
      case PRED_HOME_COORD:   if (idxGpsHome_[0] >= 0) base = gpsHomeHistory_[idxGpsHome_[0]]; break;
      case PRED_HOME_COORD_1: if (idxGpsHome_[1] >= 0) base = gpsHomeHistory_[idxGpsHome_[1]]; break;
      case PRED_1500:    base = 1500; break;
      case PRED_VBATREF: base = vbatRef_; break;
      case PRED_LAST_MAIN_FRAME_TIME:
        if (hasPrevMainFrame_ && idxTime_ >= 0) base = history_[ringPrevIdx_][idxTime_];
        break;
      case PRED_MINMOTOR: base = motorOutputLow_; break;
      default: break;
    }
    return static_cast<int32_t>(static_cast<uint32_t>(delta) +
                                static_cast<uint32_t>(static_cast<int32_t>(base)));
  }

  bool nextByteLooksLikeBoundary(size_t nextPos) const {
    if (nextPos >= binLen_) return true;
    const uint8_t nb = binBuf_[nextPos];
    if (isValidFrameMarker(nb)) return true;
    return (nb == 0xFF && (nextPos + 1 >= binLen_ || binBuf_[nextPos + 1] == 0xFF));
  }

  // Consume auxiliary frames ('S', 'G', 'H') cleanly while preserving sync
  bool consumeAuxFrame(const FrameDef<kMaxAuxFields>& def, int32_t* outFields, bool flush, bool& stopLoop) {
    stopLoop = false;
    if (def.count == 0) {
      inSync_ = false;
      ++binPos_;
      return false;
    }
    BitByteReader reader(binBuf_, binPos_ + 1, binLen_);
    if (!decodeGenericFrame(reader, def, outFields, nullptr, nullptr, 0)) {
      if (reader.overflow && flush) {
        binPos_  = binLen_;
        stopLoop = true;
        return false;
      }
      inSync_ = false;
      ++binPos_;
      return false;
    }
    if ((reader.pos - binPos_) <= kMaxFrameBytes && nextByteLooksLikeBoundary(reader.pos)) {
      binPos_ = reader.pos;
      return true;
    }
    inSync_ = false;
    ++binPos_;
    return false;
  }

  void processBinaryBuffer(bool flush) {
    while (binPos_ < binLen_) {
      const size_t avail = binLen_ - binPos_;
      if (!flush && avail < kMinLookaheadBytes) break;

      const uint8_t marker = binBuf_[binPos_];
      if (marker == 0xFF && (avail == 1 || binBuf_[binPos_ + 1] == 0xFF)) {
        ++binPos_;
        continue;
      }
      if (marker == 'H' && avail >= 10 && std::memcmp(binBuf_ + binPos_, "H Product:", 10) == 0) {
        resetSessionState();
        return;
      }
      if (!isValidFrameMarker(marker)) {
        if (inSync_) { ++corruptFrameDrops_; inSync_ = false; }
        ++binPos_;
        continue;
      }

      if (marker == 'I' || marker == 'P') {
        if (marker == 'P' && !hasPrevMainFrame_) {
          if (inSync_) { ++corruptFrameDrops_; inSync_ = false; }
          ++binPos_;
          continue;
        }

        int32_t candidate[kMaxFields]{};
        BitByteReader reader(binBuf_, binPos_ + 1, binLen_);
        const bool decodedOk = (marker == 'I')
            ? decodeGenericFrame(reader, frameI_, candidate,
                                 hasPrevMainFrame_ ? history_[ringPrevIdx_] : nullptr, nullptr, 0)
            : decodeGenericFrame(reader, frameP_, candidate,
                                 history_[ringPrevIdx_], history_[ringPrev2Idx_],
                                 countSkippedIterations());

        if (!decodedOk) {
          if (reader.overflow && flush) { binPos_ = binLen_; break; }
          ++corruptFrameDrops_;
          inSync_ = false;
          ++binPos_;
          continue;
        }

        if ((reader.pos - binPos_) > kMaxFrameBytes || !nextByteLooksLikeBoundary(reader.pos) ||
            !checkMainFramePlausibility(marker, candidate)) {
          ++corruptFrameDrops_;
          inSync_ = false;
          ++binPos_;
          continue;
        }

        commitValidMainFrame(marker, candidate);
        inSync_ = true;
        binPos_ = reader.pos;
        continue;
      }

      if (marker == 'S' || marker == 'G' || marker == 'H') {
        int32_t auxFields[kMaxAuxFields]{};
        bool stopLoop = false;
        const FrameDef<kMaxAuxFields>& def =
            (marker == 'S') ? frameS_ : ((marker == 'G') ? frameG_ : frameH_);
        const bool ok = consumeAuxFrame(def, auxFields, flush, stopLoop);
        if (ok && marker == 'S' && idxSFlightModeFlags_ >= 0) {
          const uint32_t newFlags = static_cast<uint32_t>(auxFields[idxSFlightModeFlags_]);
          if ((currentFlightModeFlags_ & 0x01u) != 0u && (newFlags & 0x01u) == 0u) {
            axes_[0].abortActiveDetectors(true);
            axes_[1].abortActiveDetectors(true);
          }
          if ((newFlags & 0x01u) != 0u) disarmEventSeen_ = false;
          currentFlightModeFlags_ = newFlags;
        } else if (ok && marker == 'H') {
          std::memcpy(gpsHomeHistory_, auxFields, sizeof(gpsHomeHistory_));
        }
        if (stopLoop) break;
        continue;
      }

      if (marker == 'E') {
        BitByteReader reader(binBuf_, binPos_ + 1, binLen_);
        bool isLogEnd = false, hasResume = false, hasFlightMode = false, isDisarm = false;
        uint32_t resumeIter = 0, resumeTime = 0, newFlightModeFlags = 0;
        if (!decodeEventFrame(reader, isLogEnd, hasResume, resumeIter, resumeTime,
                              hasFlightMode, newFlightModeFlags, isDisarm)) {
          if (reader.overflow && flush) { binPos_ = binLen_; break; }
          inSync_ = false;
          ++binPos_;
          continue;
        }
        if (isLogEnd) {
          binPos_ = reader.pos;
          resetSessionState();
          return;
        }
        if (nextByteLooksLikeBoundary(reader.pos)) {
          if (hasResume && hasPrevMainFrame_) {
            lastMainIter_   = resumeIter;
            lastMainTimeUs_ = resumeTime;
          }
          if (isDisarm) {
            disarmEventSeen_ = true;
            currentFlightModeFlags_ &= ~0x01u;
            axes_[0].abortActiveDetectors(true);
            axes_[1].abortActiveDetectors(true);
          }
          if (hasFlightMode) {
            if ((currentFlightModeFlags_ & 0x01u) != 0u && (newFlightModeFlags & 0x01u) == 0u) {
              axes_[0].abortActiveDetectors(true);
              axes_[1].abortActiveDetectors(true);
            }
            if ((newFlightModeFlags & 0x01u) != 0u) disarmEventSeen_ = false;
            currentFlightModeFlags_ = newFlightModeFlags;
          }
          binPos_ = reader.pos;
        } else {
          inSync_ = false;
          ++binPos_;
        }
      }
    }
  }

  bool decodeEventFrame(BitByteReader& reader,
                        bool& outLogEnd,
                        bool& outHasResume,
                        uint32_t& outResumeIter,
                        uint32_t& outResumeTime,
                        bool& outHasFlightMode,
                        uint32_t& outFlightModeFlags,
                        bool& outIsDisarm) const {
    outLogEnd = outHasResume = outHasFlightMode = outIsDisarm = false;
    const uint8_t evtType = reader.readByte();
    if (reader.overflow) return false;

    switch (evtType) {
      case EVT_SYNC_BEEP:             (void)reader.readUnsignedVB(); break;
      case EVT_AUTOTUNE_CYCLE_START:  for (int i = 0; i < 5; ++i) (void)reader.readByte(); break;
      case EVT_AUTOTUNE_CYCLE_RESULT: for (int i = 0; i < 4; ++i) (void)reader.readByte(); break;
      case EVT_AUTOTUNE_TARGETS:
        (void)reader.readS16LE(); (void)reader.readS8(); (void)reader.readS8();
        (void)reader.readS16LE(); (void)reader.readS16LE();
        break;
      case EVT_INFLIGHT_ADJUSTMENT: {
        const uint8_t fn = reader.readByte();
        if ((fn & 0x80u) != 0) (void)reader.readU32LE();
        else (void)reader.readSignedVB();
        break;
      }
      case EVT_LOGGING_RESUME:
        outResumeIter = reader.readUnsignedVB();
        outResumeTime = reader.readUnsignedVB();
        outHasResume  = true;
        break;
      case EVT_DISARM:
        (void)reader.readUnsignedVB();
        outIsDisarm = true;
        break;
      case EVT_GTUNE_CYCLE_RESULT:    (void)reader.readByte(); (void)reader.readSignedVB(); (void)reader.readS16LE(); break;
      case EVT_FLIGHT_MODE:
        outFlightModeFlags = reader.readUnsignedVB();
        (void)reader.readUnsignedVB(); // oldFlags
        outHasFlightMode = true;
        break;
      case EVT_TWITCH_TEST:           (void)reader.readByte(); (void)reader.readU32LE(); break;
      case EVT_LOG_END: {
        char msg[11]{};
        for (int i = 0; i < 11; ++i) msg[i] = static_cast<char>(reader.readByte());
        if (reader.overflow || std::memcmp(msg, "End of log", 11) != 0) return false;
        outLogEnd = true;
        break;
      }
      default:
        return false;
    }
    return !reader.overflow;
  }

  bool checkMainFramePlausibility(uint8_t marker, const int32_t* candidate) const {
    for (int a = 0; a < 2; ++a) {
      if (idxGyro_[a] >= 0) {
        const float g = static_cast<float>(candidate[idxGyro_[a]]) * gyroScaleToDegSec_;
        if (!std::isfinite(g) || std::fabs(g) >= 4000.0f) return false;
      }
    }
    if (idxRcCommand_[3] >= 0) {
      const float rcThr = static_cast<float>(candidate[idxRcCommand_[3]]) * highResScale_;
      if (!std::isfinite(rcThr) || rcThr < 900.0f || rcThr > 2100.0f) return false;
    }
    if (idxLoopIter_ >= 0 && candidate[idxLoopIter_] < 0) return false;

    if (hasPrevMainFrame_) {
      if (idxLoopIter_ >= 0) {
        const uint32_t curIter     = static_cast<uint32_t>(candidate[idxLoopIter_]);
        const uint32_t dIter       = curIter - lastMainIter_;
        const uint32_t maxIterJump = (marker == 'P') ? 64u : (inSync_ ? 512u : 5000u);
        if (dIter == 0u || dIter > maxIterJump) return false;
      }
      if (idxTime_ >= 0) {
        const uint32_t curTime = static_cast<uint32_t>(candidate[idxTime_]);
        const uint32_t dtUs    = curTime - lastMainTimeUs_; // 無號減法防 71.6 分鐘 32-bit 迴繞
        const uint32_t maxDtUs = (marker == 'P') ? 100000u : (inSync_ ? 100000u : 10000000u);
        if (dtUs == 0u || dtUs >= maxDtUs) return false;
      }
    }
    return true;
  }

  void commitValidMainFrame(uint8_t marker, const int32_t* candidate) {
    float dtMs = 1000.0f / sampleRateHz_;

    if (hasPrevMainFrame_ && idxTime_ >= 0) {
      const uint32_t curTime = static_cast<uint32_t>(candidate[idxTime_]);
      const uint32_t dtUs    = curTime - lastMainTimeUs_;
      if (dtUs > 0u && dtUs < 100000u) {
        dtMs = static_cast<float>(dtUs) * 1e-3f;
        if (!sampleRateLocked_ && dtUs >= 50u && dtUs <= 20000u) {
          const uint32_t curIter   = (idxLoopIter_ >= 0) ? static_cast<uint32_t>(candidate[idxLoopIter_]) : 0u;
          const uint32_t iterDelta = (idxLoopIter_ >= 0 && (curIter - lastMainIter_) > 0u)
                                         ? (curIter - lastMainIter_)
                                         : 1u;
          if (iterDelta == std::max<uint32_t>(1u, countSkippedIterations() + 1u)) {
            dtAccumUs_ += static_cast<double>(dtUs);
            if (++dtSampleCount_ == 24) {
              const float measuredHz = clampf(
                  static_cast<float>(1000000.0 / (dtAccumUs_ / static_cast<double>(dtSampleCount_))),
                  100.0f, 16000.0f);
              sampleRateLocked_ = true;
              if (std::fabs(measuredHz - sampleRateHz_) > 0.05f * sampleRateHz_) {
                sampleRateHz_ = measuredHz;
                axes_[0].configureSampleRate(sampleRateHz_, false);
                axes_[1].configureSampleRate(sampleRateHz_, false);
              }
            }
          }
        }
      }
    }

    const uint8_t writeSlot = static_cast<uint8_t>((ringPrevIdx_ + 1u) % 3u);
    std::memcpy(history_[writeSlot], candidate, sizeof(int32_t) * kMaxFields);
    if (marker == 'I') {
      std::memcpy(lastIframe_, candidate, sizeof(int32_t) * kMaxFields);
      ringPrevIdx_ = ringPrev2Idx_ = writeSlot;
    } else {
      ringPrev2Idx_ = ringPrevIdx_;
      ringPrevIdx_  = writeSlot;
    }

    lastMainIter_ = (idxLoopIter_ >= 0) ? static_cast<uint32_t>(candidate[idxLoopIter_]) : (lastMainIter_ + 1u);
    lastMainTimeUs_ = (idxTime_ >= 0)
        ? static_cast<uint32_t>(candidate[idxTime_])
        : (lastMainTimeUs_ + static_cast<uint32_t>(std::lround(1000000.0f / sampleRateHz_)));
    hasPrevMainFrame_ = true;
    ++validFrameCount_;

    bool throttleActive = true;
    if (idxSetpoint_[3] >= 0) {
      // 優先以混控油門 setpoint[3] > 120 (>12%) 判定有效飛行，避免 6S 低油門收油段被排除
      throttleActive = (candidate[idxSetpoint_[3]] > 120);
    } else if (idxRcCommand_[3] >= 0) {
      throttleActive = (static_cast<float>(candidate[idxRcCommand_[3]]) * highResScale_ > 1100.0f);
    }

    // bit 0 (0x01) = BOXARM：未解鎖或收到 EVT_DISARM 時不統計；bit1/bit2 (0x06) = Angle/Horizon 不統計 Step/Delay
    const bool isArmed = (idxSFlightModeFlags_ < 0)
                             ? !disarmEventSeen_
                             : ((currentFlightModeFlags_ & 0x01u) != 0u);
    const bool allowStepAndDelay = ((currentFlightModeFlags_ & 0x06u) == 0u);

    float gyroDegSec[2]{};
    float noiseGyroDegSec[2]{};
    float setpointDegSec[2]{};
    bool anyImpact = false;

    for (int a = 0; a < 2; ++a) {
      if (idxGyro_[a] >= 0) {
        gyroDegSec[a] = static_cast<float>(candidate[idxGyro_[a]]) * gyroScaleToDegSec_;
      } else if (debugMode_ == 6 && idxDebug_[a] >= 0) {
        gyroDegSec[a] = static_cast<float>(candidate[idxDebug_[a]]);
      }

      // 高頻噪聲通道：優先讀取未濾波 gyroUnfilt，若無則於 debug_mode==6 回退讀取 debug[0..1] (單位已是 deg/s，不套 highResScale_)
      noiseGyroDegSec[a] = gyroDegSec[a];
      if (idxGyroUnfilt_[a] >= 0) {
        noiseGyroDegSec[a] = static_cast<float>(candidate[idxGyroUnfilt_[a]]) * gyroScaleToDegSec_;
      } else if (debugMode_ == 6 && idxDebug_[a] >= 0) {
        noiseGyroDegSec[a] = static_cast<float>(candidate[idxDebug_[a]]);
      }

      if (idxSetpoint_[a] >= 0) {
        setpointDegSec[a] = static_cast<float>(candidate[idxSetpoint_[a]]) * highResScale_;
      } else if (idxRcCommand_[a] >= 0) {
        setpointDegSec[a] = static_cast<float>(candidate[idxRcCommand_[a]]) * highResScale_ * 1.2f;
      } else if (idxAxisP_[a] >= 0) {
        setpointDegSec[a] = gyroDegSec[a] +
                            static_cast<float>(candidate[idxAxisP_[a]]) * (32.028f / std::max(pidPGain_[a], 1.0f));
      }

      if (isArmed) {
        const float absG = std::fabs(gyroDegSec[a]);
        const float absS = std::fabs(setpointDegSec[a]);
        const bool gyroSpike = (absG > 500.0f && absG > absS + 450.0f);
        const bool accelSpike = axes_[a].hasPrevSample &&
                                (std::fabs(gyroDegSec[a] - axes_[a].prevGyro) / std::max(dtMs, 0.25f) > 250.0f) &&
                                (absG > absS + 250.0f);
        if (gyroSpike || accelSpike) {
          anyImpact = true;
        }
      }
    }

    if (anyImpact) {
      if (impactCooldownMs_ <= 0.0f) {
        ++impactEventCount_;
      }
      impactCooldownMs_ = 250.0f;
    } else if (impactCooldownMs_ > 0.0f) {
      impactCooldownMs_ = std::max(0.0f, impactCooldownMs_ - dtMs);
    }

    const bool isArmedAndClean = isArmed && !anyImpact && (impactCooldownMs_ <= 0.0f);

    for (int a = 0; a < 2; ++a) {
      const bool isActiveFlight = throttleActive || (std::fabs(gyroDegSec[a]) > 25.0f);
      axes_[a].processSample(setpointDegSec[a], gyroDegSec[a], noiseGyroDegSec[a],
                             dtMs, isActiveFlight, allowStepAndDelay, isArmedAndClean);
    }
  }

  bool     inBinaryMode_       = false;
  bool     headerParsed_       = false;
  size_t   headerLineLen_      = 0;
  char     headerLineBuf_[kHeaderLineCap]{};

  size_t   binPos_             = 0;
  size_t   binLen_             = 0;
  uint8_t  binBuf_[kBinBufCap]{};

  int      dataVersion_        = 2;
  bool     hasExplicitDataVer_ = false;
  bool     tag8V2UsesSignedVb_ = false;

  uint32_t looptimeUs_         = 0;
  uint32_t gyroSyncDenom_      = 1;
  uint32_t pidProcessDenom_    = 1;
  uint32_t frameIntervalI_     = 32;
  uint32_t frameIntervalPNum_  = 1;
  uint32_t frameIntervalPDen_  = 1;
  bool     hasPInterval_       = false;
  uint32_t pRatio_             = 0;

  int32_t  minThrottle_        = 1070;
  int32_t  motorOutputLow_     = 1070;
  bool     hasMotorOutputLow_  = false;
  int32_t  vbatRef_            = 0;
  float    rawGyroScale_       = 1.0f;
  float    highResScale_       = 1.0f;
  float    gyroScaleToDegSec_  = 1.0f;

  FrameDef<kMaxFields>    frameI_;
  FrameDef<kMaxFields>    frameP_;
  FrameDef<kMaxAuxFields> frameS_;
  FrameDef<kMaxAuxFields> frameG_;
  FrameDef<kMaxAuxFields> frameH_;

  int   idxLoopIter_      = -1;
  int   idxTime_          = -1;
  int   idxMotor0_        = -1;
  int   idxGpsHome_[2]    = {-1, -1};
  int   idxAxisP_[2]      = {-1, -1};
  int   idxAxisD_[2]      = {-1, -1};
  int   idxGyro_[2]            = {-1, -1};
  int   idxGyroUnfilt_[2]      = {-1, -1};
  int   idxDebug_[2]           = {-1, -1};
  int   idxRcCommand_[4]       = {-1, -1, -1, -1};
  int   idxSetpoint_[4]        = {-1, -1, -1, -1};
  int   idxSFlightModeFlags_   = -1;
  uint32_t currentFlightModeFlags_ = 0;
  bool  disarmEventSeen_       = false;
  float impactCooldownMs_      = 0.0f;
  int   simplifiedPidsMode_    = 0;
  uint8_t dMin_[2]             = {0, 0};
  int   debugMode_             = -1;
  float pidPGain_[2]           = {45.0f, 45.0f};

  int32_t  history_[3][kMaxFields]{};
  int32_t  lastIframe_[kMaxFields]{};
  int32_t  gpsHomeHistory_[kMaxAuxFields]{};
  bool     hasPrevMainFrame_ = false;
  bool     inSync_           = true;
  uint32_t lastMainIter_     = 0;
  uint32_t lastMainTimeUs_   = 0;
  uint8_t  ringPrevIdx_      = 0;
  uint8_t  ringPrev2Idx_     = 0;

  uint32_t validFrameCount_   = 0;
  uint32_t corruptFrameDrops_ = 0;
  uint32_t impactEventCount_  = 0;
  float    sampleRateHz_      = 1000.0f;
  bool     sampleRateLocked_  = false;
  double   dtAccumUs_         = 0.0;
  uint32_t dtSampleCount_     = 0;

  AxisDspState axes_[2];
};

#endif // BBL_STREAM_ANALYZER_H_


