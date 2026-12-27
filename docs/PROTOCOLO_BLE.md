# Protocolo de descarga ARTyGOL v1 (pod ↔ app)

Este documento lo comparten el firmware del pod y la app. Si algo cambia, se sube la versión (byte 4 del encabezado).

## 1. Cómo se graba una sesión en el pod

- El pod graba mientras está encendido en modo partido. Cada sesión es un archivo en la memoria flash (LittleFS), por ejemplo `/s/0003.bin`.
- Frecuencia: la dice el byte 5 del encabezado. Hasta el firmware 1.0.4, 10 registros por segundo; desde el 1.0.5, 5 por segundo, para que el MAX-M10S pueda usar más constelaciones a la vez.
- Tamaño: 16 bytes de encabezado + 20 bytes por registro. Un partido de 90 minutos ocupa unos 1,08 MB, así que caben varias sesiones en los 8 MB de flash (descontando el firmware).

### Encabezado (16 bytes, little-endian)

| Byte | Tipo | Contenido |
|---|---|---|
| 0–3 | ascii | `ARTY` |
| 4 | u8 | versión del formato: 1, o 2 desde el firmware 1.0.5. La app lee las dos |
| 5 | u8 | frecuencia en Hz: 10 (versión 1) o 5 (versión 2) |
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
| 14–15 | u16 | pico de aceleración dinámica de la IMU entre un registro y el siguiente, en mg (BMI323, sin gravedad) |
| 16 | u8 | satélites usados |
| 17 | u8 | HDOP × 10 |
| 18–19 | u16 | flags: bit 0 = fix válido. Versión 1: el resto, reservado (0). Versión 2: bits 1–6 = error horizontal estimado por el GPS (hAcc) en pasos de 0,5 m, 63 = 31,5 m o más; bits 7–15 = rumbo en pasos de 360/512 grados, 0 = norte, en sentido horario, útil solo en movimiento |

La app descarta los registros sin fix válido.

### Corrección automática en la app

El pod guarda lo que midió, sin corregir. La app corrige el recorrido al mostrarlo (`fixRaw` en `index.html`): combina la posición con la velocidad, da menos peso a las lecturas con mala señal (HDOP, o hAcc y rumbo en la versión 2) y marca como estimado lo que no calza. Los datos originales son los que se guardan y se envían a otro celular. La distancia y la velocidad salen siempre de la velocidad medida, no del trazo corregido. La precisión que se publique debe medirse contra una referencia, no contra el trazo corregido.

## 2. Bluetooth (GATT)

- Nombre anunciado: `ARTY-XXXX` (XXXX = id del pod en hex).
- Servicio: `a7c0f000-6d1e-4c2b-9b4a-2f1e7a0c5d01`

| Característica | UUID | Propiedad | Uso |
|---|---|---|---|
| INFO | `a7c0f001-…` | read | JSON: `{"id":"A1B2","fw":"1.0","bat":87,"usb":0,"rec":0,"s":[{"id":3,"t":1764400000,"n":1080016,"d":5400,"k":1}]}` (bat = batería en %, según el voltaje, aproximada; usb = 1 si está enchufado, desde el firmware 1.0.4; s = sesiones: id, inicio, bytes, segundos; `k` = 1 si la app ya la guardó). Hasta 8 sesiones, primero las pendientes de descargar |
| CTRL | `a7c0f002-…` | write | comandos de texto (abajo) |
| DATA | `a7c0f003-…` | notify | paquetes de datos |

(El sufijo de los tres UUID es igual al del servicio: `-6d1e-4c2b-9b4a-2f1e7a0c5d01`.)

### Comandos (CTRL)

- `GET <sid> <offset>`: envía el archivo de la sesión `sid` desde el byte `offset`. Un GET nuevo reemplaza al anterior.
- `STOP`: detiene el envío.
- `OK <sid> <crc32> <unix>`: la app ya guardó la sesión en el celular. `crc32` (decimal) es el de los bytes que recibió y `unix`, la hora del celular. El pod lo compara con su archivo y solo si coincide la marca como descargada (firmware 1.0.3 o posterior; los anteriores lo ignoran).
- `SEGUIR`: la app solo miró la batería. Al conectarse la app, el pod cierra la sesión en curso; con este aviso puede grabar otra apenas se desconecte. Desde el firmware 1.0.4; los anteriores lo ignoran y hay que apagar y encender el pod para volver a grabar.
- `DEL <sid>`: borra la sesión, solo cuando la app confirmó que la tiene completa.
- `TIME <unix>`: la app informa la hora (solo como respaldo; la hora buena viene del GPS).

### Paquetes (DATA)

- Datos: `[u32 offset][bytes…]`. El largo útil es MTU − 3 − 4 (con MTU 247, 240 bytes).
- Fin: `[0xFFFFFFFF][u32 total de bytes][u32 CRC32 del archivo completo]` (CRC32 estándar, polinomio 0xEDB88320, el mismo de zip).

### Cómo se recupera un corte

La app lleva la cuenta de cuántos bytes tiene. Si llega un paquete con un offset mayor (se perdió uno) o pasan 3 segundos sin datos, pide `GET <sid> <bytes que tiene>` y sigue. Al final compara el CRC32 y, si no coincide, avisa. Así una descarga cortada nunca deja datos dañados.

### Apagado al terminar (firmware 1.0.5)

Sin USB, el pod se apaga solo 5 segundos después de un `OK` válido, o 1 minuto después si le quedan sesiones pendientes. Un `GET` o una conexión nueva cancela el apagado. La app avisa «El pod se apaga solo» si `fw` es 1.0.5 o posterior y `usb` no es 1.

### Cuándo borra el pod (firmware 1.0.3)

- Una sesión **pendiente** (sin `OK` válido) no se borra sola.
- De las **descargadas** se conservan las 4 últimas, hasta 30 días desde la descarga o hasta que falte espacio. Se borra primero la más antigua. Los 30 días se revisan al empezar a grabar, con la hora del GPS.
- Si lo pendiente no deja espacio para un partido completo, el LED avisa en violeta. Se graba lo que quepa y la sesión se cierra bien al llenarse.

## 3. Velocidad esperada

Con MTU 247 y PHY 2M, Android logra en la práctica entre 30 y 80 KB/s, o sea de 15 a 40 segundos por pod para un partido completo. Con 15 pods, unos 5 a 10 minutos en total, uno tras otro.

## 4. Limitaciones conocidas

- Chrome en Android pide elegir cada pod en una lista la primera vez. Descargar los 15 sin tocar nada requiere la app nativa (versión Android/iPhone empaquetada), que puede conectarse en segundo plano.
- Safari en iPhone no tiene Bluetooth web: para iPhone se usará la app nativa con el mismo código.
- `firmware_prueba/artygol_ble_test.ino` implementa este protocolo con datos sintéticos para probar la app el día que lleguen las placas. No ha sido compilado todavía.
