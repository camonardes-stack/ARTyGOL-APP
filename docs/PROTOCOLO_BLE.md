# Protocolo de descarga ARTyGOL v1 (pod ↔ app)

Este documento lo comparten el firmware del pod y la app. Si algo cambia, se sube la versión (byte 4 del encabezado).

## 1. Cómo se graba una sesión en el pod

- El pod graba mientras está encendido en modo partido. Cada sesión es un archivo en la memoria flash (LittleFS), por ejemplo `/s/0003.bin`.
- Frecuencia: 10 registros por segundo (GNSS MAX-M10S a 10 Hz).
- Tamaño: 16 bytes de encabezado + 20 bytes por registro. Un partido de 90 minutos ocupa unos 1,08 MB, así que caben varias sesiones en los 8 MB de flash (descontando el firmware).

### Encabezado (16 bytes, little-endian)

| Byte | Tipo | Contenido |
|---|---|---|
| 0–3 | ascii | `ARTY` |
| 4 | u8 | versión del formato = 1 |
| 5 | u8 | frecuencia en Hz = 10 |
| 6–7 | u16 | tamaño de registro = 20 |
| 8–11 | u32 | inicio de la sesión (Unix, segundos, hora del GPS) |
| 12–15 | u32 | id del pod (últimos bytes de la MAC) |

### Registro (20 bytes, little-endian)

| Byte | Tipo | Contenido |
|---|---|---|
| 0–3 | u32 | ms desde el inicio de la sesión |
| 4–7 | i32 | latitud × 10⁷ |
| 8–11 | i32 | longitud × 10⁷ |
| 12–13 | u16 | velocidad del GNSS en cm/s (campo gSpeed de UBX-NAV-PVT) |
| 14–15 | u16 | pico de aceleración dinámica de la IMU en ese 0,1 s, en mg (BMI323, sin gravedad) |
| 16 | u8 | satélites usados |
| 17 | u8 | HDOP × 10 |
| 18–19 | u16 | flags: bit 0 = fix válido; el resto, reservado (0) |

La app descarta los registros sin fix válido.

## 2. Bluetooth (GATT)

- Nombre anunciado: `ARTY-XXXX` (XXXX = id del pod en hex).
- Servicio: `a7c0f000-6d1e-4c2b-9b4a-2f1e7a0c5d01`

| Característica | UUID | Propiedad | Uso |
|---|---|---|---|
| INFO | `a7c0f001-…` | read | JSON: `{"id":"A1B2","fw":"1.0","bat":87,"s":[{"id":3,"t":1764400000,"n":1080016,"d":5400}]}` (s = sesiones: id, inicio, bytes, segundos) |
| CTRL | `a7c0f002-…` | write | comandos de texto (abajo) |
| DATA | `a7c0f003-…` | notify | paquetes de datos |

(El sufijo de los tres UUID es igual al del servicio: `-6d1e-4c2b-9b4a-2f1e7a0c5d01`.)

### Comandos (CTRL)

- `GET <sid> <offset>`: envía el archivo de la sesión `sid` desde el byte `offset`. Un GET nuevo reemplaza al anterior.
- `STOP`: detiene el envío.
- `DEL <sid>`: borra la sesión, solo cuando la app confirmó que la tiene completa.
- `TIME <unix>`: la app informa la hora (solo como respaldo; la hora buena viene del GPS).

### Paquetes (DATA)

- Datos: `[u32 offset][bytes…]`. El largo útil es MTU − 3 − 4 (con MTU 247, 240 bytes).
- Fin: `[0xFFFFFFFF][u32 total de bytes][u32 CRC32 del archivo completo]` (CRC32 estándar, polinomio 0xEDB88320, el mismo de zip).

### Cómo se recupera un corte

La app lleva la cuenta de cuántos bytes tiene. Si llega un paquete con un offset mayor (se perdió uno) o pasan 3 segundos sin datos, pide `GET <sid> <bytes que tiene>` y sigue. Al final compara el CRC32 y, si no coincide, avisa. Así una descarga cortada nunca deja datos dañados.

## 3. Velocidad esperada

Con MTU 247 y PHY 2M, Android logra en la práctica entre 30 y 80 KB/s, o sea de 15 a 40 segundos por pod para un partido completo. Con 15 pods, unos 5 a 10 minutos en total, uno tras otro.

## 4. Limitaciones conocidas

- Chrome en Android pide elegir cada pod en una lista la primera vez. Descargar los 15 sin tocar nada requiere la app nativa (versión Android/iPhone empaquetada), que puede conectarse en segundo plano.
- Safari en iPhone no tiene Bluetooth web: para iPhone se usará la app nativa con el mismo código.
- `firmware_prueba/artygol_ble_test.ino` fue la primera prueba con datos sintéticos (API Bluetooth del core 3.x; no compila con el core 4). La reemplaza `firmware/artygol_pod`, que también tiene una sesión de demostración (comando `demo`).

## 5. Firmware real (`firmware/artygol_pod`)

Desde la versión 1.0 el firmware del pod implementa este protocolo con datos reales:

- **GNSS:** al encender configura el MAX-M10S a 115200 baudios y 10 Hz, solo con mensajes UBX `NAV-PVT` y `NAV-DOP` (sin NMEA). La velocidad del registro es `gSpeed` y el HDOP sale de `NAV-DOP`.
- **IMU:** BMI323 por SPI, acelerómetro a 200 Hz y ±16 g. Se le resta la gravedad con un filtro lento y se guarda el pico de cada 0,1 s.
- **Cuándo graba:** una sesión por encendido. Empieza sola cuando hay fix 3D con hora válida y precisión mejor que 10 m. Termina al apagar con el botón, al conectar el USB o cuando la app se conecta para descargar. Las sesiones de menos de 60 s se descartan.
- **INFO** agrega el campo `"rec"` (1 si está grabando). La sesión en curso no aparece en la lista hasta cerrarse.
- **Memoria llena:** al empezar una sesión, si quedan menos de 1,3 MB libres se borran las sesiones más antiguas.
- **Batería baja:** bajo 3,3 V durante 10 s (sin USB) cierra la sesión y se apaga con `PWR_OFF`.

