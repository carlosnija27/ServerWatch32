#pragma once
// Temporizador periódico que genera TEMPORIZADOR_VENCIDO.
//
// Usa un software timer de FreeRTOS: su alVencer se ejecuta en la tarea de
// temporizadores del sistema, así que solo publica el evento y vuelve.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/timers.h>
#include "GestorEventos.h"

class Planificador {
public:
    static constexpr uint32_t INTERVALO_MIN_MS = 5000;
    static constexpr uint32_t INTERVALO_MAX_MS = 3600000;

    bool iniciar(GestorEventos& eventos, uint32_t intervaloMs) {
        eventos_ = &eventos;
        intervaloMs_ = limitar(intervaloMs);
        temporizador_ = xTimerCreate("TemporizadorComprob", pdMS_TO_TICKS(intervaloMs_), pdTRUE, this, alVencer);
        return temporizador_ && xTimerStart(temporizador_, 0) == pdPASS;
    }

    // Cambia el periodo (y reinicia la cuenta).
    void setIntervalo(uint32_t ms) {
        intervaloMs_ = limitar(ms);
        if (temporizador_) xTimerChangePeriod(temporizador_, pdMS_TO_TICKS(intervaloMs_), 0);
    }

    uint32_t getIntervalo() const { return intervaloMs_; }

    static uint32_t limitar(uint32_t ms) {
        if (ms < INTERVALO_MIN_MS) return INTERVALO_MIN_MS;
        if (ms > INTERVALO_MAX_MS) return INTERVALO_MAX_MS;
        return ms;
    }

private:
    static void alVencer(TimerHandle_t t) {
        auto* self = static_cast<Planificador*>(pvTimerGetTimerID(t));
        self->eventos_->publicar(TipoEvento::TEMPORIZADOR_VENCIDO);
    }

    GestorEventos* eventos_ = nullptr;
    TimerHandle_t temporizador_ = nullptr;
    uint32_t intervaloMs_ = 10000;
};
