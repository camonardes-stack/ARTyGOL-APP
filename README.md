# ARTyGOL · GPS Football Tracker (app)

App web instalable (PWA) para analizar sesiones de los pods GPS ARTyGOL: distancia, velocidad, sprints, aceleraciones, mapa de calor, ranking del equipo, partido en vivo, formación real vs. planificada y mensajes del DT.

- Abre `index.html` desde GitHub Pages en Chrome (Android o computador) y usa "Instalar app".
- La descarga por Bluetooth necesita Chrome en Android o en computador (Safari en iPhone no tiene Bluetooth web).
- Funciona con datos de ejemplo; también importa archivos `.bin` del pod y GPX, TCX o CSV de otros GPS.

## Estructura
- `index.html`: toda la app (sin dependencias ni compilación).
- `manifest.json`, `sw.js`, `icon.svg`: instalación y uso sin internet.
- `docs/PROTOCOLO_BLE.md`: formato de datos y protocolo Bluetooth pod ↔ app.
- `firmware/`: firmware del pod para la placa V1.9 (GPS 10 Hz + IMU → flash → Bluetooth). Ver `firmware/README.md`.
- `firmware_prueba/`: primera prueba con datos sintéticos (reemplazada por `firmware/`).
- `ejemplos/`: archivo GPX de prueba (1 Hz, como un celular).

## Personalizar
En la pestaña Ajustes: nombre, colores de camiseta, escudo, plantel, umbrales de velocidad y plan (Básico, Equipo, Pro DT).
