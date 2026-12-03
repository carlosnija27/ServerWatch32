#include "GestorWeb.h"
#include "CodecJson.h"
#include "Version.h"
#include "Registro.h"

#include <AsyncJson.h>
#include <WiFi.h>
#include <LittleFS.h>

// Página de respaldo si no se ha subido el sistema de archivos (data/).
static const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="es"><cabeza><meta charset="utf-8"><title>ServerWatch32</title>
<style>body{font-family:sans-serif;max-width:640px;margin:2em auto}codigo{background:#eee;padding:2px 4px}</style>
</head><cuerpo><h1>ServerWatch32</h1>
<p><b>No se encuentra el dashboard.</b> Sube la carpeta <codigo>data/</code> con
<codigo>pio run -t uploadfs</code> (en VS Code: PlatformIO &rarr; Upload Filesystem Image).</p>
<p>API REST activa:</p><ul>
<li><a href="/api/servidores">GET /api/servidores</a></li>
<li><a href="/api/eventos">GET /api/eventos</a></li>
<li><a href="/api/estado">GET /api/estado</a></li>
<li><a href="/api/config">GET /api/config</a></li>
<li><codigo>POST /api/servidores</code>, <codigo>DELETE /api/servidores/{id}</code>, <codigo>POST /api/comprobar</code>, <codigo>PUT /api/config</code></li>
</ul></body></html>)HTML";

// Suscribe actualizarWeb a los eventos. Se llama en setup(), antes de las tareas.
void GestorWeb::registrarManejadores() {
    // Patrón Observer: la web es un suscriptor más de los eventos.
    const TipoEvento tipos[] = {
        TipoEvento::SERVIDOR_EN_LINEA, TipoEvento::SERVIDOR_CAIDO, TipoEvento::SERVIDOR_RECUPERADO,
        TipoEvento::LATENCIA_ALTA, TipoEvento::LATENCIA_NORMAL, TipoEvento::DNS_FALLIDO,
        TipoEvento::SERVIDOR_ANADIDO, TipoEvento::SERVIDOR_ELIMINADO,
        TipoEvento::INTERNET_CAIDO, TipoEvento::INTERNET_RECUPERADO,
        TipoEvento::WIFI_RECONECTADO, TipoEvento::IP_OBTENIDA,
        TipoEvento::COMPROBACION_SOLICITADA, TipoEvento::COMPROBACION_COMPLETADA,
    };
    for (TipoEvento t : tipos) {
        dep_.eventos.suscribir(t, [this](const Evento& e) { actualizarWeb(e); }, "GestorWeb::actualizarWeb");
    }
}

// Configura el WebSocket, la API y los archivos estáticos, arranca el
// servidor y crea TareaWeb.
void GestorWeb::iniciar() {
    // CORS: permite probar el dashboard desde el PC contra la placa.
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type");

    ws_.onEvent([this](AsyncWebSocket* s, AsyncWebSocketClient* c, AwsEventType t,
                       void* arg, uint8_t* datos, size_t len) { alEventoWs(s, c, t, arg, datos, len); });
    servidor_.addHandler(&ws_);

    registrarApi();

    fsMontado_ = LittleFS.exists("/index.html");  // GestorAlmacenamiento ya montó LittleFS
    if (fsMontado_) {
        servidor_.serveStatic("/", LittleFS, "/")
            .setDefaultFile("index.html")
            .setCacheControl("no-cache");
    } else {
        LOG_AVISO("No hay dashboard en LittleFS: sube data/ con 'pio run -t uploadfs'");
        servidor_.on("/", HTTP_GET, [](AsyncWebServerRequest* pet) {
            pet->send(200, "text/html", INDEX_HTML);
        });
    }

    servidor_.onNotFound([this](AsyncWebServerRequest* pet) {
        if (pet->method() == HTTP_OPTIONS) {
            pet->send(204);  // Preflight de CORS
        } else {
            enviarError(pet, 404, "Ruta no encontrada: " + pet->url());
        }
    });

    servidor_.begin();
    xTaskCreatePinnedToCore(tareaWeb, "TareaWeb", 4096, this, 1, nullptr, 1);
    LOG_INFO("Servidor web iniciado en el puerto 80");
}

// TareaWeb: mantenimiento periódico de las conexiones WebSocket.
void GestorWeb::tareaWeb(void* arg) {
    auto* self = static_cast<GestorWeb*>(arg);
    uint32_t tick = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        self->ws_.cleanupClients();  // Cierra las conexiones muertas
        if (++tick % 15 == 0 && self->ws_.count() > 0) {
            // Cada 15 s, estado general (uptime, memoria, señal WiFi...).
            JsonDocument doc;
            doc["tipo"] = "estado";
            self->construirEstado(doc["datos"].to<JsonObject>());
            self->difundir(doc);
        }
    }
}

// ---------------------------------------------------------------------------
// WebSockets
// ---------------------------------------------------------------------------

// Eventos del WebSocket: al conectarse un navegador se le envía un "hola"
// con todo el estado; después solo recibe los cambios.
void GestorWeb::alEventoWs(AsyncWebSocket*, AsyncWebSocketClient* cliente, AwsEventType tipo,
                           void*, uint8_t*, size_t) {
    if (tipo == WS_EVT_CONNECT) {
        LOG_INFO("Navegador conectado por WebSocket (#%u, %u en total)", cliente->id(), ws_.count());
        // Al conectarse recibe una foto completa del sistema.
        JsonDocument doc;
        doc["tipo"] = "hola";
        construirEstado(doc["estado"].to<JsonObject>());
        JsonArray servers = doc["servidores"].to<JsonArray>();
        for (const auto& s : dep_.monitor.instantanea()) json::servidorAJson(servers.add<JsonObject>(), s);
        JsonArray lista = doc["eventos"].to<JsonArray>();
        for (const auto& e : dep_.registro.obtenerRecientes(20)) json::eventoAJson(lista.add<JsonObject>(), e);
        String salida;
        serializeJson(doc, salida);
        cliente->text(salida);
    } else if (tipo == WS_EVT_DISCONNECT) {
        LOG_INFO("Navegador desconectado (#%u)", cliente->id());
    }
}

// Envía un JSON a todos los navegadores conectados.
void GestorWeb::difundir(JsonDocument& doc) {
    if (ws_.count() == 0) return;
    String salida;
    serializeJson(doc, salida);
    ws_.textAll(salida);
}

// Envía la lista completa de servidores a los navegadores.
void GestorWeb::difundirServidores() {
    JsonDocument doc;
    doc["tipo"] = "servidores";
    JsonArray arr = doc["datos"].to<JsonArray>();
    for (const auto& s : dep_.monitor.instantanea()) json::servidorAJson(arr.add<JsonObject>(), s);
    difundir(doc);
}

// Manejador: reenvía cada evento a los navegadores y, cuando hace falta,
// también la lista de servidores y el estado del sistema.
void GestorWeb::actualizarWeb(const Evento& e) {
    if (ws_.count() == 0) return;

    JsonDocument doc;
    doc["tipo"] = "evento";
    json::eventoAJson(doc["datos"].to<JsonObject>(), e);
    difundir(doc);

    // Tras una ronda o un cambio en la lista, enviar la lista actualizada.
    if (e.tipo == TipoEvento::COMPROBACION_COMPLETADA || e.tipo == TipoEvento::SERVIDOR_ANADIDO ||
        e.tipo == TipoEvento::SERVIDOR_ELIMINADO) {
        difundirServidores();
    }
    if (e.tipo == TipoEvento::INTERNET_CAIDO || e.tipo == TipoEvento::INTERNET_RECUPERADO ||
        e.tipo == TipoEvento::COMPROBACION_COMPLETADA) {
        JsonDocument st;
        st["tipo"] = "estado";
        construirEstado(st["datos"].to<JsonObject>());
        difundir(st);
    }
}

// Rutas de la API REST.
void GestorWeb::registrarApi() {
    servidor_.on(AsyncURIMatcher::exact("/api/servidores"), HTTP_GET,
               [this](AsyncWebServerRequest* r) { atenderGetServidores(r); });

    auto* add = new AsyncCallbackJsonWebHandler(AsyncURIMatcher::exact("/api/servidores"),
        [this](AsyncWebServerRequest* r, JsonVariant& cuerpo) { atenderAnadirServidor(r, cuerpo); });
    add->setMethod(HTTP_POST);
    add->setMaxContentLength(1024);
    servidor_.addHandler(add);

    servidor_.on(AsyncURIMatcher::prefix("/api/servidores/"), HTTP_DELETE,
               [this](AsyncWebServerRequest* r) { atenderEliminarServidor(r); });

    servidor_.on(AsyncURIMatcher::exact("/api/eventos"), HTTP_GET,
               [this](AsyncWebServerRequest* r) { atenderGetEventos(r); });

    servidor_.on(AsyncURIMatcher::exact("/api/comprobar"), HTTP_POST,
               [this](AsyncWebServerRequest* r) { atenderComprobar(r); });

    servidor_.on(AsyncURIMatcher::exact("/api/estado"), HTTP_GET,
               [this](AsyncWebServerRequest* r) { atenderEstado(r); });

    servidor_.on(AsyncURIMatcher::exact("/api/config"), HTTP_GET,
               [this](AsyncWebServerRequest* r) { atenderGetConfig(r); });

    auto* cfg = new AsyncCallbackJsonWebHandler(AsyncURIMatcher::exact("/api/config"),
        [this](AsyncWebServerRequest* r, JsonVariant& cuerpo) { atenderPutConfig(r, cuerpo); });
    cfg->setMethod(HTTP_PUT);
    cfg->setMaxContentLength(512);
    servidor_.addHandler(cfg);

    servidor_.on(AsyncURIMatcher::exact("/api/telegram/prueba"), HTTP_POST,
               [this](AsyncWebServerRequest* r) { atenderPruebaAviso(r); });
}

// POST /api/telegram/prueba: encola un mensaje de prueba.
void GestorWeb::atenderPruebaAviso(AsyncWebServerRequest* pet) {
    notificarPeticion(pet);
    int r = pruebaAviso_ ? pruebaAviso_() : -1;
    if (r < 0) return enviarError(pet, 503, "Avisos por Telegram desactivados (faltan token y chat_id)");
    if (r == 0) return enviarError(pet, 503, "Cola de avisos llena, inténtalo más tarde");
    JsonDocument doc;
    doc["mensaje"] = "Mensaje de prueba en cola";
    enviarJson(pet, 202, doc);
}

// ---------------------------------------------------------------------------
// Utilidades
// ---------------------------------------------------------------------------

// Responde con un documento JSON y el código HTTP indicado.
void GestorWeb::enviarJson(AsyncWebServerRequest* pet, int codigo, JsonDocument& doc) {
    AsyncResponseStream* resp = pet->beginResponseStream("application/json");
    resp->setCode(codigo);
    serializeJson(doc, *resp);
    pet->send(resp);
}

// Responde {"error": mensaje} con el código indicado.
void GestorWeb::enviarError(AsyncWebServerRequest* pet, int codigo, const String& mensaje) {
    JsonDocument doc;
    doc["error"] = mensaje;
    enviarJson(pet, codigo, doc);
}

// Cada petición a la API también es un evento del sistema.
void GestorWeb::notificarPeticion(AsyncWebServerRequest* pet) {
    String txt = String(pet->methodToString()) + " " + pet->url();
    dep_.eventos.publicar(TipoEvento::PETICION_HTTP, -1, pet->method(), txt.c_str());
}

// ---------------------------------------------------------------------------
// Handlers
// ---------------------------------------------------------------------------

// GET /api/servidores: lista de servidores con su estado.
void GestorWeb::atenderGetServidores(AsyncWebServerRequest* pet) {
    notificarPeticion(pet);
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (const auto& s : dep_.monitor.instantanea()) {
        json::servidorAJson(arr.add<JsonObject>(), s);
    }
    enviarJson(pet, 200, doc);
}

// POST /api/servidores: valida el JSON y añade el servidor (201 o 400).
void GestorWeb::atenderAnadirServidor(AsyncWebServerRequest* pet, JsonVariant& cuerpo) {
    notificarPeticion(pet);
    ConfigServidor cfg;
    String error;
    if (!json::configDesdeJson(cuerpo, cfg, error)) {
        enviarError(pet, 400, error);
        return;
    }
    cfg.id = 0;  // El id lo asigna el ESP32
    if (!dep_.monitor.anadirServidor(cfg, &error)) {
        enviarError(pet, 400, error);
        return;
    }
    // Comprobar enseguida el nuevo servidor.
    dep_.eventos.publicar(TipoEvento::COMPROBACION_SOLICITADA);

    JsonDocument doc;
    for (const auto& s : dep_.monitor.instantanea()) {
        if (s.getNombre() == cfg.nombre && s.getHost() == cfg.host && s.getPuerto() == cfg.puerto) {
            json::servidorAJson(doc.to<JsonObject>(), s, false);
        }
    }
    enviarJson(pet, 201, doc);
}

// DELETE /api/servidores/{id}: 204 si se borra, 400 o 404 si no.
void GestorWeb::atenderEliminarServidor(AsyncWebServerRequest* pet) {
    notificarPeticion(pet);
    String textoId = pet->url().substring(strlen("/api/servidores/"));
    int id = textoId.toInt();
    if (id <= 0 || String(id) != textoId) {
        enviarError(pet, 400, "Id no válido: " + textoId);
        return;
    }
    if (!dep_.monitor.eliminarServidor(id)) {
        enviarError(pet, 404, "No existe el servidor " + textoId);
        return;
    }
    pet->send(204);
}

// GET /api/eventos?limite=N: últimas incidencias.
void GestorWeb::atenderGetEventos(AsyncWebServerRequest* pet) {
    notificarPeticion(pet);
    size_t limite = GestorRegistro::CAPACIDAD;
    if (pet->hasParam("limite")) {
        long l = pet->getParam("limite")->value().toInt();
        if (l > 0 && l < (long)limite) limite = l;
    }
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (const auto& e : dep_.registro.obtenerRecientes(limite)) {
        json::eventoAJson(arr.add<JsonObject>(), e);
    }
    enviarJson(pet, 200, doc);
}

// POST /api/comprobar: pide una ronda ya (202, o 503 sin WiFi).
void GestorWeb::atenderComprobar(AsyncWebServerRequest* pet) {
    notificarPeticion(pet);
    if (!dep_.wifi.estaConectado()) {
        enviarError(pet, 503, "Sin WiFi");
        return;
    }
    dep_.eventos.publicar(TipoEvento::COMPROBACION_SOLICITADA);
    JsonDocument doc;
    doc["mensaje"] = "Comprobación solicitada";
    enviarJson(pet, 202, doc);
}

// GET /api/estado: estado general del sistema.
void GestorWeb::atenderEstado(AsyncWebServerRequest* pet) {
    notificarPeticion(pet);
    JsonDocument doc;
    construirEstado(doc.to<JsonObject>());
    enviarJson(pet, 200, doc);
}

// Estado del sistema: versión, WiFi, Internet, memoria, Flash y estadísticas.
void GestorWeb::construirEstado(JsonObject o) {
    o["version"] = SW_VERSION;
    o["uptime"] = millis() / 1000;
    time_t ahora = time(nullptr);
    o["hora"] = ahora > 1700000000 ? (uint32_t)ahora : 0;

    JsonObject w = o["wifi"].to<JsonObject>();
    w["conectado"] = dep_.wifi.estaConectado();
    w["ssid"] = WiFi.SSID();
    w["ip"] = dep_.wifi.getIp().toString();
    w["rssi"] = dep_.wifi.getRssi();
    o["internet"] = dep_.monitor.hayInternet();

    JsonObject m = o["monitor"].to<JsonObject>();
    m["servidores"] = dep_.monitor.cantidad();
    m["comprobando"] = dep_.monitor.estaComprobando();
    m["rondas"] = dep_.monitor.rondas();
    m["intervalo"] = dep_.planificador.getIntervalo();
    m["umbralFallos"] = dep_.monitor.getConfig().umbralFallos;

    JsonObject ev = o["eventos"].to<JsonObject>();
    ev["publicados"] = dep_.eventos.publicados();
    ev["procesados"] = dep_.eventos.procesados();
    ev["descartados"] = dep_.eventos.descartados();
    ev["pendientes"] = dep_.eventos.pendientes();

    JsonObject mem = o["memoria"].to<JsonObject>();
    mem["libre"] = ESP.getFreeHeap();
    mem["minimo"] = ESP.getMinFreeHeap();
    mem["flashTotal"] = LittleFS.totalBytes();
    mem["flashUsada"] = LittleFS.usedBytes();
    o["clientesWeb"] = ws_.count();
}

// GET /api/config: intervalo y umbral de fallos.
void GestorWeb::atenderGetConfig(AsyncWebServerRequest* pet) {
    notificarPeticion(pet);
    ConfigMonitor c = dep_.monitor.getConfig();
    JsonDocument doc;
    doc["intervalo"] = dep_.planificador.getIntervalo();
    doc["umbralFallos"] = c.umbralFallos;
    doc["hostReferencia"] = c.hostReferencia;
    doc["puertoReferencia"] = c.puertoReferencia;
    enviarJson(pet, 200, doc);
}

// PUT /api/config: cambia el intervalo o el umbral y publica CONFIG_CAMBIADA.
void GestorWeb::atenderPutConfig(AsyncWebServerRequest* pet, JsonVariant& cuerpo) {
    notificarPeticion(pet);
    if (!cuerpo.is<JsonObject>()) {
        enviarError(pet, 400, "Se esperaba un objeto JSON");
        return;
    }
    if (cuerpo["intervalo"].is<long>()) {
        long ms = cuerpo["intervalo"];
        if (ms < (long)Planificador::INTERVALO_MIN_MS || ms > (long)Planificador::INTERVALO_MAX_MS) {
            enviarError(pet, 400, "El intervalo debe estar entre 5000 y 3600000 ms");
            return;
        }
        dep_.planificador.setIntervalo(ms);
        dep_.monitor.setIntervaloMs(ms);
    }
    if (cuerpo["umbralFallos"].is<long>()) {
        long n = cuerpo["umbralFallos"];
        if (n < 1 || n > 10) {
            enviarError(pet, 400, "El umbral de fallos debe estar entre 1 y 10");
            return;
        }
        dep_.monitor.setUmbralFallos(n);
    }
    dep_.eventos.publicar(TipoEvento::CONFIG_CAMBIADA, -1, dep_.planificador.getIntervalo());
    atenderGetConfig(pet);
}
