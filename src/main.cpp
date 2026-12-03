#include <Arduino.h>

#include "Version.h"
#include "Log.h"
#include "EventManager.h"
#include "WiFiManager.h"
#include "ServerMonitor.h"
#include "CheckScheduler.h"
#include "AlertManager.h"
#include "LogManager.h"
#include "WebManager.h"
#include "StorageManager.h"
#include "TelegramNotifier.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "Falta include/secrets.h: copia secrets.example.h y pon tus datos del WiFi"
#include "secrets.example.h"
#endif

#ifndef VM_HOST
#define VM_HOST "192.168.1.10"
#endif
// Avisos por Telegram (opcionales): sin token ni chat quedan desactivados.
#ifndef TELEGRAM_BOT_TOKEN
#define TELEGRAM_BOT_TOKEN ""
#endif
#ifndef TELEGRAM_CHAT_ID
#define TELEGRAM_CHAT_ID ""
#endif
#ifndef TELEGRAM_AVISAR_LATENCIA
#define TELEGRAM_AVISAR_LATENCIA 0
#endif

EventManager events;
WiFiManager wifi;
ServerMonitor monitor;
CheckScheduler scheduler;
AlertManager alerts;
LogManager logs;
StorageManager storage;
WebManager web({events, monitor, logs, scheduler, wifi});
TelegramNotifier telegram(monitor, wifi);

// ---------------------------------------------------------------------------
// Handlers de main. Cada uno hace una sola cosa y lo registra el EventManager:
// nunca se llaman directamente entre ellos.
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

// CHECK_REQUESTED -> despierta a MonitorTask (no bloquea el event loop).
void onCheckRequested(const Event&) {
    monitor.requestCheck();
}

// Al tener IP: mostrarla, sincronizar la hora y comprobar enseguida.
void onNetworkReady(const Event& e) {
    LOG_INFO("IP: %s", wifi.getIp().toString().c_str());
    LOG_INFO("Panel web: http://%s/", wifi.getIp().toString().c_str());
    if (e.type == EventType::IP_OBTAINED) {
        configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.google.com");
    } else {
        LOG_INFO("Se reanuda la monitorización");
    }
    events.publish(EventType::CHECK_REQUESTED);
}

void onCheckCompleted(const Event& e) {
    LOG_INFO("Ronda completada: %ld de %u en línea", (long)e.value, (unsigned)monitor.count());
}

// ---------------------------------------------------------------------------
// EventTask: el event loop, en su propia tarea de FreeRTOS.
// ---------------------------------------------------------------------------
void eventTask(void*) {
    for (;;) {
        events.processNext(portMAX_DELAY);  // Duerme hasta que haya un evento
    }
}

void registrarServidoresIniciales() {
    auto add = [](const char* nombre, const char* host, uint16_t puerto, CheckType tipo,
                  const char* ruta, uint32_t timeout, uint32_t umbral) {
        ServerConfig c;
        c.nombre = nombre;
        c.host = host;
        c.puerto = puerto;
        c.tipo = tipo;
        c.ruta = ruta;
        c.timeoutMs = timeout;
        c.umbralLatencia = umbral;
        String err;
        if (!monitor.addServer(c, &err)) LOG_ERROR("%s: %s", nombre, err.c_str());
    };
    // Servicios de la máquina virtual (Fase 3), en la red local.
    add("Apache", VM_HOST, 80, CheckType::HTTP, "/health", 3000, 300);
    add("SSH", VM_HOST, 22, CheckType::TCP, "/", 3000, 300);
    add("MySQL", VM_HOST, 3306, CheckType::TCP, "/", 3000, 300);
    // Servidores remotos, fuera de nuestra red (por Internet).
    add("example.com", "example.com", 443, CheckType::HTTPS, "/", 5000, 1500);
    add("DNS Cloudflare", "1.1.1.1", 53, CheckType::TCP, "/", 5000, 300);
}

void setup() {
    Serial.begin(115200);
    delay(1000);  // Tiempo para abrir el monitor serie (USB CDC del S3)
    LOG_INFO("Iniciando ServerWatch32 v%s", SW_VERSION);

    events.begin(32);
    storage.begin();  // Montar LittleFS

    // Suscripciones: aquí se ve el comportamiento del sistema de un vistazo.
    logs.begin(events);    // Todos los eventos -> guardarIncidencia
    alerts.begin(events);  // Caídas, latencia, WiFi -> generarAlerta
    events.subscribe(EventType::TIMER_EXPIRED, onTimerExpired, "onTimerExpired");
    events.subscribe(EventType::CHECK_REQUESTED, onCheckRequested, "onCheckRequested");
    events.subscribe(EventType::IP_OBTAINED, onNetworkReady, "onNetworkReady");
    events.subscribe(EventType::WIFI_RECONNECTED, onNetworkReady, "onNetworkReady");
    events.subscribe(EventType::CHECK_COMPLETED, onCheckCompleted, "onCheckCompleted");
    web.registerHandlers();  // Eventos -> actualizarWeb (WebSockets)
    storage.registerHandlers(events, monitor, scheduler);  // Persistencia
    telegram.begin(events, TELEGRAM_BOT_TOKEN, TELEGRAM_CHAT_ID,
                   TELEGRAM_AVISAR_LATENCIA);  // Caídas y reinicios -> avisarTelegram
    web.setNotifyTest([] { return telegram.enabled() ? (telegram.sendTest() ? 1 : 0) : -1; });

    // Listener de WiFi: traduce sus avisos a eventos publicados en la cola.
    wifi.onEvent([](EventType type) { events.publish(type); });

    // Tareas
    xTaskCreatePinnedToCore(eventTask, "EventTask", 8192, nullptr, 3, nullptr, 1);
    monitor.begin(events, [] { return wifi.isConnected(); });  // Crea MonitorTask

    // Recuperar lo guardado en la Flash (o valores por defecto la primera vez).
    uint32_t intervalo = monitor.getConfig().intervalMs;
    storage.loadConfig(monitor, intervalo);
    if (!storage.loadServers(monitor)) {
        LOG_INFO("Primer arranque: se registran los servidores por defecto");
        registrarServidoresIniciales();
    }
    storage.loadEvents(logs);
    events.publish(EventType::SYSTEM_BOOT, -1, 0, SW_VERSION);
    scheduler.begin(events, intervalo);

    LOG_INFO("Conectando al WiFi...");
    wifi.begin(WIFI_SSID, WIFI_PASSWORD);
    web.begin();  // Después de iniciar el WiFi (necesita la pila de red)
}

// loop() es la tarea "loopTask" de Arduino: aquí solo vigila el WiFi.
void loop() {
    wifi.update();
    vTaskDelay(pdMS_TO_TICKS(100));
}
