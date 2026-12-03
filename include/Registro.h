#pragma once
// Registro sencillo por el monitor serie.
// En la Fase 9 se ampliará con GestorRegistro (historial en LittleFS).

#include <Arduino.h>

#define LOG_INFO(fmt, ...)  Serial.printf("[INFO] "  fmt "\n", ##__VA_ARGS__)
#define LOG_AVISO(fmt, ...)  Serial.printf("[AVISO] "  fmt "\n", ##__VA_ARGS__)
#define LOG_ERROR(fmt, ...) Serial.printf("[ERROR] " fmt "\n", ##__VA_ARGS__)
#define LOG_EVENTO(fmt, ...) Serial.printf("[EVENTO] " fmt "\n", ##__VA_ARGS__)
#define LOG_COMPROB(fmt, ...) Serial.printf("[COMPROB] " fmt "\n", ##__VA_ARGS__)
