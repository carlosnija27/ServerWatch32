#pragma once
// Handler "guardarIncidencia": registra los eventos.
//
// - Todos los eventos se escriben por el monitor serie.
// - Las incidencias (caídas, recuperaciones, WiFi...) se guardan en un búfer
//   circular en RAM para que la web pueda consultarlas.

#include <Arduino.h>
#include <vector>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "EventManager.h"

class LogManager {
public:
    static constexpr size_t CAPACITY = 50;

    void begin(EventManager& events);

    // Handler suscrito a todos los eventos.
    void guardarIncidencia(const Event& event);

    // Copia las últimas 'max' incidencias, de la más reciente a la más antigua.
    std::vector<Event> getRecent(size_t max = CAPACITY) const;
    size_t count() const;

    // Añade un evento al búfer sin imprimirlo (para cargar el historial).
    void restore(const Event& event);

    // Texto legible de un evento: "SERVER_DOWN - SSH (sin respuesta)".
    static String describe(const Event& event);

    // Oculta por serie los eventos muy frecuentes (TIMER_EXPIRED...).
    void setVerbose(bool on) { verbose_ = on; }

private:
    void push(const Event& event);

    Event buffer_[CAPACITY];
    size_t head_ = 0;    // Próxima posición a escribir
    size_t count_ = 0;
    mutable SemaphoreHandle_t mutex_ = nullptr;
    bool verbose_ = false;
};
