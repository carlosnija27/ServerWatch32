#pragma once
// Gestiona la lista de servidores y las comprobaciones.
//
// Es un "listener": observa los servidores y, cuando detecta un cambio,
// publica el evento correspondiente (SERVER_DOWN, SERVER_RECOVERED...).
// No sabe quién atenderá esos eventos: eso lo decide el EventManager.
//
// Fase 5: la ronda de comprobaciones la lanza el handler de CHECK_REQUESTED
// y se ejecuta dentro del event loop (bloqueante). En la Fase 6 pasará a su
// propia tarea de FreeRTOS.

#include <Arduino.h>
#include <vector>
#include "MonitoredServer.h"
#include "EventManager.h"

class ServerMonitor {
public:
    void begin(EventManager& events);

    MonitoredServer& addServer(const MonitoredServer& server);
    bool removeServer(int id);
    MonitoredServer* findServer(int id);
    const std::vector<MonitoredServer>& getServers() const { return servers_; }
    int nextId() const;

    void checkAll();

private:
    void publicarCambios(MonitoredServer& s, ServerStatus anterior);

    EventManager* events_ = nullptr;
    std::vector<MonitoredServer> servers_;
};
