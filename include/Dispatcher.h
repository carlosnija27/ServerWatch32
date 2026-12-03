#pragma once
// Distribuye cada evento a los handlers suscritos a su tipo (patrón Observer).

#include <Arduino.h>
#include <functional>
#include <vector>
#include "Event.h"

// Un handler es cualquier función que reciba el evento: función libre,
// lambda o método de un objeto.
using Handler = std::function<void(const Event&)>;

class Dispatcher {
public:
    // Registra un handler para un tipo de evento. 'name' sirve para trazas.
    void subscribe(EventType type, Handler handler, const char* name);

    // Registra un handler que recibe todos los eventos.
    void subscribeAll(Handler handler, const char* name);

    // Llama, en orden de registro, a todos los handlers interesados.
    // Devuelve cuántos handlers se han ejecutado.
    size_t dispatch(const Event& event) const;

    size_t handlerCount(EventType type) const;

    // Si está activo, imprime qué handler atiende cada evento.
    void setTrace(bool on) { trace_ = on; }

private:
    struct Subscription {
        bool all;
        EventType type;
        Handler handler;
        const char* name;
    };

    std::vector<Subscription> subscriptions_;
    bool trace_ = false;
};
