#pragma once
// Gestiona la conexión WiFi y traduce los eventos del sistema (callbacks de
// WiFi.onEvent) a nuestros propios EventType.
//
// Los callbacks de WiFi se ejecutan en la tarea interna de eventos del ESP32,
// no en loop(). Por eso aquí solo se anotan cosas (flags) y se notifica al
// listener; la reconexión, que es lenta, se hace desde update() en loop().

#include <Arduino.h>
#include <WiFi.h>
#include <functional>
#include "EventType.h"

class WiFiManager {
public:
    using Listener = std::function<void(EventType)>;

    // Registra la función a la que se avisará de cada evento de WiFi.
    void onEvent(Listener listener) { listener_ = listener; }

    void begin(const char* ssid, const char* password);

    // Debe llamarse a menudo desde loop(): gestiona los reintentos.
    void update();

    bool isConnected() const { return hasIp_; }
    IPAddress getIp() const { return WiFi.localIP(); }
    int getRssi() const { return WiFi.RSSI(); }

private:
    void handleSystemEvent(arduino_event_id_t event, arduino_event_info_t info);
    void emit(EventType type);

    Listener listener_;
    String ssid_;
    String password_;

    volatile bool hasIp_ = false;
    volatile bool everHadIp_ = false;      // Para distinguir IP_OBTAINED de WIFI_RECONNECTED
    volatile bool reconnectPending_ = false;
    volatile unsigned long disconnectedAt_ = 0;

    unsigned long lastAttempt_ = 0;
    unsigned long retryDelay_ = RETRY_MIN_MS;

    static constexpr unsigned long RETRY_MIN_MS = 2000;
    static constexpr unsigned long RETRY_MAX_MS = 30000;
};
