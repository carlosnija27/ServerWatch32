#pragma once
// Tipos de evento del sistema.
// Fase 2: eventos de conectividad. En la Fase 5 se completará la lista
// (SERVER_DOWN, SERVER_RECOVERED, HIGH_LATENCY...) y se creará el EventManager.

enum class EventType {
    WIFI_CONNECTED,     // Asociado al punto de acceso
    WIFI_DISCONNECTED,  // Se ha perdido la conexión con el punto de acceso
    IP_OBTAINED,        // DHCP nos ha dado una IP (primera vez)
    WIFI_RECONNECTED    // IP obtenida de nuevo tras una desconexión
};

inline const char* toString(EventType type) {
    switch (type) {
        case EventType::WIFI_CONNECTED:    return "WIFI_CONNECTED";
        case EventType::WIFI_DISCONNECTED: return "WIFI_DISCONNECTED";
        case EventType::IP_OBTAINED:       return "IP_OBTAINED";
        case EventType::WIFI_RECONNECTED:  return "WIFI_RECONNECTED";
    }
    return "UNKNOWN";
}
