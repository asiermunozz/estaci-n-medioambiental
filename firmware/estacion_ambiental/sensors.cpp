// =============================================================================
//  sensors.cpp  -  Implementación de la capa de sensores
// =============================================================================
#include "sensors.h"
#include "config.h"
#include "logger.h"
#include <DHTesp.h>

namespace {
  DHTesp     dht;
  SensorData d;

  uint32_t lastDhtPoll    = 0;
  uint32_t lastAnalogPoll = 0;
  bool     fresh          = false;
  bool     dhtFaultInjected = false;   // solo para pruebas

  // Media móvil del ruido (buffer circular)
  float    noiseBuf[NOISE_WINDOW];
  uint8_t  noiseIdx   = 0;
  uint8_t  noiseCount = 0;

  // ---- Pulsador: variables compartidas con la ISR ----
  volatile bool     btnPending  = false;
  volatile uint32_t btnIsrUs    = 0;
  volatile uint32_t btnLastUs   = 0;
  portMUX_TYPE      btnMux      = portMUX_INITIALIZER_UNLOCKED;

  // ISR mínima: solo antirrebote temporal y marca de tiempo
  void IRAM_ATTR onButtonIsr() {
    uint32_t now = micros();
    portENTER_CRITICAL_ISR(&btnMux);
    if (now - btnLastUs > (BUTTON_DEBOUNCE_MS * 1000UL)) {
      btnPending = true;
      btnIsrUs   = now;
    }
    btnLastUs = now;
    portEXIT_CRITICAL_ISR(&btnMux);
  }

  inline float ema(float prev, float x, float a) {
    return isnan(prev) ? x : (a * x + (1.0f - a) * prev);
  }

  // Conversión ADC -> lux para el módulo LDR (GL5528, gamma 0,7, RL10 = 50 kΩ).
  // Divisor: LDR a GND y 10 kΩ a VCC -> V = VCC·R/(R+10k)  =>  R = 10k·V/(VCC-V)
  // (Corregido tras la prueba P03: la fórmula de ejemplo para 5 V daba +80 % de error a 3,3 V)
  float adcToLux(int raw) {
    const float GAMMA = 0.7f, RL10 = 50.0f, VCC = 3.3f;
    float v = raw / 4095.0f * VCC;
    if (v >= VCC - 0.01f) v = VCC - 0.01f;          // evita división por 0
    if (v <= 0.001f)      v = 0.001f;
    float r = 10000.0f * v / (VCC - v);
    return powf(RL10 * 1e3f * powf(10.0f, GAMMA) / r, 1.0f / GAMMA);
  }

  // Conversión ADC -> dB(A) aproximados. Rango calibrado 30..110 dB.
  // En hardware real con un KY-038/MAX4466 se calibra con un sonómetro de móvil.
  float adcToDb(int raw) { return 30.0f + (raw / 4095.0f) * 80.0f; }

  void readDht(uint32_t nowMs) {
    TempAndHumidity th = dht.getTempAndHumidity();
    bool valid = (dht.getStatus() == DHTesp::ERROR_NONE) && !isnan(th.temperature) && !isnan(th.humidity);
    if (dhtFaultInjected) valid = false;

    if (valid && (th.temperature < TEMP_MIN_VALID || th.temperature > TEMP_MAX_VALID ||
                  th.humidity    < HUM_MIN_VALID  || th.humidity    > HUM_MAX_VALID)) {
      d.outliers++;
      LOGW("SENS", "DHT22 fuera de rango (T=%.1f H=%.1f) -> descartada", th.temperature, th.humidity);
      valid = false;
    }

    if (valid) {
      d.tempC       = ema(d.tempC,  th.temperature, EMA_ALPHA_TH);
      d.humPct      = ema(d.humPct, th.humidity,    EMA_ALPHA_TH);
      d.dhtOk       = true;
      d.dhtFailsRow = 0;
      d.dhtReadsOk++;
      d.lastDhtMs   = nowMs;
      LOGD("SENS", "DHT raw T=%.1f H=%.1f | filt T=%.2f H=%.2f", th.temperature, th.humidity, d.tempC, d.humPct);
    } else {
      d.dhtReadsFail++;
      if (d.dhtFailsRow < 255) d.dhtFailsRow++;
      LOGW("SENS", "Lectura DHT22 fallida (%s), seguidas=%u",
           dhtFaultInjected ? "fallo inyectado" : dht.getStatusString(), d.dhtFailsRow);
      if (d.dhtFailsRow >= DHT_MAX_FAILS) d.dhtOk = false;
    }
    fresh = true;
  }

  void readAnalog() {
    int rawLdr   = analogRead(PIN_LDR);
    int rawNoise = analogRead(PIN_NOISE);

    d.lux = ema(d.lux, adcToLux(rawLdr), EMA_ALPHA_LUX);

    noiseBuf[noiseIdx] = adcToDb(rawNoise);
    noiseIdx = (noiseIdx + 1) % NOISE_WINDOW;
    if (noiseCount < NOISE_WINDOW) noiseCount++;
    float sum = 0, peak = 0;
    for (uint8_t i = 0; i < noiseCount; i++) {
      sum += noiseBuf[i];
      if (noiseBuf[i] > peak) peak = noiseBuf[i];
    }
    d.noiseDb      = sum / noiseCount;
    d.noisePeak    = peak;
    d.lastSampleUs = micros();
    fresh = true;
  }
}

namespace Sensors {

void begin() {
  dht.setup(PIN_DHT, DHTesp::DHT22);
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);         // rango 0..3,3 V
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_BUTTON), onButtonIsr, FALLING);
  LOGI("SENS", "Sensores inicializados (DHT22 GPIO%d, LDR GPIO%d, ruido GPIO%d, boton GPIO%d)",
       PIN_DHT, PIN_LDR, PIN_NOISE, PIN_BUTTON);
}

bool update(uint32_t nowMs) {
  fresh = false;
  if (nowMs - lastAnalogPoll >= PERIOD_ANALOG_MS) {
    lastAnalogPoll = nowMs;
    readAnalog();
  }
  if (nowMs - lastDhtPoll >= PERIOD_DHT_MS || lastDhtPoll == 0) {
    lastDhtPoll = nowMs;
    readDht(nowMs);
  }
  return fresh;
}

const SensorData& data() { return d; }

bool takeButtonPress(uint32_t& isrUs) {
  bool pending;
  portENTER_CRITICAL(&btnMux);
  pending = btnPending;
  if (pending) { isrUs = btnIsrUs; btnPending = false; }
  portEXIT_CRITICAL(&btnMux);
  return pending;
}

void injectDhtFault(bool on) {
  dhtFaultInjected = on;
  LOGW("TEST", "Inyeccion de fallo DHT22 %s", on ? "ACTIVADA" : "desactivada");
}

} // namespace Sensors
