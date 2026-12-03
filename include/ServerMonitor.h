#pragma once
// Gestiona la lista de servidores y las comprobaciones.
//
// Es un "listener": observa los servidores y, cuando detecta un cambio,
// publica el evento correspondiente (SERVER_DOWN, SERVER_RECOVERED...).
//
// Fase 6 - concurrencia:
// - Las comprobaciones se hacen en su propia tarea de FreeRTOS (MonitorTask),
//   que duerme hasta que alguien llama a requestCheck() (lo hace el handler
//   de CHECK_REQUESTED). Así el event loop nunca se bloquea.
// - La lista de servidores la pueden tocar varias tareas (monitor, web...),
//   así que está protegida por un mutex. Durante la comprobación de red NO se
//   tiene el mutex: se trabaja con una copia de la configuración.
// - Antes de cada ronda se comprueba un host de referencia para distinguir
//   "no hay Internet" de "los servidores remotos están caídos".

#include <Arduino.h>
#include <vector>
#include <functional>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "MonitoredServer.h"
#include "EventManager.h"

struct MonitorConfig {
    uint32_t intervalMs = 10000;   // Cada cuánto se comprueba
    uint8_t failThreshold = 3;     // Fallos seguidos para declarar caída
    String refHost = "1.1.1.1";    // Referencia para saber si hay Internet
    uint16_t refPort = 53;
};

class ServerMonitor {
public:
    static constexpr size_t MAX_SERVERS = 20;

    // networkUp: función que indica si hay WiFi (inyectada para no depender
    // directamente de WiFiManager).
    void begin(EventManager& events, std::function<bool()> networkUp);

    // Despierta a MonitorTask para hacer una ronda (no bloquea).
    void requestCheck();

    // Gestión de servidores (seguras entre tareas).
    // publish=false al cargar de la Flash (no es un alta nueva).
    bool addServer(const ServerConfig& cfg, String* error = nullptr, bool publish = true);
    bool removeServer(int id);
    int nextId() const;
    size_t count() const;

    // Copia de la lista para consultarla sin bloquear al monitor.
    std::vector<MonitoredServer> snapshot() const;

    MonitorConfig getConfig() const;
    void setFailThreshold(uint8_t n);
    void setIntervalMs(uint32_t ms);

    bool isChecking() const { return checking_; }
    bool internetOk() const { return internetOk_; }
    uint32_t rounds() const { return rounds_; }

    // Valida una configuración introducida por el usuario.
    static bool validate(const ServerConfig& cfg, String& error);

private:
    static void taskEntry(void* arg);
    void runRound();
    bool checkInternet();
    void publishTransition(const MonitoredServer& s, Transition t);
    void publishLatency(MonitoredServer& s);

    EventManager* events_ = nullptr;
    std::function<bool()> networkUp_;
    std::vector<MonitoredServer> servers_;
    MonitorConfig config_;
    mutable SemaphoreHandle_t mutex_ = nullptr;
    TaskHandle_t task_ = nullptr;

    volatile bool checking_ = false;
    volatile bool internetOk_ = true;
    volatile uint32_t rounds_ = 0;
};

// Bloqueo RAII del mutex: se libera solo al salir del bloque.
class MutexLock {
public:
    explicit MutexLock(SemaphoreHandle_t m) : m_(m) { xSemaphoreTakeRecursive(m_, portMAX_DELAY); }
    ~MutexLock() { xSemaphoreGiveRecursive(m_); }
private:
    SemaphoreHandle_t m_;
};
