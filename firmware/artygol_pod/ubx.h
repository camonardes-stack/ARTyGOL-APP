// Lectura y configuracion del GNSS u-blox M10 por protocolo UBX.
// Codigo C++ puro (sin Arduino) para poder probarlo tambien en el computador.
#pragma once
#include <stdint.h>
#include <string.h>

namespace ubx {

// --- claves de configuracion (u-blox M10, interfaz CFG-VALSET) ---
static const uint32_t CFG_UART1_BAUDRATE        = 0x40520001; // U4
static const uint32_t CFG_RATE_MEAS             = 0x30210001; // U2, ms
static const uint32_t CFG_RATE_NAV              = 0x30210002; // U2
static const uint32_t CFG_UART1OUTPROT_UBX      = 0x10740001; // L
static const uint32_t CFG_UART1OUTPROT_NMEA     = 0x10740002; // L
static const uint32_t CFG_UART1INPROT_UBX       = 0x10730001; // L
static const uint32_t CFG_MSGOUT_NAV_PVT_UART1  = 0x20910007; // U1
static const uint32_t CFG_MSGOUT_NAV_DOP_UART1  = 0x20910039; // U1

struct KV { uint32_t key; uint32_t val; };

// tamano en bytes del valor, segun los bits 28..30 de la clave
inline uint8_t keySize(uint32_t key) {
  switch ((key >> 28) & 7) { case 1: case 2: return 1; case 3: return 2; case 4: return 4; default: return 8; }
}

inline void checksum(const uint8_t* p, uint16_t n, uint8_t& a, uint8_t& b) {
  a = b = 0; for (uint16_t i = 0; i < n; i++) { a += p[i]; b += a; }
}

// Arma un mensaje completo (sync + clase + id + largo + payload + checksum).
inline uint16_t frame(uint8_t cls, uint8_t id, const uint8_t* pl, uint16_t len, uint8_t* out) {
  out[0] = 0xB5; out[1] = 0x62; out[2] = cls; out[3] = id; out[4] = len & 0xFF; out[5] = len >> 8;
  if (len) memcpy(out + 6, pl, len);
  uint8_t a, b; checksum(out + 2, len + 4, a, b);
  out[6 + len] = a; out[7 + len] = b;
  return len + 8;
}

// CFG-VALSET (0x06 0x8A). layers: 1 = RAM, 2 = BBR (se guarda mientras haya V_BCKP).
inline uint16_t valset(const KV* kv, uint8_t n, uint8_t layers, uint8_t* out) {
  uint8_t pl[4 + 12 * 16]; uint16_t len = 0;
  pl[len++] = 0; pl[len++] = layers; pl[len++] = 0; pl[len++] = 0;
  for (uint8_t i = 0; i < n && i < 16; i++) {
    uint32_t k = kv[i].key; uint8_t s = keySize(k);
    for (int j = 0; j < 4; j++) pl[len++] = (k >> (8 * j)) & 0xFF;
    for (int j = 0; j < s && j < 4; j++) pl[len++] = (kv[i].val >> (8 * j)) & 0xFF;
  }
  return frame(0x06, 0x8A, pl, len, out);
}

// --- datos de navegacion ---
struct Pvt {
  uint32_t iTOW;        // ms de la semana GPS
  uint16_t year; uint8_t month, day, hour, min, sec;
  uint8_t valid;        // bit0 fecha valida, bit1 hora valida
  uint8_t fixType;      // 3 = 3D
  uint8_t flags;        // bit0 gnssFixOK
  uint8_t numSV;
  int32_t lon, lat;     // grados x 1e7
  int32_t gSpeed;       // mm/s
  uint32_t hAcc;        // mm
  uint16_t pDOP;        // x 0.01
  bool fixOk() const { return (flags & 1) && fixType >= 2 && fixType <= 4; }
  bool timeOk() const { return (valid & 3) == 3; }
};

inline uint32_t rdU32(const uint8_t* p) { return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
inline uint16_t rdU16(const uint8_t* p) { return p[0] | (p[1] << 8); }

// Segundos Unix desde fecha UTC (algoritmo days_from_civil).
inline uint32_t unixTime(uint16_t y, uint8_t m, uint8_t d, uint8_t hh, uint8_t mm, uint8_t ss) {
  int yy = y - (m <= 2); int era = (yy >= 0 ? yy : yy - 399) / 400;
  unsigned yoe = (unsigned)(yy - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = (long)era * 146097 + (long)doe - 719468;
  return (uint32_t)(days * 86400L + hh * 3600L + mm * 60L + ss);
}

enum Msg { NONE = 0, PVT, DOP, ACK, NAK, OTHER };

// Parser byte a byte. feed() devuelve el tipo de mensaje cuando uno termina bien.
class Parser {
 public:
  Pvt pvt{};
  uint16_t hDOP = 9999;     // x 0.01, del ultimo NAV-DOP
  uint32_t dopTOW = 0;
  uint8_t ackCls = 0, ackId = 0;
  uint32_t errors = 0;

  Msg feed(uint8_t c) {
    switch (st) {
      case 0: if (c == 0xB5) st = 1; return NONE;
      case 1: st = (c == 0x62) ? 2 : (c == 0xB5 ? 1 : 0); return NONE;
      case 2: cls = c; st = 3; return NONE;
      case 3: id = c; st = 4; return NONE;
      case 4: len = c; st = 5; return NONE;
      case 5: len |= c << 8; n = 0;
        if (len > sizeof(buf)) { errors++; st = 0; return NONE; }
        st = len ? 6 : 7; return NONE;
      case 6: buf[n++] = c; if (n >= len) st = 7; return NONE;
      case 7: ca = c; st = 8; return NONE;
      case 8: {
        st = 0;
        uint8_t hdr[4] = {cls, id, (uint8_t)(len & 0xFF), (uint8_t)(len >> 8)};
        uint8_t a = 0, b = 0;
        for (int i = 0; i < 4; i++) { a += hdr[i]; b += a; }
        for (uint16_t i = 0; i < len; i++) { a += buf[i]; b += a; }
        if (a != ca || b != c) { errors++; return NONE; }
        return decode();
      }
    }
    st = 0; return NONE;
  }

 private:
  uint8_t st = 0, cls = 0, id = 0, ca = 0;
  uint16_t len = 0, n = 0;
  uint8_t buf[128];

  Msg decode() {
    if (cls == 0x01 && id == 0x07 && len >= 92) {
      const uint8_t* p = buf;
      pvt.iTOW = rdU32(p); pvt.year = rdU16(p + 4); pvt.month = p[6]; pvt.day = p[7];
      pvt.hour = p[8]; pvt.min = p[9]; pvt.sec = p[10]; pvt.valid = p[11];
      pvt.fixType = p[20]; pvt.flags = p[21]; pvt.numSV = p[23];
      pvt.lon = (int32_t)rdU32(p + 24); pvt.lat = (int32_t)rdU32(p + 28);
      pvt.hAcc = rdU32(p + 40); pvt.gSpeed = (int32_t)rdU32(p + 60); pvt.pDOP = rdU16(p + 76);
      return PVT;
    }
    if (cls == 0x01 && id == 0x04 && len >= 18) { dopTOW = rdU32(buf); hDOP = rdU16(buf + 12); return DOP; }
    if (cls == 0x05 && len >= 2) { ackCls = buf[0]; ackId = buf[1]; return id == 0x01 ? ACK : NAK; }
    return OTHER;
  }
};

}  // namespace ubx
