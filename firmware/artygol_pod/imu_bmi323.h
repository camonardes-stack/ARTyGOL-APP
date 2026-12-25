// IMU Bosch BMI323 por SPI: acelerometro a 200 Hz, +-16 g.
// Calcula el pico de aceleracion dinamica (sin gravedad) en mg entre lecturas.
#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <math.h>
#include "config.h"

class Bmi323 {
 public:
  bool ok = false;
  uint8_t cs = PIN_IMU_CS, mosi = PIN_IMU_MOSI, sck = PIN_IMU_SCK, miso = PIN_IMU_MISO;

  // Busca el chip: primero el orden por defecto y luego el resto de combinaciones de IO10..IO13.
  bool begin() {
    const uint8_t pins[4] = {PIN_IMU_CS, PIN_IMU_MOSI, PIN_IMU_SCK, PIN_IMU_MISO};
    uint8_t p[4] = {0, 1, 2, 3};
    do {
      if (tryPins(pins[p[0]], pins[p[1]], pins[p[2]], pins[p[3]])) { ok = configure(); return ok; }
    } while (nextPerm(p));
    release();
    return false;
  }

  // Se llama cada IMU_PERIOD_MS desde su tarea.
  void sample() {
    if (!ok) return;
    int16_t v[3];
    readBurst(0x03, v);                       // ACC_DATA_X/Y/Z
    float a[3];
    for (int i = 0; i < 3; i++) a[i] = v[i] * (1000.0f / 2048.0f);   // mg (+-16 g)
    if (!primed) { for (int i = 0; i < 3; i++) g[i] = a[i]; primed = true; }
    float d2 = 0;
    for (int i = 0; i < 3; i++) { g[i] += (a[i] - g[i]) * 0.02f; float d = a[i] - g[i]; d2 += d * d; }
    uint32_t dyn = (uint32_t)sqrtf(d2);
    if (dyn > 65535) dyn = 65535;
    portENTER_CRITICAL(&mux);
    if (dyn > peak) peak = dyn;
    portEXIT_CRITICAL(&mux);
  }

  // Devuelve el pico desde la ultima llamada y lo reinicia.
  uint16_t takePeak() {
    portENTER_CRITICAL(&mux);
    uint16_t p = peak; peak = 0;
    portEXIT_CRITICAL(&mux);
    return p;
  }

 private:
  SPIClass spi{FSPI};
  float g[3] = {0, 0, 1000};
  bool primed = false;
  uint16_t peak = 0;
  portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
  bool started = false;

  static bool nextPerm(uint8_t* a) {          // siguiente permutacion lexicografica de 4
    int i = 2; while (i >= 0 && a[i] >= a[i + 1]) i--;
    if (i < 0) return false;
    int j = 3; while (a[j] <= a[i]) j--;
    uint8_t t = a[i]; a[i] = a[j]; a[j] = t;
    for (int l = i + 1, r = 3; l < r; l++, r--) { t = a[l]; a[l] = a[r]; a[r] = t; }
    return true;
  }
  void release() { if (started) { spi.end(); started = false; } for (uint8_t q : {cs, mosi, sck, miso}) pinMode(q, INPUT); }

  bool tryPins(uint8_t c, uint8_t mo, uint8_t sc, uint8_t mi) {
    release();
    cs = c; mosi = mo; sck = sc; miso = mi;
    pinMode(cs, OUTPUT); digitalWrite(cs, HIGH);
    spi.begin(sck, miso, mosi, -1); started = true;
    delay(2);
    read16(0x00);                              // primera lectura: pasa el BMI323 a modo SPI
    delayMicroseconds(300);
    return (read16(0x00) & 0xFF) == 0x43;      // CHIP_ID
  }

  bool configure() {
    write16(0x7E, 0xDEAF);                     // reset por software
    delay(3);
    read16(0x00);                              // volver a modo SPI
    delayMicroseconds(300);
    // ACC_CONF: modo alto rendimiento (7), sin promedio, BW = ODR/2, +-16 g (3), ODR 200 Hz (0x9)
    write16(0x20, (7 << 12) | (3 << 4) | 0x9);
    delay(5);
    return (read16(0x00) & 0xFF) == 0x43 && read16(0x01) == 0;   // ERR_REG sin errores
  }

  uint16_t read16(uint8_t reg) {
    spi.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(cs, LOW);
    spi.transfer(reg | 0x80); spi.transfer(0);   // direccion + byte de relleno
    uint8_t lo = spi.transfer(0), hi = spi.transfer(0);
    digitalWrite(cs, HIGH);
    spi.endTransaction();
    return lo | (hi << 8);
  }
  void readBurst(uint8_t reg, int16_t* v) {
    spi.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(cs, LOW);
    spi.transfer(reg | 0x80); spi.transfer(0);
    for (int i = 0; i < 3; i++) { uint8_t lo = spi.transfer(0), hi = spi.transfer(0); v[i] = (int16_t)(lo | (hi << 8)); }
    digitalWrite(cs, HIGH);
    spi.endTransaction();
  }
  void write16(uint8_t reg, uint16_t val) {
    spi.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(cs, LOW);
    spi.transfer(reg & 0x7F); spi.transfer(val & 0xFF); spi.transfer(val >> 8);
    digitalWrite(cs, HIGH);
    spi.endTransaction();
  }
};
