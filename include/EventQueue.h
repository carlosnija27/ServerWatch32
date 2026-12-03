#pragma once
// Cola FIFO de eventos pendientes.
//
// Envuelve una cola de FreeRTOS: es segura entre tareas, así que cualquier
// parte del sistema (callbacks de WiFi, temporizadores, la web...) puede
// publicar y una única tarea consume.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "Event.h"

class EventQueue {
public:
    bool begin(size_t capacity);

    // Añade al final. Si la cola está llena espera como mucho 'wait' ticks;
    // si sigue llena el evento se descarta y se cuenta en dropped().
    bool push(const Event& event, TickType_t wait = 0);

    // Saca el primero. Espera hasta 'wait' ticks a que llegue alguno.
    bool pop(Event& event, TickType_t wait = 0);

    size_t size() const;
    size_t capacity() const { return capacity_; }
    uint32_t dropped() const { return dropped_; }

private:
    QueueHandle_t queue_ = nullptr;
    size_t capacity_ = 0;
    volatile uint32_t dropped_ = 0;
};
