#include "Despachador.h"

// Guarda la suscripción en la lista. No se protege con mutex porque todas
// las suscripciones se hacen en setup(), antes de que arranquen las tareas.
void Despachador::suscribir(TipoEvento tipo, Manejador manejador, const char* nombre) {
    suscripciones_.push_back({false, tipo, manejador, nombre});
}

// Igual que suscribir(), pero el manejador recibirá todos los tipos de evento
// (lo usan el registro de incidencias y la persistencia).
void Despachador::suscribirTodos(Manejador manejador, const char* nombre) {
    suscripciones_.push_back({true, TipoEvento::TOTAL, manejador, nombre});
}

// Patrón Observer: recorre las suscripciones en el orden en que se
// registraron y llama a cada manejador interesado en este evento.
// Devuelve cuántos manejadores lo han recibido.
size_t Despachador::despachar(const Evento& evento) const {
    size_t llamados = 0;
    for (const auto& suscripcion : suscripciones_) {
        if (suscripcion.todos || suscripcion.tipo == evento.tipo) {
            if (traza_) {
                // Modo traza: muestra qué manejador atiende cada evento.
                Serial.printf("[DESPACHO] %s -> %s\n", aTexto(evento.tipo), suscripcion.nombre);
            }
            suscripcion.manejador(evento);
            llamados++;
        }
    }
    return llamados;
}

// Cuántos manejadores recibirían un evento de este tipo (se usa en las pruebas).
size_t Despachador::numManejadores(TipoEvento tipo) const {
    size_t n = 0;
    for (const auto& suscripcion : suscripciones_) {
        if (suscripcion.todos || suscripcion.tipo == tipo) n++;
    }
    return n;
}
