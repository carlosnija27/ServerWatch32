#include "CodecJson.h"
#include "GestorRegistro.h"

// Conversión entre los objetos del firmware y JSON (ArduinoJson 7).
// Se usa en la API REST, en los mensajes del WebSocket y en los archivos de
// LittleFS, así el formato es el mismo en todas partes.
namespace json {

// Configuración de un servidor: lo que se guarda en servidores.json.
void configAJson(JsonObject o, const ConfigServidor& c) {
    o["id"] = c.id;
    o["nombre"] = c.nombre;
    o["host"] = c.host;
    o["puerto"] = c.puerto;
    o["tipo"] = aTexto(c.tipo);
    if (c.tipo != TipoComprobacion::TCP) o["ruta"] = c.ruta;
    o["timeout"] = c.timeoutMs;
    o["umbralLatencia"] = c.umbralLatencia;
}

// Estado completo de un servidor para la API y el dashboard: su configuración,
// el estado actual, la última latencia y, si se pide, el historial.
void servidorAJson(JsonObject o, const ServidorMonitorizado& s, bool conHistorial) {
    configAJson(o, s.config());
    // Compatibilidad con el formato de la hoja de ruta: "ip" = host.
    o["ip"] = s.getHost();
    o["remoto"] = s.esRemoto();
    o["estado"] = s.getEnPausa() ? "EN_PAUSA" : aTexto(s.getEstado());
    o["fallos"] = s.getFallos();

    const ResultadoComprobacion& r = s.getUltimoResultado();
    // Si la última comprobación falló no hay latencia: se envía null.
    if (r.ok) o["latencia"] = r.latencia; else o["latencia"] = nullptr;
    if (!r.ok && r.error != ErrorComprobacion::NINGUNO) o["error"] = aTexto(r.error);
    if (r.codigoHttp) o["codigoHttp"] = r.codigoHttp;
    o["latenciaAlta"] = s.getLatenciaAlta();
    o["ultimaComprobacion"] = s.getUltimaComprobacion();

    if (conHistorial) {
        uint16_t h[ServidorMonitorizado::HISTORIAL];
        size_t n = s.getHistorial(h, ServidorMonitorizado::HISTORIAL);
        // Las comprobaciones fallidas se envían como null (huecos en la gráfica).
        JsonArray a = o["historial"].to<JsonArray>();
        for (size_t i = 0; i < n; i++) {
            if (h[i] == ServidorMonitorizado::HISTORIAL_FALLO) a.add(nullptr); else a.add(h[i]);
        }
    }
}

// Lee y valida un servidor recibido por la API o leído de la Flash.
// Si algo no es válido devuelve false y explica el motivo en 'error'.
bool configDesdeJson(JsonVariantConst v, ConfigServidor& c, String& error) {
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

    // El operador | de ArduinoJson da un valor por defecto si falta el campo.
    c.id = v["id"] | 0;
    c.nombre = v["nombre"].as<const char*>();
    c.nombre.trim();
    c.host = v["host"].as<const char*>();
    c.host.trim();
    c.puerto = static_cast<uint16_t>(puerto);

    String tipo = v["tipo"] | "TCP";
    if (!analizarTipoComprobacion(tipo, c.tipo)) {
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

// Evento -> JSON (API, WebSocket y eventos.jsonl).
void eventoAJson(JsonObject o, const Evento& e) {
    o["tipo"] = aTexto(e.tipo);
    o["uptime"] = e.uptimeMs;
    o["hora"] = e.horaUnix;
    if (e.idServidor >= 0) o["servidor"] = e.idServidor;
    o["valor"] = e.valor;
    o["texto"] = e.texto;
    o["descripcion"] = GestorRegistro::describir(e);
}

// JSON -> Evento, al recuperar el historial de la Flash. El tipo llega como
// texto y se busca entre todos los tipos conocidos.
bool eventoDesdeJson(JsonVariantConst v, Evento& e) {
    const char* tipo = v["tipo"];
    if (!tipo) return false;
    for (uint8_t i = 0; i < static_cast<uint8_t>(TipoEvento::TOTAL); i++) {
        TipoEvento t = static_cast<TipoEvento>(i);
        if (strcmp(tipo, aTexto(t)) == 0) {
            e = Evento{};
            e.tipo = t;
            e.uptimeMs = v["uptime"] | 0UL;
            e.horaUnix = v["hora"] | 0UL;
            e.idServidor = v["servidor"] | -1;
            e.valor = v["valor"] | 0L;
            strlcpy(e.texto, v["texto"] | "", sizeof(e.texto));
            return true;
        }
    }
    return false;
}

}  // namespace json
