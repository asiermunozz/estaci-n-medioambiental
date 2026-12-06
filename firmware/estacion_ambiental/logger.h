// =============================================================================
//  logger.h  -  Logs por puerto serie con nivel, marca de tiempo y módulo
//  Formato:  [   12345 ms][INFO ][SENS] mensaje
// =============================================================================
#pragma once
#include <Arduino.h>

enum LogLevel : uint8_t { LOG_DEBUG = 0, LOG_INFO, LOG_WARN, LOG_ERROR };

#ifndef LOG_MIN_LEVEL
#define LOG_MIN_LEVEL LOG_INFO
#endif

inline void logPrint(LogLevel lvl, const char* mod, const char* fmt, ...) {
  if (lvl < LOG_MIN_LEVEL) return;
  static const char* names[] = {"DEBUG", "INFO ", "WARN ", "ERROR"};
  char msg[160];
  va_list args;
  va_start(args, fmt);
  vsnprintf(msg, sizeof(msg), fmt, args);
  va_end(args);
  Serial.printf("[%8lu ms][%s][%-4s] %s\n", (unsigned long)millis(), names[lvl], mod, msg);
}

#define LOGD(mod, ...) logPrint(LOG_DEBUG, mod, __VA_ARGS__)
#define LOGI(mod, ...) logPrint(LOG_INFO,  mod, __VA_ARGS__)
#define LOGW(mod, ...) logPrint(LOG_WARN,  mod, __VA_ARGS__)
#define LOGE(mod, ...) logPrint(LOG_ERROR, mod, __VA_ARGS__)
