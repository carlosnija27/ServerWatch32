#include "WebManager.h"
#include "JsonCodec.h"
#include "Version.h"
#include "Log.h"

#include <AsyncJson.h>
#include <WiFi.h>
#include <LittleFS.h>

// Página de respaldo si no se ha subido el sistema de archivos (data/).
static const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="es"><head><meta charset="utf-8"><title>ServerWatch32</title>
<style>body{font-family:sans-serif;max-width:640px;margin:2em auto}code{background:#eee;padding:2px 4px}</style>
</head><body><h1>ServerWatch32</h1>
<p><b>No se encuentra el dashboard.</b> Sube la carpeta <code>data/</code> con
<code>pio run -t uploadfs</code> (en VS Code: PlatformIO &rarr; Upload Filesystem Image).</p>
<p>API REST activa:</p><ul>
<li><a href="/api/servers">GET /api/servers</a></li>
<li><a href="/api/events">GET /api/events</a></li>
<li><a href="/api/status">GET /api/status</a></li>
<li><a href="/api/config">GET /api/config</a></li>
<li><code>POST /api/servers</code>, <code>DELETE /api/servers/{id}</code>, <code>POST /api/check</code>, <code>PUT /api/config</code></li>
</ul></body></html>)HTML";

void WebManager::registerHandlers() {
    // Patrón Observer: la web es un suscriptor más de los eventos.
    const EventType tipos[] = {
        EventType::SERVER_UP, EventType::SERVER_DOWN, EventType::SERVER_RECOVERED,
        EventType::HIGH_LATENCY, EventType::LATENCY_NORMAL, EventType::DNS_FAILED,
        EventType::SERVER_ADDED, EventType::SERVER_REMOVED,
        EventType::INTERNET_DOWN, EventType::INTERNET_UP,
        EventType::WIFI_RECONNECTED, EventType::IP_OBTAINED,
        EventType::CHECK_REQUESTED, EventType::CHECK_COMPLETED,
    };
    for (EventType t : tipos) {
        d_.events.subscribe(t, [this](const Event& e) { actualizarWeb(e); }, "WebManager::actualizarWeb");
    }
}

void WebManager::begin() {
    // CORS: permite probar el dashboard desde el PC contra la placa.
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type");

    ws_.onEvent([this](AsyncWebSocket* s, AsyncWebSocketClient* c, AwsEventType t,
                       void* arg, uint8_t* data, size_t len) { onWsEvent(s, c, t, arg, data, len); });
    server_.addHandler(&ws_);

    registerApi();

    fsOk_ = LittleFS.exists("/index.html");  // StorageManager ya montó LittleFS
    if (fsOk_) {
        server_.serveStatic("/", LittleFS, "/")
            .setDefaultFile("index.html")
            .setCacheControl("no-cache");
    } else {
        LOG_WARN("No hay dashboard en LittleFS: sube data/ con 'pio run -t uploadfs'");
        server_.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
            req->send(200, "text/html", INDEX_HTML);
        });
    }

    server_.onNotFound([this](AsyncWebServerRequest* req) {
        if (req->method() == HTTP_OPTIONS) {
            req->send(204);  // Preflight de CORS
        } else {
            sendError(req, 404, "Ruta no encontrada: " + req->url());
        }
    });

    server_.begin();
    xTaskCreatePinnedToCore(webTask, "WebTask", 4096, this, 1, nullptr, 1);
    LOG_INFO("Servidor web iniciado en el puerto 80");
}

// WebTask: mantenimiento periódico de las conexiones WebSocket.
void WebManager::webTask(void* arg) {
    auto* self = static_cast<WebManager*>(arg);
    uint32_t tick = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        self->ws_.cleanupClients();  // Cierra las conexiones muertas
        if (++tick % 15 == 0 && self->ws_.count() > 0) {
            // Cada 15 s, estado general (uptime, memoria, señal WiFi...).
            JsonDocument doc;
            doc["tipo"] = "estado";
            self->buildStatus(doc["datos"].to<JsonObject>());
            self->broadcast(doc);
        }
    }
}

// ---------------------------------------------------------------------------
// WebSockets
// ---------------------------------------------------------------------------

void WebManager::onWsEvent(AsyncWebSocket*, AsyncWebSocketClient* client, AwsEventType type,
                           void*, uint8_t*, size_t) {
    if (type == WS_EVT_CONNECT) {
        LOG_INFO("Navegador conectado por WebSocket (#%u, %u en total)", client->id(), ws_.count());
        // Al conectarse recibe una foto completa del sistema.
        JsonDocument doc;
        doc["tipo"] = "hola";
        buildStatus(doc["estado"].to<JsonObject>());
        JsonArray servers = doc["servidores"].to<JsonArray>();
        for (const auto& s : d_.monitor.snapshot()) json::serverToJson(servers.add<JsonObject>(), s);
        JsonArray evs = doc["eventos"].to<JsonArray>();
        for (const auto& e : d_.logs.getRecent(20)) json::eventToJson(evs.add<JsonObject>(), e);
        String out;
        serializeJson(doc, out);
        client->text(out);
    } else if (type == WS_EVT_DISCONNECT) {
        LOG_INFO("Navegador desconectado (#%u)", client->id());
    }
}

void WebManager::broadcast(JsonDocument& doc) {
    if (ws_.count() == 0) return;
    String out;
    serializeJson(doc, out);
    ws_.textAll(out);
}

void WebManager::broadcastServers() {
    JsonDocument doc;
    doc["tipo"] = "servidores";
    JsonArray arr = doc["datos"].to<JsonArray>();
    for (const auto& s : d_.monitor.snapshot()) json::serverToJson(arr.add<JsonObject>(), s);
    broadcast(doc);
}

void WebManager::actualizarWeb(const Event& e) {
    if (ws_.count() == 0) return;

    JsonDocument doc;
    doc["tipo"] = "evento";
    json::eventToJson(doc["datos"].to<JsonObject>(), e);
    broadcast(doc);

    // Tras una ronda o un cambio en la lista, enviar la lista actualizada.
    if (e.type == EventType::CHECK_COMPLETED || e.type == EventType::SERVER_ADDED ||
        e.type == EventType::SERVER_REMOVED) {
        broadcastServers();
    }
    if (e.type == EventType::INTERNET_DOWN || e.type == EventType::INTERNET_UP ||
        e.type == EventType::CHECK_COMPLETED) {
        JsonDocument st;
        st["tipo"] = "estado";
        buildStatus(st["datos"].to<JsonObject>());
        broadcast(st);
    }
}

void WebManager::registerApi() {
    server_.on(AsyncURIMatcher::exact("/api/servers"), HTTP_GET,
               [this](AsyncWebServerRequest* r) { handleGetServers(r); });

    auto* add = new AsyncCallbackJsonWebHandler(AsyncURIMatcher::exact("/api/servers"),
        [this](AsyncWebServerRequest* r, JsonVariant& body) { handleAddServer(r, body); });
    add->setMethod(HTTP_POST);
    add->setMaxContentLength(1024);
    server_.addHandler(add);

    server_.on(AsyncURIMatcher::prefix("/api/servers/"), HTTP_DELETE,
               [this](AsyncWebServerRequest* r) { handleDeleteServer(r); });

    server_.on(AsyncURIMatcher::exact("/api/events"), HTTP_GET,
               [this](AsyncWebServerRequest* r) { handleGetEvents(r); });

    server_.on(AsyncURIMatcher::exact("/api/check"), HTTP_POST,
               [this](AsyncWebServerRequest* r) { handleCheck(r); });

    server_.on(AsyncURIMatcher::exact("/api/status"), HTTP_GET,
               [this](AsyncWebServerRequest* r) { handleStatus(r); });

    server_.on(AsyncURIMatcher::exact("/api/config"), HTTP_GET,
               [this](AsyncWebServerRequest* r) { handleGetConfig(r); });

    auto* cfg = new AsyncCallbackJsonWebHandler(AsyncURIMatcher::exact("/api/config"),
        [this](AsyncWebServerRequest* r, JsonVariant& body) { handlePutConfig(r, body); });
    cfg->setMethod(HTTP_PUT);
    cfg->setMaxContentLength(512);
    server_.addHandler(cfg);

    server_.on(AsyncURIMatcher::exact("/api/telegram/test"), HTTP_POST,
               [this](AsyncWebServerRequest* r) { handleNotifyTest(r); });
}

void WebManager::handleNotifyTest(AsyncWebServerRequest* req) {
    notifyRequest(req);
    int r = notifyTest_ ? notifyTest_() : -1;
    if (r < 0) return sendError(req, 503, "Avisos por Telegram desactivados (faltan token y chat_id)");
    if (r == 0) return sendError(req, 503, "Cola de avisos llena, inténtalo más tarde");
    JsonDocument doc;
    doc["mensaje"] = "Mensaje de prueba en cola";
    sendJson(req, 202, doc);
}

// ---------------------------------------------------------------------------
// Utilidades
// ---------------------------------------------------------------------------

void WebManager::sendJson(AsyncWebServerRequest* req, int code, JsonDocument& doc) {
    AsyncResponseStream* res = req->beginResponseStream("application/json");
    res->setCode(code);
    serializeJson(doc, *res);
    req->send(res);
}

void WebManager::sendError(AsyncWebServerRequest* req, int code, const String& msg) {
    JsonDocument doc;
    doc["error"] = msg;
    sendJson(req, code, doc);
}

// Cada petición a la API también es un evento del sistema.
void WebManager::notifyRequest(AsyncWebServerRequest* req) {
    String txt = String(req->methodToString()) + " " + req->url();
    d_.events.publish(EventType::HTTP_REQUEST, -1, req->method(), txt.c_str());
}

// ---------------------------------------------------------------------------
// Handlers
// ---------------------------------------------------------------------------

void WebManager::handleGetServers(AsyncWebServerRequest* req) {
    notifyRequest(req);
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (const auto& s : d_.monitor.snapshot()) {
        json::serverToJson(arr.add<JsonObject>(), s);
    }
    sendJson(req, 200, doc);
}

void WebManager::handleAddServer(AsyncWebServerRequest* req, JsonVariant& body) {
    notifyRequest(req);
    ServerConfig cfg;
    String error;
    if (!json::configFromJson(body, cfg, error)) {
        sendError(req, 400, error);
        return;
    }
    cfg.id = 0;  // El id lo asigna el ESP32
    if (!d_.monitor.addServer(cfg, &error)) {
        sendError(req, 400, error);
        return;
    }
    // Comprobar enseguida el nuevo servidor.
    d_.events.publish(EventType::CHECK_REQUESTED);

    JsonDocument doc;
    for (const auto& s : d_.monitor.snapshot()) {
        if (s.getNombre() == cfg.nombre && s.getHost() == cfg.host && s.getPuerto() == cfg.puerto) {
            json::serverToJson(doc.to<JsonObject>(), s, false);
        }
    }
    sendJson(req, 201, doc);
}

void WebManager::handleDeleteServer(AsyncWebServerRequest* req) {
    notifyRequest(req);
    String idStr = req->url().substring(strlen("/api/servers/"));
    int id = idStr.toInt();
    if (id <= 0 || String(id) != idStr) {
        sendError(req, 400, "Id no válido: " + idStr);
        return;
    }
    if (!d_.monitor.removeServer(id)) {
        sendError(req, 404, "No existe el servidor " + idStr);
        return;
    }
    req->send(204);
}

void WebManager::handleGetEvents(AsyncWebServerRequest* req) {
    notifyRequest(req);
    size_t limit = LogManager::CAPACITY;
    if (req->hasParam("limit")) {
        long l = req->getParam("limit")->value().toInt();
        if (l > 0 && l < (long)limit) limit = l;
    }
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (const auto& e : d_.logs.getRecent(limit)) {
        json::eventToJson(arr.add<JsonObject>(), e);
    }
    sendJson(req, 200, doc);
}

void WebManager::handleCheck(AsyncWebServerRequest* req) {
    notifyRequest(req);
    if (!d_.wifi.isConnected()) {
        sendError(req, 503, "Sin WiFi");
        return;
    }
    d_.events.publish(EventType::CHECK_REQUESTED);
    JsonDocument doc;
    doc["mensaje"] = "Comprobación solicitada";
    sendJson(req, 202, doc);
}

void WebManager::handleStatus(AsyncWebServerRequest* req) {
    notifyRequest(req);
    JsonDocument doc;
    buildStatus(doc.to<JsonObject>());
    sendJson(req, 200, doc);
}

void WebManager::buildStatus(JsonObject o) {
    o["version"] = SW_VERSION;
    o["uptime"] = millis() / 1000;
    time_t now = time(nullptr);
    o["hora"] = now > 1700000000 ? (uint32_t)now : 0;

    JsonObject w = o["wifi"].to<JsonObject>();
    w["conectado"] = d_.wifi.isConnected();
    w["ssid"] = WiFi.SSID();
    w["ip"] = d_.wifi.getIp().toString();
    w["rssi"] = d_.wifi.getRssi();
    o["internet"] = d_.monitor.internetOk();

    JsonObject m = o["monitor"].to<JsonObject>();
    m["servidores"] = d_.monitor.count();
    m["comprobando"] = d_.monitor.isChecking();
    m["rondas"] = d_.monitor.rounds();
    m["intervalo"] = d_.scheduler.getInterval();
    m["umbralFallos"] = d_.monitor.getConfig().failThreshold;

    JsonObject ev = o["eventos"].to<JsonObject>();
    ev["publicados"] = d_.events.published();
    ev["procesados"] = d_.events.processed();
    ev["descartados"] = d_.events.dropped();
    ev["pendientes"] = d_.events.pending();

    JsonObject mem = o["memoria"].to<JsonObject>();
    mem["libre"] = ESP.getFreeHeap();
    mem["minimo"] = ESP.getMinFreeHeap();
    mem["flashTotal"] = LittleFS.totalBytes();
    mem["flashUsada"] = LittleFS.usedBytes();
    o["clientesWeb"] = ws_.count();
}

void WebManager::handleGetConfig(AsyncWebServerRequest* req) {
    notifyRequest(req);
    MonitorConfig c = d_.monitor.getConfig();
    JsonDocument doc;
    doc["intervalo"] = d_.scheduler.getInterval();
    doc["umbralFallos"] = c.failThreshold;
    doc["hostReferencia"] = c.refHost;
    doc["puertoReferencia"] = c.refPort;
    sendJson(req, 200, doc);
}

void WebManager::handlePutConfig(AsyncWebServerRequest* req, JsonVariant& body) {
    notifyRequest(req);
    if (!body.is<JsonObject>()) {
        sendError(req, 400, "Se esperaba un objeto JSON");
        return;
    }
    if (body["intervalo"].is<long>()) {
        long ms = body["intervalo"];
        if (ms < (long)CheckScheduler::MIN_INTERVAL_MS || ms > (long)CheckScheduler::MAX_INTERVAL_MS) {
            sendError(req, 400, "El intervalo debe estar entre 5000 y 3600000 ms");
            return;
        }
        d_.scheduler.setInterval(ms);
        d_.monitor.setIntervalMs(ms);
    }
    if (body["umbralFallos"].is<long>()) {
        long n = body["umbralFallos"];
        if (n < 1 || n > 10) {
            sendError(req, 400, "El umbral de fallos debe estar entre 1 y 10");
            return;
        }
        d_.monitor.setFailThreshold(n);
    }
    d_.events.publish(EventType::CONFIG_CHANGED, -1, d_.scheduler.getInterval());
    handleGetConfig(req);
}
