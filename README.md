# ARTyGOL · GPS Football Tracker (app)

App web instalable (PWA) para analizar sesiones de los pods GPS ARTyGOL: distancia, velocidad, sprints, aceleraciones, mapa de calor, ranking del equipo, partido en vivo, formación real vs. planificada y mensajes del DT.

- Abre `index.html` desde GitHub Pages en Chrome (Android o computador) y usa "Instalar app".
- La descarga por Bluetooth necesita Chrome en Android o en computador (Safari en iPhone no tiene Bluetooth web).
- Funciona con datos de ejemplo; también importa archivos `.bin` del pod y GPX, TCX o CSV de otros GPS.
- Un partido se puede enviar a Soporte ARTyGOL como archivo cifrado (Partido › Ver más datos). Solo lo abre quien tiene la clave privada de soporte, que no está en este repositorio.
- Modalidades: Fútbol 11, Fútbol 7 y Fútbol 5 / Baby fútbol (cancha de 26 × 16 m por defecto; las medidas se pueden cambiar al cargar el archivo).
- Informe en PDF: en el Dashboard, "Exportar informe PDF" arma un PDF con lo mismo que muestra la app (marcador, tabla, mapa de calor, recorrido, sprints, métricas, gráfico de araña, velocidad y mensaje del DT). Se hace en el mismo celular, sin internet, y se comparte por WhatsApp o se descarga.

## Versión simple y app completa
La app abre en la versión simple: Inicio, Partido, Cancha, Progreso y Perfil. En Inicio está siempre "Graba tu partido" con el GPS del celular (iPhone y Android); solo graba con la pantalla encendida y la app abierta. Al traer, grabar o subir un partido se elige fútbol 5, 7 u 11 y el mapa de calor se dibuja en esa cancha, con repetición minuto a minuto. "Paso a paso" repite el recorrido de cerca con todas las lecturas del GPS, a velocidad real, 4 o 10 veces, para ver giros y zigzags. Donde faltó señal, el recorrido se une con una línea punteada (estimada) y se informa cuántos cortes hubo. Marcar las dos esquinas del arco propio (una vez por cancha) ubica la cancha real; sin eso, el recorrido se centra. Si no fue un partido, se elige "Recorrido libre": sin cancha ni rival. Un recorrido que no cabe en la cancha elegida (más del 25 % queda a más de 6 m de ella) se muestra completo, a escala y con el norte arriba. La app completa sigue en Perfil › Más opciones, y se vuelve desde Ajustes. Ambas usan los mismos partidos guardados. El recorrido del pod se corrige solo al abrirlo (combina posición y velocidad, y marca con línea punteada lo estimado); los datos originales se conservan y se pueden ver con "Ver lo que midió el pod". Se acerca con dos dedos, hasta 5 m de ancho, y tiene pantalla completa.

## Prueba de sprint
En Perfil o Progreso › Prueba de sprint. El cuerpo técnico anota los jugadores (nombre, edad, peso, altura, posición) y los segundos o km/h de cada ronda. Se mide lanzado: el jugador ya viene rápido cuando empieza el tramo medido. La referencia es el promedio de sus 2 mejores rondas y su sprint cuenta desde el 80 % de ella; categoría, distancias, rondas, descanso, porcentaje y cálculo se configuran. Los partidos de ese jugador se analizan con su propio límite; sin prueba, todo sigue como antes. Se guarda aparte (`artygol-sprint` en localStorage), solo en ese celular, y se puede sacar como planilla CSV. Otra categoría es una línea más en `SPC`.

## Estructura
- `index.html`: toda la app (sin dependencias ni compilación).
- `manifest.json`, `sw.js`, `icon.svg`: instalación y uso sin internet.
- `docs/PROTOCOLO_BLE.md`: formato de datos y protocolo Bluetooth pod ↔ app.
- `firmware_prueba/`: firmware de prueba para ESP32-S3 que imita un pod (sin compilar aún).
- `ejemplos/`: archivo GPX de prueba (1 Hz, como un celular).

## Personalizar
En la pestaña Ajustes: nombre, colores de camiseta, escudo, plantel, umbrales de velocidad y plan (Básico, Equipo, Pro DT).
