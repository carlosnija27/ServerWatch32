#pragma once
// Temporizador periódico que genera TIMER_EXPIRED.
//
// Usa un software timer de FreeRTOS: su callback se ejecuta en la tarea de
// temporizadores del sistema, así que solo publica el evento y vuelve.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/timers.h>
#include "EventManager.h"

class CheckScheduler {
public:
    static constexpr uint32_t MIN_INTERVAL_MS = 5000;
    static constexpr uint32_t MAX_INTERVAL_MS = 3600000;

    bool begin(EventManager& events, uint32_t intervalMs) {
        events_ = &events;
        intervalMs_ = clamp(intervalMs);
        timer_ = xTimerCreate("CheckTimer", pdMS_TO_TICKS(intervalMs_), pdTRUE, this, callback);
        return timer_ && xTimerStart(timer_, 0) == pdPASS;
    }

    // Cambia el periodo (y reinicia la cuenta).
    void setInterval(uint32_t ms) {
        intervalMs_ = clamp(ms);
        if (timer_) xTimerChangePeriod(timer_, pdMS_TO_TICKS(intervalMs_), 0);
    }

    uint32_t getInterval() const { return intervalMs_; }

    static uint32_t clamp(uint32_t ms) {
        if (ms < MIN_INTERVAL_MS) return MIN_INTERVAL_MS;
        if (ms > MAX_INTERVAL_MS) return MAX_INTERVAL_MS;
        return ms;
    }

private:
    static void callback(TimerHandle_t t) {
        auto* self = static_cast<CheckScheduler*>(pvTimerGetTimerID(t));
        self->events_->publish(EventType::TIMER_EXPIRED);
    }

    EventManager* events_ = nullptr;
    TimerHandle_t timer_ = nullptr;
    uint32_t intervalMs_ = 10000;
};
