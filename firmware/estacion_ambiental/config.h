// =============================================================================
//  config.h  -  Configuración central de la Estación Ambiental (ESP32)
//  Proyecto Sistemas Empotrados - Adrián Oliva Pizarro / Asier Muñoz
// =============================================================================
#pragma once
#include <Arduino.h>

// ----------------------------- Identificación --------------------------------
#define DEVICE_ID          "estacion-01"
#define FW_VERSION         "1.0.0"

// ----------------------------- Pines (ESP32 DevKit V1) -----------------------
#define PIN_DHT            15   // DHT22 (temperatura / humedad)  - 1-Wire propietario
#define PIN_LDR            34   // Módulo fotorresistencia (AO)    - ADC1_CH6
#define PIN_NOISE          35   // Nivel de ruido (sensor sonido / pot. en sim) - ADC1_CH7
#define PIN_BUTTON          4   // Pulsador ACK alarma (INPUT_PULLUP, interrupción FALLING)
#define PIN_RELAY_FAN      26   // Relé -> ventilador
#define PIN_LED_OK         25   // LED verde  - heartbeat / estado normal
#define PIN_LED_LIGHT      33   // LED amarillo (PWM) - iluminación adaptativa
#define PIN_LED_ALARM      32   // LED rojo   - alarma
#define PIN_BUZZER         27   // Zumbador piezo
#define PIN_I2C_SDA        21   // LCD 16x2 I2C
#define PIN_I2C_SCL        22
#define LCD_I2C_ADDR     0x27

// ----------------------------- Periodos (ms) ---------------------------------
#define PERIOD_DHT_MS          2000   // DHT22: máx. 0,5 Hz según datasheet
#define PERIOD_ANALOG_MS        100   // LDR + ruido: 10 Hz
#define PERIOD_LOGIC_MS         100   // Evaluación FSM
#define PERIOD_LCD_MS           500   // Refresco pantalla
#define PERIOD_TELEMETRY_MS   10000   // Publicación periódica MQTT
#define PERIOD_STATS_MS       30000   // Log de estadísticas por serie
#define HEARTBEAT_MS            500   // Parpadeo LED verde
#define ALARM_BLINK_MS          200   // Parpadeo LED rojo en alarma
#define BUTTON_DEBOUNCE_MS       50

// ----------------------------- Umbrales por defecto --------------------------
#define DEF_TEMP_FAN_ON     28.0f   // ºC  -> enciende ventilación
#define TEMP_HYST            2.0f   // ºC  histéresis (apaga a 26 ºC)
#define DEF_HUM_FAN_ON      70.0f   // %HR -> enciende ventilación
#define HUM_HYST             5.0f   // %HR histéresis (apaga a 65 %)
#define DEF_TEMP_ALARM      35.0f   // ºC  -> alarma
#define DEF_NOISE_ALARM     85.0f   // dB  -> alarma si se mantiene
#define NOISE_ALARM_HOLD_MS  2000   // ruido sostenido para disparar alarma
#define NOISE_HYST           5.0f   // dB
#define LUX_DARK            100.0f  // lux por debajo -> iluminación al 100 %
#define LUX_BRIGHT          800.0f  // lux por encima -> iluminación apagada

// ----------------------------- Filtros ---------------------------------------
#define EMA_ALPHA_TH         0.3f   // Filtro exponencial temp/hum
#define EMA_ALPHA_LUX        0.2f
#define NOISE_WINDOW           10   // Media móvil ruido (10 x 100 ms = 1 s)
#define DHT_MAX_FAILS           3   // Lecturas fallidas seguidas -> FALLO_SENSOR

// ----------------------------- Rangos válidos (descarta outliers) ------------
#define TEMP_MIN_VALID     -40.0f
#define TEMP_MAX_VALID      80.0f
#define HUM_MIN_VALID        0.0f
#define HUM_MAX_VALID      100.0f

// ----------------------------- Red / MQTT ------------------------------------
#define WIFI_SSID          "Wokwi-GUEST"   // red del simulador (cambiar en hardware real)
#define WIFI_PASS          ""
#define MQTT_HOST          "broker.hivemq.com"
#define MQTT_PORT          1883
#define MQTT_BASE_TOPIC    "nebrija/se/" DEVICE_ID
#define RECONNECT_MIN_MS    2000            // back-off exponencial 2 s .. 30 s
#define RECONNECT_MAX_MS   30000

// ----------------------------- Energía ---------------------------------------
#define CPU_FREQ_MHZ          80    // Reducimos de 240 a 80 MHz (suficiente, menos consumo)
