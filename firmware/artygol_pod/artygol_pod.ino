/*
  ARTyGOL pod - firmware 1.0 para la placa V1.9
  -----------------------------------------------
  ESP32-S3-WROOM-1-N8 + u-blox MAX-M10S (10 Hz) + BMI323 + BQ24074 + WS2812B.

  Que hace:
   1. Configura el GPS a 115200 baudios, 10 Hz, solo mensajes UBX NAV-PVT y NAV-DOP.
   2. Lee la IMU a 200 Hz y guarda el pico de aceleracion dinamica de cada 0,1 s.
   3. Al tener fix 3D con hora valida, abre una sesion en la flash y graba 10 registros
      por segundo con el formato de docs/PROTOCOLO_BLE.md (el mismo que lee la app).
   4. Se anuncia por Bluetooth como ARTY-XXXX y entrega las sesiones a la app
      (INFO / CTRL / DATA, con reanudacion y CRC32).

  Una sesion por encendido. La sesion termina al apagar el pod con el boton,
  al conectar el USB o cuando la app se conecta para descargar.

  Compilar: Arduino IDE 2 o arduino-cli con el core "esp32" de Espressif 4.x.
    Placa: ESP32S3 Dev Module · Flash Size: 8MB · USB CDC On Boot: Enabled
    (la tabla de particiones sale de partitions.csv, en esta misma carpeta)
*/
#include <Arduino.h>
#include <BLE.h>
#include "config.h"
#include "ubx.h"
#include "session_format.h"
#include "imu_bmi323.h"
#include "sessions.h"

static const BLEUUID SVC_UUID("a7c0f000-6d1e-4c2b-9b4a-2f1e7a0c5d01");
static const BLEUUID INFO_UUID("a7c0f001-6d1e-4c2b-9b4a-2f1e7a0c5d01");
static const BLEUUID CTRL_UUID("a7c0f002-6d1e-4c2b-9b4a-2f1e7a0c5d01");
static const BLEUUID DATA_UUID("a7c0f003-6d1e-4c2b-9b4a-2f1e7a0c5d01");

void refreshInfo();
HardwareSerial& GNSS = Serial1;
ubx::Parser gps;
Bmi323 imu;
Sessions store;

uint32_t podId = 0;
char podName[16];
bool gnssOk = false, fsOk = false;

// --- estado de la grabacion ---
bool armed = true;              // se puede abrir una sesion (una por encendido)
uint32_t iTOW0 = 0;
uint32_t lastPvtMs = 0, pvtCount = 0, pvtRate = 0;

// --- bateria / carga ---
uint16_t vbatMv = 0;
bool usbPower = false, charging = false;
uint32_t lowSince = 0;

// --- Bluetooth ---
BLEServer server;
BLECharacteristic cInfo, cCtrl, cData;
volatile bool bleConnected = false, bleJustConnected = false;
volatile uint16_t connHandle = 0xFFFF;
// comandos que llegan por CTRL (se procesan en loop, nunca en el callback)
portMUX_TYPE cmdMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool cmdGet = false, cmdStop = false, cmdDel = false;
volatile uint32_t cmdSid = 0, cmdOff = 0, cmdDelSid = 0;
// transferencia
bool sending = false;
uint16_t sendSid = 0;
uint32_t sendOff = 0, sendSize = 0, sendCrc = 0;
bool sendCrcOk = false;
File sendFile;

// ---------------------------------------------------------------- LED
uint32_t ledPhase = 0;
void led(uint8_t r, uint8_t g, uint8_t b) { rgbLedWrite(PIN_LED, r, g, b); }
void updateLed() {
  static uint32_t last = 0;
  uint32_t now = millis();
  if (now - last < 50) return;
  last = now; ledPhase = (now / 50) % 40;          // ciclo de 2 s
  const uint8_t B = LED_BRIGHT;
  bool fix = gps.pvt.fixOk() && now - lastPvtMs < 2000;
  if (bleConnected) { if (sending && (ledPhase % 4) < 2) led(0, 0, 0); else led(0, 0, B); return; }   // azul
  if (usbPower) { charging ? led(B, B / 3, 0) : led(0, B, 0); return; }                             // naranja carga, verde lleno
  if (vbatMv && vbatMv < VBAT_LOW_MV && (ledPhase % 10) < 2) { led(B, 0, 0); return; }               // rojo: bateria baja
  if (!gnssOk) { led((ledPhase % 4) < 2 ? B : 0, 0, 0); return; }                                    // rojo rapido: GPS no responde
  if (store.recording) { led(0, ledPhase < 2 ? B : 0, 0); return; }                                  // verde breve cada 2 s
  if (!fix) { led((ledPhase % 20) < 10 ? B : 0, (ledPhase % 20) < 10 ? B / 2 : 0, 0); return; }      // amarillo: buscando satelites
  led(0, (ledPhase % 20) < 10 ? B / 2 : 0, (ledPhase % 20) < 10 ? B / 2 : 0);                        // celeste: fix, sin grabar
}

// ---------------------------------------------------------------- energia
void readPower() {
  static uint32_t last = 0;
  if (millis() - last < 1000 && vbatMv) return;
  last = millis();
  uint32_t s = 0;
  for (int i = 0; i < 8; i++) s += analogReadMilliVolts(PIN_VBAT);
  vbatMv = (s / 8) * 2;                             // divisor 1M/1M
  usbPower = digitalRead(PIN_PGOOD) == LOW;
  charging = digitalRead(PIN_CHG_STAT) == LOW;
}
uint8_t batteryPct() {
  static const uint16_t mv[] = {3300, 3500, 3600, 3700, 3750, 3800, 3850, 3900, 4000, 4100, 4200};
  if (vbatMv <= mv[0]) return 0;
  for (int i = 1; i < 11; i++)
    if (vbatMv < mv[i]) return (i - 1) * 10 + (vbatMv - mv[i - 1]) * 10 / (mv[i] - mv[i - 1]);
  return 100;
}
void powerOff() {
  store.close();
  Serial.println("Apagando (bateria baja)");
  led(0, 0, 0);
  delay(50);
  digitalWrite(PIN_PWR_OFF, HIGH);                  // CLEAR del MAX16054: corta el regulador
  delay(1000);
  esp_deep_sleep_start();                           // si sigue con energia (USB), duerme
}

// ---------------------------------------------------------------- GNSS
void gnssSend(const ubx::KV* kv, uint8_t n) {
  uint8_t out[8 + 4 + 16 * 12];
  uint16_t len = ubx::valset(kv, n, 0x03, out);    // RAM + BBR
  GNSS.write(out, len);
  GNSS.flush();
}
bool gnssWaitAck(uint32_t ms) {
  uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    while (GNSS.available()) {
      ubx::Msg m = gps.feed(GNSS.read());
      if ((m == ubx::ACK || m == ubx::NAK) && gps.ackCls == 0x06 && gps.ackId == 0x8A) return m == ubx::ACK;
    }
    delay(1);
  }
  return false;
}
bool gnssSetup() {
  // 1) poner el modulo a 115200, venga de 9600 (fabrica) o de un encendido anterior
  const ubx::KV baud[] = {{ubx::CFG_UART1_BAUDRATE, GNSS_BAUD}};
  for (uint32_t b : {9600UL, 38400UL, (uint32_t)GNSS_BAUD}) {
    GNSS.end(); GNSS.begin(b, SERIAL_8N1, PIN_GNSS_RX, PIN_GNSS_TX);
    delay(20); gnssSend(baud, 1); delay(30);
  }
  GNSS.end();
  GNSS.setRxBufferSize(4096);
  GNSS.begin(GNSS_BAUD, SERIAL_8N1, PIN_GNSS_RX, PIN_GNSS_TX);
  delay(50);
  // 2) 10 Hz, solo UBX, mensajes NAV-PVT y NAV-DOP en cada solucion
  const ubx::KV cfg[] = {
    {ubx::CFG_RATE_MEAS, GNSS_RATE_MS}, {ubx::CFG_RATE_NAV, 1},
    {ubx::CFG_UART1INPROT_UBX, 1}, {ubx::CFG_UART1OUTPROT_UBX, 1}, {ubx::CFG_UART1OUTPROT_NMEA, 0},
    {ubx::CFG_MSGOUT_NAV_PVT_UART1, 1}, {ubx::CFG_MSGOUT_NAV_DOP_UART1, 1},
  };
  for (int i = 0; i < 3; i++) {
    gnssSend(cfg, sizeof(cfg) / sizeof(cfg[0]));
    if (gnssWaitAck(500)) return true;
  }
  return false;
}

void onPvt() {
  const ubx::Pvt& p = gps.pvt;
  lastPvtMs = millis(); pvtCount++;
  uint16_t imuPeak = imu.takePeak();

  // abrir sesion: fix 3D con hora valida y precision < 10 m, sin USB ni app conectada
  if (!store.recording && armed && fsOk && !usbPower && !bleConnected &&
      p.fixOk() && p.fixType == 3 && p.timeOk() && p.hAcc < 10000) {
    uint32_t t = ubx::unixTime(p.year, p.month, p.day, p.hour, p.min, p.sec);
    if (store.start(t, podId)) {
      iTOW0 = p.iTOW; armed = false;
      Serial.printf("Sesion %u iniciada (unix %lu)\n", store.curId, (unsigned long)t);
      refreshInfo();
    }
  }
  if (!store.recording) return;
  uint16_t hdop = (gps.dopTOW == p.iTOW) ? gps.hDOP : p.pDOP;   // si falta NAV-DOP, se usa PDOP
  uint8_t rec[arty::REC];
  arty::makeRecord(rec, p, arty::elapsedMs(p.iTOW, iTOW0), hdop, imuPeak);
  store.append(rec);
}

// ---------------------------------------------------------------- IMU (tarea propia, 200 Hz)
void imuTask(void*) {
  TickType_t last = xTaskGetTickCount();
  for (;;) { imu.sample(); vTaskDelayUntil(&last, pdMS_TO_TICKS(IMU_PERIOD_MS)); }
}

// ---------------------------------------------------------------- Bluetooth
void refreshInfo() {
  Sessions::Info l[8];
  int n = fsOk ? store.list(l, 8) : 0;
  String j = "{\"id\":\"" + String(podName + 5) + "\",\"fw\":\"" FW_VERSION "\",\"bat\":" + String(batteryPct()) +
             ",\"rec\":" + (store.recording ? "1" : "0") + ",\"s\":[";
  int k = 0;
  for (int i = 0; i < n; i++) {
    if (store.recording && l[i].id == store.curId) continue;     // la sesion en curso no se ofrece
    if (l[i].n <= arty::HDR) continue;
    uint32_t d = (l[i].n - arty::HDR) / arty::REC / arty::RATE_HZ;
    j += String(k++ ? "," : "") + "{\"id\":" + l[i].id + ",\"t\":" + l[i].t + ",\"n\":" + l[i].n + ",\"d\":" + d + "}";
  }
  j += "]}";
  cInfo.setValue(j);
}

void bleSetup() {
  BLE.begin(podName);
  BLE.setMTU(247);
  BLE.setDefaultPhy(BLEPhy::PHY_2M, BLEPhy::PHY_2M);
  server = BLE.createServer();
  server.onConnect([](BLEServer&, const BLEConnInfo& c) {
    connHandle = c.getHandle(); bleConnected = true; bleJustConnected = true;
  });
  server.onDisconnect([](BLEServer&, const BLEConnInfo&, uint8_t) {
    bleConnected = false; connHandle = 0xFFFF;
    portENTER_CRITICAL(&cmdMux); cmdStop = true; portEXIT_CRITICAL(&cmdMux);
    BLE.startAdvertising();
  });
  BLEService svc = server.createService(SVC_UUID);
  cInfo = svc.createCharacteristic(INFO_UUID, BLEProperty::Read, BLEPermission::ReadOpen);
  cCtrl = svc.createCharacteristic(CTRL_UUID, BLEProperty::Write, BLEPermission::WriteOpen);
  cData = svc.createCharacteristic(DATA_UUID, BLEProperty::Notify, BLEPermission::ReadOpen);
  cCtrl.onWrite([](BLECharacteristic& c, const BLEConnInfo&) {
    String s = c.getStringValue(); s.trim();
    unsigned long a = 0, b = 0;
    portENTER_CRITICAL(&cmdMux);
    if (s.startsWith("GET") && sscanf(s.c_str(), "GET %lu %lu", &a, &b) >= 1) { cmdSid = a; cmdOff = b; cmdGet = true; }
    else if (s == "STOP") cmdStop = true;
    else if (s.startsWith("DEL") && sscanf(s.c_str(), "DEL %lu", &a) == 1) { cmdDelSid = a; cmdDel = true; }
    // "TIME <unix>": la hora buena viene del GPS; se acepta y se ignora.
    portEXIT_CRITICAL(&cmdMux);
  });
  refreshInfo();
  server.start();
  BLEAdvertising adv = BLE.getAdvertising();
  adv.addServiceUUID(SVC_UUID);
  adv.start();
}

void bleLoop() {
  if (bleJustConnected) {                           // la app se conecto: termina el partido
    bleJustConnected = false;
    if (store.recording) { store.close(); Serial.println("Sesion cerrada: app conectada"); }
    refreshInfo();
  }
  bool get, stop, del; uint32_t sid, off, dsid;
  portENTER_CRITICAL(&cmdMux);
  get = cmdGet; stop = cmdStop; del = cmdDel; sid = cmdSid; off = cmdOff; dsid = cmdDelSid;
  cmdGet = false; cmdStop = false; cmdDel = false;
  portEXIT_CRITICAL(&cmdMux);

  if (stop) sending = false;
  if (del && !(store.recording && dsid == store.curId)) {
    if (sending && sendSid == dsid) { sending = false; sendFile.close(); }
    store.remove(dsid); refreshInfo();
  }
  if (get) {
    if (sendSid != sid || !sendFile) {
      if (sendFile) sendFile.close();
      char p[16]; Sessions::path(sid, p);
      sendFile = LittleFS.open(p, "r");
      sendSid = sid; sendCrcOk = false;
    }
    if (sendFile && !(store.recording && sid == store.curId)) {
      sendSize = sendFile.size();
      sendOff = off < sendSize ? off : sendSize;
      sendFile.seek(sendOff);
      sending = true;
    }
  }
  if (!sending || !bleConnected) return;

  uint16_t mtu = server.getPeerMTU(connHandle);
  uint32_t chunk = (mtu > 30 ? mtu : 23) - 3 - 4;
  if (chunk > 240) chunk = 240;
  uint8_t pkt[244];
  // hasta 8 paquetes por vuelta; si la cola del Bluetooth esta llena, se reintenta despues
  for (int i = 0; i < 8 && sending; i++) {
    if (sendOff >= sendSize) {
      if (!sendCrcOk) { sendCrc = store.crc(sendSid); sendCrcOk = true; }
      arty::putU32(pkt, arty::END_MARK); arty::putU32(pkt + 4, sendSize); arty::putU32(pkt + 8, sendCrc);
      if (cData.notify(connHandle, pkt, 12)) sending = false;
      return;
    }
    uint32_t n = sendSize - sendOff < chunk ? sendSize - sendOff : chunk;
    arty::putU32(pkt, sendOff);
    if (sendFile.position() != sendOff) sendFile.seek(sendOff);
    if (sendFile.read(pkt + 4, n) != (int)n) { sending = false; return; }
    if (!cData.notify(connHandle, pkt, n + 4)) { sendFile.seek(sendOff); return; }   // cola llena
    sendOff += n;
  }
}

// ---------------------------------------------------------------- comandos por USB (monitor serie)
// "demo": graba una sesion sintetica de 5 min (para probar la descarga bajo techo, sin GPS)
// "ls": lista las sesiones   ·   "borrar": borra todas las sesiones
void makeDemo() {
  if (store.recording) store.close();
  if (!store.start(1764400000UL, podId)) return;
  uint8_t r[arty::REC];
  for (uint32_t i = 0; i < 3000; i++) {
    double t = i * 0.1;
    double x = 50 + 30 * sin(t / 11) + 8 * sin(t / 3.1), y = 32 + 20 * sin(t / 13 + 1) + 6 * sin(t / 2.7);
    double vx = 30 / 11.0 * cos(t / 11) + 8 / 3.1 * cos(t / 3.1), vy = 20 / 13.0 * cos(t / 13 + 1) + 6 / 2.7 * cos(t / 2.7);
    ubx::Pvt p{}; p.flags = 1; p.fixType = 3; p.numSV = 14;
    p.lat = (int32_t)llround((-33.0 + y / 111320.0) * 1e7);
    p.lon = (int32_t)llround((-71.0 + x / (111320.0 * cos(-33.0 * M_PI / 180))) * 1e7);
    p.gSpeed = (int32_t)llround(sqrt(vx * vx + vy * vy) * 1000);
    arty::makeRecord(r, p, i * 100, 80, 150 + (i * 37) % 400);
    store.append(r);
  }
  store.close();
  Serial.printf("Sesion demo %u guardada\n", store.curId);
  refreshInfo();
}
void serialCommands() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') { if (line.length() < 32) line += c; continue; }
    line.trim();
    if (line == "demo") makeDemo();
    else if (line == "ls") {
      Sessions::Info l[16]; int n = store.list(l, 16);
      for (int i = 0; i < n; i++) Serial.printf("  sesion %u: %lu bytes, inicio %lu\n", l[i].id, (unsigned long)l[i].n, (unsigned long)l[i].t);
      Serial.printf("%d sesiones, %u KB libres\n", n, (unsigned)((LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024));
    } else if (line == "borrar") {
      store.close(); Sessions::Info l[64]; int n = store.list(l, 64);
      for (int i = 0; i < n; i++) store.remove(l[i].id);
      Serial.println("Sesiones borradas"); refreshInfo();
    }
    line = "";
  }
}

// ---------------------------------------------------------------- setup / loop
void setup() {
  pinMode(PIN_PWR_OFF, OUTPUT); digitalWrite(PIN_PWR_OFF, LOW);   // mantener encendido
  pinMode(PIN_PGOOD, INPUT); pinMode(PIN_CHG_STAT, INPUT);        // pull-up externos R12/R13
  pinMode(PIN_GNSS_PPS, INPUT);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VBAT, ADC_11db);
  Serial.begin(115200);
  led(LED_BRIGHT, LED_BRIGHT, LED_BRIGHT);

  uint64_t mac = ESP.getEfuseMac();
  podId = (uint32_t)(mac >> 32) & 0xFFFF;            // ultimos 2 bytes de la MAC
  snprintf(podName, sizeof(podName), "ARTY-%04X", (unsigned)podId);

  readPower();
  fsOk = store.begin();
  bool imuOk = imu.begin();
  if (imuOk) xTaskCreatePinnedToCore(imuTask, "imu", 3072, nullptr, 5, nullptr, 1);
  gnssOk = gnssSetup();
  bleSetup();

  delay(300);
  Serial.printf("\n%s fw %s\n", podName, FW_VERSION);
  Serial.printf("Flash: %s (%u KB libres)\n", fsOk ? "ok" : "ERROR",
                fsOk ? (unsigned)((LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024) : 0);
  if (imuOk) Serial.printf("IMU BMI323: ok (CS=%u MOSI=%u SCK=%u MISO=%u)\n", imu.cs, imu.mosi, imu.sck, imu.miso);
  else Serial.println("IMU BMI323: NO RESPONDE (se graba con IMU = 0)");
  Serial.printf("GNSS MAX-M10S: %s\n", gnssOk ? "configurado a 10 Hz" : "SIN RESPUESTA a la configuracion");
}

void loop() {
  while (GNSS.available()) {
    ubx::Msg m = gps.feed(GNSS.read());
    if (m == ubx::PVT) { gnssOk = true; onPvt(); }
  }
  readPower();
  serialCommands();
  bleLoop();
  updateLed();

  // USB conectado = el pod esta en la base: se cierra la sesion; al desconectar se puede grabar otra
  static bool usbBefore = false;
  if (usbPower && store.recording) { store.close(); Serial.println("Sesion cerrada: USB"); refreshInfo(); }
  if (usbBefore && !usbPower) armed = true;
  usbBefore = usbPower;

  // apagado por bateria baja (10 s seguidos bajo el umbral, sin USB)
  if (!usbPower && vbatMv && vbatMv < VBAT_OFF_MV) { if (!lowSince) lowSince = millis(); else if (millis() - lowSince > 10000) powerOff(); }
  else lowSince = 0;

  static uint32_t lastStat = 0;
  if (millis() - lastStat >= 1000) {
    lastStat = millis();
    pvtRate = pvtCount; pvtCount = 0;
    const ubx::Pvt& p = gps.pvt;
    Serial.printf("GPS %2lu Hz fix=%u sats=%2u hAcc=%.1fm vel=%.1fkm/h | bat %umV %u%%%s%s | %s %lu reg | BLE %s\n",
                  (unsigned long)pvtRate, p.fixType, p.numSV, p.hAcc / 1000.0f, p.gSpeed * 0.0036f, vbatMv, batteryPct(),
                  usbPower ? " USB" : "", charging ? " cargando" : "",
                  store.recording ? "GRABANDO" : "en espera", (unsigned long)store.curRecords,
                  bleConnected ? (sending ? "enviando" : "conectado") : "-");
    static uint8_t k = 0;
    if (++k % 10 == 0 && !bleConnected) refreshInfo();   // bateria al dia en INFO
  }
  delay(1);
}
