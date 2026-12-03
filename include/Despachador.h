#pragma once
// Distribuye cada evento a los manejadores suscritos a su tipo (patrón Observer).

#include <Arduino.h>
#include <functional>
#include <vector>
#include "Evento.h"

// Un manejador es cualquier función que reciba el evento: función libre,
// lambda o método de un objeto.
using Manejador = std::function<void(const Evento&)>;

class Despachador {
public:
    // Registra un manejador para un tipo de evento. 'nombre' sirve para trazas.
    void suscribir(TipoEvento tipo, Manejador manejador, const char* nombre);

    // Registra un manejador que recibe todos los eventos.
    void suscribirTodos(Manejador manejador, const char* nombre);

    // Llama, en orden de registro, a todos los manejadores interesados.
    // Devuelve cuántos manejadores se han ejecutado.
    size_t despachar(const Evento& evento) const;

    size_t numManejadores(TipoEvento tipo) const;

    // Si está activo, imprime qué manejador atiende cada evento.
    void setTraza(bool activa) { traza_ = activa; }

private:
    struct Suscripcion {
        bool todos;
        TipoEvento tipo;
        Manejador manejador;
        const char* nombre;
    };

    std::vector<Suscripcion> suscripciones_;
    bool traza_ = false;
};
