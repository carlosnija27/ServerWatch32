#include "JsonCodec.h"
#include "LogManager.h"

namespace json {

void configToJson(JsonObject o, const ServerConfig& c) {
    o["id"] = c.id;
    o["nombre"] = c.nombre;
    o["host"] = c.host;
    o["puerto"] = c.puerto;
    o["tipo"] = toString(c.tipo);
    if (c.tipo != CheckType::TCP) o["ruta"] = c.ruta;
    o["timeout"] = c.timeoutMs;
    o["umbralLatencia"] = c.umbralLatencia;
}

void serverToJson(JsonObject o, const MonitoredServer& s, bool history) {
    configToJson(o, s.config());
    // Compatibilidad con el formato de la hoja de ruta: "ip" = host.
    o["ip"] = s.getHost();
    o["remoto"] = s.esRemoto();
    o["estado"] = s.getEnPausa() ? "PAUSED" : toString(s.getEstado());
    o["fallos"] = s.getFallos();

    const CheckResult& r = s.getUltimoResultado();
    if (r.ok) o["latencia"] = r.latencia; else o["latencia"] = nullptr;
    if (!r.ok && r.error != CheckError::NONE) o["error"] = toString(r.error);
    if (r.codigoHttp) o["codigoHttp"] = r.codigoHttp;
    o["latenciaAlta"] = s.getLatenciaAlta();
    o["ultimaComprobacion"] = s.getUltimaComprobacion();

    if (history) {
        uint16_t h[MonitoredServer::HISTORY];
        size_t n = s.getHistorial(h, MonitoredServer::HISTORY);
        JsonArray a = o["historial"].to<JsonArray>();
        for (size_t i = 0; i < n; i++) {
            if (h[i] == MonitoredServer::HISTORY_FAIL) a.add(nullptr); else a.add(h[i]);
        }
    }
}

bool configFromJson(JsonVariantConst v, ServerConfig& c, String& error) {
    if (!v.is<JsonObjectConst>()) {
        error = "Se esperaba un objeto JSON";
        return false;
    }
    if (!v["nombre"].is<const char*>() || !v["host"].is<const char*>()) {
        error = "Faltan los campos 'nombre' y 'host'";
        return false;
    }
    if (!v["puerto"].is<long>()) {
        error = "El puerto debe ser un número";
        return false;
    }
    long puerto = v["puerto"].as<long>();
    if (puerto < 1 || puerto > 65535) {
        error = "El puerto debe estar entre 1 y 65535";
        return false;
    }

    c.id = v["id"] | 0;
    c.nombre = v["nombre"].as<const char*>();
    c.nombre.trim();
    c.host = v["host"].as<const char*>();
    c.host.trim();
    c.puerto = static_cast<uint16_t>(puerto);

    String tipo = v["tipo"] | "TCP";
    if (!parseCheckType(tipo, c.tipo)) {
        error = "Tipo no válido (TCP, HTTP o HTTPS)";
        return false;
    }
    c.ruta = v["ruta"] | "/";
    long timeout = v["timeout"] | 3000L;
    long umbral = v["umbralLatencia"] | 500L;
    if (timeout < 0 || umbral < 1) {
        error = "Valores de timeout o umbral no válidos";
        return false;
    }
    c.timeoutMs = static_cast<uint32_t>(timeout);
    c.umbralLatencia = static_cast<uint32_t>(umbral);
    return true;
}

void eventToJson(JsonObject o, const Event& e) {
    o["tipo"] = toString(e.type);
    o["uptime"] = e.uptimeMs;
    o["hora"] = e.epoch;
    if (e.serverId >= 0) o["servidor"] = e.serverId;
    o["valor"] = e.value;
    o["texto"] = e.text;
    o["descripcion"] = LogManager::describe(e);
}

bool eventFromJson(JsonVariantConst v, Event& e) {
    const char* tipo = v["tipo"];
    if (!tipo) return false;
    for (uint8_t i = 0; i < static_cast<uint8_t>(EventType::COUNT); i++) {
        EventType t = static_cast<EventType>(i);
        if (strcmp(tipo, toString(t)) == 0) {
            e = Event{};
            e.type = t;
            e.uptimeMs = v["uptime"] | 0UL;
            e.epoch = v["hora"] | 0UL;
            e.serverId = v["servidor"] | -1;
            e.value = v["valor"] | 0L;
            strlcpy(e.text, v["texto"] | "", sizeof(e.text));
            return true;
        }
    }
    return false;
}

}  // namespace json
