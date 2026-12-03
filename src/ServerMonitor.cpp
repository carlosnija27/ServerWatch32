#include "ServerMonitor.h"
#include "Log.h"

MonitoredServer& ServerMonitor::addServer(const MonitoredServer& server) {
    servers_.push_back(server);
    const MonitoredServer& s = servers_.back();
    LOG_INFO("Servidor añadido: #%d %s (%s %s:%u)", s.getId(), s.getNombre().c_str(),
             toString(s.getTipo()), s.getHost().c_str(), s.getPuerto());
    return servers_.back();
}

bool ServerMonitor::removeServer(int id) {
    for (auto it = servers_.begin(); it != servers_.end(); ++it) {
        if (it->getId() == id) {
            LOG_INFO("Servidor eliminado: #%d %s", id, it->getNombre().c_str());
            servers_.erase(it);
            return true;
        }
    }
    return false;
}

MonitoredServer* ServerMonitor::findServer(int id) {
    for (auto& s : servers_) {
        if (s.getId() == id) return &s;
    }
    return nullptr;
}

int ServerMonitor::nextId() const {
    int maxId = 0;
    for (const auto& s : servers_) {
        if (s.getId() > maxId) maxId = s.getId();
    }
    return maxId + 1;
}

void ServerMonitor::update(bool redDisponible) {
    if (!redDisponible) {
        return;
    }
    unsigned long now = millis();
    if (checkRequested_ || !firstCheckDone_ || now - lastCheck_ >= intervalMs_) {
        checkRequested_ = false;
        firstCheckDone_ = true;
        lastCheck_ = now;
        checkAll();
    }
}

void ServerMonitor::markAllUnknown() {
    for (auto& s : servers_) {
        s.marcarDesconocido();
    }
}

void ServerMonitor::checkAll() {
    for (auto& s : servers_) {
        ServerStatus anterior = s.getEstado();
        bool ok = s.comprobarEstado();

        if (ok) {
            if (s.getTipo() == CheckType::TCP) {
                LOG_CHECK("%s: ONLINE - %lu ms", s.getNombre().c_str(), s.getLatencia());
            } else {
                LOG_CHECK("%s: ONLINE - %lu ms (HTTP %d)", s.getNombre().c_str(),
                          s.getLatencia(), s.getUltimoCodigoHttp());
            }
        } else if (s.getUltimoError() == CheckError::HTTP_ERROR) {
            LOG_CHECK("%s: OFFLINE (HTTP %d)", s.getNombre().c_str(), s.getUltimoCodigoHttp());
        } else {
            LOG_CHECK("%s: OFFLINE (%s)", s.getNombre().c_str(), toString(s.getUltimoError()));
        }

        if (s.getEstado() != anterior && listener_) {
            listener_(s, anterior);
        }
    }
}
