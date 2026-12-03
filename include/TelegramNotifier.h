#pragma once
// Handler "avisarTelegram": manda un mensaje a Telegram cuando pasa algo
// importante, para enterarse aunque no se esté mirando el panel.
//
//   SERVER_DOWN       🔴 servidor caído (host, puerto y motivo)
//   SERVER_RECOVERED  🟢 servidor recuperado y cuánto tiempo estuvo caído
//   SYSTEM_BOOT       🔄 la placa se ha reiniciado (motivo del reinicio)
//   WIFI_RECONNECTED  📶 WiFi recuperado tras un corte
//   INTERNET_UP       🌐 Internet recuperado tras un corte
//   HIGH_LATENCY      🐢 latencia alta (opcional, TELEGRAM_AVISAR_LATENCIA)
//
// Es un suscriptor más del EventManager: el monitor no sabe que existe.
// El handler solo prepara el texto y lo deja en una cola; la tarea
// NotifyTask lo envía por HTTPS. Así el event loop nunca se bloquea
// esperando a Telegram, y si no hay red el mensaje espera y se reintenta.

#include <Arduino.h>
#include <map>
#include "EventManager.h"
#include "ServerMonitor.h"
#include "WiFiManager.h"

class TelegramNotifier {
public:
    static constexpr size_t MAX_TEXT = 384;   // Longitud máxima de un mensaje
    static constexpr size_t QUEUE_LEN = 10;   // Mensajes pendientes como máximo
    static constexpr uint32_t RETRY_MS = 30000;

    TelegramNotifier(ServerMonitor& monitor, WiFiManager& wifi) : monitor_(monitor), wifi_(wifi) {}

    // Suscribe el handler. Con token o chat vacíos la función queda desactivada.
    void begin(EventManager& events, const char* token, const char* chatId,
               bool avisarLatencia = false);

    bool enabled() const { return enabled_; }

    // Handler suscrito a los eventos (se ejecuta en EventTask).
    void avisarTelegram(const Event& e);

    // Encola un mensaje (texto en HTML de Telegram). false si la cola está llena.
    bool enqueue(const String& html);

    // Mensaje de prueba (POST /api/telegram/test).
    bool sendTest();

    uint32_t sent() const { return sent_; }
    uint32_t failed() const { return failed_; }

    static String escapeHtml(const char* s);

private:
    struct Message { char text[MAX_TEXT]; };

    static void notifyTask(void* arg);
    bool post(const char* text, int& httpCode);
    String nombreServidor(int id, const char* fallback, String* detalle);
    static String duracion(uint32_t ms);
    static String hora(const Event& e);
    static const char* motivoReinicio();

    ServerMonitor& monitor_;
    WiFiManager& wifi_;
    QueueHandle_t queue_ = nullptr;
    String token_;
    String chatId_;
    bool enabled_ = false;
    bool avisarLatencia_ = false;
    bool bootPending_ = false;      // Falta avisar del reinicio
    uint32_t wifiLostMs_ = 0;       // Cuándo se perdió el WiFi (0 = no perdido)
    uint32_t internetLostMs_ = 0;
    std::map<int16_t, uint32_t> caidoDesde_;  // id -> millis() de la caída
    volatile uint32_t sent_ = 0;
    volatile uint32_t failed_ = 0;
};
