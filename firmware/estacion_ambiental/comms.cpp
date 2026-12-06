// =============================================================================
//  comms.cpp  -  WiFi + MQTT (PubSubClient) en tarea FreeRTOS (núcleo 0)
//
//  Tópicos (base = nebrija/se/estacion-01):
//    <base>/telemetria  (pub, cada 10 s)    JSON con medidas y estado
//    <base>/evento      (pub, inmediato)    cambios de estado, ACK, comandos
//    <base>/status      (pub, retenido)     "online" / "offline" (LWT)
//    <base>/cmd         (sub)               FAN_ON | FAN_OFF | FAN_AUTO | ACK |
//                                           TFAN=x | TALARM=x | HFAN=x | NOISE=x
//    <base>/ping        (pub+sub)           medida de RTT con el broker
// =============================================================================
#include "comms.h"
#include "config.h"
#include "logger.h"
#include <WiFi.h>
#include <PubSubClient.h>

namespace {
  WiFiClient   net;
  PubSubClient mqtt(net);

  QueueHandle_t     evQueue  = nullptr;   // Event      loop -> comms
  QueueHandle_t     cmdQueue = nullptr;   // char[48]   comms -> loop
  SemaphoreHandle_t snapMux  = nullptr;   // protege snapshot y stats
  Telemetry         snap;
  bool              snapValid = false;
  CommsStats        st;

  const char* T_TELE   = MQTT_BASE_TOPIC "/telemetria";
  const char* T_EVENT  = MQTT_BASE_TOPIC "/evento";
  const char* T_STATUS = MQTT_BASE_TOPIC "/status";
  const char* T_CMD    = MQTT_BASE_TOPIC "/cmd";
  const char* T_PING   = MQTT_BASE_TOPIC "/ping";

  enum class Link : uint8_t { WIFI_DOWN, WIFI_WAIT, MQTT_DOWN, ONLINE };
  Link     link        = Link::WIFI_DOWN;
  uint32_t nextTryMs   = 0;
  uint32_t backoffMs   = RECONNECT_MIN_MS;
  uint32_t wifiStartMs = 0;
  uint32_t lastTeleMs  = 0;
  uint32_t lastPingMs  = 0;
  uint32_t pingSentMs  = 0;
  char     clientId[32];
  volatile bool dropRequested = false;     // pruebas (escrito por loop, leído por comms)

  void setStat(void (*fn)(CommsStats&)) {
    xSemaphoreTake(snapMux, portMAX_DELAY); fn(st); xSemaphoreGive(snapMux);
  }

  bool publish(const char* topic, const char* payload, bool retained = false) {
    bool ok = mqtt.publish(topic, payload, retained);
    xSemaphoreTake(snapMux, portMAX_DELAY);
    if (ok) st.published++; else st.publishFailed++;
    xSemaphoreGive(snapMux);
    if (!ok) LOGW("MQTT", "Fallo al publicar en %s", topic);
    return ok;
  }

  void onMessage(char* topic, byte* payload, unsigned int len) {
    char msg[48];
    unsigned int n = len < sizeof(msg) - 1 ? len : sizeof(msg) - 1;
    memcpy(msg, payload, n); msg[n] = 0;

    if (!strcmp(topic, T_PING)) {                    // eco de nuestro propio ping
      uint32_t sent = strtoul(msg, nullptr, 10);
      if (sent == pingSentMs) {
        uint32_t rtt = millis() - sent;
        xSemaphoreTake(snapMux, portMAX_DELAY); st.lastRttMs = rtt; xSemaphoreGive(snapMux);
        LOGI("MQTT", "RTT broker = %lu ms", (unsigned long)rtt);
      }
      return;
    }
    if (!strcmp(topic, T_CMD)) {
      LOGI("MQTT", "Comando recibido: '%s'", msg);
      if (xQueueSend(cmdQueue, msg, 0) != pdTRUE) LOGW("MQTT", "Cola de comandos llena");
      xSemaphoreTake(snapMux, portMAX_DELAY); st.cmdsReceived++; xSemaphoreGive(snapMux);
    }
  }

  void bumpBackoff(uint32_t now) {
    nextTryMs = now + backoffMs;
    backoffMs = min<uint32_t>(backoffMs * 2, RECONNECT_MAX_MS);
  }

  void manageLink(uint32_t now) {
    bool wifiOk = (WiFi.status() == WL_CONNECTED);
    switch (link) {
      case Link::WIFI_DOWN:
        if ((int32_t)(now - nextTryMs) < 0) break;
        LOGI("WIFI", "Conectando a '%s'...", WIFI_SSID);
        WiFi.disconnect();
        WiFi.begin(WIFI_SSID, WIFI_PASS, 6);   // canal 6: conexión rápida en Wokwi
        wifiStartMs = now;
        link = Link::WIFI_WAIT;
        break;

      case Link::WIFI_WAIT:
        if (wifiOk) {
          LOGI("WIFI", "Conectado. IP=%s RSSI=%d dBm (en %lu ms)",
               WiFi.localIP().toString().c_str(), WiFi.RSSI(), (unsigned long)(now - wifiStartMs));
          WiFi.setSleep(true);                 // modem-sleep entre beacons DTIM
          backoffMs = RECONNECT_MIN_MS; nextTryMs = now;
          link = Link::MQTT_DOWN;
        } else if (now - wifiStartMs > 15000) {
          LOGW("WIFI", "Timeout de conexion, reintento en %lu ms", (unsigned long)backoffMs);
          setStat([](CommsStats& s) { s.wifiReconnects++; });
          bumpBackoff(now);
          link = Link::WIFI_DOWN;
        }
        break;

      case Link::MQTT_DOWN:
        if (!wifiOk) { link = Link::WIFI_DOWN; break; }
        if ((int32_t)(now - nextTryMs) < 0) break;
        LOGI("MQTT", "Conectando a %s:%d como %s...", MQTT_HOST, MQTT_PORT, clientId);
        if (mqtt.connect(clientId, nullptr, nullptr, T_STATUS, 1, true, "offline")) {
          LOGI("MQTT", "Conectado al broker");
          mqtt.subscribe(T_CMD, 1);
          mqtt.subscribe(T_PING, 0);
          publish(T_STATUS, "online", true);
          backoffMs = RECONNECT_MIN_MS;
          lastTeleMs = 0;                      // telemetría inmediata
          link = Link::ONLINE;
        } else {
          LOGW("MQTT", "Fallo de conexion (rc=%d), reintento en %lu ms", mqtt.state(), (unsigned long)backoffMs);
          setStat([](CommsStats& s) { s.mqttReconnects++; });
          bumpBackoff(now);
        }
        break;

      case Link::ONLINE:
        if (!wifiOk) {
          LOGW("WIFI", "Conexion WiFi perdida");
          setStat([](CommsStats& s) { s.wifiReconnects++; });
          link = Link::WIFI_DOWN; nextTryMs = now;
        } else if (!mqtt.connected()) {
          LOGW("MQTT", "Conexion MQTT perdida (rc=%d)", mqtt.state());
          link = Link::MQTT_DOWN; nextTryMs = now;
        }
        break;
    }
    xSemaphoreTake(snapMux, portMAX_DELAY);
    st.wifiUp = wifiOk;
    st.mqttUp = (link == Link::ONLINE);
    st.rssi   = wifiOk ? WiFi.RSSI() : 0;
    xSemaphoreGive(snapMux);
  }

  void publishTelemetry() {
    Telemetry t;
    bool valid;
    CommsStats cs;
    xSemaphoreTake(snapMux, portMAX_DELAY);
    t = snap; valid = snapValid; cs = st;
    xSemaphoreGive(snapMux);
    if (!valid) return;

    char json[420];
    snprintf(json, sizeof(json),
      "{\"id\":\"%s\",\"ts\":%lu,\"estado\":\"%s\",\"t\":%.2f,\"h\":%.1f,\"lux\":%.0f,"
      "\"ruido\":%.1f,\"ruido_pico\":%.1f,\"vent\":%s,\"vent_modo\":\"%s\",\"luz\":%u,"
      "\"zumbador\":%s,\"ack\":%s,\"dht_ok\":%s,\"dht_fallos\":%lu,\"outliers\":%lu,"
      "\"alarmas\":%lu,\"loop_max_us\":%lu,\"lat_max_us\":%lu,\"rssi\":%ld,\"rtt_ms\":%lu,\"heap\":%lu}",
      DEVICE_ID, (unsigned long)millis(), t.state, t.tempC, t.humPct, t.lux,
      t.noiseDb, t.noisePeak, t.fan ? "true" : "false", t.fanMode, t.light,
      t.buzzer ? "true" : "false", t.acked ? "true" : "false", t.dhtOk ? "true" : "false",
      (unsigned long)t.dhtFail, (unsigned long)t.outliers, (unsigned long)t.alarms,
      (unsigned long)t.loopMaxUs, (unsigned long)t.latMaxUs, (long)cs.rssi,
      (unsigned long)cs.lastRttMs, (unsigned long)ESP.getFreeHeap());
    if (publish(T_TELE, json)) LOGI("MQTT", "Telemetria publicada (%u bytes)", (unsigned)strlen(json));
  }

  void commsTask(void*) {
    LOGI("COMM", "Tarea de comunicaciones en nucleo %d", xPortGetCoreID());
    for (;;) {
      uint32_t now = millis();
      if (dropRequested) {
        dropRequested = false;
        LOGW("TEST", "Caida de red forzada: desconectando MQTT y WiFi");
        mqtt.disconnect();
        WiFi.disconnect();
      }
      manageLink(now);

      if (link == Link::ONLINE) {
        mqtt.loop();

        Event e;                               // eventos -> publicación inmediata
        while (xQueueReceive(evQueue, &e, 0) == pdTRUE) {
          char json[200];
          snprintf(json, sizeof(json),
                   "{\"id\":\"%s\",\"tipo\":\"%s\",\"detalle\":\"%s\",\"lat_us\":%lu,\"ts\":%lu}",
                   DEVICE_ID, e.type, e.detail, (unsigned long)e.latencyUs, (unsigned long)e.tsMs);
          if (publish(T_EVENT, json)) LOGI("MQTT", "Evento publicado: %s", e.detail);
        }

        if (lastTeleMs == 0 || now - lastTeleMs >= PERIOD_TELEMETRY_MS) {
          lastTeleMs = now ? now : 1;
          publishTelemetry();
        }
        if (now - lastPingMs >= 30000 || lastPingMs == 0) {
          lastPingMs = now ? now : 1;
          pingSentMs = now;
          char b[16]; snprintf(b, sizeof(b), "%lu", (unsigned long)now);
          mqtt.publish(T_PING, b);
        }
      }
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
}

namespace Comms {

void begin() {
  evQueue  = xQueueCreate(16, sizeof(Event));
  cmdQueue = xQueueCreate(4, 48);
  snapMux  = xSemaphoreCreateMutex();
  if (!evQueue || !cmdQueue || !snapMux) { LOGE("COMM", "Sin memoria para colas/mutex"); return; }

  uint64_t mac = ESP.getEfuseMac();
  snprintf(clientId, sizeof(clientId), "%s-%04X", DEVICE_ID, (uint16_t)(mac >> 32));

  WiFi.persistent(false);   // no guardar SSID en NVS: escribir flash congela la caché
                            // de AMBOS núcleos (~110 ms de loop() bloqueado, ver P13)
  WiFi.mode(WIFI_STA);
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMessage);
  mqtt.setBufferSize(512);
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(3);

  xTaskCreatePinnedToCore(commsTask, "comms", 6144, nullptr, 1, nullptr, 0);
}

void updateSnapshot(const Telemetry& t) {
  if (!snapMux) return;
  xSemaphoreTake(snapMux, portMAX_DELAY);
  snap = t; snapValid = true;
  xSemaphoreGive(snapMux);
}

void enqueueEvent(const Event& e) {
  if (!evQueue) return;
  if (xQueueSend(evQueue, &e, 0) != pdTRUE) {
    xSemaphoreTake(snapMux, portMAX_DELAY); st.eventsDropped++; xSemaphoreGive(snapMux);
  }
}

bool takeCommand(char* buf, size_t len) {
  char tmp[48];
  if (!cmdQueue || xQueueReceive(cmdQueue, tmp, 0) != pdTRUE) return false;
  strncpy(buf, tmp, len - 1); buf[len - 1] = 0;
  return true;
}

void requestNetDrop() { dropRequested = true; }

CommsStats stats() {
  CommsStats c;
  xSemaphoreTake(snapMux, portMAX_DELAY); c = st; xSemaphoreGive(snapMux);
  return c;
}

} // namespace Comms
