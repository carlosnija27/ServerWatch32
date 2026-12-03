#include "EventManager.h"
#include "Log.h"

bool EventManager::begin(size_t queueCapacity) {
    if (!queue_.begin(queueCapacity)) {
        LOG_ERROR("No se pudo crear la cola de eventos");
        return false;
    }
    return true;
}

void EventManager::subscribe(EventType type, Handler handler, const char* name) {
    dispatcher_.subscribe(type, handler, name);
}

void EventManager::subscribeAll(Handler handler, const char* name) {
    dispatcher_.subscribeAll(handler, name);
}

bool EventManager::publish(const Event& event) {
    if (!queue_.push(event)) {
        // No usamos LOG aquí: publish puede llamarse desde contextos delicados.
        return false;
    }
    published_ = published_ + 1;
    return true;
}

bool EventManager::publish(EventType type, int16_t serverId, int32_t value, const char* text) {
    return publish(Event::make(type, serverId, value, text));
}

bool EventManager::processNext(TickType_t wait) {
    Event event;
    if (!queue_.pop(event, wait)) {
        return false;
    }
    dispatcher_.dispatch(event);
    processed_ = processed_ + 1;
    return true;
}

size_t EventManager::processAll() {
    size_t n = 0;
    while (processNext(0)) {
        n++;
    }
    return n;
}
