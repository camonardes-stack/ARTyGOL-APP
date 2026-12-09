# Firmware del pod ARTyGOL (placa V1.9)

Firmware 1.0 para el ESP32-S3 de la placa V1.9: lee el GPS a 10 Hz y la IMU, graba cada partido en la memoria del pod y lo entrega a la app por Bluetooth con el protocolo de [`docs/PROTOCOLO_BLE.md`](../docs/PROTOCOLO_BLE.md).

```
MAX-M10S (UBX 10 Hz) ─┐
                      ├─> registro de 20 bytes cada 0,1 s ─> flash (LittleFS) ─> Bluetooth ─> app
BMI323 (200 Hz) ──────┘
```

## Archivos

| Archivo | Qué hace |
|---|---|
| `artygol_pod/artygol_pod.ino` | Programa principal: arranque, grabación, Bluetooth, LED, batería |
| `artygol_pod/config.h` | Pines de la V1.9 y parámetros (umbrales de batería, brillo del LED…) |
| `artygol_pod/ubx.h` | Lectura y configuración del GPS u-blox (protocolo UBX) |
| `artygol_pod/session_format.h` | Formato del archivo de sesión (el mismo que lee la app) y CRC32 |
| `artygol_pod/imu_bmi323.h` | IMU BMI323 por SPI y cálculo del pico de aceleración |
| `artygol_pod/sessions.h` | Sesiones guardadas en la flash |
| `artygol_pod/partitions.csv` | 2 MB para el programa y ~5,9 MB para sesiones (unos 5 partidos de 90 min) |
| `test/host_test.cpp` | Prueba en el computador: GPS simulado → archivo de sesión |

## Pines (V1.9)

| Señal | GPIO | Pin del módulo |
|---|---|---|
| GNSS TX → RX del ESP32 | IO18 | 11 |
| GNSS RX ← TX del ESP32 | IO17 | 10 |
| GNSS TIMEPULSE | IO21 | 23 |
| IMU SPI (CS, MOSI, SCK, MISO) | IO10–IO13 | 18–21 |
| IMU INT1 (no se usa) | IO14 | 22 |
| LED WS2812B | IO38 | 31 |
| PWR_OFF (CLEAR del MAX16054) | IO7 | 7 |
| VBAT_SENSE (÷2) | IO1 | 39 |
| CHG_STAT (bajo = cargando) | IO4 | 4 |
| PGOOD (bajo = hay USB) | IO5 | 5 |

El orden exacto de las 4 líneas SPI de la IMU no está confirmado en el esquemático. El firmware prueba primero el orden estándar del ESP32-S3 (CS 10, MOSI 11, SCK 12, MISO 13) y, si el BMI323 no responde, las demás combinaciones de esos 4 pines. Al arrancar imprime cuál funcionó.

## Cómo cargarlo

**Opción A, sin instalar nada (recomendada para la primera prueba):**
1. Conecta el pod por USB-C a un computador con Chrome.
2. Abre https://espressif.github.io/esptool-js/ y pulsa **Connect**. Si no aparece el puerto, mantén apretado **SW1 (BOOT)**, conecta el USB y suelta.
3. En *Flash Address* deja `0x0`, elige `artygol_pod_v1.0_completo.bin` y pulsa **Program**.
4. Desconecta y vuelve a conectar el USB.

**Opción B, con Arduino IDE 2:**
1. Gestor de placas: instala **esp32 de Espressif** (versión 4.x).
2. Abre `artygol_pod/artygol_pod.ino`.
3. Herramientas: Placa **ESP32S3 Dev Module**, Flash Size **8MB**, USB CDC On Boot **Enabled**. La tabla de particiones se toma de `partitions.csv` automáticamente.
4. Subir.

Con `arduino-cli`:
```
arduino-cli compile -b esp32:esp32:esp32s3:FlashSize=8M,CDCOnBoot=cdc artygol_pod
arduino-cli upload  -b esp32:esp32:esp32s3:FlashSize=8M,CDCOnBoot=cdc -p /dev/cu.usbmodem* artygol_pod
```

## Primera prueba con la placa

1. Abre el monitor serie (115200). Al arrancar dice si respondieron la flash, la IMU y el GPS. Luego imprime una línea por segundo:
   `GPS 10 Hz fix=3 sats=14 hAcc=1.8m vel=0.4km/h | bat 4012mV 78% | GRABANDO 350 reg | BLE -`
2. **Bajo techo (sin GPS):** escribe `demo` en el monitor serie. Graba una sesión sintética de 5 minutos. Luego, en la app, **Sesiones → Conectar pod por Bluetooth**, elige `ARTY-XXXX` y descarga. Así se prueba todo el camino Bluetooth → app sin esperar satélites.
3. **En la cancha:** desconecta el USB, enciende el pod y espera el LED verde breve (grabando). Camina o trota unos minutos, y descarga desde la app. Al conectarse la app, la sesión se cierra.

Otros comandos del monitor serie: `ls` (lista las sesiones) y `borrar` (borra todas).

## LED

| Color | Significa |
|---|---|
| Amarillo parpadeando | Buscando satélites |
| Celeste parpadeando | Con señal GPS, aún sin grabar |
| Destello verde cada 2 s | Grabando |
| Azul fijo / parpadeando | App conectada / enviando datos |
| Naranja fijo | Cargando (USB) |
| Verde fijo | Carga completa (USB) |
| Destello rojo cada 0,5 s | Batería baja |
| Rojo parpadeo rápido | El GPS no responde |

## Prueba en el computador

```
cd test && g++ -std=c++17 -I../artygol_pod host_test.cpp -o host_test && ./host_test sesion.bin
```
Genera 6 minutos de mensajes UBX a 10 Hz (con un mensaje dañado, pérdida de señal y cambio de semana GPS), los pasa por el mismo código del firmware y escribe `sesion.bin`. Ese archivo se puede abrir en la app (**Sesiones → Cargar archivos**).

## Pendiente de verificar con la placa

- Orden de los pines SPI de la IMU (el firmware lo detecta solo, pero conviene anotarlo).
- Que el MAX-M10S entregue 10 Hz reales con las constelaciones de fábrica (el monitor serie muestra los Hz).
- Velocidad de descarga por Bluetooth en el celular (el protocolo espera 30–80 KB/s).
- Consumo y autonomía con la batería real.
