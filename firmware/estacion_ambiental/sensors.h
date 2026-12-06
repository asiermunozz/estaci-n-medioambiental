// =============================================================================
//  sensors.h  -  Capa de drivers de entrada: DHT22, LDR, ruido y pulsador
// =============================================================================
#pragma once
#include <Arduino.h>

struct SensorData {
  // Valores filtrados (los que usa la lógica)
  float tempC      = NAN;
  float humPct     = NAN;
  float lux        = NAN;
  float noiseDb    = NAN;   // media móvil 1 s
  float noisePeak  = NAN;   // pico en la ventana
  // Diagnóstico
  bool     dhtOk        = false;
  uint8_t  dhtFailsRow  = 0;
  uint32_t dhtReadsOk   = 0;
  uint32_t dhtReadsFail = 0;
  uint32_t outliers     = 0;
  uint32_t lastDhtMs    = 0;     // instante de la última lectura válida
  uint32_t lastSampleUs = 0;     // instante (micros) de la última muestra analógica
};

namespace Sensors {
  void begin();
  // Llamar en cada iteración de loop(): muestrea cuando toca (no bloqueante)
  // Devuelve true si hay muestras nuevas desde la última llamada.
  bool update(uint32_t nowMs);
  const SensorData& data();

  // Pulsador (interrupción). Devuelve true una sola vez por pulsación válida
  // y en isrUs el instante (micros) en que saltó la ISR.
  bool takeButtonPress(uint32_t& isrUs);

  // Inyección de fallos para pruebas (comando TEST_DHT=1/0): simula un DHT22
  // desconectado sin tocar el cableado.
  void injectDhtFault(bool on);
}
