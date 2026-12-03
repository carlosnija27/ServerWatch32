#include "AlertManager.h"

#define LOG_ALERT(fmt, ...) Serial.printf("[ALERT] " fmt "\n", ##__VA_ARGS__)

void AlertManager::begin(EventManager& events) {
    auto handler = [this](const Event& e) { generarAlerta(e); };
    const EventType tipos[] = {
        EventType::SERVER_DOWN, EventType::SERVER_RECOVERED, EventType::SERVER_UP,
        EventType::HIGH_LATENCY, EventType::LATENCY_NORMAL, EventType::SERVER_REMOVED,
        EventType::WIFI_DISCONNECTED, EventType::IP_OBTAINED, EventType::WIFI_RECONNECTED,
        EventType::INTERNET_DOWN, EventType::INTERNET_UP,
    };
    for (EventType t : tipos) {
        events.subscribe(t, handler, "AlertManager::generarAlerta");
    }
    setLed(20, 20, 20);  // Blanco tenue: arrancando
}

void AlertManager::generarAlerta(const Event& e) {
    switch (e.type) {
        case EventType::SERVER_DOWN:
            down_.insert(e.serverId);
            LOG_ALERT("¡%s está CAÍDO!", e.text);
            break;
        case EventType::SERVER_RECOVERED:
            down_.erase(e.serverId);
            LOG_ALERT("%s se ha recuperado (%ld ms)", e.text, (long)e.value);
            break;
        case EventType::SERVER_UP:
            down_.erase(e.serverId);
            break;
        case EventType::HIGH_LATENCY:
            slow_.insert(e.serverId);
            LOG_ALERT("%s responde lento: %ld ms", e.text, (long)e.value);
            break;
        case EventType::LATENCY_NORMAL:
            slow_.erase(e.serverId);
            break;
        case EventType::SERVER_REMOVED:
            down_.erase(e.serverId);
            slow_.erase(e.serverId);
            break;
        case EventType::WIFI_DISCONNECTED:
            wifiOk_ = false;
            LOG_ALERT("Sin WiFi: no es una caída de los servidores, se pausa la monitorización");
            break;
        case EventType::IP_OBTAINED:
        case EventType::WIFI_RECONNECTED:
            wifiOk_ = true;
            break;
        case EventType::INTERNET_DOWN:
            internetOk_ = false;
            LOG_ALERT("Sin acceso a Internet: se pausan los servidores remotos");
            break;
        case EventType::INTERNET_UP:
            internetOk_ = true;
            break;
        default:
            break;
    }
    updateLed();
}

void AlertManager::updateLed() {
    if (!wifiOk_)              setLed(0, 0, 40);    // Azul
    else if (!down_.empty())   setLed(60, 0, 0);    // Rojo
    else if (!internetOk_)     setLed(40, 0, 40);   // Magenta
    else if (!slow_.empty())   setLed(50, 30, 0);   // Amarillo
    else                       setLed(0, 40, 0);    // Verde
}

void AlertManager::setLed(uint8_t r, uint8_t g, uint8_t b) {
    // RGB_BUILTIN es una constante, no un número de preprocesador: se
    // comprueba en tiempo de ejecución.
    const int pin = STATUS_LED_PIN;
    if (pin >= 0) {
        neopixelWrite(static_cast<uint8_t>(pin), r, g, b);
    }
}
