// Sesiones guardadas en la flash (LittleFS): /s/0001.bin, /s/0002.bin, ...
#pragma once
#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include "config.h"
#include "session_format.h"

class Sessions {
 public:
  struct Info { uint16_t id; uint32_t t; uint32_t n; };
  bool recording = false;
  uint16_t curId = 0;
  uint32_t curRecords = 0;

  bool begin() {
    if (!LittleFS.begin(true, "/fs", 10, "spiffs")) return false;   // formatea si esta vacia
    LittleFS.mkdir("/s");
    return true;
  }

  // Lista ordenada por id (la mas nueva al final). Devuelve cuantas hay.
  int list(Info* out, int maxN) {
    int n = 0;
    File dir = LittleFS.open("/s");
    if (!dir) return 0;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      uint16_t id = atoi(f.name() + (f.name()[0] == '/' ? 1 : 0));
      if (!id) continue;
      Info in{id, 0, (uint32_t)f.size()};
      uint8_t h[16];
      if (f.read(h, 16) == 16 && h[0] == 'A') in.t = h[8] | (h[9] << 8) | ((uint32_t)h[10] << 16) | ((uint32_t)h[11] << 24);
      // insercion ordenada; si no cabe, se queda con las mas nuevas
      int pos = n; while (pos > 0 && out[pos - 1].id > id) pos--;
      if (n < maxN) { memmove(out + pos + 1, out + pos, (n - pos) * sizeof(Info)); out[pos] = in; n++; }
      else if (pos > 0) { memmove(out, out + 1, (pos - 1) * sizeof(Info)); out[pos - 1] = in; }
    }
    return n;
  }

  static void path(uint16_t id, char* p) { snprintf(p, 16, "/s/%04u.bin", id); }

  bool start(uint32_t startUnix, uint32_t podId) {
    makeRoom();
    Info l[1]; int n = list(l, 1);
    curId = n ? l[0].id + 1 : 1;
    if (curId > 9999) curId = 1;
    char p[16]; path(curId, p);
    file = LittleFS.open(p, "w");
    if (!file) return false;
    uint8_t h[arty::HDR]; arty::makeHeader(h, startUnix, podId);
    file.write(h, arty::HDR); file.flush();
    recording = true; curRecords = 0; pending = 0;
    return true;
  }

  void append(const uint8_t* rec) {
    if (!recording) return;
    memcpy(buf + pending * arty::REC, rec, arty::REC);
    curRecords++;
    if (++pending >= REC_FLUSH_EVERY) flush();
  }

  void flush() {
    if (!recording || !pending) return;
    file.write(buf, pending * arty::REC);
    file.flush();                               // fsync: si se corta la energia se pierde a lo mas 1 s
    pending = 0;
  }

  // Cierra la sesion en curso; si es muy corta, la descarta.
  void close() {
    if (!recording) return;
    flush(); file.close(); recording = false;
    if (curRecords < MIN_SESSION_REC) remove(curId);
  }

  bool remove(uint16_t id) { char p[16]; path(id, p); return LittleFS.remove(p); }

  // Borra las sesiones mas antiguas hasta tener espacio para un partido completo.
  void makeRoom() {
    while (LittleFS.totalBytes() - LittleFS.usedBytes() < FREE_MARGIN) {
      Info l[64]; int n = list(l, 64);
      if (!n) break;
      remove(l[0].id);
    }
  }

  uint32_t crc(uint16_t id) {
    char p[16]; path(id, p);
    File f = LittleFS.open(p, "r");
    uint32_t c = 0xFFFFFFFFUL; uint8_t b[512]; int r;
    while (f && (r = f.read(b, sizeof(b))) > 0) c = arty::crc32Update(c, b, r);
    return c ^ 0xFFFFFFFFUL;
  }

 private:
  File file;
  uint8_t buf[REC_FLUSH_EVERY * arty::REC];
  uint16_t pending = 0;
};
