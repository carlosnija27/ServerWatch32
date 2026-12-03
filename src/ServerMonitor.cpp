#include "ServerMonitor.h"
#include "Log.h"

void ServerMonitor::begin(EventManager& events) {
    events_ = &events;
}

MonitoredServer& ServerMonitor::addServer(const MonitoredServer& server) {
    servers_.push_back(server);
    MonitoredServer& s = servers_.back();
    if (events_) {
        events_->publish(EventType::SERVER_ADDED, s.getId(), s.getPuerto(), s.getNombre().c_str());
    }
    return s;
}

bool ServerMonitor::removeServer(int id) {
    for (auto it = servers_.begin(); it != servers_.end(); ++it) {
        if (it->getId() == id) {
            if (events_) {
                events_->publish(EventType::SERVER_REMOVED, id, 0, it->getNombre().c_str());
            }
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

void ServerMonitor::checkAll() {
    int online = 0;
    for (auto& s : servers_) {
        ServerStatus anterior = s.getEstado();
        bool ok = s.comprobarEstado();

        if (ok) {
            online++;
            LOG_CHECK("%s: ONLINE - %lu ms", s.getNombre().c_str(), s.getLatencia());
        } else if (s.getUltimoError() == CheckError::HTTP_ERROR) {
            LOG_CHECK("%s: OFFLINE (HTTP %d)", s.getNombre().c_str(), s.getUltimoCodigoHttp());
        } else {
            LOG_CHECK("%s: OFFLINE (%s)", s.getNombre().c_str(), toString(s.getUltimoError()));
        }

        publicarCambios(s, anterior);
    }
    if (events_) {
        events_->publish(EventType::CHECK_COMPLETED, -1, online);
    }
}

void ServerMonitor::publicarCambios(MonitoredServer& s, ServerStatus anterior) {
    if (!events_) return;
    const int16_t id = s.getId();
    const char* nombre = s.getNombre().c_str();
    const ServerStatus actual = s.getEstado();

    if (actual == ServerStatus::ONLINE && anterior != ServerStatus::ONLINE) {
        EventType t = anterior == ServerStatus::OFFLINE ? EventType::SERVER_RECOVERED
                                                        : EventType::SERVER_UP;
        events_->publish(t, id, s.getLatencia(), nombre);
    } else if (actual == ServerStatus::OFFLINE && anterior != ServerStatus::OFFLINE) {
        events_->publish(EventType::SERVER_DOWN, id, 0, nombre);
    }

    if (actual == ServerStatus::OFFLINE && s.getUltimoError() == CheckError::DNS_FAILED) {
        events_->publish(EventType::DNS_FAILED, id, 0, s.getHost().c_str());
    }

    // Latencia: se avisa al cruzar el umbral, no en cada comprobación.
    bool alta = actual == ServerStatus::ONLINE && s.getLatencia() > s.getUmbralLatencia();
    if (alta && !s.getLatenciaAlta()) {
        events_->publish(EventType::HIGH_LATENCY, id, s.getLatencia(), nombre);
    } else if (!alta && s.getLatenciaAlta() && actual == ServerStatus::ONLINE) {
        events_->publish(EventType::LATENCY_NORMAL, id, s.getLatencia(), nombre);
    }
    if (actual == ServerStatus::ONLINE) {
        s.setLatenciaAlta(alta);
    }
}
