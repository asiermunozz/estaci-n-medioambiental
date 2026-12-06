# Pruebas y validación

Todas las pruebas se han hecho en **Wokwi**, en el navegador del portátil del grupo, el 06/12/2026. Los estímulos se aplican con los controles de cada componente durante la simulación:

* **DHT22:** temperatura y humedad.
* **LDR:** lux.
* **Slider:** nivel de ruido.
* **Pulsador ACK.**
* **Comandos por el monitor serie**, incluidos los de inyección de fallos `TEST_DHT=1/0` y `TEST_NET_DROP`.

Los logs completos están en [`logs/`](logs/).

| ID | Caso | Esperado | Obtenido | Log |
|---|---|---|---|---|
| P01 | Arranque y conexión | Salidas en estado seguro, LCD, WiFi + MQTT, telemetría | OK. WiFi en 1,39 s, MQTT conectado, telemetría de 298 B, RTT 207 ms | ejecucion1 |
| P02 | Reposo (24 ºC, 45 %) | NORMAL, LCD correcto, latido | OK. LCD `24.0C  45% NORM` | ejecucion2/3 |
| P03 | Luz → PWM | 100 lx → 100 %, 500 lx → ~43 %, más de 800 lx → 0 % | **Fallo detectado y corregido**: 500 lx se leían como 905 lx. Tras el fix: 500 lx → 42 %, 1000 lx → 0 %, 50 lx → 100 % | ejecucion1/3 |
| P04 | T de 24 a 30 ºC | NORMAL → VENTILANDO, relé ON | OK. 547 µs | ejecucion2 |
| P05 | Histéresis 30 → 27 → 25 ºC | Se mantiene a 27 ºC; NORMAL por debajo de 26 ºC | OK. 14 s ventilando a 27 ºC; NORMAL a 25 ºC | ejecucion2 |
| P06 | Humedad 75 % | VENTILANDO (humedad) | OK. 502 µs | ejecucion2 |
| P07 | T = 40 ºC | ALARMA: LED parpadeando, zumbador, ventilador | OK. 1568 µs | ejecucion2 |
| P08 | Pulsador ACK | Zumbador OFF, LED sigue | OK. ISR → zumbador OFF en 961 µs | ejecucion3 |
| P09 | 90 dB durante 1 s | Sin alarma | OK | ejecucion3 |
| P10 | 90 dB sostenidos | ALARMA a los ~2 s; vuelve al bajar | OK. Alarma a los 2,9 s; NORMAL al bajar | ejecucion3 |
| P11 | Comandos | Se aplican; los inválidos se rechazan | OK. FAN_ON, FAN_AUTO, TFAN=23/28; `HOLA` y `TFAN=999` rechazados | ejecucion3 |
| P12 | Fallo del DHT22 | FALLO_SENSOR y recuperación | OK. FALLO_SENSOR a los 5,7 s; NORMAL al volver | ejecucion3 |
| P13 | Red caída o inaccesible | El control sigue funcionando; espera creciente | OK. Con la pasarela WiFi de Wokwi caída: reintentos 2 → 4 → 8 → 16 → 30 s y el control siguió funcionando | ejecucion2/3 |

## Fallos encontrados gracias a las pruebas

1. **Conversión a lux** (P03). La fórmula de ejemplo es para 5 V; a 3,3 V daba un +81 % de error. Corregido en la rama `fix/lux`.
2. **loop() bloqueado hasta 113 ms** mientras se reconectaba la WiFi. `WiFi.begin()` escribe en NVS y la escritura en flash congela la caché de los dos núcleos. Corregido con `WiFi.persistent(false)` (rama `fix/wifi-nvs`) y un buffer TX serie de 1 KB (rama `fix/serial-buffer`). La peor iteración bajó de 113,5 ms a **7,1 ms**.
3. **Rebote al soltar el pulsador** (P08). Genera un segundo flanco unos 100 ms después. No tiene efecto (el ACK es idempotente) y queda como mejora.
