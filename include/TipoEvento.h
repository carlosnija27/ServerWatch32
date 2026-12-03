#pragma once
// Tipos de evento del sistema ServerWatch32.

#include <stdint.h>

enum class TipoEvento : uint8_t {
    // Conectividad (GestorWiFi)
    WIFI_CONECTADO,     // Asociado al punto de acceso
    WIFI_DESCONECTADO,  // Se ha perdido la conexión con el punto de acceso
    IP_OBTENIDA,        // DHCP nos ha dado una IP (primera vez)
    WIFI_RECONECTADO,   // IP obtenida de nuevo tras una desconexión
    INTERNET_CAIDO,      // Hay WiFi pero no salida a Internet
    INTERNET_RECUPERADO,        // Vuelve la salida a Internet

    // Planificación de comprobaciones
    TEMPORIZADOR_VENCIDO,      // Ha vencido el temporizador periódico
    COMPROBACION_SOLICITADA,    // Se pide una ronda de comprobaciones
    COMPROBACION_COMPLETADA,    // Ha terminado una ronda

    // Estado de los servidores (MonitorServidores)
    SERVIDOR_EN_LINEA,          // Primera vez que se ve disponible
    SERVIDOR_CAIDO,        // Ha caído
    SERVIDOR_RECUPERADO,   // Vuelve a estar disponible tras una caída
    LATENCIA_ALTA,       // Supera el umbral de latencia
    LATENCIA_NORMAL,     // Vuelve a estar por debajo del umbral
    DNS_FALLIDO,         // No se pudo resolver su dominio

    // Gestión
    SERVIDOR_ANADIDO,
    SERVIDOR_ELIMINADO,
    PETICION_HTTP,       // Petición recibida por la API web
    CONFIG_CAMBIADA,     // Se ha cambiado la configuración del monitor
    SISTEMA_ARRANCADO,        // El ESP32 ha arrancado

    TOTAL               // Número de tipos (no es un evento)
};

inline const char* aTexto(TipoEvento tipo) {
    switch (tipo) {
        case TipoEvento::WIFI_CONECTADO:    return "WIFI_CONECTADO";
        case TipoEvento::WIFI_DESCONECTADO: return "WIFI_DESCONECTADO";
        case TipoEvento::IP_OBTENIDA:       return "IP_OBTENIDA";
        case TipoEvento::WIFI_RECONECTADO:  return "WIFI_RECONECTADO";
        case TipoEvento::INTERNET_CAIDO:     return "INTERNET_CAIDO";
        case TipoEvento::INTERNET_RECUPERADO:       return "INTERNET_RECUPERADO";
        case TipoEvento::TEMPORIZADOR_VENCIDO:     return "TEMPORIZADOR_VENCIDO";
        case TipoEvento::COMPROBACION_SOLICITADA:   return "COMPROBACION_SOLICITADA";
        case TipoEvento::COMPROBACION_COMPLETADA:   return "COMPROBACION_COMPLETADA";
        case TipoEvento::SERVIDOR_EN_LINEA:         return "SERVIDOR_EN_LINEA";
        case TipoEvento::SERVIDOR_CAIDO:       return "SERVIDOR_CAIDO";
        case TipoEvento::SERVIDOR_RECUPERADO:  return "SERVIDOR_RECUPERADO";
        case TipoEvento::LATENCIA_ALTA:      return "LATENCIA_ALTA";
        case TipoEvento::LATENCIA_NORMAL:    return "LATENCIA_NORMAL";
        case TipoEvento::DNS_FALLIDO:        return "DNS_FALLIDO";
        case TipoEvento::SERVIDOR_ANADIDO:      return "SERVIDOR_ANADIDO";
        case TipoEvento::SERVIDOR_ELIMINADO:    return "SERVIDOR_ELIMINADO";
        case TipoEvento::PETICION_HTTP:      return "PETICION_HTTP";
        case TipoEvento::CONFIG_CAMBIADA:    return "CONFIG_CAMBIADA";
        case TipoEvento::SISTEMA_ARRANCADO:       return "SISTEMA_ARRANCADO";
        case TipoEvento::TOTAL:             break;
    }
    return "DESCONOCIDO";
}

// Eventos que merece la pena guardar en el historial de incidencias
// (el resto, como TEMPORIZADOR_VENCIDO, son internos y muy frecuentes).
inline bool esIncidencia(TipoEvento tipo) {
    switch (tipo) {
        case TipoEvento::WIFI_DESCONECTADO:
        case TipoEvento::WIFI_RECONECTADO:
        case TipoEvento::IP_OBTENIDA:
        case TipoEvento::INTERNET_CAIDO:
        case TipoEvento::INTERNET_RECUPERADO:
        case TipoEvento::SERVIDOR_EN_LINEA:
        case TipoEvento::SERVIDOR_CAIDO:
        case TipoEvento::SERVIDOR_RECUPERADO:
        case TipoEvento::LATENCIA_ALTA:
        case TipoEvento::LATENCIA_NORMAL:
        case TipoEvento::DNS_FALLIDO:
        case TipoEvento::SERVIDOR_ANADIDO:
        case TipoEvento::SERVIDOR_ELIMINADO:
        case TipoEvento::CONFIG_CAMBIADA:
        case TipoEvento::SISTEMA_ARRANCADO:
            return true;
        default:
            return false;
    }
}
