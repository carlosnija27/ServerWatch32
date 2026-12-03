#include "StorageManager.h"
#include "JsonCodec.h"
#include "Log.h"

#include <LittleFS.h>
#include <deque>

static const char* SERVERS_FILE = "/servers.json";
static const char* CONFIG_FILE = "/config.json";
static const char* EVENTS_FILE = "/events.jsonl";
static const char* EVENTS_OLD = "/events.old.jsonl";

bool StorageManager::begin() {
    // true = formatear si no se puede montar (primer arranque).
    mounted_ = LittleFS.begin(true);
    if (mounted_) {
        LOG_INFO("LittleFS: %u KB usados de %u KB", usedBytes() / 1024, totalBytes() / 1024);
    } else {
        LOG_ERROR("No se pudo montar LittleFS: no habrá persistencia");
    }
    return mounted_;
}

size_t StorageManager::totalBytes() const { return mounted_ ? LittleFS.totalBytes() : 0; }
size_t StorageManager::usedBytes() const { return mounted_ ? LittleFS.usedBytes() : 0; }

bool StorageManager::writeFile(const char* path, const String& content) {
    // Escritura segura: primero a un temporal y luego se renombra, para no
    // dejar un archivo a medias si se va la corriente.
    String tmp = String(path) + ".tmp";
    File f = LittleFS.open(tmp, "w");
    if (!f) return false;
    size_t n = f.print(content);
    f.close();
    if (n != content.length()) {
        LittleFS.remove(tmp);
        return false;
    }
    LittleFS.remove(path);
    return LittleFS.rename(tmp, path);
}

// ---------------------------------------------------------------------------
// Carga
// ---------------------------------------------------------------------------

bool StorageManager::loadConfig(ServerMonitor& monitor, uint32_t& intervalMs) {
    if (!mounted_ || !LittleFS.exists(CONFIG_FILE)) return false;
    File f = LittleFS.open(CONFIG_FILE, "r");
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) {
        LOG_WARN("config.json dañado (%s): se usan los valores por defecto", err.c_str());
        return false;
    }
    intervalMs = CheckScheduler::clamp(doc["intervalo"] | intervalMs);
    uint8_t umbral = doc["umbralFallos"] | 3;
    monitor.setFailThreshold(umbral);
    monitor.setIntervalMs(intervalMs);
    LOG_INFO("Configuración cargada: intervalo %lu ms, %u fallos", (unsigned long)intervalMs, umbral);
    return true;
}

bool StorageManager::loadServers(ServerMonitor& monitor) {
    if (!mounted_ || !LittleFS.exists(SERVERS_FILE)) return false;
    File f = LittleFS.open(SERVERS_FILE, "r");
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err || !doc.is<JsonArray>()) {
        LOG_WARN("servers.json dañado: se ignora");
        return false;
    }
    size_t n = 0;
    for (JsonVariantConst v : doc.as<JsonArrayConst>()) {
        ServerConfig c;
        String error;
        if (!json::configFromJson(v, c, error) || !monitor.addServer(c, &error, false)) {
            LOG_WARN("Servidor guardado no válido: %s", error.c_str());
            continue;
        }
        n++;
    }
    LOG_INFO("%u servidores cargados de la Flash", (unsigned)n);
    return true;
}

size_t StorageManager::loadEvents(LogManager& logs) {
    if (!mounted_) return 0;
    // Nos quedamos con las últimas CAPACITY líneas (primero el archivo antiguo).
    std::deque<Event> last;
    for (const char* path : {EVENTS_OLD, EVENTS_FILE}) {
        if (!LittleFS.exists(path)) continue;
        File f = LittleFS.open(path, "r");
        while (f.available()) {
            String line = f.readStringUntil('\n');
            JsonDocument doc;
            Event e;
            if (deserializeJson(doc, line) || !json::eventFromJson(doc, e)) continue;
            e.uptimeMs = 0;  // El uptime de otro arranque no tiene sentido
            last.push_back(e);
            if (last.size() > LogManager::CAPACITY) last.pop_front();
        }
        f.close();
    }
    for (const auto& e : last) logs.restore(e);
    if (!last.empty()) LOG_INFO("%u incidencias recuperadas del historial", (unsigned)last.size());
    return last.size();
}

// ---------------------------------------------------------------------------
// Guardado (handlers de eventos)
// ---------------------------------------------------------------------------

void StorageManager::registerHandlers(EventManager& events, ServerMonitor& monitor, CheckScheduler& scheduler) {
    monitor_ = &monitor;
    scheduler_ = &scheduler;
    lastFlush_ = millis();
    events.subscribeAll([this](const Event& e) { onEvent(e); }, "StorageManager::onEvent");
}

void StorageManager::onEvent(const Event& e) {
    if (!mounted_) return;

    if (e.type == EventType::SERVER_ADDED || e.type == EventType::SERVER_REMOVED) {
        saveServers();
    } else if (e.type == EventType::CONFIG_CHANGED) {
        saveConfig();
    }

    if (isIncident(e.type)) {
        pending_.push_back(e);
    }
    // Escritura por lotes: se aprovecha el final de cada ronda.
    bool lleno = pending_.size() >= FLUSH_EVERY;
    bool tiempo = millis() - lastFlush_ >= FLUSH_MS;
    if (!pending_.empty() && (lleno || (tiempo && e.type == EventType::CHECK_COMPLETED))) {
        flushEvents();
    }
}

void StorageManager::saveServers() {
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (const auto& s : monitor_->snapshot()) json::configToJson(arr.add<JsonObject>(), s.config());
    String out;
    serializeJsonPretty(doc, out);
    if (out == lastServersJson_) return;  // Sin cambios: no gastar escrituras
    if (writeFile(SERVERS_FILE, out)) {
        lastServersJson_ = out;
        LOG_INFO("servers.json guardado (%u servidores)", (unsigned)arr.size());
    } else {
        LOG_ERROR("No se pudo guardar servers.json");
    }
}

void StorageManager::saveConfig() {
    JsonDocument doc;
    doc["intervalo"] = scheduler_->getInterval();
    doc["umbralFallos"] = monitor_->getConfig().failThreshold;
    String out;
    serializeJsonPretty(doc, out);
    if (writeFile(CONFIG_FILE, out)) LOG_INFO("config.json guardado");
}

void StorageManager::flushEvents() {
    lastFlush_ = millis();
    if (!mounted_ || pending_.empty()) return;

    File cur = LittleFS.open(EVENTS_FILE, "r");
    size_t size = cur ? cur.size() : 0;
    if (cur) cur.close();
    if (size > MAX_EVENTS_FILE) {
        LittleFS.remove(EVENTS_OLD);
        LittleFS.rename(EVENTS_FILE, EVENTS_OLD);
        LOG_INFO("Historial rotado (%u bytes)", (unsigned)size);
    }

    File f = LittleFS.open(EVENTS_FILE, "a");
    if (!f) {
        LOG_ERROR("No se pudo abrir el historial");
        return;
    }
    for (const auto& e : pending_) {
        JsonDocument doc;
        JsonObject o = doc.to<JsonObject>();
        json::eventToJson(o, e);
        o.remove("descripcion");  // Se recalcula al leer: ahorra espacio
        o.remove("uptime");
        serializeJson(doc, f);
        f.print('\n');
    }
    f.close();
    pending_.clear();
}
