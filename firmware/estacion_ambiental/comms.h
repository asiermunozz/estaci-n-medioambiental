// =============================================================================
//  comms.h  -  Capa de comunicación: WiFi + MQTT en una tarea FreeRTOS propia
//
//  La conexión (WiFi.begin, connect() de MQTT) puede bloquear varios segundos,
//  así que vive en una tarea separada en el núcleo 0. El loop() de Arduino
//  (núcleo 1) nunca se bloquea por la red. Intercambio de datos:
//    loop  -> comms : snapshot de telemetría (mutex) + cola de eventos
//    comms -> loop  : cola de comandos recibidos por MQTT
// =============================================================================
#pragma once
#include <Arduino.h>
#include "logic.h"

struct Telemetry {
  char     state[16];
  char     fanMode[8];
  float    tempC, humPct, lux, noiseDb, noisePeak;
  bool     fan, buzzer, acked, dhtOk;
  uint8_t  light;
  uint32_t dhtFail, outliers, loopMaxUs, latMaxUs, alarms;
};

struct CommsStats {
  uint32_t wifiReconnects = 0;
  uint32_t mqttReconnects = 0;
  uint32_t published      = 0;
  uint32_t publishFailed  = 0;
  uint32_t eventsDropped  = 0;
  uint32_t cmdsReceived   = 0;
  uint32_t lastRttMs      = 0;    // ida y vuelta al broker
  bool     wifiUp         = false;
  bool     mqttUp         = false;
  int32_t  rssi           = 0;
};

namespace Comms {
  void begin();                            // crea colas, mutex y tarea
  void updateSnapshot(const Telemetry& t); // llamado desde loop()
  void enqueueEvent(const Event& e);       // no bloqueante
  bool takeCommand(char* buf, size_t len); // no bloqueante
  CommsStats stats();
  void requestNetDrop();                   // pruebas: fuerza la caída de WiFi
}
