// Prueba en el computador: genera un flujo UBX de 10 Hz como el del MAX-M10S,
// lo pasa por el mismo parser y formato del firmware y escribe una sesion .bin.
// Uso: g++ -std=c++17 -I../artygol_pod host_test.cpp -o host_test && ./host_test sesion.bin
#include <cstdio>
#include <cmath>
#include <vector>
#include <cassert>
#include "ubx.h"
#include "session_format.h"

static void put32(uint8_t* p, uint32_t v) { arty::putU32(p, v); }
static void put16(uint8_t* p, uint16_t v) { arty::putU16(p, v); }

int main(int argc, char** argv) {
  // 1) checksum y VALSET conocidos: CFG-RATE-MEAS = 100 ms en RAM
  uint8_t out[64];
  ubx::KV kv[] = {{ubx::CFG_RATE_MEAS, 100}};
  uint16_t n = ubx::valset(kv, 1, 1, out);
  const uint8_t expect[] = {0xB5,0x62,0x06,0x8A,0x0A,0x00,0x00,0x01,0x00,0x00,0x01,0x00,0x21,0x30,0x64,0x00,0x51,0xB9};
  assert(n == sizeof(expect));
  for (int i = 0; i < n; i++) assert(out[i] == expect[i]);
  assert(ubx::unixTime(2026, 11, 29, 22, 0, 0) == 1795989600UL);
  assert(arty::elapsedMs(100, 604799900) == 200);

  // 2) flujo simulado: 6 minutos a 10 Hz, jugador recorriendo una cancha en Santiago
  ubx::Parser ps; std::vector<uint8_t> file(arty::HDR);
  bool rec = false; uint32_t tow0 = 0, nrec = 0;
  const double lat0 = -33.4489, lon0 = -70.6693;
  uint32_t tow = 604700000;   // cerca del cambio de semana, para probarlo
  for (int i = 0; i < 3600; i++, tow = (tow + 100) % arty::WEEK_MS) {
    double t = i * 0.1;
    double x = 50 + 30 * sin(t / 11) + 8 * sin(t / 3.1), y = 32 + 20 * sin(t / 13 + 1) + 6 * sin(t / 2.7);
    double vx = 30 / 11.0 * cos(t / 11) + 8 / 3.1 * cos(t / 3.1), vy = 20 / 13.0 * cos(t / 13 + 1) + 6 / 2.7 * cos(t / 2.7);
    bool fix = i >= 50 && !(i >= 2000 && i < 2010);   // 5 s sin fix al inicio y 1 s de perdida al medio
    uint8_t dop[18] = {0}; put32(dop, tow); put16(dop + 12, 85);
    uint8_t pvt[92] = {0};
    put32(pvt, tow); put16(pvt + 4, 2026); pvt[6] = 11; pvt[7] = 29; pvt[8] = 22; pvt[9] = i / 600; pvt[10] = (i / 10) % 60;
    pvt[11] = fix ? 0x07 : 0; pvt[20] = fix ? 3 : 0; pvt[21] = fix ? 1 : 0; pvt[23] = fix ? 14 : 3;
    put32(pvt + 24, (uint32_t)(int32_t)llround((lon0 + x / (111320.0 * cos(lat0 * M_PI / 180))) * 1e7));
    put32(pvt + 28, (uint32_t)(int32_t)llround((lat0 + y / 111320.0) * 1e7));
    put32(pvt + 40, fix ? 1500 : 50000); put32(pvt + 60, (uint32_t)llround(sqrt(vx * vx + vy * vy) * 1000)); put16(pvt + 76, 140);
    uint8_t stream[256]; uint16_t a = ubx::frame(1, 4, dop, 18, stream); a += ubx::frame(1, 7, pvt, 92, stream + a);
    if (i == 700) stream[40] ^= 0xFF;                   // un mensaje danado: debe descartarse
    for (int k = 0; k < a; k++) {
      if (ps.feed(stream[k]) != ubx::PVT) continue;
      const ubx::Pvt& p = ps.pvt;
      if (!rec && p.fixOk() && p.fixType == 3 && p.timeOk() && p.hAcc < 10000) {
        arty::makeHeader(file.data(), ubx::unixTime(p.year, p.month, p.day, p.hour, p.min, p.sec), 0xA1B2);
        tow0 = p.iTOW; rec = true;
      }
      if (!rec) continue;
      uint8_t r[20]; arty::makeRecord(r, p, arty::elapsedMs(p.iTOW, tow0), ps.dopTOW == p.iTOW ? ps.hDOP : p.pDOP, 300 + i % 200);
      file.insert(file.end(), r, r + 20); nrec++;
    }
  }
  assert(ps.errors == 1);
  uint32_t crc = arty::crc32Update(0xFFFFFFFF, file.data(), file.size()) ^ 0xFFFFFFFF;
  printf("registros=%u bytes=%zu crc=%08X errores_ubx=%u\n", nrec, file.size(), crc, ps.errors);
  FILE* f = fopen(argc > 1 ? argv[1] : "sesion.bin", "wb"); fwrite(file.data(), 1, file.size(), f); fclose(f);
  return 0;
}
