#include "WiFiManager.h"
#include "Log.h"

void WiFiManager::begin(const char* ssid, const char* password) {
    ssid_ = ssid;
    password_ = password;

    WiFi.mode(WIFI_STA);
    // Gestionamos nosotros la reconexión para poder generar los eventos
    // y aplicar una espera creciente entre intentos.
    WiFi.setAutoReconnect(false);

    WiFi.onEvent([this](arduino_event_id_t event, arduino_event_info_t info) {
        handleSystemEvent(event, info);
    });

    LOG_INFO("Conectando al WiFi \"%s\"...", ssid_.c_str());
    lastAttempt_ = millis();
    WiFi.begin(ssid_.c_str(), password_.c_str());
}

void WiFiManager::handleSystemEvent(arduino_event_id_t event, arduino_event_info_t info) {
    switch (event) {
        case ARDUINO_EVENT_WIFI_STA_CONNECTED:
            emit(EventType::WIFI_CONNECTED);
            break;

        case ARDUINO_EVENT_WIFI_STA_GOT_IP:
            hasIp_ = true;
            reconnectPending_ = false;
            if (everHadIp_) {
                emit(EventType::WIFI_RECONNECTED);
            } else {
                everHadIp_ = true;
                emit(EventType::IP_OBTAINED);
            }
            break;

        case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
            // Durante los reintentos este evento se repite; solo avisamos
            // la primera vez que pasamos de conectado a desconectado.
            bool wasConnected = hasIp_;
            hasIp_ = false;
            if (wasConnected || !reconnectPending_) {
                LOG_WARN("WiFi desconectado (motivo %u)", info.wifi_sta_disconnected.reason);
            }
            if (!reconnectPending_) {
                reconnectPending_ = true;
                disconnectedAt_ = millis();
            }
            if (wasConnected) {
                emit(EventType::WIFI_DISCONNECTED);
            }
            break;
        }

        default:
            break;
    }
}

void WiFiManager::update() {
    if (!reconnectPending_) {
        retryDelay_ = RETRY_MIN_MS;
        return;
    }

    unsigned long now = millis();
    if (now - lastAttempt_ < retryDelay_) {
        return;
    }

    lastAttempt_ = now;
    LOG_INFO("Reintentando conexión WiFi (espera %lu ms, sin conexión desde hace %lu s)",
             retryDelay_, (now - disconnectedAt_) / 1000);
    WiFi.disconnect();
    WiFi.begin(ssid_.c_str(), password_.c_str());

    // Espera exponencial: 2 s, 4 s, 8 s... hasta 30 s.
    retryDelay_ = min(retryDelay_ * 2, RETRY_MAX_MS);
}

void WiFiManager::emit(EventType type) {
    if (listener_) {
        listener_(type);
    }
}
