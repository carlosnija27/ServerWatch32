#pragma once
// Almacenamiento persistente en la Flash del ESP32 (LittleFS).
//
//   /servers.json   Servidores registrados
//   /config.json    Configuración del monitor (intervalo, umbral de fallos)
//   /events.jsonl   Historial de incidencias, un evento JSON por línea
//   /events.old.jsonl  Historial anterior (rotación)
//   /index.html, /style.css, /script.js   Dashboard (subido desde data/)
//
// Es otro suscriptor del EventManager: guarda cuando algo cambia
// (SERVER_ADDED, SERVER_REMOVED, CONFIG_CHANGED) y acumula las incidencias.
//
// Para cuidar la Flash (tiene un número limitado de escrituras):
// - Las incidencias se escriben por lotes: cada 10 o cada 60 s como mucho.
// - Solo se guardan las incidencias, no los eventos internos frecuentes.
// - El historial rota al llegar a 32 KB (se conserva el anterior).
// - servers.json solo se reescribe si su contenido cambia.

#include <Arduino.h>
#include <vector>
#include "EventManager.h"
#include "ServerMonitor.h"
#include "CheckScheduler.h"
#include "LogManager.h"

class StorageManager {
public:
    static constexpr size_t MAX_EVENTS_FILE = 32 * 1024;
    static constexpr size_t FLUSH_EVERY = 10;
    static constexpr uint32_t FLUSH_MS = 60000;

    bool begin();
    bool isMounted() const { return mounted_; }

    // Carga al arrancar (antes de crear las tareas).
    bool loadConfig(ServerMonitor& monitor, uint32_t& intervalMs);
    bool loadServers(ServerMonitor& monitor);   // false si no hay archivo
    size_t loadEvents(LogManager& logs);

    void registerHandlers(EventManager& events, ServerMonitor& monitor, CheckScheduler& scheduler);

    // Guarda ya las incidencias pendientes.
    void flushEvents();

    size_t totalBytes() const;
    size_t usedBytes() const;

private:
    void onEvent(const Event& e);
    void saveServers();
    void saveConfig();
    bool writeFile(const char* path, const String& content);

    bool mounted_ = false;
    ServerMonitor* monitor_ = nullptr;
    CheckScheduler* scheduler_ = nullptr;
    std::vector<Event> pending_;
    uint32_t lastFlush_ = 0;
    String lastServersJson_;
};
