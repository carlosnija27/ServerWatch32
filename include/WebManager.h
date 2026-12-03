#pragma once
// Servidor web del ESP32: dashboard, API REST en JSON y WebSockets.
//
// Usa ESPAsyncWebServer, que es asíncrono y dirigido por eventos: cada
// petición llega como un callback ejecutado en la tarea de AsyncTCP (nuestra
// "WebTask"). Por eso los handlers deben ser rápidos y no bloquear: leen una
// copia del estado y, si hay que hacer algo largo (comprobar), publican un
// evento.
//
//   GET    /                   Página principal
//   GET    /api/servers        Lista de servidores
//   POST   /api/servers        Añadir servidor (JSON)
//   DELETE /api/servers/{id}   Eliminar servidor
//   GET    /api/events         Últimas incidencias (?limit=N)
//   POST   /api/check          Forzar una comprobación
//   GET    /api/status         Estado del ESP32
//   GET    /api/config         Configuración del monitor
//   PUT    /api/config         Cambiar intervalo / umbral de fallos
//   WS     /ws                 Eventos en tiempo real (Fase 8)
//
// Fase 8: el handler actualizarWeb está suscrito a los eventos del sistema y
// los reenvía por WebSocket a todos los navegadores conectados, que se
// actualizan sin recargar. La WebTask limpia las conexiones cerradas.

#include <Arduino.h>
#include <functional>
#include <ESPAsyncWebServer.h>
#include "EventManager.h"
#include "ServerMonitor.h"
#include "LogManager.h"
#include "CheckScheduler.h"
#include "WiFiManager.h"

class WebManager {
public:
    struct Deps {
        EventManager& events;
        ServerMonitor& monitor;
        LogManager& logs;
        CheckScheduler& scheduler;
        WiFiManager& wifi;
    };

    explicit WebManager(const Deps& d) : d_(d), server_(80), ws_("/ws") {}

    // Suscribe actualizarWeb. Debe llamarse en setup() antes de crear las
    // tareas (las suscripciones no se protegen con mutex).
    void registerHandlers();

    // Arranca el servidor. Debe llamarse después de iniciar el WiFi.
    void begin();

    // Handler suscrito a los eventos: los envía a los navegadores.
    void actualizarWeb(const Event& event);

    size_t clientCount() const { return ws_.count(); }

    // Prueba de avisos (POST /api/telegram/test). La función devuelve
    // -1 si los avisos están desactivados, 0 si no se pudo encolar y 1 si sí.
    // Se inyecta desde main para que la web no dependa de Telegram.
    void setNotifyTest(std::function<int()> fn) { notifyTest_ = fn; }

private:
    static void webTask(void* arg);
    void onWsEvent(AsyncWebSocket* server, AsyncWebSocketClient* client,
                   AwsEventType type, void* arg, uint8_t* data, size_t len);
    void buildStatus(JsonObject o);
    void broadcastServers();
    void broadcast(JsonDocument& doc);

    void registerApi();
    void sendJson(AsyncWebServerRequest* req, int code, JsonDocument& doc);
    void sendError(AsyncWebServerRequest* req, int code, const String& msg);
    void notifyRequest(AsyncWebServerRequest* req);

    void handleGetServers(AsyncWebServerRequest* req);
    void handleAddServer(AsyncWebServerRequest* req, JsonVariant& body);
    void handleDeleteServer(AsyncWebServerRequest* req);
    void handleGetEvents(AsyncWebServerRequest* req);
    void handleCheck(AsyncWebServerRequest* req);
    void handleStatus(AsyncWebServerRequest* req);
    void handleGetConfig(AsyncWebServerRequest* req);
    void handlePutConfig(AsyncWebServerRequest* req, JsonVariant& body);
    void handleNotifyTest(AsyncWebServerRequest* req);

    Deps d_;
    std::function<int()> notifyTest_;
    AsyncWebServer server_;
    AsyncWebSocket ws_;
    bool fsOk_ = false;
};
