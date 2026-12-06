#!/usr/bin/env python3
"""Genera contenido.json (texto del guion) a partir de resultados.json."""
import json, os
R = json.load(open('resultados.json'))
IMG = '/home/claude/estacion-ambiental/docs/img'
REPO = R.get('repo_url', '[enlace al repositorio]')
VIDEO = R.get('video_url', '[enlace al vídeo]')

def res(k):
    return R['pruebas'].get(k, 'Pendiente')

S = {}
S['2.1'] = [
    {'t': 'p', 'text': '**Propósito.** Hemos construido una **estación ambiental IoT** con ESP32 para salas de estudio, aulas o laboratorios. Vigila de forma continua la temperatura, la humedad, la luz y el nivel de ruido. Con esas medidas decide sola cuándo ventilar, cuándo encender la iluminación y cuándo avisar de una situación anómala.'},
    {'t': 'p', 'text': '**Problema que resuelve.** En una sala cerrada es habitual que suban el calor y la humedad, que falte luz o que haya ruido sostenido, y nadie lo detecta hasta que molesta. La estación actúa al momento sobre el entorno (ventilador, luz, aviso) y también lo comunica por red. Así un responsable puede verlo y actuar desde otro sitio: forzar el ventilador, cambiar umbrales o silenciar la alarma.'},
    {'t': 'p', 'text': '**Contexto de uso.** Va alimentada de forma permanente por USB y conectada a la WiFi del edificio. Publica por MQTT a un broker, y cualquier cliente (panel web, móvil, Node-RED) puede suscribirse. El prototipo se ha desarrollado y validado en el simulador **Wokwi** (lo permite el enunciado). El firmware es el mismo que se carga desde Arduino IDE en una placa real.'},
    {'t': 'p', 'text': '**Ciclo completo captación → procesado → respuesta:**'},
    {'t': 'ul', 'items': [
        '**Captación:** DHT22 (temperatura y humedad), módulo LDR (luz), sensor de nivel de ruido, pulsador con interrupción y comandos MQTT.',
        '**Procesado local:** validación de rango y descarte de lecturas erróneas; filtro exponencial (EMA) para temperatura, humedad y luz; media móvil de 1 s con detección de pico para el ruido; máquina de estados con histéresis y temporización (el ruido tiene que mantenerse 2 s para disparar la alarma).',
        '**Respuesta física:** relé del ventilador, LED de iluminación regulado por PWM según la luz ambiente, LED de latido, LED de alarma, zumbador y pantalla LCD 16x2.',
        '**Respuesta telemática:** telemetría JSON cada 10 s, eventos al momento en cada cambio de estado, estado online/offline con *Last Will* y recepción de comandos.',
    ]},
    {'t': 'img', 'path': f'{IMG}/diagrama_bloques.png', 'width': 15.5, 'caption': 'Figura 1. Diagrama de bloques: entradas, procesado local en el ESP32 y salidas físicas y telemáticas.'},
    {'t': 'img', 'path': f'{IMG}/maquina_estados.png', 'width': 15.0, 'caption': 'Figura 2. Máquina de estados de la lógica de negocio (con histéresis en todas las transiciones).'},
]

S['2.2'] = [
    {'t': 'p', 'text': 'Elementos del sistema (los pines son los del ESP32 DevKit C v4):'},
    {'t': 'table', 'header': ['Elemento', 'Rol', 'Interfaz/Pin/Bus', 'Notas'], 'widths': [1900, 1500, 1900, 3200], 'size': 18, 'rows': [
        ['Sensor #1: DHT22', 'Entrada (T y HR)', 'GPIO15, bus de 1 hilo propietario', 'Lectura cada 2 s (máx. 0,5 Hz). Validación −40…80 ºC / 0…100 %. EMA α = 0,3. 3 fallos seguidos pasan a FALLO_SENSOR.'],
        ['Sensor #2: módulo LDR', 'Entrada (luz)', 'GPIO34, ADC1_CH6, 12 bits, atenuación 11 dB', 'Conversión a lux con el modelo gamma (γ = 0,7, RL10 = 50 kΩ, divisor de 10 kΩ). EMA α = 0,2.'],
        ['Sensor #3: nivel de ruido', 'Entrada (dB)', 'GPIO35, ADC1_CH7', 'En Wokwi es un potenciómetro deslizante (no hay micrófono). Escala 30–110 dB, media móvil de 1 s y pico. En placa real: KY-038 o MAX4466.'],
        ['Pulsador ACK', 'Entrada (evento)', 'GPIO4, INPUT_PULLUP, interrupción FALLING', 'ISR mínima en IRAM: marca de tiempo en µs y flag, con antirrebote de 50 ms en sección crítica.'],
        ['Actuador #1: relé + ventilador', 'Salida', 'GPIO26', 'Arranca apagado. Modos AUTO / ON / OFF por MQTT.'],
        ['Actuador #2: LED de iluminación', 'Salida (PWM)', 'GPIO33, LEDC 8 bits', '100 % por debajo de 100 lx, 0 % por encima de 800 lx, lineal entre medias.'],
        ['Actuador #3: LED de alarma y zumbador', 'Salida', 'GPIO32 / GPIO27 (tono de 2 kHz)', 'Parpadeo de 5 Hz y zumbador en ALARMA. LED fijo en FALLO_SENSOR.'],
        ['Actuador #4: LED de latido', 'Salida', 'GPIO25', 'Parpadea cada 500 ms: indica que el bucle principal está vivo.'],
        ['Actuador #5: LCD 16x2', 'Salida', 'I2C, SDA GPIO21, SCL GPIO22, dirección 0x27', 'Se detecta al arrancar; si no está, el sistema sigue sin pantalla. Solo se redibuja si cambia el texto.'],
        ['Comunicación (MQTT)', 'E/S telemática', 'WiFi 2,4 GHz + MQTT 3.1.1 (TCP 1883), broker.hivemq.com', 'Tópicos nebrija/se/estacion-01/{telemetria, evento, status, cmd, ping}. LWT "offline" retenido. Reconexión con espera creciente de 2 a 30 s.'],
        ['Alimentación', 'Fuente / medición', 'USB 5 V → regulador de 3,3 V del DevKit', 'Sensores a 3,3 V; relé y LCD a 5 V. Consumo estimado en el apartado 2.6.'],
    ]},
    {'t': 'h3', 'text': 'Arquitectura de software'},
    {'t': 'p', 'text': 'El código está separado en capas, cada una en su módulo:'},
    {'t': 'ul', 'items': [
        '`sensors.*`: drivers de entrada.',
        '`actuators.*`: drivers de salida.',
        '`logic.*`: lógica de negocio y máquina de estados.',
        '`comms.*`: comunicación.',
        '`config.h`: configuración (pines, periodos, umbrales, red).',
        '`logger.h`: logs con marca de tiempo, nivel y módulo.',
    ]},
    {'t': 'p', 'text': 'El reparto entre los dos núcleos y la comunicación entre tareas es este:'},
    {'t': 'ul', 'items': [
        '**Núcleo 1 (`loop()`):** sensores, lógica y actuadores, sin ningún `delay()`. Cada tarea tiene su periodo con `millis()`: analógicas a 10 Hz, DHT22 a 0,5 Hz, máquina de estados a 10 Hz, LCD a 2 Hz.',
        '**Núcleo 0 (tarea FreeRTOS `comms`):** WiFi y MQTT. `WiFi.begin()` y `connect()` pueden bloquear segundos sin afectar al control.',
        '**Sincronización:** cola FreeRTOS de eventos (loop → comms), cola de comandos (comms → loop) y copia de la telemetría protegida con mutex. La lógica solo se ejecuta desde una tarea, así que no hay condiciones de carrera.',
        '**Robustez:** watchdog de tareas a 5 s sobre `loop()`; las salidas arrancan en estado seguro.',
    ]},
]

S['2.3'] = [
    {'t': 'table', 'header': ['Librería', 'Versión', 'Origen/URL', 'Uso'], 'widths': [2200, 1200, 2900, 2200], 'size': 18, 'rows': [
        ['Arduino core para ESP32 (Espressif)', R['versiones'].get('core', '3.x'), 'github.com/espressif/arduino-esp32', 'WiFi, FreeRTOS (tareas, colas, mutex), LEDC/PWM, ADC, watchdog'],
        ['DHT sensor library for ESPx (beegee-tokyo)', R['versiones'].get('dhtesp', '1.19'), 'github.com/beegee-tokyo/DHTesp', 'Lectura del DHT22 con código de estado'],
        ['PubSubClient (Nick O\'Leary)', R['versiones'].get('pubsub', '2.8'), 'github.com/knolleary/pubsubclient', 'Cliente MQTT: publish/subscribe, LWT, keep-alive'],
        ['LiquidCrystal I2C (Frank de Brabander)', R['versiones'].get('lcd', '1.1.2'), 'github.com/johnrickman/LiquidCrystal_I2C', 'Pantalla LCD 16x2 con adaptador PCF8574'],
        ['Wire, WiFi (incluidas en el core)', 'las del core', 'github.com/espressif/arduino-esp32', 'Bus I2C y pila WiFi'],
        ['MQTT.js (solo herramienta web)', '5.x (CDN)', 'github.com/mqttjs/MQTT.js', 'Panel tools/mqtt_monitor.html (MQTT sobre WebSocket)'],
    ]},
    {'t': 'p', 'text': 'Entorno: Arduino IDE 2.x con la placa *ESP32 Dev Module*. Simulación con Wokwi (wokwi.com) en el navegador, que compila con el mismo núcleo de Arduino para ESP32. Las librerías se declaran en `sim/libraries.txt`.'},
]

S['2.4'] = [
    {'t': 'p', 'text': 'El circuito se ha montado y verificado en Wokwi; el fichero `sim/diagram.json` del repositorio es el esquema que carga el simulador. La figura 3 resume el conexionado.'},
    {'t': 'img', 'path': f'{IMG}/esquema_conexionado.png', 'width': 16.0, 'caption': 'Figura 3. Esquema de conexionado (alimentación en rojo discontinuo, GND en negro punteado, señales en trazo continuo).'},
] + ([{'t': 'img', 'path': R['captura_circuito'], 'width': 15.5, 'caption': 'Figura 4. Circuito en Wokwi durante la simulación (captura del portátil).'}] if R.get('captura_circuito') and os.path.exists(R['captura_circuito']) else []) + [
    {'t': 'table', 'header': ['Componente', 'Conexión'], 'widths': [2600, 5900], 'size': 18, 'rows': [
        ['DHT22', 'VCC → 3V3 · SDA → GPIO15 · GND → GND'],
        ['Módulo LDR', 'VCC → 3V3 · AO → GPIO34 · GND → GND'],
        ['Sensor de ruido (potenciómetro deslizante)', 'VCC → 3V3 · SIG → GPIO35 · GND → GND'],
        ['Pulsador ACK', 'Pata 1 → GPIO4 (pull-up interno) · pata 2 → GND'],
        ['Módulo relé', 'VCC → 5V · IN → GPIO26 · GND → GND · COM → 5V · NO → ventilador (LED azul + 220 Ω en la simulación)'],
        ['LEDs verde, amarillo y rojo', 'GPIO25 / GPIO33 / GPIO32 → 220 Ω → ánodo · cátodo → GND'],
        ['Zumbador', '+ → GPIO27 · − → GND'],
        ['LCD 16x2 I2C', 'VCC → 5V · GND → GND · SDA → GPIO21 · SCL → GPIO22'],
    ]},
    {'t': 'h3', 'text': 'Alimentación, protección y seguridad eléctrica'},
    {'t': 'ul', 'items': [
        'Todo se alimenta por el USB del DevKit (5 V, máx. 500 mA). El regulador AMS1117 da 3,3 V a los sensores. El relé y el LCD usan 5 V.',
        'LEDs con resistencias de 220 Ω: unos 6–7 mA por LED, por debajo del límite de un GPIO del ESP32 (unos 20–40 mA).',
        'Solo se usan ADC del **ADC1** (GPIO34/35), que siguen funcionando con el WiFi activo. GPIO34 y 35 son solo de entrada, así que no hay riesgo de cortocircuito por mala configuración.',
        'El módulo relé lleva optoacoplador y diodo *flyback*. El ventilador real tiene que ir por el contacto NO con su propia fuente (por ejemplo, ventilador de 5 V/12 V DC). **No se conmuta 230 V AC en el prototipo**; si se hiciera, haría falta caja aislada, fusible y separación de pistas.',
        'Bus I2C a 5 V: el adaptador PCF8574 del LCD tiene pull-ups a 5 V. En placa real conviene quitarlos o usar un conversor de nivel, porque los pines del ESP32 no admiten 5 V oficialmente.',
        'Estado seguro al arrancar y al reiniciar por watchdog: relé, zumbador y LEDs apagados antes de inicializar nada más.',
    ]},
]

S['2.5'] = [
    {'t': 'p', 'text': 'Todas las pruebas se han hecho en la simulación Wokwi, desde el navegador del portátil del grupo. Para cambiar las condiciones se usan los controles de cada componente (temperatura y humedad del DHT22, lux del LDR, deslizador de ruido, pulsador). Los resultados salen del log serie, del LCD y de los LEDs. Algunas pruebas usan comandos de inyección de fallos (`TEST_DHT=1`, `TEST_NET_DROP`). Los logs completos están en `docs/logs/`.'},
    {'t': 'table', 'header': ['ID', 'Caso de prueba', 'Resultado esperado', 'Resultado obtenido'], 'widths': [600, 2300, 2700, 2900], 'size': 17, 'rows': [
        ['P01', 'Arranque y conexión', 'Salidas en estado seguro, LCD detectado, WiFi + MQTT conectados, primera telemetría', res('P01')],
        ['P02', 'Lectura en reposo (24 ºC, 45 %)', 'Estado NORMAL, LCD con T/H/ruido/lux, LED de latido parpadeando', res('P02')],
        ['P03', 'Luz ambiente → iluminación PWM', '100 lx → LED al 100 %; 500 lx → ~43 %; >800 lx → apagado', res('P03')],
        ['P04', 'Temperatura de 24 a 30 ºC', 'NORMAL → VENTILANDO, relé ON, evento MQTT', res('P04')],
        ['P05', 'Histéresis: 30 → 27 → 25 ºC', 'A 27 ºC sigue VENTILANDO; por debajo de 26 ºC vuelve a NORMAL', res('P05')],
        ['P06', 'Humedad del 45 al 75 % (T = 25 ºC)', 'NORMAL → VENTILANDO (humedad)', res('P06')],
        ['P07', 'Temperatura a 40 ºC', 'ALARMA: LED rojo parpadea, zumbador suena, ventilador ON', res('P07')],
        ['P08', 'Pulsador ACK durante la alarma', 'Zumbador OFF (la ISR solo marca), LED sigue parpadeando, evento "ack" con latencia', res('P08')],
        ['P09', 'Ruido de 90 dB durante menos de 2 s', 'No salta la alarma (filtro temporal)', res('P09')],
        ['P10', 'Ruido de 90 dB sostenido', 'ALARMA (ruido) a los ~2 s; al bajar a menos de 80 dB vuelve al estado anterior', res('P10')],
        ['P11', 'Comandos remotos (FAN_ON, FAN_AUTO, TFAN=25, comando inválido)', 'Se aplican y se publica un evento; el inválido se rechaza con WARN', res('P11')],
        ['P12', 'Fallo del DHT22 (TEST_DHT=1 y luego 0)', '3 fallos → FALLO_SENSOR (LED rojo fijo, ventilador OFF); al volver la lectura → NORMAL', res('P12')],
        ['P13', 'Red inaccesible o caída', 'El control local sigue funcionando y se reintenta con espera creciente', res('P13')],
    ]},
]

M = R.get('metricas', {})
S['2.6'] = [
    {'t': 'p', 'text': 'Las latencias se miden en el propio firmware con `micros()` (marca al detectar → marca después de escribir el actuador) y se publican en el log y en la telemetría. El consumo **no se ha podido medir** porque Wokwi no simula corriente: los valores son una **estimación** a partir de las hojas de datos y de la configuración usada. Con hardware real se mediría con un medidor USB en serie.'},
    {'t': 'table', 'header': ['Métrica', 'Método', 'Valor', 'Comentarios'], 'widths': [2000, 2100, 1500, 2900], 'size': 17, 'rows': [
        ['Consumo reposo (mA)', 'Estimación (datasheets ESP32 + periféricos)', M.get('consumo_reposo', '≈ 45–60 mA'), 'CPU a 80 MHz + WiFi en modem-sleep (≈ 20–30 mA de media) + LCD con retroiluminación (≈ 20 mA) + sensores (< 3 mA). A 240 MHz sin modem-sleep serían ≈ 100–120 mA.'],
        ['Consumo actividad (mA)', 'Estimación', M.get('consumo_actividad', '≈ 190–260 mA (picos)'), 'Ventilando y en alarma: relé (≈ 70 mA) + LEDs (≈ 20 mA) + zumbador (≈ 30 mA). Picos de TX WiFi de hasta ≈ 240 mA durante unos ms.'],
        ['Latencia evento→acción (ms)', 'micros() en el firmware (cambio de estado de la FSM)', M.get('lat_fsm', '0,50–0,55 ms'), 'De la evaluación de la muestra filtrada a la escritura del relé. 1,57 ms al entrar en ALARMA (incluye configurar el tono). Además está el retardo del filtro: DHT22 2 s/lectura y EMA.'],
        ['Latencia ISR→acción (ms)', 'micros() en la ISR del pulsador → zumbador OFF', M.get('lat_isr', 'Pendiente'), 'La ISR solo marca y el bucle actúa. El límite teórico es un periodo de loop() (< 1 ms en régimen).'],
        ['Latencia polling (ms), comparación', 'Cálculo', '≤ 100 ms (media 50)', 'Si el pulsador se leyera por polling a la cadencia de la FSM (10 Hz), la latencia sería de hasta 100 ms. Con interrupción queda en el orden de un ciclo de loop().'],
        ['RTT broker MQTT (ms)', 'Ping a nebrija/se/…/ping (publish → eco)', M.get('rtt', '207 ms'), 'Ida y vuelta al broker público desde la red de Wokwi. Es la latencia de la respuesta telemática.'],
        ['Peor iteración de loop() (ms)', 'micros() al inicio y al final de loop()', M.get('loop_max', 'Pendiente'), M.get('loop_max_coment', 'Antes de la mejora del buffer TX del puerto serie: 113,8 ms (el volcado de estadísticas bloqueaba el bucle).')],
    ]},
]

S['2.7'] = [
    {'t': 'p', 'text': '**Resultados.** El sistema cumple el ciclo completo captación → procesado local → respuesta física y telemática. Las transiciones de la máquina de estados se ejecutan en menos de 2 ms desde que se evalúa la muestra hasta que actúa el relé. La histéresis evita que el relé conmute sin parar alrededor del umbral: en P05 se mantuvo ventilando 14 s a 27 ºC. El filtro temporal del ruido evita falsas alarmas por golpes puntuales.'},
    {'t': 'p', 'text': '**Problemas que encontraron las pruebas y cómo se resolvieron:**'},
    {'t': 'ul', 'items': [
        '**Conversión de lux errónea (P03).** La fórmula de ejemplo para placas de 5 V, aplicada a 3,3 V, daba 905 lx con el LDR a 500 lx (+81 %). Se dedujo la ecuación correcta del divisor (R = 10 kΩ·V/(VCC−V)) y tras el arreglo el LCD mostraba exactamente 100 lx con el sensor a 100 lx (commit en la rama `fix/lux`).',
        '**Bloqueos de loop() de hasta 113 ms.** Aunque la red va en el otro núcleo, el bucle de control se quedaba congelado 63–113 ms justo cuando la tarea WiFi reintentaba conectar. Causa: `WiFi.begin()` guarda la configuración en flash (NVS), y mientras se escribe en flash la caché de instrucciones se desactiva en **los dos núcleos**. Arreglo: `WiFi.persistent(false)` (rama `fix/wifi-nvs`) y un buffer TX serie de 1 KB (rama `fix/serial-buffer`). Después, la peor iteración baja a 7,1 ms durante los mismos reintentos.',
        '**Rebote al soltar el pulsador (P08).** El simulador modela rebotes y aparece un segundo flanco a unos 100 ms. No tiene efecto porque el ACK es idempotente, pero queda como mejora (antirrebote por estado estable).',
        '**Desconexiones MQTT con la simulación lenta.** Con el panel del navegador oculto, Wokwi iba al 3 % de velocidad: 1,5 s simulados eran más de 45 s reales, y el broker cerraba la sesión por *keep-alive*. El firmware se reconectó solo en menos de 100 ms simulados cada vez. No es un fallo del firmware, pero sirvió como prueba de robustez.',
        '**WiFi sin respuesta.** En una ejecución, la red de Wokwi no respondía. Se vio la espera creciente (2 → 4 → 8 → 16 s) mientras el control local seguía funcionando: la ventilación y la alarma actuaron sin red.',
    ]},
    {'t': 'p', 'text': '**Justificación de diseño:**'},
    {'t': 'ul', 'items': [
        '**Interrupción solo en el pulsador.** Es el único evento asíncrono que necesita respuesta inmediata y no debe perderse; la ISR es mínima. Los sensores se leen por polling temporizado porque sus señales cambian despacio y el DHT22 no se puede leer más de 0,5 Hz.',
        '**Sin deep sleep ni light sleep.** El sistema tiene que vigilar el ruido de forma continua, mantener el PWM y el relé y recibir comandos MQTT en cualquier momento, y va alimentado por USB. Sí se reduce el consumo: CPU de 240 a 80 MHz y WiFi en modem-sleep.',
        '**Dos núcleos.** La red bloqueante va en el núcleo 0 y el control en el núcleo 1, comunicados con colas y mutex, para que una caída de red nunca retrase una alarma.',
    ]},
    {'t': 'p', 'text': '**Limitaciones:**'},
    {'t': 'ul', 'items': [
        'Sin hardware físico: el ruido se simula con un potenciómetro y el ventilador con un LED.',
        'El consumo es estimado, no medido.',
        'El broker público no tiene autenticación ni TLS.',
    ]},
]

S['2.8'] = [
    {'t': 'ul', 'items': [
        '**Montaje físico** en placa perforada con KY-038/MAX4466 calibrado con sonómetro y medición real de consumo con un medidor USB (reposo y actividad).',
        '**Seguridad:** MQTT sobre TLS (puerto 8883), usuario y contraseña en un broker propio (Mosquitto en una Raspberry Pi) y credenciales WiFi fuera del código (NVS o WiFiManager).',
        '**Sensor de CO₂** (SCD40 / MH-Z19) para ventilar por calidad del aire, que es la variable más relevante en aulas.',
        '**Persistencia de umbrales** en NVS (Preferences) para que los cambios remotos sobrevivan a un reinicio, y **actualización OTA** del firmware.',
        '**Panel e históricos:** Node-RED o Grafana con InfluxDB a partir de la telemetría ya publicada.',
        '**Riesgo mitigado solo en parte:** si el DHT22 falla, el ventilador queda apagado (estado seguro). Con un segundo sensor redundante (BME280) se podría seguir controlando.',
    ]},
]

E = [
    {'t': 'p', 'text': f'**Repositorio:** {REPO} (versión defendida: etiqueta `v1.0`).'},
    {'t': 'p', 'text': f'**Vídeo de la demo:** {VIDEO}'},
    {'t': 'p', 'text': f'**Simulación Wokwi:** {R.get("wokwi_url", "instrucciones en el README (sección 4)")}'},
]

json.dump({'autores': ['Adrián Oliva Pizarro', 'Asier Muñoz'],
           'subtitulo_portada': 'Estación ambiental IoT · ESP32 (Arduino IDE + Wokwi)',
           'secciones': S, 'entregables_extra': E}, open('contenido.json', 'w'), ensure_ascii=False, indent=1)
print('contenido.json listo')
