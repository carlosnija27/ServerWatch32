#include <Arduino.h>
#include "Log.h"
#include "WiFiManager.h"
#include "ServerMonitor.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "Falta include/secrets.h: copia secrets.example.h y pon tus datos del WiFi"
#include "secrets.example.h"
#endif

#ifndef VM_HOST
#define VM_HOST "192.168.1.10"
#endif

WiFiManager wifi;
ServerMonitor monitor;

// Handler de los eventos de WiFi (Fase 2: solo informa por serie).
// Se ejecuta en la tarea de eventos WiFi: aquí no tocamos el monitor.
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

// Avance de la Fase 5: aquí se publicarán SERVER_DOWN / SERVER_RECOVERED.
void onServerStatusChange(const MonitoredServer& s, ServerStatus anterior) {
    LOG_INFO("%s: %s -> %s", s.getNombre().c_str(), toString(anterior), toString(s.getEstado()));
}

void registrarServidores() {
    // Servicios de la máquina virtual (Fase 3), en la red local.
    monitor.addServer(MonitoredServer(1, "Apache", VM_HOST, 80, CheckType::HTTP, "/health"));
    monitor.addServer(MonitoredServer(2, "SSH", VM_HOST, 22));
    monitor.addServer(MonitoredServer(3, "MySQL", VM_HOST, 3306));

    // Servidores remotos, fuera de nuestra red (por Internet).
    monitor.addServer(MonitoredServer(4, "example.com", "example.com", 443,
                                      CheckType::HTTPS, "/", 5000));
    monitor.addServer(MonitoredServer(5, "DNS Cloudflare", "1.1.1.1", 53,
                                      CheckType::TCP, "/", 5000));
}

void setup() {
    Serial.begin(115200);
    delay(1000);  // Tiempo para abrir el monitor serie (USB CDC del S3)

    LOG_INFO("Iniciando ServerWatch32");
    wifi.onEvent(onWiFiEvent);
    monitor.onStatusChange(onServerStatusChange);
    monitor.setInterval(10000);
    registrarServidores();

    wifi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void loop() {
    static bool teniaRed = false;

    wifi.update();

    bool hayRed = wifi.isConnected();
    if (teniaRed && !hayRed) {
        // Sin WiFi no sabemos el estado de los servidores: no es una caída suya.
        monitor.markAllUnknown();
    }
    if (!teniaRed && hayRed) {
        monitor.requestCheck();  // Comprobar en cuanto volvemos a tener red
    }
    teniaRed = hayRed;

    monitor.update(hayRed);
    delay(10);
}
