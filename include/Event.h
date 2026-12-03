#pragma once
// Un evento: qué ha pasado, cuándo y a quién.
//
// Es una estructura de datos simple (sin String ni punteros) porque las colas
// de FreeRTOS copian los bytes del objeto: así puede viajar entre tareas.

#include <Arduino.h>
#include <time.h>
#include "EventType.h"

struct Event {
    EventType type;
    uint32_t uptimeMs;   // millis() en el momento del evento
    uint32_t epoch;      // Hora real (Unix) si hay NTP; 0 si aún no se conoce
    int16_t serverId;    // Servidor afectado, -1 si no aplica
    int32_t value;       // Dato numérico (latencia en ms, código de error...)
    char text[48];       // Texto breve (nombre del servidor, detalle...)

    static Event make(EventType type, int16_t serverId = -1, int32_t value = 0,
                      const char* text = nullptr) {
        Event e{};
        e.type = type;
        e.uptimeMs = millis();
        time_t now = time(nullptr);
        e.epoch = now > 1700000000 ? static_cast<uint32_t>(now) : 0;  // ¿hora sincronizada?
        e.serverId = serverId;
        e.value = value;
        if (text) {
            strlcpy(e.text, text, sizeof(e.text));
        }
        return e;
    }
};
