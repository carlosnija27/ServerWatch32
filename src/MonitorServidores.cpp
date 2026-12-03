#include "MonitorServidores.h"
#include "UtilRed.h"
#include "Registro.h"

#include <WiFiClient.h>

// La comprobación HTTPS (mbedTLS) necesita bastante pila.
static constexpr uint32_t PILA_MONITOR = 12288;
static constexpr UBaseType_t PRIORIDAD_MONITOR = 2;

// Crea el mutex y la tarea TareaMonitor, que duerme hasta que se le pide una ronda.
void MonitorServidores::iniciar(GestorEventos& eventos, std::function<bool()> hayRed) {
    eventos_ = &eventos;
    hayRed_ = hayRed;
    mutex_ = xSemaphoreCreateRecursiveMutex();
    xTaskCreatePinnedToCore(entradaTarea, "TareaMonitor", PILA_MONITOR, this,
                            PRIORIDAD_MONITOR, &tarea_, 1);
}

// Despierta a TareaMonitor con una notificación de FreeRTOS. Vuelve enseguida:
// la ronda se hace en la otra tarea y no bloquea el bucle de eventos.
void MonitorServidores::solicitarComprobacion() {
    if (tarea_) {
        xTaskNotifyGive(tarea_);  // Varias peticiones seguidas se agrupan en una ronda
    }
}

// ---------------------------------------------------------------------------
// TareaMonitor
// ---------------------------------------------------------------------------

// Bucle de TareaMonitor: espera una notificación y hace una ronda.
void MonitorServidores::entradaTarea(void* arg) {
    auto* self = static_cast<MonitorServidores*>(arg);
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);  // Dormir hasta que nos avisen
        self->ejecutarRonda();
    }
}

// Comprueba la salida a Internet contra el host de referencia (1.1.1.1:53)
// y publica INTERNET_CAIDO o INTERNET_RECUPERADO solo cuando cambia.
bool MonitorServidores::comprobarInternet() {
    String host;
    uint16_t port;
    {
        BloqueoMutex bloqueo(mutex_);
        host = config_.hostReferencia;
        port = config_.puertoReferencia;
    }
    IPAddress ip;
    if (!ip.fromString(host)) {
        return false;
    }
    WiFiClient cliente;
    bool ok = cliente.connect(ip, port, 3000);
    cliente.stop();
    return ok;
}

// Una ronda: comprueba Internet y después cada servidor. Las comprobaciones
// (lentas, de red) se hacen sobre una copia sin tener el mutex; solo se
// bloquea para aplicar los resultados.
void MonitorServidores::ejecutarRonda() {
    if (!hayRed_()) {
        return;  // Sin WiFi no se comprueba: no queremos falsas caídas
    }
    comprobando_ = true;

    // 1. ¿Hay salida a Internet?
    bool internet = comprobarInternet();
    if (internet != hayInternet_) {
        hayInternet_ = internet;
        eventos_->publicar(internet ? TipoEvento::INTERNET_RECUPERADO : TipoEvento::INTERNET_CAIDO);
    }

    // 2. Copia de las configuraciones (sin mantener el mutex durante la red).
    std::vector<ConfigServidor> destinos;
    {
        BloqueoMutex bloqueo(mutex_);
        for (const auto& s : servidores_) destinos.push_back(s.config());
    }

    // 3. Comprobar uno a uno.
    int online = 0;
    for (const auto& cfg : destinos) {
        bool remoto = !utilred::esHostLocal(cfg.host.c_str());
        if (remoto && !internet) {
            BloqueoMutex bloqueo(mutex_);
            for (auto& s : servidores_) {
                if (s.getId() == cfg.id) s.setEnPausa(true);
            }
            LOG_COMPROB("%s: EN PAUSA (sin Internet)", cfg.nombre.c_str());
            continue;
        }

        ResultadoComprobacion r = ServidorMonitorizado::comprobar(cfg);  // Puede tardar

        if (!hayRed_()) {
            // Se ha caído el WiFi durante la comprobación: el fallo es nuestro,
            // no del servidor. Descartamos el resultado.
            LOG_AVISO("WiFi perdido durante la ronda: se descartan los resultados");
            break;
        }

        BloqueoMutex bloqueo(mutex_);
        for (auto& s : servidores_) {
            if (s.getId() != cfg.id) continue;  // Puede haberse borrado mientras tanto
            Transicion t = s.aplicarResultado(r);

            if (r.ok) {
                online++;
                LOG_COMPROB("%s: EN_LINEA - %lu ms", cfg.nombre.c_str(), (unsigned long)r.latencia);
            } else if (r.error == ErrorComprobacion::ERROR_HTTP) {
                LOG_COMPROB("%s: %s (HTTP %d, fallo %u/%u)", cfg.nombre.c_str(), aTexto(s.getEstado()),
                          r.codigoHttp, s.getFallos(), config_.umbralFallos);
            } else {
                LOG_COMPROB("%s: %s (%s, fallo %u/%u)", cfg.nombre.c_str(), aTexto(s.getEstado()),
                          aTexto(r.error), s.getFallos(), config_.umbralFallos);
            }

            publicarTransicion(s, t);
            if (r.error == ErrorComprobacion::DNS_FALLIDO && t == Transicion::PASA_A_CAIDO) {
                eventos_->publicar(TipoEvento::DNS_FALLIDO, cfg.id, 0, cfg.host.c_str());
            }
            publicarLatencia(s);
        }
    }

    rondas_ = rondas_ + 1;
    comprobando_ = false;
    eventos_->publicar(TipoEvento::COMPROBACION_COMPLETADA, -1, online);
}

// Traduce la transición de la máquina de estados a un evento.
void MonitorServidores::publicarTransicion(const ServidorMonitorizado& s, Transicion t) {
    const int16_t id = s.getId();
    const char* nombre = s.getNombre().c_str();
    switch (t) {
        case Transicion::PASA_A_EN_LINEA:
            eventos_->publicar(TipoEvento::SERVIDOR_EN_LINEA, id, s.getLatencia(), nombre);
            break;
        case Transicion::RECUPERADO:
            eventos_->publicar(TipoEvento::SERVIDOR_RECUPERADO, id, s.getLatencia(), nombre);
            break;
        case Transicion::PASA_A_CAIDO:
            eventos_->publicar(TipoEvento::SERVIDOR_CAIDO, id, s.getUltimoResultado().codigoHttp, nombre);
            break;
        case Transicion::SOSPECHA:
            LOG_AVISO("%s ha fallado: se confirmará tras %u fallos seguidos", nombre, config_.umbralFallos);
            break;
        case Transicion::FALSA_ALARMA:
            LOG_INFO("%s vuelve a responder: falsa alarma evitada", nombre);
            break;
        case Transicion::NINGUNA:
            break;
    }
}

// Publica LATENCIA_ALTA o LATENCIA_NORMAL solo cuando se cruza el umbral.
void MonitorServidores::publicarLatencia(ServidorMonitorizado& s) {
    if (s.getEstado() != EstadoServidor::EN_LINEA) return;
    bool alta = s.getLatencia() > s.getUmbralLatencia();
    if (alta && !s.getLatenciaAlta()) {
        eventos_->publicar(TipoEvento::LATENCIA_ALTA, s.getId(), s.getLatencia(), s.getNombre().c_str());
    } else if (!alta && s.getLatenciaAlta()) {
        eventos_->publicar(TipoEvento::LATENCIA_NORMAL, s.getId(), s.getLatencia(), s.getNombre().c_str());
    }
    s.setLatenciaAlta(alta);
}

// ---------------------------------------------------------------------------
// Gestión de servidores
// ---------------------------------------------------------------------------

// Valida una configuración antes de aceptarla (API o archivo).
bool MonitorServidores::validar(const ConfigServidor& cfg, String& error) {
    if (cfg.nombre.length() == 0 || cfg.nombre.length() > 40) {
        error = "El nombre debe tener entre 1 y 40 caracteres";
        return false;
    }
    if (!utilred::esHostValido(cfg.host.c_str())) {
        error = "Host no válido (usa una IP o un dominio, sin http://)";
        return false;
    }
    if (cfg.puerto == 0) {
        error = "El puerto debe estar entre 1 y 65535";
        return false;
    }
    if (cfg.tipo != TipoComprobacion::TCP && (cfg.ruta.length() == 0 || cfg.ruta[0] != '/')) {
        error = "La ruta HTTP debe empezar por /";
        return false;
    }
    if (cfg.timeoutMs < 500 || cfg.timeoutMs > 10000) {
        error = "El timeout debe estar entre 500 y 10000 ms";
        return false;
    }
    return true;
}

// Añade un servidor (con un id nuevo si no trae uno) y publica SERVIDOR_ANADIDO.
bool MonitorServidores::anadirServidor(const ConfigServidor& cfgEntrada, String* error, bool publicar) {
    String err;
    if (!validar(cfgEntrada, err)) {
        if (error) *error = err;
        return false;
    }
    ConfigServidor cfg = cfgEntrada;
    {
        BloqueoMutex bloqueo(mutex_);
        if (servidores_.size() >= MAX_SERVIDORES) {
            if (error) *error = "Se ha alcanzado el máximo de servidores";
            return false;
        }
        if (cfg.id <= 0) cfg.id = siguienteId();
        for (const auto& s : servidores_) {
            if (s.getId() == cfg.id) {
                if (error) *error = "Ya existe un servidor con ese id";
                return false;
            }
        }
        servidores_.emplace_back(cfg, config_.umbralFallos);
    }
    if (publicar) {
        eventos_->publicar(TipoEvento::SERVIDOR_ANADIDO, cfg.id, cfg.puerto, cfg.nombre.c_str());
    }
    return true;
}

// Quita un servidor por su id y publica SERVIDOR_ELIMINADO.
bool MonitorServidores::eliminarServidor(int id) {
    String nombre;
    {
        BloqueoMutex bloqueo(mutex_);
        auto it = servidores_.begin();
        for (; it != servidores_.end(); ++it) {
            if (it->getId() == id) break;
        }
        if (it == servidores_.end()) return false;
        nombre = it->getNombre();
        servidores_.erase(it);
    }
    eventos_->publicar(TipoEvento::SERVIDOR_ELIMINADO, id, 0, nombre.c_str());
    return true;
}

// Primer id libre: el mayor actual más uno.
int MonitorServidores::siguienteId() const {
    BloqueoMutex bloqueo(mutex_);
    int idMaximo = 0;
    for (const auto& s : servidores_) {
        if (s.getId() > idMaximo) idMaximo = s.getId();
    }
    return idMaximo + 1;
}

// Número de servidores vigilados.
size_t MonitorServidores::cantidad() const {
    BloqueoMutex bloqueo(mutex_);
    return servidores_.size();
}

// Copia de todos los servidores, para leerlos desde otras tareas sin riesgo.
std::vector<ServidorMonitorizado> MonitorServidores::instantanea() const {
    BloqueoMutex bloqueo(mutex_);
    return servidores_;
}

// Copia de la configuración actual del monitor.
ConfigMonitor MonitorServidores::getConfig() const {
    BloqueoMutex bloqueo(mutex_);
    return config_;
}

// Cambia los fallos seguidos necesarios para declarar una caída.
void MonitorServidores::setUmbralFallos(uint8_t n) {
    BloqueoMutex bloqueo(mutex_);
    config_.umbralFallos = n < 1 ? 1 : n;
    for (auto& s : servidores_) s.setUmbralFallos(config_.umbralFallos);
}

// Guarda el intervalo entre rondas (el temporizador lo cambia el planificador).
void MonitorServidores::setIntervaloMs(uint32_t ms) {
    BloqueoMutex bloqueo(mutex_);
    config_.intervaloMs = ms;
}
