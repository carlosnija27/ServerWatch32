#include "ColaEventos.h"

// Crea la cola de FreeRTOS. Cada hueco ocupa sizeof(Evento) bytes: la cola
// guarda copias de los eventos, no punteros, así que son seguras entre tareas.
bool ColaEventos::iniciar(size_t capacidad) {
    cola_ = xQueueCreate(capacidad, sizeof(Evento));
    capacidad_ = cola_ ? capacidad : 0;
    return cola_ != nullptr;
}

// Añade un evento al final (FIFO). Si la cola está llena y no llega a haber
// sitio en 'espera' ticks, el evento se descarta y se cuenta.
bool ColaEventos::meter(const Evento& evento, TickType_t espera) {
    if (!cola_) return false;
    if (xQueueSend(cola_, &evento, espera) != pdTRUE) {
        descartados_ = descartados_ + 1;  // volatile: sin ++ para evitar avisos
        return false;
    }
    return true;
}

// Saca el evento más antiguo. La tarea que llama se bloquea (sin gastar CPU)
// hasta 'espera' ticks si la cola está vacía.
bool ColaEventos::sacar(Evento& evento, TickType_t espera) {
    if (!cola_) return false;
    return xQueueReceive(cola_, &evento, espera) == pdTRUE;
}

// Eventos que esperan en la cola ahora mismo.
size_t ColaEventos::tamano() const {
    return cola_ ? uxQueueMessagesWaiting(cola_) : 0;
}
