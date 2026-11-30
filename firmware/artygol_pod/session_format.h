// Formato de archivo de sesion ARTyGOL v1 (ver docs/PROTOCOLO_BLE.md).
// Codigo C++ puro, compartido por el firmware y la prueba en el computador.
#pragma once
#include <stdint.h>
#include "ubx.h"

namespace arty {

static const uint8_t  FMT_VERSION = 1;
static const uint8_t  RATE_HZ = 10;
static const uint32_t HDR = 16, REC = 20;
static const uint32_t END_MARK = 0xFFFFFFFFUL;
static const uint32_t WEEK_MS = 604800000UL;

inline void putU16(uint8_t* p, uint16_t v) { p[0] = v; p[1] = v >> 8; }
inline void putU32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

inline void makeHeader(uint8_t* h, uint32_t startUnix, uint32_t podId) {
  h[0] = 'A'; h[1] = 'R'; h[2] = 'T'; h[3] = 'Y'; h[4] = FMT_VERSION; h[5] = RATE_HZ;
  putU16(h + 6, REC); putU32(h + 8, startUnix); putU32(h + 12, podId);
}

// Un registro de 20 bytes a partir de un NAV-PVT, el HDOP y el pico de la IMU.
inline void makeRecord(uint8_t* r, const ubx::Pvt& p, uint32_t tMs, uint16_t hDOP100, uint16_t imuPeakMg) {
  putU32(r, tMs);
  putU32(r + 4, (uint32_t)p.lat);
  putU32(r + 8, (uint32_t)p.lon);
  int32_t cms = p.gSpeed / 10; if (cms < 0) cms = 0; if (cms > 65535) cms = 65535;
  putU16(r + 12, (uint16_t)cms);
  putU16(r + 14, imuPeakMg);
  r[16] = p.numSV;
  uint32_t h10 = (hDOP100 + 5) / 10; r[17] = h10 > 255 ? 255 : (uint8_t)h10;
  putU16(r + 18, p.fixOk() ? 1 : 0);
}

// ms desde el inicio de la sesion, tolerando el cambio de semana GPS
inline uint32_t elapsedMs(uint32_t iTOW, uint32_t iTOW0) { return (iTOW + WEEK_MS - iTOW0) % WEEK_MS; }

inline uint32_t crc32Update(uint32_t c, const uint8_t* d, uint32_t n) {
  for (uint32_t i = 0; i < n; i++) { c ^= d[i]; for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320UL ^ (c >> 1)) : (c >> 1); }
  return c;
}

}  // namespace arty
