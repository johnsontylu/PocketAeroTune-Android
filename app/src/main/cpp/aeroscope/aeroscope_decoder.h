#pragma once

#include "aeroscope_models.h"
#include <fstream>

namespace aeroscope {

class BblDecoder {
public:
  struct MultiLogScanResult {
    std::vector<BblLogSummary> summaries;
    std::vector<std::string>   skippedReasons;
    int                        bestLogIndex = 1; // 1-based
  };

private:
  struct ByteReader {
    const uint8_t* buf;
    size_t pos;
    size_t end;
    bool overflow = false;

    ByteReader(const uint8_t* b, size_t p, size_t e) : buf(b), pos(p), end(e) {}

    uint8_t readByte() {
      if (pos >= end) {
        overflow = true;
        return 0;
      }
      return buf[pos++];
    }

    uint32_t readUnsignedVB() {
      uint32_t res = 0;
      for (int shift = 0; shift <= 28; shift += 7) {
        const uint8_t b = readByte();
        res |= static_cast<uint32_t>(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0) return res;
      }
      overflow = true;
      return 0;
    }

    int32_t readSignedVB() {
      const uint32_t u = readUnsignedVB();
      return static_cast<int32_t>((u >> 1) ^ static_cast<uint32_t>(-static_cast<int32_t>(u & 1u)));
    }

    int32_t readNeg14Bit() {
      int32_t u = static_cast<int32_t>(readUnsignedVB());
      if ((u & 0x2000) != 0) u -= 0x4000;
      return -u;
    }

    int32_t readS8() {
      return static_cast<int8_t>(readByte());
    }

    int32_t readS16LE() {
      const uint16_t b0 = readByte();
      const uint16_t b1 = readByte();
      return static_cast<int16_t>(b0 | (b1 << 8));
    }

    uint32_t readU32LE() {
      const uint32_t b0 = readByte();
      const uint32_t b1 = readByte();
      const uint32_t b2 = readByte();
      const uint32_t b3 = readByte();
      return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
    }

    static int32_t signExtend(int32_t val, int bits) {
      const int32_t mask = 1 << (bits - 1);
      return (val ^ mask) - mask;
    }

    void readTag8_8SVB(int32_t* outVals, int count) {
      if (count == 1) {
        outVals[0] = readSignedVB();
        return;
      }
      const uint8_t hdr = readByte();
      for (int i = 0; i < count; ++i) {
        outVals[i] = ((hdr & (1u << i)) != 0) ? readSignedVB() : 0;
      }
    }

    void readVarByteTriple(uint8_t lead, int32_t* outVals) {
      for (int i = 0; i < 3; ++i) {
        const int sel = (lead >> (i * 2)) & 0x03;
        if (sel == 0) outVals[i] = readS8();
        else if (sel == 1) outVals[i] = readS16LE();
        else if (sel == 2) {
          const int32_t b0 = readByte();
          const int32_t b1 = readByte();
          const int32_t b2 = readByte();
          outVals[i] = signExtend(b0 | (b1 << 8) | (b2 << 16), 24);
        } else {
          outVals[i] = static_cast<int32_t>(readU32LE());
        }
      }
    }

    void readTag2_3S32(int32_t* outVals) {
      const uint8_t lead = readByte();
      const int sel = lead >> 6;
      if (sel == 0) {
        outVals[0] = signExtend((lead >> 4) & 3, 2);
        outVals[1] = signExtend((lead >> 2) & 3, 2);
        outVals[2] = signExtend(lead & 3, 2);
      } else if (sel == 1) {
        const uint8_t b2 = readByte();
        outVals[0] = signExtend(lead & 0x0F, 4);
        outVals[1] = signExtend((b2 >> 4) & 0x0F, 4);
        outVals[2] = signExtend(b2 & 0x0F, 4);
      } else if (sel == 2) {
        const uint8_t b2 = readByte();
        const uint8_t b3 = readByte();
        outVals[0] = signExtend(lead & 0x3F, 6);
        outVals[1] = signExtend(b2 & 0x3F, 6);
        outVals[2] = signExtend(b3 & 0x3F, 6);
      } else {
        readVarByteTriple(lead, outVals);
      }
    }

    void readTag2_3SVariable(int32_t* outVals) {
      const uint8_t lead = readByte();
      const int sel = lead >> 6;
      if (sel == 0) {
        outVals[0] = signExtend((lead >> 4) & 3, 2);
        outVals[1] = signExtend((lead >> 2) & 3, 2);
        outVals[2] = signExtend(lead & 3, 2);
      } else if (sel == 1) {
        const uint8_t b2 = readByte();
        outVals[0] = signExtend((lead & 0x3E) >> 1, 5);
        outVals[1] = signExtend(((lead & 0x01) << 4) | ((b2 & 0xF0) >> 4), 5);
        outVals[2] = signExtend(b2 & 0x0F, 4);
      } else if (sel == 2) {
        const uint8_t b2 = readByte();
        const uint8_t b3 = readByte();
        outVals[0] = signExtend(((lead & 0x3F) << 2) | ((b2 & 0xC0) >> 6), 8);
        outVals[1] = signExtend(((b2 & 0x3F) << 1) | ((b3 & 0x80) >> 7), 7);
        outVals[2] = signExtend(b3 & 0x7F, 7);
      } else {
        readVarByteTriple(lead, outVals);
      }
    }

    void readTag8_4S16_V1(int32_t* outVals) {
      uint8_t selector = readByte();
      for (int i = 0; i < 4; ++i, selector >>= 2) {
        const int s = selector & 0x03;
        if (s == 0) {
          outVals[i] = 0;
        } else if (s == 1) {
          const uint8_t combined = readByte();
          outVals[i] = signExtend(combined & 0x0F, 4);
          ++i;
          selector >>= 2;
          if (i < 4) outVals[i] = signExtend((combined >> 4) & 0x0F, 4);
        } else if (s == 2) {
          outVals[i] = readS8();
        } else {
          outVals[i] = readS16LE();
        }
      }
    }

    void readTag8_4S16_V2(int32_t* outVals) {
      uint8_t selector = readByte();
      int nibbleIdx = 0;
      uint8_t bufB = 0;
      for (int i = 0; i < 4; ++i, selector >>= 2) {
        const int s = selector & 0x03;
        if (s == 0) {
          outVals[i] = 0;
        } else if (s == 1) {
          if (nibbleIdx == 0) {
            bufB = readByte();
            outVals[i] = signExtend((bufB >> 4) & 0x0F, 4);
            nibbleIdx = 1;
          } else {
            outVals[i] = signExtend(bufB & 0x0F, 4);
            nibbleIdx = 0;
          }
        } else if (s == 2) {
          if (nibbleIdx == 0) {
            outVals[i] = readS8();
          } else {
            int c = (bufB & 0x0F) << 4;
            bufB = readByte();
            c |= (bufB >> 4) & 0x0F;
            outVals[i] = static_cast<int8_t>(c);
          }
        } else {
          if (nibbleIdx == 0) {
            const int hi = readByte();
            const int lo = readByte();
            outVals[i] = static_cast<int16_t>((hi << 8) | lo);
          } else {
            const int c1 = readByte();
            const int c2 = readByte();
            outVals[i] = static_cast<int16_t>(((bufB & 0x0F) << 12) | (c1 << 4) | ((c2 >> 4) & 0x0F));
            bufB = static_cast<uint8_t>(c2);
          }
        }
      }
    }
  };

public:
  static bool IsSupportedBf43Plus(bool isBf, int major, int minor) {
    return isBf && ((major == 4 && minor >= 3) || (major >= 2025));
  }

  static bool ParseBfVersion(const std::string& fw, int& major, int& minor) {
    major = 0;
    minor = 0;
    if (fw.empty()) return false;
    std::string low = fw;
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    size_t p = low.find("betaflight");
    if (p == std::string::npos) return false;
    p += 10;
    while (p < fw.size() && !std::isdigit(static_cast<unsigned char>(fw[p]))) ++p;
    size_t s = p;
    while (p < fw.size() && std::isdigit(static_cast<unsigned char>(fw[p]))) ++p;
    if (p == s) return false;
    major = std::atoi(fw.substr(s, p - s).c_str());
    if (p >= fw.size() || fw[p] != '.') return false;
    ++p;
    s = p;
    while (p < fw.size() && std::isdigit(static_cast<unsigned char>(fw[p]))) ++p;
    if (p == s) return false;
    minor = std::atoi(fw.substr(s, p - s).c_str());
    return true;
  }

  static bool ReadFileBytes(const std::string& filePath, std::vector<uint8_t>& outBytes) {
    FILE* f = std::fopen(filePath.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    if (sz <= 0) {
      std::fclose(f);
      return false;
    }
    std::fseek(f, 0, SEEK_SET);
    outBytes.resize(static_cast<size_t>(sz));
    const size_t n = std::fread(outBytes.data(), 1, outBytes.size(), f);
    std::fclose(f);
    outBytes.resize(n);
    return !outBytes.empty();
  }

  static std::vector<size_t> FindLogOffsets(const uint8_t* data, size_t len) {
    static const char kMarker[] = "H Product:Blackbox flight data recorder";
    static constexpr size_t kMLen = sizeof(kMarker) - 1;
    std::vector<size_t> offsets;
    if (len < kMLen) return offsets;
    const size_t limit = len - kMLen;
    for (size_t i = 0; i <= limit; ++i) {
      if (data[i] == static_cast<uint8_t>(kMarker[0]) &&
          std::memcmp(data + i, kMarker, kMLen) == 0) {
        offsets.push_back(i);
        i += kMLen - 1;
      }
    }
    return offsets;
  }

  /**
   * Memory-bounded scan & decode:
   * Scans all log segments sequentially, freeing non-target SoA buffers immediately so only ONE
   * flight's float arrays stay allocated in RAM.
   * If requestedLogIndex <= 0, picks the best log (highest active frames, tie-break by frameCount).
   */
  static bool DecodeBestOrTargetLog(
      const std::string& filePath,
      int requestedLogIndex,
      MultiLogScanResult& outScan,
      BblLogData& outTargetLog,
      bool isZhHant = false) {
    outScan = MultiLogScanResult{};
    outTargetLog = BblLogData{};

    std::vector<uint8_t> raw;
    if (!ReadFileBytes(filePath, raw)) return false;

    const std::vector<size_t> starts = FindLogOffsets(raw.data(), raw.size());
    if (starts.empty()) return false;

    int bestIdx = -1;
    int bestActive = -1;
    int bestFrames = -1;
    bool foundTarget = false;

    for (size_t i = 0; i < starts.size(); ++i) {
      const size_t segStart = starts[i];
      const size_t segEnd = (i + 1 < starts.size()) ? starts[i + 1] : raw.size();
      const int logNum = static_cast<int>(i + 1);

      BblLogData candidate;
      std::string errReason;
      const bool ok = DecodeSingleLog(raw.data(), segStart, segEnd, logNum, candidate, errReason, isZhHant);

      BblLogSummary sum;
      sum.logIndex = logNum;
      sum.startOffset = segStart;
      sum.byteLength = segEnd - segStart;

      if (!ok) {
        sum.valid = false;
        sum.skipReason = errReason;
        outScan.summaries.push_back(sum);
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      isZhHant ? "Log #%d 已略過：%s" : "Log #%d skipped: %s",
                      logNum, errReason.c_str());
        outScan.skippedReasons.emplace_back(buf);
        continue;
      }

      int act = 0;
      for (float mt : candidate.mixerThrottle) {
        if (mt > 12.0f) ++act;
      }
      sum.valid = true;
      sum.craftName = candidate.craftName;
      sum.frameCount = candidate.frameCount;
      sum.activeFrames = act;
      sum.durationSec = candidate.totalDurationSec;
      sum.sampleRateHz = candidate.sampleRateHz;
      outScan.summaries.push_back(sum);

      if (act > bestActive || (act == bestActive && candidate.frameCount > bestFrames)) {
        bestActive = act;
        bestFrames = candidate.frameCount;
        bestIdx = logNum;
        if (requestedLogIndex <= 0) {
          outTargetLog = std::move(candidate);
          foundTarget = true;
          continue;
        }
      }

      if (requestedLogIndex == logNum) {
        outTargetLog = std::move(candidate);
        foundTarget = true;
        continue;
      }

      // Immediately release heavy float vectors of non-selected logs
      candidate.clearHeavyArrays();
    }

    outScan.bestLogIndex = (bestIdx > 0) ? bestIdx : 1;

    // Fallback if requestedLogIndex was invalid/skipped, decode bestIdx
    if (!foundTarget && bestIdx > 0 && static_cast<size_t>(bestIdx - 1) < starts.size()) {
      const size_t idx0 = static_cast<size_t>(bestIdx - 1);
      const size_t segStart = starts[idx0];
      const size_t segEnd = (idx0 + 1 < starts.size()) ? starts[idx0 + 1] : raw.size();
      std::string dummyErr;
      foundTarget = DecodeSingleLog(raw.data(), segStart, segEnd, bestIdx, outTargetLog, dummyErr, isZhHant);
    }

    return foundTarget && outTargetLog.frameCount > 0;
  }

private:
  static bool BoundaryOk(const uint8_t* data, size_t pos, size_t end) {
    if (pos >= end) return true;
    const uint8_t b = data[pos];
    if (b == 'I' || b == 'P' || b == 'S' || b == 'G' || b == 'H' || b == 'E') return true;
    if (b == 0xFF && (pos + 1 >= end || data[pos + 1] == 0xFF)) return true;
    // Mass Storage virtual FAT zero-padded sector tail check (at least 16 consecutive 0x00 bytes)
    if (b == 0x00) {
      const size_t chkEnd = std::min(end, pos + 16);
      bool allZero = (chkEnd - pos >= 8);
      for (size_t k = pos; k < chkEnd; ++k) {
        if (data[k] != 0x00) { allZero = false; break; }
      }
      if (allZero) return true;
    }
    return false;
  }

  static int CountSkippedIterations(int lastIter, int iInterval, int pNum, int pDen) {
    if (pNum == 0) return iInterval - 1;
    int skipped = 0;
    int it = lastIter + 1;
    while (true) {
      int modI = it % iInterval;
      if (modI < 0) modI += iInterval;
      if (((modI + pNum - 1) % pDen) < pNum) return skipped;
      ++skipped;
      ++it;
      if (skipped > iInterval + 4) return 0;
    }
  }

  static bool MainFrameSane(
      const int32_t* cur,
      int idxIter,
      int idxTime,
      bool hasLast,
      uint32_t lastIter,
      uint32_t lastTime,
      const int* idxGa,
      float gs,
      int idxThr,
      float rcScale,
      bool isPFrame) {
    if (hasLast) {
      if (idxIter >= 0) {
        const uint32_t dIt = static_cast<uint32_t>(cur[idxIter]) - lastIter;
        if (dIt == 0u || dIt > (isPFrame ? 512u : 500000u)) return false;
      }
      if (idxTime >= 0) {
        const uint32_t dT = static_cast<uint32_t>(cur[idxTime]) - lastTime;
        if (dT > (isPFrame ? 100000u : 10000000u)) return false;
      }
    }
    for (int a = 0; a < 3; ++a) {
      if (idxGa[a] >= 0 && std::fabs(static_cast<float>(cur[idxGa[a]]) * gs) > 2500.0f) return false;
    }
    if (idxThr >= 0) {
      const float thr = static_cast<float>(cur[idxThr]) * rcScale;
      if (thr < 900.0f || thr > 2100.0f) return false;
    }
    return true;
  }

  static int32_t ApplyPredictor(
      int fi,
      int pred,
      int32_t delta,
      const int32_t* cur,
      const int32_t* prev,
      const int32_t* prev2,
      int minThrottle,
      int vbatRef,
      int motorMin,
      int idxMotor0,
      int32_t lastMainTime,
      const int32_t* gpsHome,
      int iInterval,
      int pNum,
      int pDen,
      bool isPFrame) {
    int64_t baseVal = 0;
    switch (pred) {
      case 0: baseVal = 0; break;
      case 1: baseVal = (prev != nullptr) ? prev[fi] : 0; break;
      case 2:
        if (prev != nullptr && prev2 != nullptr) baseVal = 2LL * prev[fi] - prev2[fi];
        else if (prev != nullptr) baseVal = prev[fi];
        break;
      case 3:
        if (prev != nullptr && prev2 != nullptr) baseVal = (static_cast<int64_t>(prev[fi]) + prev2[fi]) / 2;
        else if (prev != nullptr) baseVal = prev[fi];
        break;
      case 4: baseVal = minThrottle; break;
      case 5: baseVal = (idxMotor0 >= 0 && idxMotor0 < fi) ? cur[idxMotor0] : 0; break;
      case 6:
        if (prev != nullptr) {
          const int sk = isPFrame ? CountSkippedIterations(prev[fi], iInterval, pNum, pDen) : 0;
          baseVal = static_cast<int64_t>(prev[fi]) + 1LL + sk;
        } else {
          baseVal = 1;
        }
        break;
      case 7:  baseVal = gpsHome[0]; break;
      case 8:  baseVal = 1500; break;
      case 9:  baseVal = vbatRef; break;
      case 10: baseVal = lastMainTime; break;
      case 11: baseVal = motorMin; break;
      default: break;
    }
    return static_cast<int32_t>(static_cast<uint32_t>(static_cast<int32_t>(baseVal)) +
                                static_cast<uint32_t>(delta));
  }

  static bool DecodeFrame(
      ByteReader& rd,
      const std::vector<int>& preds,
      const std::vector<int>& encs,
      int32_t* cur,
      const int32_t* prev,
      const int32_t* prev2,
      int minThrottle,
      int vbatRef,
      int motorMin,
      int idxMotor0,
      int32_t lastMainTime,
      const int32_t* gpsHome,
      int iInterval,
      int pNum,
      int pDen,
      int dataVersion,
      bool isPFrame,
      int32_t* groupVals) {
    const int nf = static_cast<int>(preds.size());
    int i = 0;
    int gpsHomeSeen = 0;
    while (i < nf) {
      const int enc = encs[static_cast<size_t>(i)];
      if (enc == 0) {
        const int32_t d = rd.readSignedVB();
        const int pr = preds[static_cast<size_t>(i)];
        if (pr == 7 && gpsHomeSeen == 1) {
          cur[i] = static_cast<int32_t>(static_cast<uint32_t>(gpsHome[1]) + static_cast<uint32_t>(d));
        } else {
          cur[i] = ApplyPredictor(i, pr, d, cur, prev, prev2, minThrottle, vbatRef, motorMin,
                                  idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, isPFrame);
        }
        if (pr == 7) ++gpsHomeSeen;
        ++i;
      } else if (enc == 1) {
        const int32_t d = static_cast<int32_t>(rd.readUnsignedVB());
        cur[i] = ApplyPredictor(i, preds[static_cast<size_t>(i)], d, cur, prev, prev2, minThrottle, vbatRef, motorMin,
                                idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, isPFrame);
        ++i;
      } else if (enc == 3) {
        const int32_t d = rd.readNeg14Bit();
        cur[i] = ApplyPredictor(i, preds[static_cast<size_t>(i)], d, cur, prev, prev2, minThrottle, vbatRef, motorMin,
                                idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, isPFrame);
        ++i;
      } else if (enc == 6) {
        int j = i + 1;
        while (j < nf && (j - i) < 8 && encs[static_cast<size_t>(j)] == 6 && preds[static_cast<size_t>(j)] != 6) ++j;
        const int cnt = j - i;
        rd.readTag8_8SVB(groupVals, cnt);
        for (int k = 0; k < cnt; ++k, ++i) {
          cur[i] = ApplyPredictor(i, preds[static_cast<size_t>(i)], groupVals[k], cur, prev, prev2, minThrottle, vbatRef, motorMin,
                                  idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, isPFrame);
        }
      } else if (enc == 7) {
        rd.readTag2_3S32(groupVals);
        for (int k = 0; k < 3 && i < nf; ++k, ++i) {
          cur[i] = ApplyPredictor(i, preds[static_cast<size_t>(i)], groupVals[k], cur, prev, prev2, minThrottle, vbatRef, motorMin,
                                  idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, isPFrame);
        }
      } else if (enc == 8) {
        if (dataVersion < 2) rd.readTag8_4S16_V1(groupVals);
        else rd.readTag8_4S16_V2(groupVals);
        for (int k = 0; k < 4 && i < nf; ++k, ++i) {
          cur[i] = ApplyPredictor(i, preds[static_cast<size_t>(i)], groupVals[k], cur, prev, prev2, minThrottle, vbatRef, motorMin,
                                  idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, isPFrame);
        }
      } else if (enc == 9) {
        cur[i] = ApplyPredictor(i, preds[static_cast<size_t>(i)], 0, cur, prev, prev2, minThrottle, vbatRef, motorMin,
                                idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, isPFrame);
        ++i;
      } else if (enc == 10) {
        rd.readTag2_3SVariable(groupVals);
        for (int k = 0; k < 3 && i < nf; ++k, ++i) {
          cur[i] = ApplyPredictor(i, preds[static_cast<size_t>(i)], groupVals[k], cur, prev, prev2, minThrottle, vbatRef, motorMin,
                                  idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, isPFrame);
        }
      } else {
        return false;
      }
      if (rd.overflow) return false;
    }
    return true;
  }

  static int GetCol(const std::map<std::string, int>& m, const char* name) {
    auto it = m.find(name);
    return (it != m.end()) ? it->second : -1;
  }

  static std::vector<std::string> SplitCsv(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
      size_t comma = s.find(',', start);
      if (comma == std::string::npos) comma = s.size();
      out.push_back(TrimStr(s.substr(start, comma - start)));
      if (comma == s.size()) break;
      start = comma + 1;
    }
    return out;
  }

  static bool DecodeSingleLog(
      const uint8_t* data,
      size_t start,
      size_t end,
      int logIndex,
      BblLogData& log,
      std::string& errReason,
      bool isZhHant = false) {
    errReason.clear();
    log = BblLogData{};
    log.logIndex = logIndex;
    log.startOffset = start;

    // Trim trailing 0xFF (erased NOR flash) and 0x00 (Betaflight USB Mass Storage virtual FAT padding)
    while (end > start && (data[end - 1] == 0xFF || data[end - 1] == 0x00)) {
      --end;
    }
    log.byteLength = end - start;

    size_t p = start;
    while (p + 2 < end && data[p] == 'H' && data[p + 1] == ' ') {
      size_t nl = p + 2;
      while (nl < end && data[nl] != '\n') ++nl;
      size_t lineLen = nl - (p + 2);
      if (lineLen > 0 && data[p + 2 + lineLen - 1] == '\r') --lineLen;
      std::string line = TrimStr(std::string(reinterpret_cast<const char*>(data + p + 2), lineLen));
      const size_t colon = line.find(':');
      if (colon != std::string::npos && colon > 0) {
        const std::string k = TrimStr(line.substr(0, colon));
        const std::string v = TrimStr(line.substr(colon + 1));
        log.headers[k] = v;
      }
      p = (nl < end) ? (nl + 1) : end;
    }

    const size_t binStart = p;
    const size_t binBytes = std::max<size_t>(1, end - binStart);

    const std::string iNamesRaw = log.getHeader("Field I name", "");
    if (iNamesRaw.empty()) {
      errReason = isZhHant ? "缺少 Field I name 標頭" : "Missing Field I name header";
      return false;
    }

    const std::vector<std::string> iNames = SplitCsv(iNamesRaw);
    std::map<std::string, int> idxMap;
    for (size_t i = 0; i < iNames.size(); ++i) {
      idxMap[iNames[i]] = static_cast<int>(i);
    }

    const std::vector<int> iPred = log.getHeaderIntArray("Field I predictor");
    const std::vector<int> iEnc  = log.getHeaderIntArray("Field I encoding");
    const std::vector<int> pPred = log.getHeaderIntArray("Field P predictor");
    const std::vector<int> pEnc  = log.getHeaderIntArray("Field P encoding");
    const std::vector<int> sPred = log.getHeaderIntArray("Field S predictor");
    const std::vector<int> sEnc  = log.getHeaderIntArray("Field S encoding");
    const std::vector<int> gPred = log.getHeaderIntArray("Field G predictor");
    const std::vector<int> gEnc  = log.getHeaderIntArray("Field G encoding");
    const std::vector<int> hPred = log.getHeaderIntArray("Field H predictor");
    const std::vector<int> hEnc  = log.getHeaderIntArray("Field H encoding");

    const size_t nFields = iNames.size();
    if (iPred.size() != nFields || iEnc.size() != nFields) {
      errReason = isZhHant ? "Field I predictor/encoding 長度不符" : "Field I predictor/encoding length mismatch";
      return false;
    }
    if (pPred.size() != pEnc.size() || (!pPred.empty() && pPred.size() != nFields)) {
      errReason = isZhHant ? "Field P 標頭被截斷" : "Truncated Field P header";
      return false;
    }
    if (sPred.size() != sEnc.size() || gPred.size() != gEnc.size() || hPred.size() != hEnc.size()) {
      errReason = isZhHant ? "輔助幀 (S/G/H) 標頭損毀" : "Corrupted auxiliary frame (S/G/H) header";
      return false;
    }

    int idxSFlightMode = -1;
    const std::string sNamesRaw = log.getHeader("Field S name", "");
    if (!sNamesRaw.empty()) {
      const std::vector<std::string> sNames = SplitCsv(sNamesRaw);
      for (size_t i = 0; i < sNames.size(); ++i) {
        if (sNames[i] == "flightModeFlags") {
          idxSFlightMode = static_cast<int>(i);
          break;
        }
      }
    }

    const int dataVersion = log.getHeaderInt("Data version", 2);
    const int iInterval = std::max(1, log.getHeaderInt("I interval", 32));
    const std::string pIntStr = log.getHeader("P interval", "1");
    int pNum = 1, pDen = 1;
    const size_t slash = pIntStr.find('/');
    if (slash != std::string::npos) {
      const int a = std::atoi(pIntStr.substr(0, slash).c_str());
      const int b = std::atoi(pIntStr.substr(slash + 1).c_str());
      if (a > 0 && b > 0) {
        pNum = a;
        pDen = b;
      }
    } else {
      const int val = std::atoi(pIntStr.c_str());
      if (val > 0) {
        pNum = 1;
        pDen = val;
      }
    }

    log.craftName = log.getHeader("Craft name", "Unknown");
    if (log.craftName.empty()) log.craftName = "Unknown";
    log.firmware = log.getHeader("Firmware revision", "Unknown");
    log.isBetaflight = ParseBfVersion(log.firmware, log.fwMajor, log.fwMinor);
    log.board = log.getHeader("Board information", "Unknown");
    log.startDateTime = log.getHeader("Log start datetime", "");
    log.motorPoles = std::max(2, log.getHeaderInt("motor_poles", 14));
    log.debugMode = log.getHeaderInt("debug_mode", -1);
    log.yawMotorsReversed = log.getHeaderInt("yaw_motors_reversed", 0) != 0;

    const int minThrottle = log.getHeaderInt("minthrottle", 1070);
    const int vbatRef = log.getHeaderInt("vbatref", 0);
    const int acc1G = std::max(1, log.getHeaderInt("acc_1G", 2048));
    const std::vector<int> mOut = log.getHeaderIntArray("motorOutput");
    log.motorOutMin = (mOut.size() >= 1) ? mOut[0] : 48;
    log.motorOutMax = (mOut.size() >= 2) ? mOut[1] : 2047;

    const std::string gsStr = TrimStr(log.getHeader("gyro_scale", "0x3f800000"));
    float gsRaw = 1.0f;
    if (gsStr.size() > 2 && (gsStr[0] == '0') && (gsStr[1] == 'x' || gsStr[1] == 'X')) {
      const uint32_t bits = static_cast<uint32_t>(std::strtoul(gsStr.c_str() + 2, nullptr, 16));
      std::memcpy(&gsRaw, &bits, sizeof(float));
    } else {
      gsRaw = std::strtof(gsStr.c_str(), nullptr);
    }

    const int hiRes = log.getHeaderInt("blackbox_high_resolution", 0);
    log.highResolution = (hiRes != 0);
    const float hiResScale = log.highResolution ? 0.1f : 1.0f;
    const float rcScale = hiResScale;
    const int hiResMul = log.highResolution ? 10 : 1;

    constexpr double kPi = 3.14159265358979323846;
    log.gyroScaleToDps = (gsRaw > 0.0f && gsRaw < 0.01f)
        ? static_cast<float>(gsRaw * (180.0 / kPi) * hiResScale)
        : (gsRaw * hiResScale);
    if (log.gyroScaleToDps <= 0.0f || std::isnan(log.gyroScaleToDps)) {
      log.gyroScaleToDps = hiResScale;
    }

    const int idxIter   = GetCol(idxMap, "loopIteration");
    const int idxTime   = GetCol(idxMap, "time");
    const int idxMotor0 = GetCol(idxMap, "motor[0]");
    const int idxGu[3]  = {GetCol(idxMap, "gyroUnfilt[0]"), GetCol(idxMap, "gyroUnfilt[1]"), GetCol(idxMap, "gyroUnfilt[2]")};
    const int idxGa[3]  = {GetCol(idxMap, "gyroADC[0]"), GetCol(idxMap, "gyroADC[1]"), GetCol(idxMap, "gyroADC[2]")};
    const int idxSp[3]  = {GetCol(idxMap, "setpoint[0]"), GetCol(idxMap, "setpoint[1]"), GetCol(idxMap, "setpoint[2]")};
    const int idxSp3    = GetCol(idxMap, "setpoint[3]");
    const int idxAp[3]  = {GetCol(idxMap, "axisP[0]"), GetCol(idxMap, "axisP[1]"), GetCol(idxMap, "axisP[2]")};
    const int idxAi[3]  = {GetCol(idxMap, "axisI[0]"), GetCol(idxMap, "axisI[1]"), GetCol(idxMap, "axisI[2]")};
    const int idxAd[2]  = {GetCol(idxMap, "axisD[0]"), GetCol(idxMap, "axisD[1]")};
    const int idxAf[3]  = {GetCol(idxMap, "axisF[0]"), GetCol(idxMap, "axisF[1]"), GetCol(idxMap, "axisF[2]")};
    const int idxRc[4]  = {GetCol(idxMap, "rcCommand[0]"), GetCol(idxMap, "rcCommand[1]"), GetCol(idxMap, "rcCommand[2]"), GetCol(idxMap, "rcCommand[3]")};
    const int idxMot[4] = {GetCol(idxMap, "motor[0]"), GetCol(idxMap, "motor[1]"), GetCol(idxMap, "motor[2]"), GetCol(idxMap, "motor[3]")};
    const int idxErpm[4] = {GetCol(idxMap, "eRPM[0]"), GetCol(idxMap, "eRPM[1]"), GetCol(idxMap, "eRPM[2]"), GetCol(idxMap, "eRPM[3]")};
    const int idxDbg[3] = {GetCol(idxMap, "debug[0]"), GetCol(idxMap, "debug[1]"), GetCol(idxMap, "debug[2]")};
    const int idxAccZ   = GetCol(idxMap, "accSmooth[2]");
    const int idxVbat   = GetCol(idxMap, "vbatLatest");
    const int idxAmp    = GetCol(idxMap, "amperageLatest");

    const bool hasUnfiltField = idxGu[0] >= 0 && idxGu[1] >= 0 && idxGu[2] >= 0;
    const bool hasDbg = idxDbg[0] >= 0 && idxDbg[1] >= 0 && idxDbg[2] >= 0;
    const bool debugIsGyroScaled = IsSupportedBf43Plus(log.isBetaflight, log.fwMajor, log.fwMinor) &&
                                   log.debugMode == 6 && hasDbg;
    const bool useDebugAsUnfilt = !hasUnfiltField && debugIsGyroScaled;

    log.hasGyroUnfiltField = hasUnfiltField;
    log.usedDebugAsUnfilt  = useDebugAsUnfilt;
    log.hasGyroUnfilt      = hasUnfiltField || useDebugAsUnfilt;
    log.hasGoldenCheck     = hasUnfiltField && hasDbg && (log.debugMode == 6);
    log.hasMixerThrottle   = idxSp3 >= 0;
    log.hasRcThrottle      = idxRc[3] >= 0;
    log.hasAxisD           = idxAd[0] >= 0 && idxAd[1] >= 0;
    log.hasAxisF           = idxAf[0] >= 0 && idxAf[1] >= 0;
    log.hasErpm            = idxErpm[0] >= 0 && idxErpm[1] >= 0 && idxErpm[2] >= 0 && idxErpm[3] >= 0;
    log.hasAccZ            = idxAccZ >= 0;
    log.hasVbat            = idxVbat >= 0;
    log.hasCurrent         = idxAmp >= 0;

    const size_t estCap = std::max<size_t>(1024, binBytes / 32);
    log.loopIteration.reserve(estCap);
    log.timeUs.reserve(estCap);
    log.flightModeFlags.reserve(estCap);
    log.isArmedFrame.reserve(estCap);
    log.mixerThrottle.reserve(estCap);
    log.rcThrottle.reserve(estCap);
    log.accZ.reserve(estCap);
    log.vbatV.reserve(estCap);
    log.currentA.reserve(estCap);
    for (int a = 0; a < 3; ++a) {
      log.gyroUnfilt[a].reserve(estCap);
      log.gyroAdc[a].reserve(estCap);
      log.setpoint[a].reserve(estCap);
      log.axisP[a].reserve(estCap);
      log.axisI[a].reserve(estCap);
      log.axisF[a].reserve(estCap);
      log.rcStick[a].reserve(estCap);
    }
    for (int a = 0; a < 2; ++a) log.axisD[a].reserve(estCap);
    for (int m = 0; m < 4; ++m) {
      log.motor[m].reserve(estCap);
      log.motor1PHz[m].reserve(estCap);
    }

    std::vector<int32_t> cur(nFields, 0);
    std::vector<int32_t> prev(nFields, 0);
    std::vector<int32_t> prev2(nFields, 0);
    std::vector<int32_t> auxBuf(std::max<size_t>(16, std::max(sPred.size(), std::max(gPred.size(), hPred.size()))), 0);
    int32_t groupVals[8]{};
    int32_t gpsHome[2]{};

    bool hasPrev = false;
    bool hasLastAccepted = false;
    uint32_t lastIter = 0;
    uint32_t lastTime = 0;
    uint32_t curFlightModeFlags = 0;
    bool disarmEventSeen = false;
    bool inSync = false;
    int32_t lastMainTime = 0;
    size_t pos = binStart;
    const float erpmToHz = 100.0f / ((static_cast<float>(log.motorPoles) * 0.5f) * 60.0f);
    const float invAcc1G = 1.0f / static_cast<float>(acc1G);

    auto appendMainFrame = [&]() {
      const bool curArmed = (idxSFlightMode < 0 || !log.hasFlightModes)
          ? !disarmEventSeen
          : (((curFlightModeFlags & 0x01u) != 0u) && !disarmEventSeen);

      log.loopIteration.push_back(idxIter >= 0 ? static_cast<uint32_t>(cur[idxIter]) : 0u);
      log.timeUs.push_back(idxTime >= 0 ? static_cast<uint32_t>(cur[idxTime]) : 0u);
      log.flightModeFlags.push_back(curFlightModeFlags);
      log.isArmedFrame.push_back(curArmed ? 1u : 0u);

      const float gs = log.gyroScaleToDps;
      for (int a = 0; a < 3; ++a) {
        float gu = 0.0f;
        if (idxGu[a] >= 0) gu = static_cast<float>(cur[idxGu[a]]) * gs;
        else if (useDebugAsUnfilt) gu = static_cast<float>(cur[idxDbg[a]]);
        log.gyroUnfilt[a].push_back(gu);

        log.gyroAdc[a].push_back(idxGa[a] >= 0 ? static_cast<float>(cur[idxGa[a]]) * gs : gu);
        log.setpoint[a].push_back(idxSp[a] >= 0 ? static_cast<float>(cur[idxSp[a]]) * rcScale : 0.0f);
        log.axisP[a].push_back(idxAp[a] >= 0 ? static_cast<float>(cur[idxAp[a]]) : 0.0f);
        log.axisI[a].push_back(idxAi[a] >= 0 ? static_cast<float>(cur[idxAi[a]]) : 0.0f);
        log.axisF[a].push_back(idxAf[a] >= 0 ? static_cast<float>(cur[idxAf[a]]) : 0.0f);
        log.rcStick[a].push_back(idxRc[a] >= 0 ? static_cast<float>(cur[idxRc[a]]) * rcScale : 0.0f);
      }
      log.axisD[0].push_back(idxAd[0] >= 0 ? static_cast<float>(cur[idxAd[0]]) : 0.0f);
      log.axisD[1].push_back(idxAd[1] >= 0 ? static_cast<float>(cur[idxAd[1]]) : 0.0f);

      const float rcThr = (idxRc[3] >= 0) ? (static_cast<float>(cur[idxRc[3]]) * rcScale) : 1000.0f;
      log.rcThrottle.push_back(rcThr);
      const float mixThr = (idxSp3 >= 0)
          ? (static_cast<float>(cur[idxSp3]) * 0.1f)
          : std::max(0.0f, std::min(100.0f, (rcThr - 1000.0f) * 0.1f));
      log.mixerThrottle.push_back(mixThr);

      for (int m = 0; m < 4; ++m) {
        log.motor[m].push_back(idxMot[m] >= 0 ? static_cast<float>(cur[idxMot[m]]) : 0.0f);
        log.motor1PHz[m].push_back(idxErpm[m] >= 0 ? static_cast<float>(cur[idxErpm[m]]) * erpmToHz : 0.0f);
      }
      log.accZ.push_back(idxAccZ >= 0 ? static_cast<float>(cur[idxAccZ]) * invAcc1G : 0.0f);
      log.vbatV.push_back(idxVbat >= 0 ? static_cast<float>(cur[idxVbat]) * 0.01f : 0.0f);
      log.currentA.push_back(idxAmp >= 0 ? static_cast<float>(cur[idxAmp]) * 0.01f : 0.0f);

      if (log.hasGoldenCheck) {
        const int tol = hiResMul / 2;
        const int d0 = std::abs(cur[idxGu[0]] - cur[idxDbg[0]] * hiResMul);
        const int d1 = std::abs(cur[idxGu[1]] - cur[idxDbg[1]] * hiResMul);
        const int d2 = std::abs(cur[idxGu[2]] - cur[idxDbg[2]] * hiResMul);
        const int md = std::max(d0, std::max(d1, d2));
        if (md <= tol) ++log.goldenMatchCount;
        if (md > log.goldenMaxDiff) log.goldenMaxDiff = md;
      }
    };

    while (pos < end) {
      const uint8_t m = data[pos];
      if (m == 'I') {
        ByteReader rd(data, pos + 1, end);
        if (DecodeFrame(rd, iPred, iEnc, cur.data(), nullptr, nullptr, minThrottle, vbatRef, log.motorOutMin,
                        idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, dataVersion, false, groupVals) &&
            BoundaryOk(data, rd.pos, end) &&
            MainFrameSane(cur.data(), idxIter, idxTime, hasLastAccepted, lastIter, lastTime, idxGa, log.gyroScaleToDps, idxRc[3], rcScale, false)) {
          appendMainFrame();
          prev = cur;
          prev2 = cur;
          hasPrev = true;
          hasLastAccepted = true;
          if (idxIter >= 0) lastIter = static_cast<uint32_t>(cur[idxIter]);
          if (idxTime >= 0) {
            lastTime = static_cast<uint32_t>(cur[idxTime]);
            lastMainTime = cur[idxTime];
          }
          inSync = true;
          ++log.iFrameCount;
          pos = rd.pos;
          continue;
        }
        ++log.syncErrorBytes;
        inSync = false;
        ++pos;
      } else if (m == 'P' && inSync && hasPrev && pPred.size() == nFields) {
        ByteReader rd(data, pos + 1, end);
        if (DecodeFrame(rd, pPred, pEnc, cur.data(), prev.data(), prev2.data(), minThrottle, vbatRef, log.motorOutMin,
                        idxMotor0, lastMainTime, gpsHome, iInterval, pNum, pDen, dataVersion, true, groupVals) &&
            BoundaryOk(data, rd.pos, end) &&
            MainFrameSane(cur.data(), idxIter, idxTime, hasLastAccepted, lastIter, lastTime, idxGa, log.gyroScaleToDps, idxRc[3], rcScale, true)) {
          appendMainFrame();
          prev2 = prev;
          prev = cur;
          if (idxIter >= 0) lastIter = static_cast<uint32_t>(cur[idxIter]);
          if (idxTime >= 0) {
            lastTime = static_cast<uint32_t>(cur[idxTime]);
            lastMainTime = cur[idxTime];
          }
          ++log.pFrameCount;
          pos = rd.pos;
          continue;
        }
        ++log.syncErrorBytes;
        inSync = false;
        ++pos;
      } else if (m == 'S' && inSync && !sPred.empty()) {
        ByteReader rd(data, pos + 1, end);
        if (DecodeFrame(rd, sPred, sEnc, auxBuf.data(), nullptr, nullptr, minThrottle, vbatRef, log.motorOutMin,
                        -1, lastMainTime, gpsHome, iInterval, pNum, pDen, dataVersion, false, groupVals) &&
            BoundaryOk(data, rd.pos, end)) {
          if (idxSFlightMode >= 0 && static_cast<size_t>(idxSFlightMode) < sPred.size()) {
            curFlightModeFlags = static_cast<uint32_t>(auxBuf[static_cast<size_t>(idxSFlightMode)]);
            log.hasFlightModes = true;
            if ((curFlightModeFlags & 0x01u) != 0u) disarmEventSeen = false;
          }
          ++log.sFrameCount;
          pos = rd.pos;
          continue;
        }
        ++log.syncErrorBytes;
        inSync = false;
        ++pos;
      } else if (m == 'H' && inSync && !hPred.empty()) {
        ByteReader rd(data, pos + 1, end);
        if (DecodeFrame(rd, hPred, hEnc, auxBuf.data(), nullptr, nullptr, minThrottle, vbatRef, log.motorOutMin,
                        -1, lastMainTime, gpsHome, iInterval, pNum, pDen, dataVersion, false, groupVals) &&
            BoundaryOk(data, rd.pos, end)) {
          if (hPred.size() >= 2) {
            gpsHome[0] = auxBuf[0];
            gpsHome[1] = auxBuf[1];
          }
          ++log.hFrameCount;
          pos = rd.pos;
          continue;
        }
        ++log.syncErrorBytes;
        inSync = false;
        ++pos;
      } else if (m == 'G' && inSync && !gPred.empty()) {
        ByteReader rd(data, pos + 1, end);
        if (DecodeFrame(rd, gPred, gEnc, auxBuf.data(), nullptr, nullptr, minThrottle, vbatRef, log.motorOutMin,
                        -1, lastMainTime, gpsHome, iInterval, pNum, pDen, dataVersion, false, groupVals) &&
            BoundaryOk(data, rd.pos, end)) {
          ++log.gFrameCount;
          pos = rd.pos;
          continue;
        }
        ++log.syncErrorBytes;
        inSync = false;
        ++pos;
      } else if (m == 'E' && inSync) {
        ByteReader rd(data, pos + 1, end);
        const uint8_t et = rd.readByte();
        bool ok = true;
        bool logEnd = false;
        bool hasResume = false;
        uint32_t resIter = 0, resTime = 0;

        if (et == 0) {
          (void)rd.readUnsignedVB();
        } else if (et == 10) {
          for (int k = 0; k < 5; ++k) (void)rd.readByte();
        } else if (et == 11) {
          for (int k = 0; k < 4; ++k) (void)rd.readByte();
        } else if (et == 12) {
          (void)rd.readS16LE(); (void)rd.readS8(); (void)rd.readS8(); (void)rd.readS16LE(); (void)rd.readS16LE();
        } else if (et == 13) {
          const uint8_t fn = rd.readByte();
          if ((fn & 0x80u) != 0) (void)rd.readU32LE();
          else (void)rd.readSignedVB();
        } else if (et == 14) {
          resIter = rd.readUnsignedVB();
          resTime = rd.readUnsignedVB();
          hasResume = true;
        } else if (et == 15) {
          (void)rd.readUnsignedVB();
          disarmEventSeen = true;
          curFlightModeFlags &= ~0x01u;
          ++log.disarmEventCount;
        } else if (et == 20) {
          (void)rd.readByte(); (void)rd.readSignedVB(); (void)rd.readS16LE();
        } else if (et == 30) {
          const uint32_t newFlags = rd.readUnsignedVB();
          (void)rd.readUnsignedVB();
          curFlightModeFlags = newFlags;
          log.hasFlightModes = true;
          if ((newFlags & 0x01u) != 0u) disarmEventSeen = false;
        } else if (et == 40) {
          (void)rd.readByte(); (void)rd.readU32LE();
        } else if (et == 255) {
          char endMsg[11]{};
          for (int k = 0; k < 11; ++k) endMsg[k] = static_cast<char>(rd.readByte());
          if (!rd.overflow && std::memcmp(endMsg, "End of log", 10) == 0 && endMsg[10] == '\0') {
            logEnd = true;
          } else {
            ok = false;
          }
        } else {
          ok = false;
        }

        if (ok && !rd.overflow && (logEnd || BoundaryOk(data, rd.pos, end))) {
          if (hasResume) {
            lastIter = resIter;
            lastTime = resTime;
            lastMainTime = static_cast<int32_t>(resTime);
            hasLastAccepted = true;
          }
          ++log.eFrameCount;
          pos = rd.pos;
          if (logEnd) break;
          continue;
        }
        ++log.syncErrorBytes;
        inSync = false;
        ++pos;
      } else {
        if (m == 0xFF) {
          ++pos;
          continue;
        }
        // Skip contiguous zero-padded flash alignment blocks (>= 32 consecutive 0x00 bytes)
        if (m == 0x00 && pos + 32 <= end) {
          bool zeroBlock = true;
          for (size_t z = 1; z < 32; ++z) {
            if (data[pos + z] != 0x00) { zeroBlock = false; break; }
          }
          if (zeroBlock) {
            while (pos < end && data[pos] == 0x00) ++pos;
            continue;
          }
        }
        ++log.syncErrorBytes;
        ++pos;
      }
    }

    log.frameCount = static_cast<int>(log.loopIteration.size());
    log.syncErrorPercent = 100.0 * static_cast<double>(log.syncErrorBytes) / static_cast<double>(binBytes);

    if (log.frameCount >= 2) {
      std::vector<double> dts;
      dts.reserve(std::min(log.frameCount, 4096));
      const int step = std::max(1, log.frameCount / 4096);
      for (int k = 1; k < log.frameCount; k += step) {
        const uint32_t dt = log.timeUs[static_cast<size_t>(k)] - log.timeUs[static_cast<size_t>(k - 1)];
        if (dt > 0u && dt < 20000u) dts.push_back(static_cast<double>(dt));
      }
      if (!dts.empty()) {
        std::sort(dts.begin(), dts.end());
        log.medianDtUs = dts[dts.size() / 2];
        log.sampleRateHz = 1000000.0 / log.medianDtUs;
      } else {
        const int lt = log.getHeaderInt("looptime", 125);
        log.medianDtUs = static_cast<double>(lt * pDen);
        log.sampleRateHz = 1000000.0 / std::max(1.0, log.medianDtUs);
      }

      double totalUs = 0.0;
      for (int k = 1; k < log.frameCount; ++k) {
        const uint32_t dt = log.timeUs[static_cast<size_t>(k)] - log.timeUs[static_cast<size_t>(k - 1)];
        if (dt < 5000000u) totalUs += static_cast<double>(dt);
      }
      log.totalDurationSec = totalUs / 1e6;

      RunScalingSelfCheck(log, isZhHant);
    }

    if (log.frameCount <= 0) {
      errReason = isZhHant ? "無有效主資料幀" : "No valid main data frames";
      return false;
    }
    return true;
  }

  static void RunScalingSelfCheck(BblLogData& log, bool isZhHant = false) {
    if (log.hasRcThrottle && log.frameCount > 20) {
      std::vector<double> thrs;
      const int step = std::max(1, log.frameCount / 4096);
      for (int i = 0; i < log.frameCount; i += step) {
        thrs.push_back(log.rcThrottle[static_cast<size_t>(i)]);
      }
      std::sort(thrs.begin(), thrs.end());
      const double medThr = thrs[thrs.size() / 2];
      if (medThr < 900.0 || medThr > 2100.0) {
        log.scalingSanityOk = false;
        char buf[180];
        std::snprintf(buf, sizeof(buf),
                      isZhHant
                          ? "rcCommand[3] 中位數異常 (%.1f，應在 900..2100)，可能為未知縮放格式。"
                          : "Abnormal rcCommand[3] median (%.1f, expected 900..2100); unknown scaling format.",
                      medThr);
        log.scalingSanityMessage = buf;
        return;
      }
    }

    std::vector<double> ratios;
    for (int i = 0; i < log.frameCount && ratios.size() < 4000; ++i) {
      const float sp = log.setpoint[0][static_cast<size_t>(i)];
      if (std::fabs(sp) > 100.0f) {
        const double r = static_cast<double>(log.gyroAdc[0][static_cast<size_t>(i)]) / static_cast<double>(sp);
        if (r > -5.0 && r < 20.0) ratios.push_back(r);
      }
    }
    if (ratios.size() >= 50) {
      std::sort(ratios.begin(), ratios.end());
      const double medR = ratios[ratios.size() / 2];
      if (medR < 0.4 || medR > 1.8) {
        log.scalingSanityOk = false;
        char buf[200];
        std::snprintf(buf, sizeof(buf),
                      isZhHant
                          ? "gyroADC / setpoint 中位比值異常 (%.2f，應在 0.4..1.8)，可能為高解析度縮放或 gyro_scale 異常。"
                          : "Abnormal gyroADC/setpoint median ratio (%.2f, expected 0.4..1.8); check high-res scaling or gyro_scale.",
                      medR);
        log.scalingSanityMessage = buf;
      }
    }
  }
};

} // namespace aeroscope
