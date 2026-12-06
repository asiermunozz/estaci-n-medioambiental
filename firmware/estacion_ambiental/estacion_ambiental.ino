// =============================================================================
//  Estación Ambiental IoT con detección de eventos y actuación
//  Sistemas Empotrados - Universidad Nebrija - Curso 2026/27
//  Autores: Adrián Oliva Pizarro, Asier Muñoz
//
//  Ciclo: captación (DHT22, LDR, ruido, pulsador)
//         -> procesado local (filtros EMA / media móvil, validación, FSM con histéresis)
//         -> respuesta física (relé ventilador, LEDs, PWM, zumbador, LCD)
//         -> respuesta telemática (MQTT: telemetría, eventos, comandos remotos)
//
//  Arquitectura de tareas:
//    loop()  (núcleo 1): sensores + lógica + actuadores. Nunca bloquea (millis()).
//    comms   (núcleo 0): WiFi + MQTT. Puede bloquear sin afectar al control.
// =============================================================================
#include "config.h"
#include "logger.h"
#include "sensors.h"
#include "actuators.h"
#include "logic.h"
#include "comms.h"
#include <esp_task_wdt.h>

static uint32_t lastLogic = 0, lastLcd = 0, lastSnap = 0, lastStats = 0;
static char     serialBuf[48];
static uint8_t  serialLen = 0;

// ---------------------------------------------------------------------------
static void setupWatchdog() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t cfg = { .timeout_ms = 5000, .idle_core_mask = 0, .trigger_panic = true };
  esp_task_wdt_reconfigure(&cfg);
#else
  esp_task_wdt_init(5, true);
#endif
  esp_task_wdt_add(NULL);   // vigila la tarea loop(): si se cuelga 5 s -> reinicio
}

static const char* shortState(State s) {
  switch (s) {
    case State::NORMAL:       return "NORM";
    case State::VENTILANDO:   return "VENT";
    case State::ALARMA:       return "ALRM";
    case State::FALLO_SENSOR: return "FALL";
  }
  return "?";
}

static void printStats() {
  const SensorData& s = Sensors::data();
  LogicStats& ls = Logic::stats();
  CommsStats cs = Comms::stats();
  LOGI("STAT", "estado=%s T=%.2f H=%.1f lux=%.0f ruido=%.1fdB vent=%s(%s) luz=%u%%",
       stateName(Logic::state()), s.tempC, s.humPct, s.lux, s.noiseDb,
       Actuators::fanOn() ? "ON" : "OFF", fanModeName(Logic::fanMode()), Actuators::lightLevel());
  LOGI("STAT", "DHT ok=%lu fail=%lu outliers=%lu | transiciones=%lu alarmas=%lu acks=%lu",
       (unsigned long)s.dhtReadsOk, (unsigned long)s.dhtReadsFail, (unsigned long)s.outliers,
       (unsigned long)ls.transitions, (unsigned long)ls.alarms, (unsigned long)ls.acks);
  LOGI("STAT", "lat ult=%lu us max=%lu us ack=%lu us | loop max=%lu us | heap=%lu",
       (unsigned long)ls.lastLatencyUs, (unsigned long)ls.maxLatencyUs, (unsigned long)ls.lastAckLatUs,
       (unsigned long)ls.loopMaxUs, (unsigned long)ESP.getFreeHeap());
  LOGI("STAT", "WiFi=%s MQTT=%s RSSI=%ld pub=%lu fail=%lu cmds=%lu rtt=%lu ms reconWiFi=%lu reconMQTT=%lu",
       cs.wifiUp ? "UP" : "DOWN", cs.mqttUp ? "UP" : "DOWN", (long)cs.rssi,
       (unsigned long)cs.published, (unsigned long)cs.publishFailed, (unsigned long)cs.cmdsReceived,
       (unsigned long)cs.lastRttMs, (unsigned long)cs.wifiReconnects, (unsigned long)cs.mqttReconnects);
}

// Comandos comunes a MQTT y puerto serie. Los TEST_* son ganchos de pruebas.
static void handleAnyCommand(const char* c) {
  if      (!strcasecmp(c, "stats"))      printStats();
  else if (!strcasecmp(c, "help"))
    LOGI("CMD", "stats | FAN_ON | FAN_OFF | FAN_AUTO | ACK | TFAN=x | TALARM=x | HFAN=x | NOISE=x | TEST_DHT=0/1 | TEST_NET_DROP");
  else if (!strcasecmp(c, "TEST_DHT=1")) Sensors::injectDhtFault(true);
  else if (!strcasecmp(c, "TEST_DHT=0")) Sensors::injectDhtFault(false);
  else if (!strcasecmp(c, "TEST_NET_DROP")) Comms::requestNetDrop();
  else Logic::handleCommand(c);
}

// Lectura de comandos por puerto serie sin bloquear (carácter a carácter)
static void pollSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      serialBuf[serialLen] = 0;
      if (serialLen > 0) handleAnyCommand(serialBuf);
      serialLen = 0;
    } else if (serialLen < sizeof(serialBuf) - 1) {
      serialBuf[serialLen++] = c;
    }
  }
}

static void refreshLcd() {
  const SensorData& s = Sensors::data();
  char l1[17], l2[17];
  if (s.dhtOk) snprintf(l1, sizeof(l1), "%4.1fC %3.0f%% %s", s.tempC, s.humPct, shortState(Logic::state()));
  else         snprintf(l1, sizeof(l1), "T --  H --  %s", shortState(Logic::state()));
  snprintf(l2, sizeof(l2), "%3.0fdB %4.0flx V%c", s.noiseDb, s.lux > 9999 ? 9999 : s.lux,
           Actuators::fanOn() ? '1' : '0');
  Actuators::lcdShow(l1, l2);
}

static void pushSnapshot() {
  const SensorData& s = Sensors::data();
  LogicStats& ls = Logic::stats();
  Telemetry t;
  strncpy(t.state, stateName(Logic::state()), sizeof(t.state));
  strncpy(t.fanMode, fanModeName(Logic::fanMode()), sizeof(t.fanMode));
  t.tempC = s.tempC; t.humPct = s.humPct; t.lux = s.lux;
  t.noiseDb = s.noiseDb; t.noisePeak = s.noisePeak;
  t.fan = Actuators::fanOn(); t.buzzer = Actuators::buzzerOn();
  t.acked = Logic::alarmAcked(); t.dhtOk = s.dhtOk; t.light = Actuators::lightLevel();
  t.dhtFail = s.dhtReadsFail; t.outliers = s.outliers;
  t.loopMaxUs = ls.loopMaxUs; t.latMaxUs = ls.maxLatencyUs; t.alarms = ls.alarms;
  Comms::updateSnapshot(t);
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.setTxBufferSize(1024);   // los logs no bloquean loop() mientras el UART envía
  Serial.begin(115200);
  setCpuFrequencyMhz(CPU_FREQ_MHZ);
  delay(100);   // único delay: solo en arranque, para estabilizar el puerto serie
  LOGI("MAIN", "=== Estacion Ambiental %s v%s | CPU %lu MHz | core %d ===",
       DEVICE_ID, FW_VERSION, (unsigned long)getCpuFrequencyMhz(), xPortGetCoreID());

  Actuators::begin();   // primero: salidas en estado seguro
  Sensors::begin();
  Logic::begin();
  Comms::begin();
  setupWatchdog();
  Actuators::lcdShow("Estacion Amb.", "v" FW_VERSION " iniciando");
  LOGI("MAIN", "Arranque completado. Escribe 'help' para ver comandos.");
}

void loop() {
  uint32_t t0  = micros();
  uint32_t now = millis();

  Sensors::update(now);

  uint32_t isrUs;
  if (Sensors::takeButtonPress(isrUs)) Logic::onButton(isrUs);

  char cmd[48];
  while (Comms::takeCommand(cmd, sizeof(cmd))) handleAnyCommand(cmd);
  pollSerial();

  if (now - lastLogic >= PERIOD_LOGIC_MS) {
    lastLogic = now;
    Logic::update(now, Sensors::data());
  }

  Event e;
  while (Logic::takeEvent(e)) Comms::enqueueEvent(e);

  if (now - lastSnap >= 1000)               { lastSnap  = now; pushSnapshot(); }
  if (now - lastLcd  >= PERIOD_LCD_MS)      { lastLcd   = now; refreshLcd(); }
  if (now - lastStats >= PERIOD_STATS_MS)   { lastStats = now; printStats(); }

  esp_task_wdt_reset();

  uint32_t dt = micros() - t0;
  LogicStats& ls = Logic::stats();
  if (dt > ls.loopMaxUs && now > 5000) ls.loopMaxUs = dt;   // ignora el arranque
}
