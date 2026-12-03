#include "GestorAlmacenamiento.h"
#include "CodecJson.h"
#include "Registro.h"

#include <LittleFS.h>
#include <deque>

static const char* ARCHIVO_SERVIDORES = "/servidores.json";
static const char* ARCHIVO_CONFIG = "/config.json";
static const char* ARCHIVO_EVENTOS = "/eventos.jsonl";
static const char* ARCHIVO_EVENTOS_ANTIGUO = "/eventos.antiguo.jsonl";

// Monta LittleFS (si no se puede, por ejemplo la primera vez, lo formatea).
bool GestorAlmacenamiento::iniciar() {
    // true = formatear si no se puede montar (primer arranque).
    montado_ = LittleFS.begin(true);
    if (montado_) {
        LOG_INFO("LittleFS: %u KB usados de %u KB", bytesUsados() / 1024, bytesTotales() / 1024);
    } else {
        LOG_ERROR("No se pudo montar LittleFS: no habrá persistencia");
    }
    return montado_;
}

size_t GestorAlmacenamiento::bytesTotales() const { return montado_ ? LittleFS.totalBytes() : 0; }
size_t GestorAlmacenamiento::bytesUsados() const { return montado_ ? LittleFS.usedBytes() : 0; }

// Escritura atómica: se escribe en un .tmp y se renombra. Si se va la
// corriente a mitad, el archivo anterior queda intacto.
bool GestorAlmacenamiento::escribirArchivo(const char* ruta, const String& contenido) {
    // Escritura segura: primero a un temporal y luego se renombra, para no
    // dejar un archivo a medias si se va la corriente.
    String tmp = String(ruta) + ".tmp";
    File f = LittleFS.open(tmp, "w");
    if (!f) return false;
    size_t n = f.print(contenido);
    f.close();
    if (n != contenido.length()) {
        LittleFS.remove(tmp);
        return false;
    }
    LittleFS.remove(ruta);
    return LittleFS.rename(tmp, ruta);
}

// ---------------------------------------------------------------------------
// Carga
// ---------------------------------------------------------------------------

// Lee config.json (intervalo y umbral de fallos), si existe.
bool GestorAlmacenamiento::cargarConfig(MonitorServidores& monitor, uint32_t& intervaloMs) {
    if (!montado_ || !LittleFS.exists(ARCHIVO_CONFIG)) return false;
    File f = LittleFS.open(ARCHIVO_CONFIG, "r");
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) {
        LOG_AVISO("config.json dañado (%s): se usan los valores por defecto", err.c_str());
        return false;
    }
    intervaloMs = Planificador::limitar(doc["intervalo"] | intervaloMs);
    uint8_t umbral = doc["umbralFallos"] | 3;
    monitor.setUmbralFallos(umbral);
    monitor.setIntervaloMs(intervaloMs);
    LOG_INFO("Configuración cargada: intervalo %lu ms, %u fallos", (unsigned long)intervaloMs, umbral);
    return true;
}

// Lee servidores.json. Devuelve false si no existe (primer arranque).
bool GestorAlmacenamiento::cargarServidores(MonitorServidores& monitor) {
    if (!montado_ || !LittleFS.exists(ARCHIVO_SERVIDORES)) return false;
    File f = LittleFS.open(ARCHIVO_SERVIDORES, "r");
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err || !doc.is<JsonArray>()) {
        LOG_AVISO("servidores.json dañado: se ignora");
        return false;
    }
    size_t n = 0;
    for (JsonVariantConst v : doc.as<JsonArrayConst>()) {
        ConfigServidor c;
        String error;
        if (!json::configDesdeJson(v, c, error) || !monitor.anadirServidor(c, &error, false)) {
            LOG_AVISO("Servidor guardado no válido: %s", error.c_str());
            continue;
        }
        n++;
    }
    LOG_INFO("%u servidores cargados de la Flash", (unsigned)n);
    return true;
}

// Recupera las últimas incidencias de eventos.jsonl (una por línea).
size_t GestorAlmacenamiento::cargarEventos(GestorRegistro& registro) {
    if (!montado_) return 0;
    // Nos quedamos con las últimas CAPACIDAD líneas (primero el archivo antiguo).
    std::deque<Evento> ultimo;
    for (const char* ruta : {ARCHIVO_EVENTOS_ANTIGUO, ARCHIVO_EVENTOS}) {
        if (!LittleFS.exists(ruta)) continue;
        File f = LittleFS.open(ruta, "r");
        while (f.available()) {
            String linea = f.readStringUntil('\n');
            JsonDocument doc;
            Evento e;
            if (deserializeJson(doc, linea) || !json::eventoDesdeJson(doc, e)) continue;
            e.uptimeMs = 0;  // El uptime de otro arranque no tiene sentido
            ultimo.push_back(e);
            if (ultimo.size() > GestorRegistro::CAPACIDAD) ultimo.pop_front();
        }
        f.close();
    }
    for (const auto& e : ultimo) registro.restaurar(e);
    if (!ultimo.empty()) LOG_INFO("%u incidencias recuperadas del historial", (unsigned)ultimo.size());
    return ultimo.size();
}

// ---------------------------------------------------------------------------
// Guardado (manejadores de eventos)
// ---------------------------------------------------------------------------

// Se suscribe a todos los eventos para guardar lo que cambie.
void GestorAlmacenamiento::registrarManejadores(GestorEventos& eventos, MonitorServidores& monitor, Planificador& planificador) {
    monitor_ = &monitor;
    planificador_ = &planificador;
    ultimoVolcado_ = millis();
    eventos.suscribirTodos([this](const Evento& e) { alEvento(e); }, "GestorAlmacenamiento::onEvent");
}

// Manejador: guarda servidores o configuración cuando cambian y acumula
// las incidencias para escribirlas por lotes (para no gastar la Flash).
void GestorAlmacenamiento::alEvento(const Evento& e) {
    if (!montado_) return;

    if (e.tipo == TipoEvento::SERVIDOR_ANADIDO || e.tipo == TipoEvento::SERVIDOR_ELIMINADO) {
        guardarServidores();
    } else if (e.tipo == TipoEvento::CONFIG_CAMBIADA) {
        guardarConfig();
    }

    if (esIncidencia(e.tipo)) {
        pendientes_.push_back(e);
    }
    // Escritura por lotes: se aprovecha el final de cada ronda.
    bool lleno = pendientes_.size() >= VOLCAR_CADA;
    bool tiempo = millis() - ultimoVolcado_ >= VOLCAR_MS;
    if (!pendientes_.empty() && (lleno || (tiempo && e.tipo == TipoEvento::COMPROBACION_COMPLETADA))) {
        volcarEventos();
    }
}

// Escribe servidores.json, solo si el contenido ha cambiado.
void GestorAlmacenamiento::guardarServidores() {
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (const auto& s : monitor_->instantanea()) json::configAJson(arr.add<JsonObject>(), s.config());
    String salida;
    serializeJsonPretty(doc, salida);
    if (salida == ultimoJsonServidores_) return;  // Sin cambios: no gastar escrituras
    if (escribirArchivo(ARCHIVO_SERVIDORES, salida)) {
        ultimoJsonServidores_ = salida;
        LOG_INFO("servidores.json guardado (%u servidores)", (unsigned)arr.size());
    } else {
        LOG_ERROR("No se pudo guardar servidores.json");
    }
}

// Escribe config.json con el intervalo y el umbral de fallos.
void GestorAlmacenamiento::guardarConfig() {
    JsonDocument doc;
    doc["intervalo"] = planificador_->getIntervalo();
    doc["umbralFallos"] = monitor_->getConfig().umbralFallos;
    String salida;
    serializeJsonPretty(doc, salida);
    if (escribirArchivo(ARCHIVO_CONFIG, salida)) LOG_INFO("config.json guardado");
}

// Añade las incidencias pendientes a eventos.jsonl. Si pasa de 32 KB,
// lo rota: el actual pasa a ser el antiguo y se empieza uno nuevo.
void GestorAlmacenamiento::volcarEventos() {
    ultimoVolcado_ = millis();
    if (!montado_ || pendientes_.empty()) return;

    File actual = LittleFS.open(ARCHIVO_EVENTOS, "r");
    size_t size = actual ? actual.size() : 0;
    if (actual) actual.close();
    if (size > MAX_ARCHIVO_EVENTOS) {
        LittleFS.remove(ARCHIVO_EVENTOS_ANTIGUO);
        LittleFS.rename(ARCHIVO_EVENTOS, ARCHIVO_EVENTOS_ANTIGUO);
        LOG_INFO("Historial rotado (%u bytes)", (unsigned)size);
    }

    File f = LittleFS.open(ARCHIVO_EVENTOS, "a");
    if (!f) {
        LOG_ERROR("No se pudo abrir el historial");
        return;
    }
    for (const auto& e : pendientes_) {
        JsonDocument doc;
        JsonObject o = doc.to<JsonObject>();
        json::eventoAJson(o, e);
        o.remove("descripcion");  // Se recalcula al leer: ahorra espacio
        o.remove("uptime");
        serializeJson(doc, f);
        f.print('\n');
    }
    f.close();
    pendientes_.clear();
}
