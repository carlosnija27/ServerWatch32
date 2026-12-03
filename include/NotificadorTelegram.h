#pragma once
// Manejador "avisarTelegram": manda un mensaje a Telegram cuando pasa algo
// importante, para enterarse aunque no se esté mirando el panel.
//
//   SERVIDOR_CAIDO       🔴 servidor caído (host, puerto y motivo)
//   SERVIDOR_RECUPERADO  🟢 servidor recuperado y cuánto tiempo estuvo caído
//   SISTEMA_ARRANCADO       🔄 la placa se ha reiniciado (motivo del reinicio)
//   WIFI_RECONECTADO  📶 WiFi recuperado tras un corte
//   INTERNET_RECUPERADO       🌐 Internet recuperado tras un corte
//   LATENCIA_ALTA      🐢 latencia alta (opcional, TELEGRAM_AVISAR_LATENCIA)
//
// Es un suscriptor más del GestorEventos: el monitor no sabe que existe.
// El manejador solo prepara el texto y lo deja en una cola; la tarea
// TareaAvisos lo envía por HTTPS. Así el bucle de eventos nunca se bloquea
// esperando a Telegram, y si no hay red el mensaje espera y se reintenta.

#include <Arduino.h>
#include <map>
#include "GestorEventos.h"
#include "MonitorServidores.h"
#include "GestorWiFi.h"

class NotificadorTelegram {
public:
    static constexpr size_t MAX_TEXTO = 384;   // Longitud máxima de un mensaje
    static constexpr size_t LONG_COLA = 10;   // Mensajes pendientes como máximo
    static constexpr uint32_t REINTENTO_MS = 30000;

    NotificadorTelegram(MonitorServidores& monitor, GestorWiFi& wifi) : monitor_(monitor), wifi_(wifi) {}

    // Suscribe el manejador. Con token o chat vacíos la función queda desactivada.
    void iniciar(GestorEventos& eventos, const char* token, const char* chatId,
               bool avisarLatencia = false);

    bool activo() const { return activo_; }

    // Manejador suscrito a los eventos (se ejecuta en TareaEventos).
    void avisarTelegram(const Evento& e);

    // Encola un mensaje (texto en HTML de Telegram). false si la cola está llena.
    bool encolar(const String& html);

    // Mensaje de prueba (POST /api/telegram/prueba).
    bool enviarPrueba();

    uint32_t enviados() const { return enviados_; }
    uint32_t fallidos() const { return fallidos_; }

    static String escaparHtml(const char* s);

private:
    struct Mensaje { char texto[MAX_TEXTO]; };

    static void tareaAvisos(void* arg);
    bool enviar(const char* texto, int& codigoHttp);
    String nombreServidor(int id, const char* alternativo, String* detalle);
    static String duracion(uint32_t ms);
    static String hora(const Evento& e);
    static const char* motivoReinicio();

    MonitorServidores& monitor_;
    GestorWiFi& wifi_;
    QueueHandle_t cola_ = nullptr;
    String token_;
    String chatId_;
    bool activo_ = false;
    bool avisarLatencia_ = false;
    bool arranquePendiente_ = false;      // Falta avisar del reinicio
    uint32_t wifiPerdidoMs_ = 0;       // Cuándo se perdió el WiFi (0 = no perdido)
    uint32_t internetPerdidoMs_ = 0;
    std::map<int16_t, uint32_t> caidoDesde_;  // id -> millis() de la caída
    volatile uint32_t enviados_ = 0;
    volatile uint32_t fallidos_ = 0;
};
