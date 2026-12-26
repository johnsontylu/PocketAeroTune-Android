#pragma once
#ifdef ARDUINO
#include <Arduino.h>
#else
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#endif

// Betaflight 標準 MSP 指令碼
#define MSP_API_VERSION         1
#define MSP_FC_VARIANT          2
#define MSP_FC_VERSION          3
#define MSP_NAME                10
#define MSP_DATAFLASH_SUMMARY   70
#define MSP_DATAFLASH_READ      71
#define MSP_DATAFLASH_ERASE     72
#define MSP_STATUS              101
#define MSP_PID                 112
#define MSP_SET_PID             202
#define MSP_EEPROM_WRITE        250

struct AxisPID {
  uint8_t P;
  uint8_t I;
  uint8_t D;
  uint16_t F; // Feedforward (由 MSP_PID_ADVANCED 讀取或選配)
};

struct FlightControllerState {
  bool connected = false;
  char variant[5] = "BTFL";
  uint8_t verMajor = 4, verMinor = 5, verPatch = 0;
  AxisPID roll  = {45, 80, 40, 120};
  AxisPID pitch = {47, 84, 46, 125};
  AxisPID yaw   = {45, 80,  0, 120};
  uint32_t flashTotalBytes = 16 * 1024 * 1024;
  uint32_t flashUsedBytes  = 0;
  bool flashReady = false;
  uint8_t activePidProfile = 0; // 0-based (0 = Profile 1, 1 = Profile 2, ...)
  char craftName[20] = "BBL";   // 來自 MSP_NAME 的 sanitized 機型名稱
};

class MSPProtocol {
public:
  // MSPv2 標準 CRC8-DVB-S2 (polynomial 0xD5)
  static uint8_t crc8DvbS2(uint8_t crc, uint8_t a) {
    crc ^= a;
    for (uint8_t i = 0; i < 8; i++) {
      if (crc & 0x80) crc = (uint8_t)((crc << 1) ^ 0xD5);
      else crc = (uint8_t)(crc << 1);
    }
    return crc;
  }

  // 組裝標準 MSPv1 請求封包 ($M< + size + cmd + payload + crc)
  static size_t buildPacket(uint8_t cmd, const uint8_t *payload, uint8_t size, uint8_t *outBuf) {
    outBuf[0] = '$';
    outBuf[1] = 'M';
    outBuf[2] = '<';
    outBuf[3] = size;
    outBuf[4] = cmd;
    uint8_t crc = size ^ cmd;
    for (uint8_t i = 0; i < size; i++) {
      outBuf[5 + i] = payload[i];
      crc ^= payload[i];
    }
    outBuf[5 + size] = crc;
    return 6 + size;
  }

  // 組裝標準 MSPv2 Native 請求封包 ($X< + flags(1) + cmd(2 LE) + size(2 LE) + payload + crc8_dvb_s2)
  static size_t buildPacketV2(uint16_t cmd, const uint8_t *payload, uint16_t size, uint8_t *outBuf) {
    outBuf[0] = '$';
    outBuf[1] = 'X';
    outBuf[2] = '<';
    outBuf[3] = 0; // flags
    outBuf[4] = (uint8_t)(cmd & 0xFF);
    outBuf[5] = (uint8_t)((cmd >> 8) & 0xFF);
    outBuf[6] = (uint8_t)(size & 0xFF);
    outBuf[7] = (uint8_t)((size >> 8) & 0xFF);
    uint8_t crc = 0;
    for (uint8_t i = 3; i < 8; i++) {
      crc = crc8DvbS2(crc, outBuf[i]);
    }
    for (uint16_t i = 0; i < size; i++) {
      outBuf[8 + i] = payload[i];
      crc = crc8DvbS2(crc, payload[i]);
    }
    outBuf[8 + size] = crc;
    return 9 + size;
  }

  // 解析 MSP_FC_VARIANT (4 bytes ASCII, e.g. "BTFL")
  static bool parseVariantPayload(const uint8_t *payload, uint8_t len, FlightControllerState &fc) {
    if (len < 4) return false;
    memcpy(fc.variant, payload, 4);
    fc.variant[4] = '\0';
    return true;
  }

  // 解析 MSP_FC_VERSION (3 bytes: major, minor, patch)
  static bool parseVersionPayload(const uint8_t *payload, uint8_t len, FlightControllerState &fc) {
    if (len < 3) return false;
    fc.verMajor = payload[0];
    fc.verMinor = payload[1];
    fc.verPatch = payload[2];
    return true;
  }

  // 解析 MSP_PID (30 bytes, 前 9 bytes 為 Roll/Pitch/Yaw 之 P,I,D)
  static bool parsePidPayload(const uint8_t *payload, uint8_t len, FlightControllerState &fc) {
    if (len < 9) return false;
    fc.roll.P  = payload[0]; fc.roll.I  = payload[1]; fc.roll.D  = payload[2];
    fc.pitch.P = payload[3]; fc.pitch.I = payload[4]; fc.pitch.D = payload[5];
    fc.yaw.P   = payload[6]; fc.yaw.I   = payload[7]; fc.yaw.D   = payload[8];
    return true;
  }

  // 解析 MSP_DATAFLASH_SUMMARY (13 bytes: flags(1), sectors(4), totalSize(4), usedSize(4))
  static bool parseDataflashSummary(const uint8_t *payload, uint8_t len, FlightControllerState &fc) {
    if (len < 13) return false;
    fc.flashReady = (payload[0] & 0x01) != 0;
    memcpy(&fc.flashTotalBytes, payload + 5, 4);
    memcpy(&fc.flashUsedBytes,  payload + 9, 4);
    return true;
  }

  // 解析 MSP_STATUS (byte 10 = currentPidProfileIndex, 0..3)
  static bool parseStatusPayload(const uint8_t *payload, uint8_t len, FlightControllerState &fc) {
    if (len < 11) return false;
    fc.activePidProfile = payload[10] & 0x03;
    return true;
  }

  // 解析 MSP_NAME (最多 16 bytes ASCII) 並清洗為合法 FAT32 檔名前綴
  static bool parseNamePayload(const uint8_t *payload, uint8_t len, FlightControllerState &fc) {
    char clean[17];
    uint8_t outLen = 0;
    bool prevUnderscore = false;
    uint8_t maxIn = (len > 16) ? 16 : len;
    for (uint8_t i = 0; i < maxIn; i++) {
      char c = (char)payload[i];
      if (c == '\0') break;
      bool valid = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || c == '-' || c == '_';
      if (valid) {
        clean[outLen++] = c;
        prevUnderscore = (c == '_');
      } else if (outLen > 0 && !prevUnderscore) {
        clean[outLen++] = '_';
        prevUnderscore = true;
      }
    }
    while (outLen > 0 && clean[outLen - 1] == '_') {
      outLen--;
    }
    clean[outLen] = '\0';
    if (outLen == 0) {
      snprintf(fc.craftName, sizeof(fc.craftName), "BBL");
      return false;
    }
    snprintf(fc.craftName, sizeof(fc.craftName), "%s", clean);
    return true;
  }
};
