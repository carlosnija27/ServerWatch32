#pragma once
// Punto central del framework de eventos.
//
//   Listeners  --publicar()-->  ColaEventos  --procesarSiguiente()-->  Despachador  -->  Handlers
//
// Inversión de control: los módulos solo registran sus manejadores con
// suscribir(); es el GestorEventos quien decide cuándo llamarlos.
//
// Las suscripciones se hacen en setup(), antes de que empiecen a llegar
// eventos; publicar() se puede llamar desde cualquier tarea.

#include <Arduino.h>
#include "Evento.h"
#include "ColaEventos.h"
#include "Despachador.h"

class GestorEventos {
public:
    bool iniciar(size_t capacidadCola = 32);

    void suscribir(TipoEvento tipo, Manejador manejador, const char* nombre = "manejador");
    void suscribirTodos(Manejador manejador, const char* nombre = "manejador");

    // Encola un evento para procesarlo más tarde (no bloquea).
    bool publicar(const Evento& evento);
    bool publicar(TipoEvento tipo, int16_t idServidor = -1, int32_t valor = 0,
                 const char* texto = nullptr);

    // Bucle de eventos (event loop): saca un evento de la cola (esperando como mucho 'espera'
    // ticks) y lo reparte. Devuelve false si no había ninguno.
    bool procesarSiguiente(TickType_t espera = 0);

    // Procesa todos los eventos pendientes.
    size_t procesarTodos();

    void setTraza(bool activa) { despachador_.setTraza(activa); }

    uint32_t publicados() const { return publicados_; }
    uint32_t procesados() const { return procesados_; }
    uint32_t descartados() const { return cola_.descartados(); }
    size_t pendientes() const { return cola_.tamano(); }

private:
    ColaEventos cola_;
    Despachador despachador_;
    volatile uint32_t publicados_ = 0;
    volatile uint32_t procesados_ = 0;
};
