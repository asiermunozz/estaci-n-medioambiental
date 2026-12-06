// =============================================================================
//  logic.cpp  -  Máquina de estados de la estación ambiental
//
//   NORMAL ──(T>=28 ó H>=70)──> VENTILANDO ──(T<26 y H<65)──> NORMAL
//     │                            │
//     └──(T>=35 ó ruido>=85dB 2s)──┴──> ALARMA ──(condición desaparece)──> NORMAL/VENTILANDO
//   cualquier estado ──(3 lecturas DHT fallidas)──> FALLO_SENSOR ──(lectura OK)──> NORMAL
// =============================================================================
#include "logic.h"
#include "actuators.h"
#include "config.h"
#include "logger.h"

namespace {
  State      st        = State::NORMAL;
  FanMode    fanMode_  = FanMode::AUTO;
  Thresholds th;
  LogicStats stats_;

  bool     ventNeeded    = false;  // con histéresis
  bool     tempAlarm     = false;
  bool     noiseAlarm    = false;
  uint32_t noiseOverSince = 0;     // ms desde que el ruido supera el umbral
  bool     acked         = false;

  uint32_t lastBlink = 0, lastHeartbeat = 0;
  bool     blinkOn = false, hbOn = false;

  // Cola circular de eventos (productor: lógica, consumidor: comms)
  const uint8_t EVQ = 8;
  Event    evq[EVQ];
  uint8_t  evHead = 0, evTail = 0;

  void pushEvent(const char* type, const char* detail, uint32_t latUs) {
    Event& e = evq[evHead];
    strncpy(e.type, type, sizeof(e.type) - 1);     e.type[sizeof(e.type) - 1] = 0;
    strncpy(e.detail, detail, sizeof(e.detail) - 1); e.detail[sizeof(e.detail) - 1] = 0;
    e.latencyUs = latUs;
    e.tsMs = millis();
    evHead = (evHead + 1) % EVQ;
    if (evHead == evTail) evTail = (evTail + 1) % EVQ;  // cola llena: descarta el más antiguo
  }

  uint8_t luxToLight(float lux) {
    if (isnan(lux)) return 0;
    if (lux <= LUX_DARK)   return 100;
    if (lux >= LUX_BRIGHT) return 0;
    return (uint8_t)(100.0f * (LUX_BRIGHT - lux) / (LUX_BRIGHT - LUX_DARK));
  }

  void applyOutputs(uint32_t nowMs) {
    // --- Ventilador según modo y estado ---
    bool fan;
    switch (fanMode_) {
      case FanMode::MANUAL_ON:  fan = true;  break;
      case FanMode::MANUAL_OFF: fan = false; break;
      default:
        fan = (st == State::VENTILANDO) || (st == State::ALARMA && (tempAlarm || ventNeeded));
    }
    Actuators::setFan(fan);

    // --- LED rojo + zumbador ---
    if (st == State::ALARMA) {
      if (nowMs - lastBlink >= ALARM_BLINK_MS) { lastBlink = nowMs; blinkOn = !blinkOn; }
      Actuators::setAlarmLed(blinkOn);
      Actuators::setBuzzer(!acked);
    } else if (st == State::FALLO_SENSOR) {
      Actuators::setAlarmLed(true);          // fijo: avería
      Actuators::setBuzzer(false);
    } else {
      Actuators::setAlarmLed(false);
      Actuators::setBuzzer(false);
    }

    // --- LED verde: heartbeat (sistema vivo) salvo en fallo ---
    if (nowMs - lastHeartbeat >= HEARTBEAT_MS) { lastHeartbeat = nowMs; hbOn = !hbOn; }
    Actuators::setOkLed(st == State::FALLO_SENSOR ? false : hbOn);
  }

  void changeState(State ns, const char* reason, uint32_t detectUs) {
    if (ns == st) return;
    State old = st;
    st = ns;
    if (ns == State::ALARMA) { acked = false; stats_.alarms++; }
    stats_.transitions++;
    applyOutputs(millis());                    // actuamos en el mismo ciclo
    uint32_t lat = micros() - detectUs;
    stats_.lastLatencyUs = lat;
    if (lat > stats_.maxLatencyUs) stats_.maxLatencyUs = lat;
    char buf[64];
    snprintf(buf, sizeof(buf), "%s->%s (%s)", stateName(old), stateName(ns), reason);
    LOGI("FSM", "%s | latencia deteccion->accion %lu us", buf, (unsigned long)lat);
    pushEvent("estado", buf, lat);
  }
}

const char* stateName(State s) {
  switch (s) {
    case State::NORMAL:       return "NORMAL";
    case State::VENTILANDO:   return "VENTILANDO";
    case State::ALARMA:       return "ALARMA";
    case State::FALLO_SENSOR: return "FALLO_SENSOR";
  }
  return "?";
}
const char* fanModeName(FanMode m) {
  switch (m) {
    case FanMode::AUTO:       return "AUTO";
    case FanMode::MANUAL_ON:  return "ON";
    case FanMode::MANUAL_OFF: return "OFF";
  }
  return "?";
}

namespace Logic {

void begin() {
  th.tempFanOn  = DEF_TEMP_FAN_ON;
  th.humFanOn   = DEF_HUM_FAN_ON;
  th.tempAlarm  = DEF_TEMP_ALARM;
  th.noiseAlarm = DEF_NOISE_ALARM;
  LOGI("FSM", "Logica iniciada. Umbrales: vent T>=%.1f H>=%.1f | alarma T>=%.1f ruido>=%.1f dB",
       th.tempFanOn, th.humFanOn, th.tempAlarm, th.noiseAlarm);
}

void update(uint32_t nowMs, const SensorData& s) {
  uint32_t detectUs = micros();

  // 1) Reglas con histéresis (temperatura/humedad solo si el DHT22 es fiable;
  //    el ruido se sigue vigilando aunque falle el DHT22)
  if (!s.dhtOk) { ventNeeded = false; tempAlarm = false; }
  if (s.dhtOk) {
    if (!ventNeeded && (s.tempC >= th.tempFanOn || s.humPct >= th.humFanOn)) ventNeeded = true;
    else if (ventNeeded && s.tempC < th.tempFanOn - TEMP_HYST && s.humPct < th.humFanOn - HUM_HYST) ventNeeded = false;

    if (!tempAlarm && s.tempC >= th.tempAlarm) tempAlarm = true;
    else if (tempAlarm && s.tempC < th.tempAlarm - 1.0f) tempAlarm = false;
  }

  if (!isnan(s.noiseDb)) {
    if (s.noiseDb >= th.noiseAlarm) {
      if (noiseOverSince == 0) noiseOverSince = nowMs ? nowMs : 1;
      if (!noiseAlarm && nowMs - noiseOverSince >= NOISE_ALARM_HOLD_MS) noiseAlarm = true;
    } else {
      noiseOverSince = 0;
      if (noiseAlarm && s.noiseDb < th.noiseAlarm - NOISE_HYST) noiseAlarm = false;
    }
  }

  // 2) Estado objetivo (prioridad: ALARMA > FALLO_SENSOR > VENTILANDO > NORMAL)
  State target;
  const char* reason;
  if (tempAlarm || noiseAlarm) {
    target = State::ALARMA;
    reason = tempAlarm && noiseAlarm ? "temp+ruido" : (tempAlarm ? "temperatura" : "ruido");
  } else if (!s.dhtOk && (s.dhtReadsOk + s.dhtReadsFail > 0)) {
    target = State::FALLO_SENSOR;
    reason = "DHT22 sin respuesta";
  } else if (ventNeeded) {
    target = State::VENTILANDO;
    reason = s.tempC >= th.tempFanOn ? "temperatura" : "humedad";
  } else {
    target = State::NORMAL;
    reason = "condiciones OK";
  }
  changeState(target, reason, detectUs);

  // 3) Salidas continuas (parpadeos, iluminación adaptativa)
  Actuators::setLightLevel(luxToLight(s.lux));
  applyOutputs(nowMs);
}

void onButton(uint32_t isrUs) {
  if (st == State::ALARMA && !acked) {
    acked = true;
    Actuators::setBuzzer(false);
    uint32_t lat = micros() - isrUs;
    stats_.acks++;
    stats_.lastAckLatUs = lat;
    LOGI("FSM", "Alarma reconocida por pulsador | latencia ISR->zumbador OFF %lu us", (unsigned long)lat);
    pushEvent("ack", "alarma silenciada (pulsador)", lat);
  } else {
    LOGI("FSM", "Pulsador sin efecto (estado %s)", stateName(st));
  }
}

bool handleCommand(const char* cmdIn) {
  char cmd[48];
  strncpy(cmd, cmdIn, sizeof(cmd) - 1); cmd[sizeof(cmd) - 1] = 0;
  for (char* p = cmd; *p; p++) *p = toupper(*p);
  // quita espacios / saltos finales
  for (int i = strlen(cmd) - 1; i >= 0 && isspace((unsigned char)cmd[i]); i--) cmd[i] = 0;

  bool ok = true;
  float v;
  if      (!strcmp(cmd, "FAN_ON"))   fanMode_ = FanMode::MANUAL_ON;
  else if (!strcmp(cmd, "FAN_OFF"))  fanMode_ = FanMode::MANUAL_OFF;
  else if (!strcmp(cmd, "FAN_AUTO")) fanMode_ = FanMode::AUTO;
  else if (!strcmp(cmd, "ACK"))      { onButton(micros()); return true; }
  else if (sscanf(cmd, "TFAN=%f", &v) == 1   && v > 0 && v < 60)   th.tempFanOn  = v;
  else if (sscanf(cmd, "TALARM=%f", &v) == 1 && v > 0 && v < 80)   th.tempAlarm  = v;
  else if (sscanf(cmd, "HFAN=%f", &v) == 1   && v > 0 && v < 100)  th.humFanOn   = v;
  else if (sscanf(cmd, "NOISE=%f", &v) == 1  && v > 30 && v < 110) th.noiseAlarm = v;
  else ok = false;

  if (ok) {
    LOGI("CMD", "Comando aplicado: %s (ventilador=%s)", cmd, fanModeName(fanMode_));
    pushEvent("cmd", cmd, 0);
  } else {
    LOGW("CMD", "Comando no reconocido o fuera de rango: '%s'", cmdIn);
  }
  return ok;
}

State       state()      { return st; }
FanMode     fanMode()    { return fanMode_; }
bool        alarmAcked() { return acked; }
Thresholds& thresholds() { return th; }
LogicStats& stats()      { return stats_; }

bool takeEvent(Event& e) {
  if (evHead == evTail) return false;
  e = evq[evTail];
  evTail = (evTail + 1) % EVQ;
  return true;
}

} // namespace Logic
