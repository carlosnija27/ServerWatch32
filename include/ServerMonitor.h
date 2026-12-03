#pragma once
// Gestiona la lista de servidores y las comprobaciones periódicas.
//
// Fase 4: un temporizador basado en millis() lanza una ronda de comprobaciones
// cada intervalo. Las comprobaciones son bloqueantes; en la Fase 6 se moverán
// a una tarea de FreeRTOS (MonitorTask) para no bloquear el resto del sistema.

#include <Arduino.h>
#include <vector>
#include <functional>
#include "MonitoredServer.h"

class ServerMonitor {
public:
    // Se llama cuando un servidor cambia de estado (anterior -> nuevo).
    // En la Fase 5 servirá para publicar SERVER_DOWN / SERVER_RECOVERED.
    using StatusListener = std::function<void(const MonitoredServer&, ServerStatus anterior)>;

    void onStatusChange(StatusListener listener) { listener_ = listener; }

    MonitoredServer& addServer(const MonitoredServer& server);
    bool removeServer(int id);
    MonitoredServer* findServer(int id);
    const std::vector<MonitoredServer>& getServers() const { return servers_; }
    int nextId() const;

    void setInterval(unsigned long ms) { intervalMs_ = ms; }
    unsigned long getInterval() const { return intervalMs_; }

    // Debe llamarse desde loop(). Solo comprueba si hay red.
    void update(bool redDisponible);

    // Fuerza una ronda en la próxima llamada a update().
    void requestCheck() { checkRequested_ = true; }

    // Marca todos como UNKNOWN (al perder el WiFi no podemos saber su estado).
    void markAllUnknown();

    void checkAll();

private:
    std::vector<MonitoredServer> servers_;
    StatusListener listener_;
    unsigned long intervalMs_ = 10000;
    unsigned long lastCheck_ = 0;
    bool firstCheckDone_ = false;
    bool checkRequested_ = false;
};
