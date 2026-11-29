/*
  ARTYGOL - firmware de PRUEBA de descarga por Bluetooth (protocolo v1)
  ---------------------------------------------------------------------
  Para: ESP32-S3 (Arduino core 3.x, libreria BLE incluida en el core).
  Que hace: se anuncia como "ARTY-xxxx" y entrega UNA sesion sintetica de
  45 minutos a 10 Hz con el mismo formato binario que usara el firmware real.
  Sirve para probar la app el mismo dia que llegan las placas, antes de que
  el GPS y la memoria esten integrados. No lee el GPS ni la IMU.

  Protocolo (ver PROTOCOLO_BLE.md):
    Servicio  a7c0f000-6d1e-4c2b-9b4a-2f1e7a0c5d01
    INFO  f001 (read)          JSON con id, firmware, bateria y sesiones
    CTRL  f002 (write)         "GET <sid> <offset>", "STOP", "DEL <sid>", "TIME <unix>"
    DATA  f003 (notify)        [u32 offset LE][bytes]; fin = [0xFFFFFFFF][u32 total][u32 crc32]
*/
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>
#include <math.h>

#define SVC_UUID  "a7c0f000-6d1e-4c2b-9b4a-2f1e7a0c5d01"
#define INFO_UUID "a7c0f001-6d1e-4c2b-9b4a-2f1e7a0c5d01"
#define CTRL_UUID "a7c0f002-6d1e-4c2b-9b4a-2f1e7a0c5d01"
#define DATA_UUID "a7c0f003-6d1e-4c2b-9b4a-2f1e7a0c5d01"

static const uint32_t N_REC = 45UL * 60UL * 10UL;   // 45 min a 10 Hz
static const uint32_t REC = 20, HDR = 16;
static const uint32_t TOTAL = HDR + N_REC * REC;
static const uint32_t START_UNIX = 1764400000UL;    // fecha ficticia
static const uint32_t END_MARK = 0xFFFFFFFFUL;

BLEServer* server;
BLECharacteristic *cInfo, *cCtrl, *cData;
uint16_t connId = 0;
volatile bool connected = false;
uint32_t podId = 0, fileCrc = 0;

// estado de la transferencia
volatile bool sending = false;
volatile uint32_t sendOff = 0;

// ---- registro sintetico: posicion parametrica (sin estado, permite reanudar) ----
static void putU16(uint8_t* p, uint16_t v){p[0]=v;p[1]=v>>8;}
static void putU32(uint8_t* p, uint32_t v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;}
static void makeHeader(uint8_t* h){
  h[0]='A';h[1]='R';h[2]='T';h[3]='Y';h[4]=1;h[5]=10;putU16(h+6,REC);putU32(h+8,START_UNIX);putU32(h+12,podId);
}
static void makeRecord(uint32_t i, uint8_t* r){
  double t = i * 0.1;
  double x = 50 + 30*sin(t/11) + 8*sin(t/3.1);
  double y = 32 + 20*sin(t/13+1) + 6*sin(t/2.7);
  double vx = 30/11.0*cos(t/11) + 8/3.1*cos(t/3.1);
  double vy = 20/13.0*cos(t/13+1) + 6/2.7*cos(t/2.7);
  double spd = sqrt(vx*vx+vy*vy);
  double lat = -33.0 + y/111320.0;
  double lon = -71.0 + x/(111320.0*cos(-33.0*M_PI/180));
  putU32(r, (uint32_t)(i*100));
  putU32(r+4, (uint32_t)(int32_t)llround(lat*1e7));
  putU32(r+8, (uint32_t)(int32_t)llround(lon*1e7));
  putU16(r+12, (uint16_t)lround(spd*100));     // cm/s
  putU16(r+14, (uint16_t)(150 + (i*37)%400));  // pico IMU en mg (ficticio)
  r[16] = 14;                                  // satelites
  r[17] = 8;                                   // HDOP x10
  putU16(r+18, 1);                             // flags: bit0 = fix valido
}
// copia 'len' bytes del archivo virtual a partir de 'off'
static void readFile(uint32_t off, uint8_t* out, uint32_t len){
  uint8_t tmp[20];
  while(len){
    if(off < HDR){ makeHeader(tmp); uint32_t n=min(len,HDR-off); memcpy(out,tmp+off,n); off+=n; out+=n; len-=n; continue; }
    uint32_t ri=(off-HDR)/REC, ro=(off-HDR)%REC; makeRecord(ri,tmp);
    uint32_t n=min(len,REC-ro); memcpy(out,tmp+ro,n); off+=n; out+=n; len-=n;
  }
}
static uint32_t crc32Update(uint32_t c, const uint8_t* d, uint32_t n){
  for(uint32_t i=0;i<n;i++){ c^=d[i]; for(int k=0;k<8;k++) c = (c&1) ? (0xEDB88320UL ^ (c>>1)) : (c>>1); }
  return c;
}

class SrvCb : public BLEServerCallbacks {
  void onConnect(BLEServer* s, esp_ble_gatts_cb_param_t* p) override { connId = p->connect.conn_id; connected = true; }
  void onDisconnect(BLEServer* s) override { connected = false; sending = false; BLEDevice::startAdvertising(); }
};
class CtrlCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String cmd = String(c->getValue().c_str()); cmd.trim();
    if(cmd.startsWith("GET")){
      unsigned long sid=0, off=0; sscanf(cmd.c_str(), "GET %lu %lu", &sid, &off);
      sendOff = (off < TOTAL) ? off : TOTAL; sending = true;     // un GET nuevo reemplaza al anterior
    } else if(cmd == "STOP"){ sending = false; }
    // "DEL" y "TIME": en esta prueba solo se aceptan, no hacen nada.
  }
};

void setup(){
  Serial.begin(115200);
  uint64_t mac = ESP.getEfuseMac();
  podId = (uint32_t)(mac >> 16) & 0xFFFF;
  // CRC del archivo completo (se calcula una vez)
  uint8_t buf[256]; uint32_t c=0xFFFFFFFFUL;
  for(uint32_t o=0;o<TOTAL;o+=sizeof(buf)){ uint32_t n=min((uint32_t)sizeof(buf),TOTAL-o); readFile(o,buf,n); c=crc32Update(c,buf,n); }
  fileCrc = c ^ 0xFFFFFFFFUL;

  char name[16]; snprintf(name, sizeof(name), "ARTY-%04X", podId);
  BLEDevice::init(name);
  BLEDevice::setMTU(247);
  server = BLEDevice::createServer(); server->setCallbacks(new SrvCb());
  BLEService* svc = server->createService(SVC_UUID);
  cInfo = svc->createCharacteristic(INFO_UUID, BLECharacteristic::PROPERTY_READ);
  cCtrl = svc->createCharacteristic(CTRL_UUID, BLECharacteristic::PROPERTY_WRITE);
  cData = svc->createCharacteristic(DATA_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  cData->addDescriptor(new BLE2902());
  cCtrl->setCallbacks(new CtrlCb());
  char info[200];
  snprintf(info, sizeof(info), "{\"id\":\"%04X\",\"fw\":\"test-1\",\"bat\":100,\"s\":[{\"id\":1,\"t\":%lu,\"n\":%lu,\"d\":%lu}]}",
           podId, (unsigned long)START_UNIX, (unsigned long)TOTAL, (unsigned long)(N_REC/10));
  cInfo->setValue(info);
  svc->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising(); adv->addServiceUUID(SVC_UUID); adv->setScanResponse(true);
  BLEDevice::startAdvertising();
  Serial.printf("%s listo. Archivo %lu bytes, CRC %08lX\n", name, (unsigned long)TOTAL, (unsigned long)fileCrc);
}

void loop(){
  if(!connected || !sending){ delay(5); return; }
  uint16_t mtu = server->getPeerMTU(connId);
  uint32_t chunk = (mtu > 30 ? mtu : 23) - 3 - 4;       // 3 de cabecera ATT + 4 de offset
  if(chunk > 240) chunk = 240;
  uint8_t pkt[244];
  uint32_t off = sendOff;
  if(off >= TOTAL){
    putU32(pkt, END_MARK); putU32(pkt+4, TOTAL); putU32(pkt+8, fileCrc);
    cData->setValue(pkt, 12); cData->notify(); sending = false; return;
  }
  uint32_t n = min(chunk, TOTAL - off);
  putU32(pkt, off); readFile(off, pkt+4, n);
  cData->setValue(pkt, n+4); cData->notify();
  if(sendOff == off) sendOff = off + n;                   // si llego un GET nuevo, se respeta
  delay(4);                                               // evita saturar la cola BLE; ajustar en pruebas
}
