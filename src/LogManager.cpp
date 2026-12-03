#include "LogManager.h"
#include "Log.h"

void LogManager::begin(EventManager& events) {
    mutex_ = xSemaphoreCreateMutex();
    events.subscribeAll([this](const Event& e) { guardarIncidencia(e); }, "LogManager::guardarIncidencia");
}

String LogManager::describe(const Event& e) {
    String s = toString(e.type);
    if (e.text[0]) {
        s += " - ";
        s += e.text;
    }
    switch (e.type) {
        case EventType::SERVER_UP:
        case EventType::SERVER_RECOVERED:
        case EventType::HIGH_LATENCY:
        case EventType::LATENCY_NORMAL:
            s += " (" + String(e.value) + " ms)";
            break;
        case EventType::CHECK_COMPLETED:
            s += " (" + String(e.value) + " en línea)";
            break;
        case EventType::CONFIG_CHANGED:
            s += " (intervalo " + String(e.value / 1000) + " s)";
            break;
        default:
            break;
    }
    return s;
}

void LogManager::guardarIncidencia(const Event& e) {
    bool frecuente = e.type == EventType::TIMER_EXPIRED ||
                     e.type == EventType::CHECK_REQUESTED ||
                     e.type == EventType::HTTP_REQUEST;
    if (verbose_ || !frecuente) {
        LOG_EVENT("%s", describe(e).c_str());
    }
    if (isIncident(e.type)) {
        push(e);
    }
}

void LogManager::restore(const Event& e) {
    push(e);
}

void LogManager::push(const Event& e) {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    buffer_[head_] = e;
    head_ = (head_ + 1) % CAPACITY;
    if (count_ < CAPACITY) count_++;
    xSemaphoreGive(mutex_);
}

std::vector<Event> LogManager::getRecent(size_t max) const {
    std::vector<Event> out;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    size_t n = min(max, count_);
    out.reserve(n);
    for (size_t i = 0; i < n; i++) {
        size_t idx = (head_ + CAPACITY - 1 - i) % CAPACITY;
        out.push_back(buffer_[idx]);
    }
    xSemaphoreGive(mutex_);
    return out;
}

size_t LogManager::count() const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    size_t n = count_;
    xSemaphoreGive(mutex_);
    return n;
}
