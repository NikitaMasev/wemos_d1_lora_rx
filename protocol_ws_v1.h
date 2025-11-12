#pragma once
#include <Arduino.h>
#include "protocol_v1.h"

// MAGIC(2)=B2 E4 | VER(1)=0x01 | SRC_ID(1) | DST_ID(1) | TYPE(1) | CNT32(4,BE) | PL_LEN(1)
static const uint8_t WS_MAGIC0 = 0xB2;
static const uint8_t WS_MAGIC1 = 0xE4;
static const uint8_t WS_VER    = 0x01;

static const uint8_t WS_HEADER_LEN = 11;
static const uint8_t WS_NONCE_LEN  = 12;
static const uint8_t WS_TAG_LEN    = 16;

#pragma pack(push, 1)
struct SpiderWsPayload {
  float   temperature;
  float   humidity;
  float   temperatureExt;
  uint32_t ts;            // Unix time (sec), little-endian (как лежит в uint32_t на ESP)
};
#pragma pack(pop)
static_assert(sizeof(SpiderWsPayload) == 16, "SpiderWsPayload must be 16 bytes");

#pragma pack(push, 1)
struct WsFrame {
  uint8_t header[WS_HEADER_LEN];
  uint8_t nonce[WS_NONCE_LEN];
  uint8_t payload[sizeof(SpiderWsPayload)];
  uint8_t tag[WS_TAG_LEN];
};
#pragma pack(pop)
static_assert(sizeof(WsFrame) == WS_HEADER_LEN + WS_NONCE_LEN + sizeof(SpiderWsPayload) + WS_TAG_LEN, "WsFrame size mismatch");

// HEADER WS = MAGIC, VER, SRC_ID, DST_ID, TYPE, CNT32, PL_LEN
inline void ws_buildHeader(uint8_t* hdr,
                           uint8_t srcId, uint8_t dstId,
                           uint8_t type, uint32_t cnt32, uint8_t pl_len) {
  hdr[0] = WS_MAGIC0;
  hdr[1] = WS_MAGIC1;
  hdr[2] = WS_VER;
  hdr[3] = srcId;
  hdr[4] = dstId;
  hdr[5] = type;
  write_be32(&hdr[6], cnt32);
  hdr[10] = pl_len;
}

// NONCE WS = SRC_ID | CNT32 | WS_SALT7
inline void ws_buildNonce12(uint8_t* n12, uint8_t srcId, uint32_t cnt32, const uint8_t salt7[7]) {
  n12[0] = srcId;
  write_be32(&n12[1], cnt32);
  memcpy(&n12[5], salt7, 7);
}
