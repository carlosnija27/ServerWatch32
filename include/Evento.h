#pragma once
// Un evento: qué ha pasado, cuándo y a quién.
//
// Es una estructura de datos simple (sin String ni punteros) porque las colas
// de FreeRTOS copian los bytes del objeto: así puede viajar entre tareas.

#include <Arduino.h>
#include <time.h>
#include "TipoEvento.h"

struct Evento {
    TipoEvento tipo;
    uint32_t uptimeMs;   // millis() en el momento del evento
    uint32_t horaUnix;   // Hora real (Unix) si hay NTP; 0 si aún no se conoce
    int16_t idServidor;    // Servidor afectado, -1 si no aplica
    int32_t valor;       // Dato numérico (latencia en ms, código de error...)
    char texto[48];      // Texto breve (nombre del servidor, detalle...)

    static Evento crear(TipoEvento tipo, int16_t idServidor = -1, int32_t valor = 0,
                      const char* texto = nullptr) {
        Evento e{};
        e.tipo = tipo;
        e.uptimeMs = millis();
        time_t ahora = time(nullptr);
        e.horaUnix = ahora > 1700000000 ? static_cast<uint32_t>(ahora) : 0;  // ¿hora sincronizada?
        e.idServidor = idServidor;
        e.valor = valor;
        if (texto) {
            strlcpy(e.texto, texto, sizeof(e.texto));
        }
        return e;
    }
};
