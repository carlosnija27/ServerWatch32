#include <Arduino.h>
#include <freertos/timers.h>

#include "Version.h"
#include "Log.h"
#include "EventManager.h"
#include "WiFiManager.h"
#include "ServerMonitor.h"
#include "AlertManager.h"
#include "LogManager.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "Falta include/secrets.h: copia secrets.example.h y pon tus datos del WiFi"
#include "secrets.example.h"
#endif

#ifndef VM_HOST
#define VM_HOST "192.168.1.10"
#endif

static constexpr uint32_t CHECK_INTERVAL_MS = 10000;

EventManager events;
WiFiManager wifi;
ServerMonitor monitor;
AlertManager alerts;
LogManager logs;
TimerHandle_t checkTimer;

// ---------------------------------------------------------------------------
// Handlers propios de main. Cada uno hace una sola cosa y lo registra el
// EventManager: nunca se llaman directamente entre ellos.
// ---------------------------------------------------------------------------

// TIMER_EXPIRED -> CHECK_REQUESTED (solo si hay red: sin WiFi no tiene
// sentido comprobar y daríamos falsas caídas).
void onTimerExpired(const Event&) {
    if (wifi.isConnected()) {
        events.publish(EventType::CHECK_REQUESTED);
    } else {
        LOG_WARN("Sin WiFi: se omite la comprobación periódica");
    }
}

// CHECK_REQUESTED -> ronda de comprobaciones.
void onCheckRequested(const Event&) {
    monitor.checkAll();
}

// Al tener IP: mostrarla, sincronizar la hora y comprobar enseguida.
void onNetworkReady(const Event& e) {
    LOG_INFO("IP: %s", wifi.getIp().toString().c_str());
    if (e.type == EventType::IP_OBTAINED) {
        configTime(0, 0, "pool.ntp.org", "time.google.com");
        setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);  // Hora de España peninsular
        tzset();
    } else {
        LOG_INFO("Se reanuda la monitorización");
    }
    events.publish(EventType::CHECK_REQUESTED);
}

// Callback del temporizador de FreeRTOS: solo publica el evento.
void checkTimerCallback(TimerHandle_t) {
    events.publish(EventType::TIMER_EXPIRED);
}

void registrarServidores() {
    // Servicios de la máquina virtual (Fase 3), en la red local.
    monitor.addServer(MonitoredServer(1, "Apache", VM_HOST, 80, CheckType::HTTP, "/health"));
    monitor.addServer(MonitoredServer(2, "SSH", VM_HOST, 22));
    monitor.addServer(MonitoredServer(3, "MySQL", VM_HOST, 3306));

    // Servidores remotos, fuera de nuestra red (por Internet).
    MonitoredServer web(4, "example.com", "example.com", 443, CheckType::HTTPS, "/", 5000);
    web.setUmbralLatencia(1500);  // HTTPS por Internet: el TLS añade tiempo
    monitor.addServer(web);
    MonitoredServer dns(5, "DNS Cloudflare", "1.1.1.1", 53, CheckType::TCP, "/", 5000);
    dns.setUmbralLatencia(300);
    monitor.addServer(dns);
}

void setup() {
    Serial.begin(115200);
    delay(1000);  // Tiempo para abrir el monitor serie (USB CDC del S3)
    LOG_INFO("Iniciando ServerWatch32 v%s", SW_VERSION);

    events.begin(32);

    // Suscripciones: aquí se ve todo el comportamiento del sistema de un vistazo.
    logs.begin(events);    // Todos los eventos -> guardarIncidencia
    alerts.begin(events);  // Caídas, latencia, WiFi -> generarAlerta
    monitor.begin(events);
    events.subscribe(EventType::TIMER_EXPIRED, onTimerExpired, "onTimerExpired");
    events.subscribe(EventType::CHECK_REQUESTED, onCheckRequested, "onCheckRequested");
    events.subscribe(EventType::IP_OBTAINED, onNetworkReady, "onNetworkReady");
    events.subscribe(EventType::WIFI_RECONNECTED, onNetworkReady, "onNetworkReady");

    // Listener de WiFi: traduce sus avisos a eventos publicados en la cola.
    wifi.onEvent([](EventType type) { events.publish(type); });

    registrarServidores();

    checkTimer = xTimerCreate("checkTimer", pdMS_TO_TICKS(CHECK_INTERVAL_MS), pdTRUE,
                              nullptr, checkTimerCallback);
    xTimerStart(checkTimer, 0);

    LOG_INFO("Conectando al WiFi...");
    wifi.begin(WIFI_SSID, WIFI_PASSWORD);
}

// Event loop: atiende la reconexión WiFi y procesa la cola de eventos.
void loop() {
    wifi.update();
    events.processNext(pdMS_TO_TICKS(50));
}
