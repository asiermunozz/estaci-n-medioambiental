// =============================================================================
//  actuators.cpp  -  Implementación de la capa de actuadores
// =============================================================================
#include "actuators.h"
#include "config.h"
#include "logger.h"
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

namespace {
  LiquidCrystal_I2C lcd(LCD_I2C_ADDR, 16, 2);
  bool    lcdOk    = false;
  bool    fan      = false;
  bool    buzzer   = false;
  uint8_t light    = 0;
  char    lcdCache[2][17] = {"", ""};

  void writeLine(uint8_t row, const char* txt) {
    char buf[17];
    snprintf(buf, sizeof(buf), "%-16s", txt);   // rellena con espacios
    if (strcmp(buf, lcdCache[row]) == 0) return;
    strcpy(lcdCache[row], buf);
    lcd.setCursor(0, row);
    lcd.print(buf);
  }
}

namespace Actuators {

void begin() {
  pinMode(PIN_RELAY_FAN, OUTPUT);
  pinMode(PIN_LED_OK,    OUTPUT);
  pinMode(PIN_LED_ALARM, OUTPUT);
  pinMode(PIN_LED_LIGHT, OUTPUT);
  pinMode(PIN_BUZZER,    OUTPUT);
  digitalWrite(PIN_RELAY_FAN, LOW);       // estado seguro: todo apagado
  digitalWrite(PIN_LED_OK,    LOW);
  digitalWrite(PIN_LED_ALARM, LOW);
  analogWrite(PIN_LED_LIGHT, 0);
  noTone(PIN_BUZZER);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.beginTransmission(LCD_I2C_ADDR);    // comprobamos que el LCD responde
  lcdOk = (Wire.endTransmission() == 0);
  if (lcdOk) {
    lcd.init();
    lcd.backlight();
    LOGI("ACT", "LCD 16x2 detectado en 0x%02X", LCD_I2C_ADDR);
  } else {
    LOGW("ACT", "LCD no responde en 0x%02X -> se continua sin pantalla", LCD_I2C_ADDR);
  }
  LOGI("ACT", "Actuadores inicializados en estado seguro");
}

void setFan(bool on) {
  if (on == fan) return;
  fan = on;
  digitalWrite(PIN_RELAY_FAN, on ? HIGH : LOW);
  LOGI("ACT", "Ventilador %s", on ? "ON" : "OFF");
}
bool fanOn() { return fan; }

void setLightLevel(uint8_t pct) {
  if (pct > 100) pct = 100;
  if (pct == light) return;
  light = pct;
  analogWrite(PIN_LED_LIGHT, map(pct, 0, 100, 0, 255));
}
uint8_t lightLevel() { return light; }

void setOkLed(bool on)    { digitalWrite(PIN_LED_OK,    on ? HIGH : LOW); }
void setAlarmLed(bool on) { digitalWrite(PIN_LED_ALARM, on ? HIGH : LOW); }

void setBuzzer(bool on) {
  if (on == buzzer) return;
  buzzer = on;
  if (on) tone(PIN_BUZZER, 2000); else noTone(PIN_BUZZER);
}
bool buzzerOn() { return buzzer; }

void lcdShow(const char* l1, const char* l2) {
  if (!lcdOk) return;
  writeLine(0, l1);
  writeLine(1, l2);
}
bool lcdPresent() { return lcdOk; }

} // namespace Actuators
