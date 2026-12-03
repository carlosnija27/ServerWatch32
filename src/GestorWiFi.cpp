#include "GestorWiFi.h"
#include "Registro.h"

// Arranca la conexión en modo estación (cliente de un punto de acceso).
void GestorWiFi::iniciar(const char* ssid, const char* contrasena) {
    ssid_ = ssid;
    contrasena_ = contrasena;

    WiFi.mode(WIFI_STA);
    // Gestionamos nosotros la reconexión para poder generar los eventos
    // y aplicar una espera creciente entre intentos.
    WiFi.setAutoReconnect(false);

    // Listener: el ESP32 avisa de los cambios del WiFi y los traducimos a
    // eventos propios en atenderEventoSistema().
    WiFi.onEvent([this](arduino_event_id_t evento, arduino_event_info_t info) {
        atenderEventoSistema(evento, info);
    });

    LOG_INFO("Conectando al WiFi \"%s\"...", ssid_.c_str());
    ultimoIntento_ = millis();
    WiFi.begin(ssid_.c_str(), contrasena_.c_str());
}

// Se ejecuta en la tarea interna de eventos del ESP32: debe ser rápido,
// así que solo actualiza variables y emite el evento; nunca reconecta aquí.
void GestorWiFi::atenderEventoSistema(arduino_event_id_t evento, arduino_event_info_t info) {
    switch (evento) {
        case ARDUINO_EVENT_WIFI_STA_CONNECTED:
            emitir(TipoEvento::WIFI_CONECTADO);
            break;

        case ARDUINO_EVENT_WIFI_STA_GOT_IP:
            tieneIp_ = true;
            reconexionPendiente_ = false;
            // La primera IP es IP_OBTENIDA; las siguientes, una reconexión.
            if (tuvoIp_) {
                emitir(TipoEvento::WIFI_RECONECTADO);
            } else {
                tuvoIp_ = true;
                emitir(TipoEvento::IP_OBTENIDA);
            }
            break;

        case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
            // Durante los reintentos este evento se repite; solo avisamos
            // la primera vez que pasamos de conectado a desconectado.
            bool estabaConectado = tieneIp_;
            tieneIp_ = false;
            if (estabaConectado || !reconexionPendiente_) {
                LOG_AVISO("WiFi desconectado (motivo %u)", info.wifi_sta_disconnected.reason);
            }
            if (!reconexionPendiente_) {
                reconexionPendiente_ = true;
                desconectadoEn_ = millis();
            }
            if (estabaConectado) {
                emitir(TipoEvento::WIFI_DESCONECTADO);
            }
            break;
        }

        default:
            break;
    }
}

// Se llama desde loop() cada 100 ms. Si se ha perdido la conexión,
// reintenta cuando haya pasado la espera actual, que se va duplicando
// para no saturar el punto de acceso.
void GestorWiFi::actualizar() {
    if (!reconexionPendiente_) {
        esperaReintento_ = REINTENTO_MIN_MS;
        return;
    }

    unsigned long ahora = millis();
    if (ahora - ultimoIntento_ < esperaReintento_) {
        return;
    }

    ultimoIntento_ = ahora;
    LOG_INFO("Reintentando conexión WiFi (espera %lu ms, sin conexión desde hace %lu s)",
             esperaReintento_, (ahora - desconectadoEn_) / 1000);
    WiFi.disconnect();
    WiFi.begin(ssid_.c_str(), contrasena_.c_str());

    // Espera exponencial: 2 s, 4 s, 8 s... hasta 30 s.
    esperaReintento_ = min(esperaReintento_ * 2, REINTENTO_MAX_MS);
}

// Pasa el evento al oyente registrado (en main.cpp lo publica en la cola).
void GestorWiFi::emitir(TipoEvento tipo) {
    if (oyente_) {
        oyente_(tipo);
    }
}
