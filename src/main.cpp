#include <Arduino.h>
#include "Log.h"
#include "WiFiManager.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "Falta include/secrets.h: copia secrets.example.h y pon tus datos del WiFi"
#include "secrets.example.h"
#endif

WiFiManager wifi;

// Handler de los eventos de WiFi (Fase 2: solo informa por serie).
// En la Fase 5 esto pasará a estar suscrito a través del EventManager.
void onWiFiEvent(EventType type) {
    LOG_EVENT("%s", toString(type));

    switch (type) {
        case EventType::IP_OBTAINED:
            LOG_INFO("IP: %s", wifi.getIp().toString().c_str());
            break;
        case EventType::WIFI_DISCONNECTED:
            LOG_WARN("Sin WiFi: se pausa la monitorización y se inicia la reconexión");
            break;
        case EventType::WIFI_RECONNECTED:
            LOG_INFO("IP: %s - se reanuda la monitorización", wifi.getIp().toString().c_str());
            break;
        default:
            break;
    }
}

void setup() {
    Serial.begin(115200);
    delay(1000);  // Tiempo para abrir el monitor serie (USB CDC del S3)

    LOG_INFO("Iniciando ServerWatch32");
    wifi.onEvent(onWiFiEvent);
    wifi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void loop() {
    wifi.update();
    delay(10);
}
