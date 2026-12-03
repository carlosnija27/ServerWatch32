#pragma once
// Manejador "generarAlerta": avisa de los problemas.
//
// - Escribe [ALERTA] por el monitor serie.
// - Usa el LED RGB de la placa (GPIO 48 en la ESP32-S3-DevKitC-1) como
//   semáforo, sin necesidad de componentes adicionales:
//     verde    todo correcto
//     amarillo algún servidor con latencia alta
//     rojo     algún servidor caído
//     magenta  hay WiFi pero no Internet
//     azul     sin WiFi
//     blanco   arrancando

#include <Arduino.h>
#include <set>
#include "GestorEventos.h"

// Si tu placa tiene el LED RGB en otro pin (algunas v1.1 usan el 38),
// defínelo en platformio.ini con -D PIN_LED_ESTADO=38. Con -1 se desactiva.
#ifndef PIN_LED_ESTADO
#ifdef RGB_BUILTIN
#define PIN_LED_ESTADO RGB_BUILTIN
#else
#define PIN_LED_ESTADO -1
#endif
#endif

class GestorAlertas {
public:
    void iniciar(GestorEventos& eventos);

    void generarAlerta(const Evento& evento);

    size_t servidoresCaidos() const { return caidos_.size(); }
    size_t servidoresLentos() const { return lentos_.size(); }

private:
    void actualizarLed();
    void ponerLed(uint8_t r, uint8_t g, uint8_t b);

    std::set<int16_t> caidos_;   // Servidores caídos
    std::set<int16_t> lentos_;   // Servidores con latencia alta
    bool hayWifi_ = false;
    bool hayInternet_ = true;
};
