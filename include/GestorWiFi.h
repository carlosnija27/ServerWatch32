#pragma once
// Gestiona la conexión WiFi y traduce los eventos del sistema (callbacks de
// WiFi.onEvent) a nuestros propios TipoEvento.
//
// Los callbacks de WiFi se ejecutan en la tarea interna de eventos del ESP32,
// no en loop(). Por eso aquí solo se anotan cosas (flags) y se notifica al
// oyente; la reconexión, que es lenta, se hace desde actualizar() en loop().

#include <Arduino.h>
#include <WiFi.h>
#include <functional>
#include "TipoEvento.h"

class GestorWiFi {
public:
    using Oyente = std::function<void(TipoEvento)>;

    // Registra la función a la que se avisará de cada evento de WiFi.
    void alEvento(Oyente oyente) { oyente_ = oyente; }

    void iniciar(const char* ssid, const char* contrasena);

    // Debe llamarse a menudo desde loop(): gestiona los reintentos.
    void actualizar();

    bool estaConectado() const { return tieneIp_; }
    IPAddress getIp() const { return WiFi.localIP(); }
    int getRssi() const { return WiFi.RSSI(); }

private:
    void atenderEventoSistema(arduino_event_id_t evento, arduino_event_info_t info);
    void emitir(TipoEvento tipo);

    Oyente oyente_;
    String ssid_;
    String contrasena_;

    volatile bool tieneIp_ = false;
    volatile bool tuvoIp_ = false;      // Para distinguir IP_OBTENIDA de WIFI_RECONECTADO
    volatile bool reconexionPendiente_ = false;
    volatile unsigned long desconectadoEn_ = 0;

    unsigned long ultimoIntento_ = 0;
    unsigned long esperaReintento_ = REINTENTO_MIN_MS;

    static constexpr unsigned long REINTENTO_MIN_MS = 2000;
    static constexpr unsigned long REINTENTO_MAX_MS = 30000;
};
