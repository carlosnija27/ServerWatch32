#include "ServerMonitor.h"
#include "NetUtils.h"
#include "Log.h"

#include <WiFiClient.h>

// La comprobación HTTPS (mbedTLS) necesita bastante pila.
static constexpr uint32_t MONITOR_STACK = 12288;
static constexpr UBaseType_t MONITOR_PRIORITY = 2;

void ServerMonitor::begin(EventManager& events, std::function<bool()> networkUp) {
    events_ = &events;
    networkUp_ = networkUp;
    mutex_ = xSemaphoreCreateRecursiveMutex();
    xTaskCreatePinnedToCore(taskEntry, "MonitorTask", MONITOR_STACK, this,
                            MONITOR_PRIORITY, &task_, 1);
}

void ServerMonitor::requestCheck() {
    if (task_) {
        xTaskNotifyGive(task_);  // Varias peticiones seguidas se agrupan en una ronda
    }
}

// ---------------------------------------------------------------------------
// MonitorTask
// ---------------------------------------------------------------------------

void ServerMonitor::taskEntry(void* arg) {
    auto* self = static_cast<ServerMonitor*>(arg);
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);  // Dormir hasta que nos avisen
        self->runRound();
    }
}

bool ServerMonitor::checkInternet() {
    String host;
    uint16_t port;
    {
        MutexLock lock(mutex_);
        host = config_.refHost;
        port = config_.refPort;
    }
    IPAddress ip;
    if (!ip.fromString(host)) {
        return false;
    }
    WiFiClient client;
    bool ok = client.connect(ip, port, 3000);
    client.stop();
    return ok;
}

void ServerMonitor::runRound() {
    if (!networkUp_()) {
        return;  // Sin WiFi no se comprueba: no queremos falsas caídas
    }
    checking_ = true;

    // 1. ¿Hay salida a Internet?
    bool internet = checkInternet();
    if (internet != internetOk_) {
        internetOk_ = internet;
        events_->publish(internet ? EventType::INTERNET_UP : EventType::INTERNET_DOWN);
    }

    // 2. Copia de las configuraciones (sin mantener el mutex durante la red).
    std::vector<ServerConfig> targets;
    {
        MutexLock lock(mutex_);
        for (const auto& s : servers_) targets.push_back(s.config());
    }

    // 3. Comprobar uno a uno.
    int online = 0;
    for (const auto& cfg : targets) {
        bool remoto = !netutils::isLocalHost(cfg.host.c_str());
        if (remoto && !internet) {
            MutexLock lock(mutex_);
            for (auto& s : servers_) {
                if (s.getId() == cfg.id) s.setEnPausa(true);
            }
            LOG_CHECK("%s: EN PAUSA (sin Internet)", cfg.nombre.c_str());
            continue;
        }

        CheckResult r = MonitoredServer::comprobar(cfg);  // Puede tardar

        if (!networkUp_()) {
            // Se ha caído el WiFi durante la comprobación: el fallo es nuestro,
            // no del servidor. Descartamos el resultado.
            LOG_WARN("WiFi perdido durante la ronda: se descartan los resultados");
            break;
        }

        MutexLock lock(mutex_);
        for (auto& s : servers_) {
            if (s.getId() != cfg.id) continue;  // Puede haberse borrado mientras tanto
            Transition t = s.aplicarResultado(r);

            if (r.ok) {
                online++;
                LOG_CHECK("%s: ONLINE - %lu ms", cfg.nombre.c_str(), (unsigned long)r.latencia);
            } else if (r.error == CheckError::HTTP_ERROR) {
                LOG_CHECK("%s: %s (HTTP %d, fallo %u/%u)", cfg.nombre.c_str(), toString(s.getEstado()),
                          r.codigoHttp, s.getFallos(), config_.failThreshold);
            } else {
                LOG_CHECK("%s: %s (%s, fallo %u/%u)", cfg.nombre.c_str(), toString(s.getEstado()),
                          toString(r.error), s.getFallos(), config_.failThreshold);
            }

            publishTransition(s, t);
            if (r.error == CheckError::DNS_FAILED && t == Transition::BECAME_DOWN) {
                events_->publish(EventType::DNS_FAILED, cfg.id, 0, cfg.host.c_str());
            }
            publishLatency(s);
        }
    }

    rounds_ = rounds_ + 1;
    checking_ = false;
    events_->publish(EventType::CHECK_COMPLETED, -1, online);
}

void ServerMonitor::publishTransition(const MonitoredServer& s, Transition t) {
    const int16_t id = s.getId();
    const char* nombre = s.getNombre().c_str();
    switch (t) {
        case Transition::BECAME_UP:
            events_->publish(EventType::SERVER_UP, id, s.getLatencia(), nombre);
            break;
        case Transition::RECOVERED:
            events_->publish(EventType::SERVER_RECOVERED, id, s.getLatencia(), nombre);
            break;
        case Transition::BECAME_DOWN:
            events_->publish(EventType::SERVER_DOWN, id, s.getUltimoResultado().codigoHttp, nombre);
            break;
        case Transition::SUSPECT:
            LOG_WARN("%s ha fallado: se confirmará tras %u fallos seguidos", nombre, config_.failThreshold);
            break;
        case Transition::FALSE_ALARM:
            LOG_INFO("%s vuelve a responder: falsa alarma evitada", nombre);
            break;
        case Transition::NONE:
            break;
    }
}

void ServerMonitor::publishLatency(MonitoredServer& s) {
    if (s.getEstado() != ServerState::UP) return;
    bool alta = s.getLatencia() > s.getUmbralLatencia();
    if (alta && !s.getLatenciaAlta()) {
        events_->publish(EventType::HIGH_LATENCY, s.getId(), s.getLatencia(), s.getNombre().c_str());
    } else if (!alta && s.getLatenciaAlta()) {
        events_->publish(EventType::LATENCY_NORMAL, s.getId(), s.getLatencia(), s.getNombre().c_str());
    }
    s.setLatenciaAlta(alta);
}

// ---------------------------------------------------------------------------
// Gestión de servidores
// ---------------------------------------------------------------------------

bool ServerMonitor::validate(const ServerConfig& cfg, String& error) {
    if (cfg.nombre.length() == 0 || cfg.nombre.length() > 40) {
        error = "El nombre debe tener entre 1 y 40 caracteres";
        return false;
    }
    if (!netutils::isValidHost(cfg.host.c_str())) {
        error = "Host no válido (usa una IP o un dominio, sin http://)";
        return false;
    }
    if (cfg.puerto == 0) {
        error = "El puerto debe estar entre 1 y 65535";
        return false;
    }
    if (cfg.tipo != CheckType::TCP && (cfg.ruta.length() == 0 || cfg.ruta[0] != '/')) {
        error = "La ruta HTTP debe empezar por /";
        return false;
    }
    if (cfg.timeoutMs < 500 || cfg.timeoutMs > 10000) {
        error = "El timeout debe estar entre 500 y 10000 ms";
        return false;
    }
    return true;
}

bool ServerMonitor::addServer(const ServerConfig& cfgIn, String* error, bool publish) {
    String err;
    if (!validate(cfgIn, err)) {
        if (error) *error = err;
        return false;
    }
    ServerConfig cfg = cfgIn;
    {
        MutexLock lock(mutex_);
        if (servers_.size() >= MAX_SERVERS) {
            if (error) *error = "Se ha alcanzado el máximo de servidores";
            return false;
        }
        if (cfg.id <= 0) cfg.id = nextId();
        for (const auto& s : servers_) {
            if (s.getId() == cfg.id) {
                if (error) *error = "Ya existe un servidor con ese id";
                return false;
            }
        }
        servers_.emplace_back(cfg, config_.failThreshold);
    }
    if (publish) {
        events_->publish(EventType::SERVER_ADDED, cfg.id, cfg.puerto, cfg.nombre.c_str());
    }
    return true;
}

bool ServerMonitor::removeServer(int id) {
    String nombre;
    {
        MutexLock lock(mutex_);
        auto it = servers_.begin();
        for (; it != servers_.end(); ++it) {
            if (it->getId() == id) break;
        }
        if (it == servers_.end()) return false;
        nombre = it->getNombre();
        servers_.erase(it);
    }
    events_->publish(EventType::SERVER_REMOVED, id, 0, nombre.c_str());
    return true;
}

int ServerMonitor::nextId() const {
    MutexLock lock(mutex_);
    int maxId = 0;
    for (const auto& s : servers_) {
        if (s.getId() > maxId) maxId = s.getId();
    }
    return maxId + 1;
}

size_t ServerMonitor::count() const {
    MutexLock lock(mutex_);
    return servers_.size();
}

std::vector<MonitoredServer> ServerMonitor::snapshot() const {
    MutexLock lock(mutex_);
    return servers_;
}

MonitorConfig ServerMonitor::getConfig() const {
    MutexLock lock(mutex_);
    return config_;
}

void ServerMonitor::setFailThreshold(uint8_t n) {
    MutexLock lock(mutex_);
    config_.failThreshold = n < 1 ? 1 : n;
    for (auto& s : servers_) s.setUmbralFallos(config_.failThreshold);
}

void ServerMonitor::setIntervalMs(uint32_t ms) {
    MutexLock lock(mutex_);
    config_.intervalMs = ms;
}
