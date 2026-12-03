#pragma once
// Punto central del framework de eventos.
//
//   Listeners  --publish()-->  EventQueue  --processNext()-->  Dispatcher  -->  Handlers
//
// Inversión de control: los módulos solo registran sus handlers con
// subscribe(); es el EventManager quien decide cuándo llamarlos.
//
// Las suscripciones se hacen en setup(), antes de que empiecen a llegar
// eventos; publish() se puede llamar desde cualquier tarea.

#include <Arduino.h>
#include "Event.h"
#include "EventQueue.h"
#include "Dispatcher.h"

class EventManager {
public:
    bool begin(size_t queueCapacity = 32);

    void subscribe(EventType type, Handler handler, const char* name = "handler");
    void subscribeAll(Handler handler, const char* name = "handler");

    // Encola un evento para procesarlo más tarde (no bloquea).
    bool publish(const Event& event);
    bool publish(EventType type, int16_t serverId = -1, int32_t value = 0,
                 const char* text = nullptr);

    // Event loop: saca un evento de la cola (esperando como mucho 'wait'
    // ticks) y lo reparte. Devuelve false si no había ninguno.
    bool processNext(TickType_t wait = 0);

    // Procesa todos los eventos pendientes.
    size_t processAll();

    void setTrace(bool on) { dispatcher_.setTrace(on); }

    uint32_t published() const { return published_; }
    uint32_t processed() const { return processed_; }
    uint32_t dropped() const { return queue_.dropped(); }
    size_t pending() const { return queue_.size(); }

private:
    EventQueue queue_;
    Dispatcher dispatcher_;
    volatile uint32_t published_ = 0;
    volatile uint32_t processed_ = 0;
};
