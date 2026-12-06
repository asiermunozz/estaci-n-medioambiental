// =============================================================================
//  actuators.h  -  Capa de drivers de salida: relé, LEDs, zumbador y LCD
// =============================================================================
#pragma once
#include <Arduino.h>

namespace Actuators {
  void begin();

  void setFan(bool on);              // Relé del ventilador
  bool fanOn();

  void setLightLevel(uint8_t pct);   // LED amarillo PWM 0..100 %
  uint8_t lightLevel();

  void setOkLed(bool on);
  void setAlarmLed(bool on);
  void setBuzzer(bool on);           // Tono 2 kHz no bloqueante
  bool buzzerOn();

  // Pantalla 16x2: solo reescribe si el contenido cambia (evita parpadeo
  // y tráfico I2C innecesario)
  void lcdShow(const char* line1, const char* line2);
  bool lcdPresent();
}
