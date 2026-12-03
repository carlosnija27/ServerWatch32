#pragma once
// Tipos de evento del sistema ServerWatch32.

#include <stdint.h>

enum class EventType : uint8_t {
    // Conectividad (WiFiManager)
    WIFI_CONNECTED,     // Asociado al punto de acceso
    WIFI_DISCONNECTED,  // Se ha perdido la conexión con el punto de acceso
    IP_OBTAINED,        // DHCP nos ha dado una IP (primera vez)
    WIFI_RECONNECTED,   // IP obtenida de nuevo tras una desconexión
    INTERNET_DOWN,      // Hay WiFi pero no salida a Internet
    INTERNET_UP,        // Vuelve la salida a Internet

    // Planificación de comprobaciones
    TIMER_EXPIRED,      // Ha vencido el temporizador periódico
    CHECK_REQUESTED,    // Se pide una ronda de comprobaciones
    CHECK_COMPLETED,    // Ha terminado una ronda

    // Estado de los servidores (ServerMonitor)
    SERVER_UP,          // Primera vez que se ve disponible
    SERVER_DOWN,        // Ha caído
    SERVER_RECOVERED,   // Vuelve a estar disponible tras una caída
    HIGH_LATENCY,       // Supera el umbral de latencia
    LATENCY_NORMAL,     // Vuelve a estar por debajo del umbral
    DNS_FAILED,         // No se pudo resolver su dominio

    // Gestión
    SERVER_ADDED,
    SERVER_REMOVED,
    HTTP_REQUEST,       // Petición recibida por la API web
    CONFIG_CHANGED,     // Se ha cambiado la configuración del monitor
    SYSTEM_BOOT,        // El ESP32 ha arrancado

    COUNT               // Número de tipos (no es un evento)
};

inline const char* toString(EventType type) {
    switch (type) {
        case EventType::WIFI_CONNECTED:    return "WIFI_CONNECTED";
        case EventType::WIFI_DISCONNECTED: return "WIFI_DISCONNECTED";
        case EventType::IP_OBTAINED:       return "IP_OBTAINED";
        case EventType::WIFI_RECONNECTED:  return "WIFI_RECONNECTED";
        case EventType::INTERNET_DOWN:     return "INTERNET_DOWN";
        case EventType::INTERNET_UP:       return "INTERNET_UP";
        case EventType::TIMER_EXPIRED:     return "TIMER_EXPIRED";
        case EventType::CHECK_REQUESTED:   return "CHECK_REQUESTED";
        case EventType::CHECK_COMPLETED:   return "CHECK_COMPLETED";
        case EventType::SERVER_UP:         return "SERVER_UP";
        case EventType::SERVER_DOWN:       return "SERVER_DOWN";
        case EventType::SERVER_RECOVERED:  return "SERVER_RECOVERED";
        case EventType::HIGH_LATENCY:      return "HIGH_LATENCY";
        case EventType::LATENCY_NORMAL:    return "LATENCY_NORMAL";
        case EventType::DNS_FAILED:        return "DNS_FAILED";
        case EventType::SERVER_ADDED:      return "SERVER_ADDED";
        case EventType::SERVER_REMOVED:    return "SERVER_REMOVED";
        case EventType::HTTP_REQUEST:      return "HTTP_REQUEST";
        case EventType::CONFIG_CHANGED:    return "CONFIG_CHANGED";
        case EventType::SYSTEM_BOOT:       return "SYSTEM_BOOT";
        case EventType::COUNT:             break;
    }
    return "UNKNOWN";
}

// Eventos que merece la pena guardar en el historial de incidencias
// (el resto, como TIMER_EXPIRED, son internos y muy frecuentes).
inline bool isIncident(EventType type) {
    switch (type) {
        case EventType::WIFI_DISCONNECTED:
        case EventType::WIFI_RECONNECTED:
        case EventType::IP_OBTAINED:
        case EventType::INTERNET_DOWN:
        case EventType::INTERNET_UP:
        case EventType::SERVER_UP:
        case EventType::SERVER_DOWN:
        case EventType::SERVER_RECOVERED:
        case EventType::HIGH_LATENCY:
        case EventType::LATENCY_NORMAL:
        case EventType::DNS_FAILED:
        case EventType::SERVER_ADDED:
        case EventType::SERVER_REMOVED:
        case EventType::CONFIG_CHANGED:
        case EventType::SYSTEM_BOOT:
            return true;
        default:
            return false;
    }
}
