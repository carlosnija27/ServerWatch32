#include "GestorAlertas.h"

#define LOG_ALERT(fmt, ...) Serial.printf("[ALERTA] " fmt "\n", ##__VA_ARGS__)

// Prepara el LED y suscribe generarAlerta a los eventos que afectan al estado.
void GestorAlertas::iniciar(GestorEventos& eventos) {
    auto manejador = [this](const Evento& e) { generarAlerta(e); };
    const TipoEvento tipos[] = {
        TipoEvento::SERVIDOR_CAIDO, TipoEvento::SERVIDOR_RECUPERADO, TipoEvento::SERVIDOR_EN_LINEA,
        TipoEvento::LATENCIA_ALTA, TipoEvento::LATENCIA_NORMAL, TipoEvento::SERVIDOR_ELIMINADO,
        TipoEvento::WIFI_DESCONECTADO, TipoEvento::IP_OBTENIDA, TipoEvento::WIFI_RECONECTADO,
        TipoEvento::INTERNET_CAIDO, TipoEvento::INTERNET_RECUPERADO,
    };
    for (TipoEvento t : tipos) {
        eventos.suscribir(t, manejador, "GestorAlertas::generarAlerta");
    }
    ponerLed(20, 20, 20);  // Blanco tenue: arrancando
}

// Manejador: escribe [ALERTA] en el monitor serie, apunta qué servidores
// están caídos o lentos y actualiza el color del LED.
void GestorAlertas::generarAlerta(const Evento& e) {
    switch (e.tipo) {
        case TipoEvento::SERVIDOR_CAIDO:
            caidos_.insert(e.idServidor);
            LOG_ALERT("¡%s está CAÍDO!", e.texto);
            break;
        case TipoEvento::SERVIDOR_RECUPERADO:
            caidos_.erase(e.idServidor);
            LOG_ALERT("%s se ha recuperado (%ld ms)", e.texto, (long)e.valor);
            break;
        case TipoEvento::SERVIDOR_EN_LINEA:
            caidos_.erase(e.idServidor);
            break;
        case TipoEvento::LATENCIA_ALTA:
            lentos_.insert(e.idServidor);
            LOG_ALERT("%s responde lento: %ld ms", e.texto, (long)e.valor);
            break;
        case TipoEvento::LATENCIA_NORMAL:
            lentos_.erase(e.idServidor);
            break;
        case TipoEvento::SERVIDOR_ELIMINADO:
            caidos_.erase(e.idServidor);
            lentos_.erase(e.idServidor);
            break;
        case TipoEvento::WIFI_DESCONECTADO:
            hayWifi_ = false;
            LOG_ALERT("Sin WiFi: no es una caída de los servidores, se pausa la monitorización");
            break;
        case TipoEvento::IP_OBTENIDA:
        case TipoEvento::WIFI_RECONECTADO:
            hayWifi_ = true;
            break;
        case TipoEvento::INTERNET_CAIDO:
            hayInternet_ = false;
            LOG_ALERT("Sin acceso a Internet: se pausan los servidores remotos");
            break;
        case TipoEvento::INTERNET_RECUPERADO:
            hayInternet_ = true;
            break;
        default:
            break;
    }
    actualizarLed();
}

// Elige el color según el problema más grave: sin WiFi > servidor caído >
// sin Internet > latencia alta > todo correcto.
void GestorAlertas::actualizarLed() {
    if (!hayWifi_)              ponerLed(0, 0, 40);    // Azul
    else if (!caidos_.empty())   ponerLed(60, 0, 0);    // Rojo
    else if (!hayInternet_)     ponerLed(40, 0, 40);   // Magenta
    else if (!lentos_.empty())   ponerLed(50, 30, 0);   // Amarillo
    else                       ponerLed(0, 40, 0);    // Verde
}

// Enciende el LED RGB integrado (WS2812) con el color indicado.
void GestorAlertas::ponerLed(uint8_t r, uint8_t g, uint8_t b) {
    // RGB_BUILTIN es una constante, no un número de preprocesador: se
    // comprueba en tiempo de ejecución.
    const int pin = PIN_LED_ESTADO;
    if (pin >= 0) {
        neopixelWrite(static_cast<uint8_t>(pin), r, g, b);
    }
}
