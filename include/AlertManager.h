#pragma once
// Handler "generarAlerta": avisa de los problemas.
//
// - Escribe [ALERT] por el monitor serie.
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
#include "EventManager.h"

// Si tu placa tiene el LED RGB en otro pin (algunas v1.1 usan el 38),
// defínelo en platformio.ini con -D STATUS_LED_PIN=38. Con -1 se desactiva.
#ifndef STATUS_LED_PIN
#ifdef RGB_BUILTIN
#define STATUS_LED_PIN RGB_BUILTIN
#else
#define STATUS_LED_PIN -1
#endif
#endif

class AlertManager {
public:
    void begin(EventManager& events);

    void generarAlerta(const Event& event);

    size_t serversDown() const { return down_.size(); }
    size_t serversSlow() const { return slow_.size(); }

private:
    void updateLed();
    void setLed(uint8_t r, uint8_t g, uint8_t b);

    std::set<int16_t> down_;   // Servidores caídos
    std::set<int16_t> slow_;   // Servidores con latencia alta
    bool wifiOk_ = false;
    bool internetOk_ = true;
};
