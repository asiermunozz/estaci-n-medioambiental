# Guía de demo, vídeo y defensa

## Vídeo de 1–2 min (se graba la pantalla de Wokwi con el monitor serie visible)

| Tiempo | Qué se ve | Qué se dice |
|---|---|---|
| 0:00–0:10 | Circuito completo en Wokwi | «Estación ambiental con ESP32: mide temperatura, humedad, luz y ruido; ventila, ilumina, avisa y lo publica por MQTT». |
| 0:10–0:25 | Pulsar ▶. Arranque en el monitor serie y en el LCD | Salidas en estado seguro, LCD detectado, WiFi y MQTT en la otra tarea. |
| 0:25–0:45 | DHT22 a 30 ºC: el LCD pasa a `VENT` y se enciende el LED azul (ventilador) | Máquina de estados con histéresis: enciende a 28 ºC y apaga por debajo de 26 ºC. Latencia de ~0,5 ms en el log. |
| 0:45–1:00 | LDR a 50 lx y luego a 1000 lx: el LED amarillo sube y baja | Iluminación adaptativa con PWM. |
| 1:00–1:20 | Slider de ruido al máximo: tras ~2 s, ALARMA con LED rojo y zumbador. Pulsar ACK | La alarma exige ruido sostenido (filtro temporal); el pulsador va por interrupción y la ISR es mínima. |
| 1:20–1:40 | Escribir `TEST_DHT=1` en el monitor: FALLO_SENSOR. Luego `FAN_ON` | Robustez: inyección de fallos y comandos remotos (los mismos que llegan por MQTT). |
| 1:40–1:55 | `stats` en el monitor | Métricas: latencias, peor iteración de loop(), reconexiones. |

## Reparto de la defensa individual (sugerido)

* **Adrián:** arquitectura, máquina de estados, tareas y sincronización (FreeRTOS, colas, mutex), MQTT y pruebas.
* **Asier:** hardware y pines, drivers (DHT22, ADC1, PWM/LEDC, I2C), alimentación y seguridad eléctrica, consumo.

Los dos deben saber explicar el ciclo completo y los fallos que encontraron las pruebas.

## Preguntas probables y respuesta corta

* **¿Por qué no hay `delay()`?** Todo está temporizado con `millis()`. El único `delay(100)` está en `setup()`.
* **¿Qué hace la ISR?** Solo guarda `micros()` y un flag, dentro de `portENTER_CRITICAL_ISR`. La lógica va en `loop()`. Así la ISR dura microsegundos y está en IRAM.
* **¿Interrupción o polling?** Interrupción en el pulsador: ~1 ms de respuesta frente a hasta 100 ms con polling a 10 Hz. Los sensores van por polling porque cambian despacio y el DHT22 no admite más de 0,5 Hz.
* **¿Cómo evitáis condiciones de carrera?** La lógica solo se ejecuta en la tarea de `loop()`. La tarea de comunicaciones se comunica con ella por colas FreeRTOS y una copia protegida con mutex.
* **¿Por qué no deep sleep?** El sistema tiene que vigilar el ruido de forma continua, mantener PWM y relé y recibir comandos, y va alimentado por USB. Sí se baja la CPU a 80 MHz y se usa modem-sleep.
* **¿Por qué el ADC1?** El ADC2 no funciona con el WiFi activo.
* **¿Para qué sirve la histéresis?** Para que el relé no conmute sin parar cerca del umbral (prueba P05).
* **¿Qué pasa si se cae la red?** El control local sigue funcionando; reconexión con espera creciente de 2 a 30 s; el *Last Will* publica `offline`.
* **¿Qué pasa si falla el DHT22?** 3 lecturas fallidas → FALLO_SENSOR: ventilador apagado (estado seguro) y LED rojo fijo. El ruido se sigue vigilando.
* **¿Qué fallos encontrasteis?** La conversión a lux (+81 % de error) y los bloqueos de loop() por escrituras en NVS al reconectar la WiFi (113 ms → 7 ms).
* **¿Qué cambia en hardware real?** Credenciales WiFi, sensor de ruido real calibrado, conversor de nivel en el I2C de 5 V y fuente propia para el ventilador.
