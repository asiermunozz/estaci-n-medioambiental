// =============================================================================
//  logic.h  -  Lógica de negocio: máquina de estados, umbrales e histéresis
// =============================================================================
#pragma once
#include <Arduino.h>
#include "sensors.h"

enum class State : uint8_t { NORMAL = 0, VENTILANDO, ALARMA, FALLO_SENSOR };
enum class FanMode : uint8_t { AUTO = 0, MANUAL_ON, MANUAL_OFF };

const char* stateName(State s);
const char* fanModeName(FanMode m);

struct Event {
  char     type[16];     // "estado", "ack", "cmd", ...
  char     detail[64];
  uint32_t latencyUs;    // latencia detección -> actuación (0 si no aplica)
  uint32_t tsMs;
};

struct Thresholds {
  float tempFanOn  = 28.0f;
  float humFanOn   = 70.0f;
  float tempAlarm  = 35.0f;
  float noiseAlarm = 85.0f;
};

struct LogicStats {
  uint32_t transitions   = 0;
  uint32_t alarms        = 0;
  uint32_t acks          = 0;
  uint32_t lastLatencyUs = 0;
  uint32_t maxLatencyUs  = 0;
  uint32_t lastAckLatUs  = 0;
  uint32_t loopMaxUs     = 0;   // peor iteración de loop() observada
};

namespace Logic {
  void begin();
  // Evalúa la FSM y aplica actuadores. Llamar periódicamente (no bloqueante).
  void update(uint32_t nowMs, const SensorData& s);
  // Pulsación del botón (ACK de alarma) con instante de la ISR
  void onButton(uint32_t isrUs);
  // Comando de texto (MQTT o puerto serie). Devuelve false si no se reconoce.
  bool handleCommand(const char* cmd);

  State       state();
  FanMode     fanMode();
  bool        alarmAcked();
  Thresholds& thresholds();
  LogicStats& stats();

  bool takeEvent(Event& e);   // cola de eventos para telemetría
}
