#pragma once
// Cola FIFO de eventos pendientes.
//
// Envuelve una cola de FreeRTOS: es segura entre tareas, así que cualquier
// parte del sistema (callbacks de WiFi, temporizadores, la web...) puede
// publicar y una única tarea consume.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "Evento.h"

class ColaEventos {
public:
    bool iniciar(size_t capacidad);

    // Añade al final. Si la cola está llena espera como mucho 'espera' ticks;
    // si sigue llena el evento se descarta y se cuenta en descartados().
    bool meter(const Evento& evento, TickType_t espera = 0);

    // Saca el primero. Espera hasta 'espera' ticks a que llegue alguno.
    bool sacar(Evento& evento, TickType_t espera = 0);

    size_t tamano() const;
    size_t capacidad() const { return capacidad_; }
    uint32_t descartados() const { return descartados_; }

private:
    QueueHandle_t cola_ = nullptr;
    size_t capacidad_ = 0;
    volatile uint32_t descartados_ = 0;
};
