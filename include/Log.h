#pragma once
// Registro sencillo por el monitor serie.
// En la Fase 9 se ampliará con LogManager (historial en LittleFS).

#include <Arduino.h>

#define LOG_INFO(fmt, ...)  Serial.printf("[INFO] "  fmt "\n", ##__VA_ARGS__)
#define LOG_WARN(fmt, ...)  Serial.printf("[WARN] "  fmt "\n", ##__VA_ARGS__)
#define LOG_ERROR(fmt, ...) Serial.printf("[ERROR] " fmt "\n", ##__VA_ARGS__)
#define LOG_EVENT(fmt, ...) Serial.printf("[EVENT] " fmt "\n", ##__VA_ARGS__)
#define LOG_CHECK(fmt, ...) Serial.printf("[CHECK] " fmt "\n", ##__VA_ARGS__)
