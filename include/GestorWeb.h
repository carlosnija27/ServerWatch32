#pragma once
// Servidor web del ESP32: dashboard, API REST en JSON y WebSockets.
//
// Usa ESPAsyncWebServer, que es asíncrono y dirigido por eventos: cada
// petición llega como un alVencer ejecutado en la tarea de AsyncTCP (nuestra
// "TareaWeb"). Por eso los manejadores deben ser rápidos y no bloquear: leen una
// copia del estado y, si hay que hacer algo largo (comprobar), publican un
// evento.
//
//   GET    /                   Página principal
//   GET    /api/servidores        Lista de servidores
//   POST   /api/servidores        Añadir servidor (JSON)
//   DELETE /api/servidores/{id}   Eliminar servidor
//   GET    /api/eventos         Últimas incidencias (?limite=N)
//   POST   /api/comprobar          Forzar una comprobación
//   GET    /api/estado         Estado del ESP32
//   GET    /api/config         Configuración del monitor
//   PUT    /api/config         Cambiar intervalo / umbral de fallos
//   WS     /ws                 Eventos en tiempo real (Fase 8)
//
// Fase 8: el manejador actualizarWeb está suscrito a los eventos del sistema y
// los reenvía por WebSocket a todos los navegadores conectados, que se
// actualizan sin recargar. La TareaWeb limpia las conexiones cerradas.

#include <Arduino.h>
#include <functional>
#include <ESPAsyncWebServer.h>
#include "GestorEventos.h"
#include "MonitorServidores.h"
#include "GestorRegistro.h"
#include "Planificador.h"
#include "GestorWiFi.h"

class GestorWeb {
public:
    struct Dependencias {
        GestorEventos& eventos;
        MonitorServidores& monitor;
        GestorRegistro& registro;
        Planificador& planificador;
        GestorWiFi& wifi;
    };

    explicit GestorWeb(const Dependencias& d) : dep_(d), servidor_(80), ws_("/ws") {}

    // Suscribe actualizarWeb. Debe llamarse en setup() antes de crear las
    // tareas (las suscripciones no se protegen con mutex).
    void registrarManejadores();

    // Arranca el servidor. Debe llamarse después de iniciar el WiFi.
    void iniciar();

    // Manejador suscrito a los eventos: los envía a los navegadores.
    void actualizarWeb(const Evento& evento);

    size_t numClientes() const { return ws_.count(); }

    // Prueba de avisos (POST /api/telegram/prueba). La función devuelve
    // -1 si los avisos están desactivados, 0 si no se pudo encolar y 1 si sí.
    // Se inyecta desde main para que la web no dependa de Telegram.
    void setPruebaAviso(std::function<int()> fn) { pruebaAviso_ = fn; }

private:
    static void tareaWeb(void* arg);
    void alEventoWs(AsyncWebSocket* server, AsyncWebSocketClient* cliente,
                   AwsEventType tipo, void* arg, uint8_t* datos, size_t len);
    void construirEstado(JsonObject o);
    void difundirServidores();
    void difundir(JsonDocument& doc);

    void registrarApi();
    void enviarJson(AsyncWebServerRequest* pet, int codigo, JsonDocument& doc);
    void enviarError(AsyncWebServerRequest* pet, int codigo, const String& mensaje);
    void notificarPeticion(AsyncWebServerRequest* pet);

    void atenderGetServidores(AsyncWebServerRequest* pet);
    void atenderAnadirServidor(AsyncWebServerRequest* pet, JsonVariant& cuerpo);
    void atenderEliminarServidor(AsyncWebServerRequest* pet);
    void atenderGetEventos(AsyncWebServerRequest* pet);
    void atenderComprobar(AsyncWebServerRequest* pet);
    void atenderEstado(AsyncWebServerRequest* pet);
    void atenderGetConfig(AsyncWebServerRequest* pet);
    void atenderPutConfig(AsyncWebServerRequest* pet, JsonVariant& cuerpo);
    void atenderPruebaAviso(AsyncWebServerRequest* pet);

    Dependencias dep_;
    std::function<int()> pruebaAviso_;
    AsyncWebServer servidor_;
    AsyncWebSocket ws_;
    bool fsMontado_ = false;
};
