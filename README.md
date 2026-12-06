# Estación Ambiental IoT con detección de eventos y actuación

Proyecto de **Sistemas Empotrados** (Universidad Nebrija, curso 2026/27)
**Autores:** Adrián Oliva Pizarro · Asier Muñoz
**Versión defendida:** `v1.0` (etiqueta Git)

Estación basada en **ESP32** que mide temperatura, humedad, luz y nivel de ruido de una sala, procesa las medidas localmente (filtros, validación, máquina de estados con histéresis) y responde:

* **En el mundo físico:** activa un ventilador con un relé, regula una luz con PWM según la luz ambiente, avisa con LED y zumbador y muestra el estado en una pantalla LCD.
* **Por red:** publica telemetría y eventos por **MQTT** y acepta comandos remotos (forzar el ventilador, cambiar umbrales, silenciar la alarma).

El sistema se ha desarrollado y validado en el simulador **Wokwi**, que el enunciado permite. El código es el mismo que se cargaría desde Arduino IDE en una placa real.

![Diagrama de bloques](docs/img/diagrama_bloques.png)

---

## 1. Estructura del repositorio

```
estacion-ambiental/
├── firmware/estacion_ambiental/     ← sketch de Arduino IDE (abrir el .ino)
│   ├── estacion_ambiental.ino       bucle principal no bloqueante + watchdog
│   ├── config.h                     pines, periodos, umbrales, red
│   ├── logger.h                     logs con marca de tiempo, nivel y módulo
│   ├── sensors.h / .cpp             drivers de entrada: DHT22, LDR, ruido, pulsador (ISR)
│   ├── actuators.h / .cpp           drivers de salida: relé, LEDs, PWM, zumbador, LCD I2C
│   ├── logic.h / .cpp               lógica de negocio: FSM, histéresis, latencias
│   └── comms.h / .cpp               WiFi + MQTT en tarea FreeRTOS (núcleo 0)
├── sim/
│   ├── diagram.json                 circuito Wokwi (esquema eléctrico)
│   └── libraries.txt                librerías que instala Wokwi
├── tools/
│   └── mqtt_monitor.html            panel web para ver la telemetría y enviar comandos
├── docs/
│   ├── img/                         diagramas, esquemas y capturas
│   ├── pruebas.md                   casos de prueba y resultados
│   └── logs/                        logs serie de las pruebas
└── README.md
```

## 2. Hardware y conexiones

| Elemento | Rol | Interfaz / pin | Notas |
|---|---|---|---|
| ESP32 DevKit C v4 | Controlador | — | 2 núcleos, CPU a 80 MHz para gastar menos |
| DHT22 | Entrada: temperatura y humedad | GPIO15 (protocolo 1 hilo propio) | Se lee cada 2 s (límite del sensor) |
| Módulo LDR | Entrada: luz | GPIO34 (ADC1_CH6) | Conversión a lux con el modelo gamma |
| Sensor de ruido (slider en la simulación) | Entrada: nivel de sonido | GPIO35 (ADC1_CH7) | Escala 30–110 dB; en placa real, KY-038 o MAX4466 |
| Pulsador ACK | Entrada: silenciar alarma | GPIO4, `INPUT_PULLUP`, interrupción FALLING | ISR mínima con antirrebote de 50 ms |
| Módulo relé | Salida: ventilador | GPIO26 | En la simulación, un LED azul representa el ventilador |
| LED verde | Salida: latido del sistema | GPIO25 + 220 Ω | Parpadea cada 500 ms si el sistema funciona |
| LED amarillo | Salida: iluminación adaptativa | GPIO33 (PWM) + 220 Ω | 100 % con menos de 100 lx, 0 % con más de 800 lx |
| LED rojo | Salida: alarma o avería | GPIO32 + 220 Ω | Parpadea en alarma, fijo en avería |
| Zumbador | Salida: aviso sonoro | GPIO27 (tono de 2 kHz) | Se silencia con el pulsador o con el comando `ACK` |
| LCD 16x2 I2C | Salida: pantalla local | SDA GPIO21, SCL GPIO22, dirección 0x27 | Solo se redibuja si cambia el texto |
| WiFi + MQTT | Entrada y salida por red | `broker.hivemq.com:1883` | Telemetría, eventos, estado (LWT) y comandos |
| USB 5 V | Alimentación | Puerto USB del DevKit | Relé y LCD a 5 V; sensores a 3,3 V |

Los ADC usados son del **ADC1**, que sigue funcionando con el WiFi activo; el ADC2 no.

## 3. Funcionamiento

### Máquina de estados

![Máquina de estados](docs/img/maquina_estados.png)

| Estado | Condición | Ventilador | LED rojo | Zumbador |
|---|---|---|---|---|
| `NORMAL` | Todo en rango | Apagado | Apagado | Apagado |
| `VENTILANDO` | T ≥ 28 ºC o H ≥ 70 % (sale con T < 26 ºC y H < 65 %) | Encendido | Apagado | Apagado |
| `ALARMA` | T ≥ 35 ºC, o ruido ≥ 85 dB durante 2 s | Encendido si la alarma es por temperatura | Parpadea | Suena hasta pulsar ACK |
| `FALLO_SENSOR` | 3 lecturas seguidas del DHT22 fallan | Apagado (estado seguro) | Fijo | Apagado |

Prioridad entre estados: `ALARMA` > `FALLO_SENSOR` > `VENTILANDO` > `NORMAL`. El ruido se sigue vigilando aunque falle el DHT22.

### Procesado local
* **Validación:** se descartan las lecturas del DHT22 con error o fuera de rango (−40…80 ºC, 0…100 %) y se cuentan como `outliers`.
* **Filtrado:** media exponencial (EMA) con α = 0,3 para temperatura y humedad, y α = 0,2 para la luz. El ruido usa una media móvil de 1 s (10 muestras) y guarda también el pico.
* **Histéresis** en todos los umbrales, para que el relé no conmute sin parar alrededor del límite.
* **Temporización:** el ruido tiene que pasar del umbral 2 s seguidos para que salte la alarma, así un golpe puntual no la dispara.

### Arquitectura de tareas y sincronización
* `loop()` (núcleo 1): sensores, lógica, actuadores y LCD. **No usa `delay()`**: todo funciona con `millis()`. Un watchdog de 5 s reinicia la placa si el bucle se cuelga.
* Tarea `comms` (núcleo 0): WiFi y MQTT. `WiFi.begin()` y `connect()` pueden bloquear varios segundos, por eso viven fuera del bucle de control.
* Comunicación entre las dos tareas:
  * `loop` → `comms`: cola FreeRTOS de eventos y una copia de la telemetría protegida con mutex.
  * `comms` → `loop`: cola FreeRTOS de comandos.
  * Así la lógica solo se ejecuta desde una tarea y no hay condiciones de carrera.
* **ISR del pulsador:** solo apunta el instante (`micros()`) y activa un flag, dentro de una sección crítica (`portENTER_CRITICAL_ISR`). Toda la lógica se hace después en `loop()`.

### MQTT

| Tópico | Dirección | Contenido |
|---|---|---|
| `nebrija/se/estacion-01/telemetria` | publica cada 10 s | JSON con medidas, estado, actuadores y diagnóstico (RSSI, RTT, heap, latencias) |
| `nebrija/se/estacion-01/evento` | publica al momento | cambios de estado, ACK y comandos aplicados, con su latencia en µs |
| `nebrija/se/estacion-01/status` | retenido + LWT | `online` / `offline` |
| `nebrija/se/estacion-01/cmd` | se suscribe | `FAN_ON`, `FAN_OFF`, `FAN_AUTO`, `ACK`, `TFAN=x`, `TALARM=x`, `HFAN=x`, `NOISE=x` |
| `nebrija/se/estacion-01/ping` | publica y se suscribe | medida del tiempo de ida y vuelta (RTT) al broker |

Si se pierde la conexión, se reconecta con espera creciente (de 2 a 30 s) sin afectar al control local.

### Consumo
* CPU a **80 MHz** en lugar de 240 MHz.
* WiFi en **modem-sleep** (`WiFi.setSleep(true)`): la radio duerme entre balizas DTIM.
* **No se usa deep sleep ni light sleep**, y está justificado: el sistema tiene que vigilar el ruido de forma continua (10 Hz), mantener el PWM y el relé, y recibir comandos MQTT en cualquier momento. Con deep sleep se perdería el estado de las salidas y la conexión al broker. Va alimentado por USB, no por batería.

## 4. Cómo ejecutarlo

### Opción A: simulación en Wokwi (sin hardware)
1. Abre <https://wokwi.com/projects/new/esp32>.
2. Sustituye el contenido de `sketch.ino` por `firmware/estacion_ambiental/estacion_ambiental.ino`, y el de `diagram.json` por `sim/diagram.json`.
3. En el menú ▾ de las pestañas, elige **Upload file(s)…** y sube el resto de archivos de `firmware/estacion_ambiental/` y `sim/libraries.txt`.
4. Pulsa ▶. La placa se conecta a la red `Wokwi-GUEST` y al broker público.
5. Para interactuar durante la simulación:
   * Haz clic en el **DHT22** para cambiar la temperatura y la humedad.
   * Haz clic en el **LDR** para cambiar la luz.
   * Mueve el **slider** para cambiar el ruido.
   * Pulsa **ACK** para silenciar la alarma.
   * Escribe comandos en el monitor serie (`help`, `stats`, `FAN_ON`…).

### Opción B: placa real con Arduino IDE
1. Arduino IDE 2.x con el núcleo **esp32 by Espressif** (Gestor de placas).
2. Instala las librerías de la tabla siguiente desde el Gestor de librerías.
3. Abre `firmware/estacion_ambiental/estacion_ambiental.ino`. El IDE carga solo los demás archivos de la carpeta.
4. En `config.h`, cambia `WIFI_SSID` y `WIFI_PASS` por los de tu red.
5. Placa: *ESP32 Dev Module*. Sube el sketch y abre el monitor serie a 115200 baudios.

### Ver la telemetría
* Abre `tools/mqtt_monitor.html` en el navegador. Se conecta por WebSocket a `broker.hivemq.com:8884`, muestra la telemetría y los eventos en directo y tiene botones para enviar comandos.
* También puedes usar `mosquitto_sub -h broker.hivemq.com -t 'nebrija/se/estacion-01/#' -v`.

## 5. Librerías

| Librería | Versión | Origen | Uso |
|---|---|---|---|
| esp32 Arduino core (Espressif) | 3.x | <https://github.com/espressif/arduino-esp32> | WiFi, FreeRTOS, LEDC, ADC, watchdog |
| DHT sensor library for ESPx (beegee-tokyo) | 1.19 | <https://github.com/beegee-tokyo/DHTesp> | Lectura del DHT22 |
| PubSubClient (Nick O'Leary) | 2.8 | <https://github.com/knolleary/pubsubclient> | Cliente MQTT |
| LiquidCrystal I2C (Frank de Brabander) | 1.1.2 | <https://github.com/johnrickman/LiquidCrystal_I2C> | Pantalla LCD 16x2 |
| MQTT.js (solo para la herramienta web) | 5.x (CDN) | <https://github.com/mqttjs/MQTT.js> | Panel `tools/mqtt_monitor.html` |

## 6. Pruebas, métricas y resultados

Ver [`docs/pruebas.md`](docs/pruebas.md): 13 casos de prueba superados, logs reales de la simulación (`docs/logs/`) y los fallos que encontraron las pruebas. La guía de demo, vídeo y defensa está en [`docs/defensa.md`](docs/defensa.md).

| Métrica | Valor |
|---|---|
| Latencia de la máquina de estados (detección → relé) | 0,45–0,55 ms (1,6 ms al entrar en ALARMA) |
| Latencia ISR del pulsador → zumbador OFF | 0,96 ms |
| Peor iteración de `loop()` | 7,1 ms (antes del fix NVS: 113,5 ms) |
| RTT con el broker MQTT | 207 ms |

## 7. Gestión del proyecto (Git)
* Rama `main` estable y ramas `feature/*` para cada funcionalidad (por ejemplo, `feature/mqtt`), integradas con *merge*.
* Commits que describen cada cambio.
* Versión defendida etiquetada como **`v1.0`**.
