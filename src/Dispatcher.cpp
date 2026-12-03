#include "Dispatcher.h"

void Dispatcher::subscribe(EventType type, Handler handler, const char* name) {
    subscriptions_.push_back({false, type, handler, name});
}

void Dispatcher::subscribeAll(Handler handler, const char* name) {
    subscriptions_.push_back({true, EventType::COUNT, handler, name});
}

size_t Dispatcher::dispatch(const Event& event) const {
    size_t count = 0;
    for (const auto& sub : subscriptions_) {
        if (sub.all || sub.type == event.type) {
            if (trace_) {
                Serial.printf("[DISPATCH] %s -> %s\n", toString(event.type), sub.name);
            }
            sub.handler(event);
            count++;
        }
    }
    return count;
}

size_t Dispatcher::handlerCount(EventType type) const {
    size_t count = 0;
    for (const auto& sub : subscriptions_) {
        if (sub.all || sub.type == type) count++;
    }
    return count;
}
