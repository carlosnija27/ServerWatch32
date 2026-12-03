#pragma once
// Máquina de estados de un servidor.
//
//              éxito                         éxito
//   DESCONOCIDO ───────► EN_LINEA ◄──────────────────────┐
//      │                   │ fallo                       │ éxito
//      │                   ▼                             │ (falsa alarma)
//      │               FALLANDO ── fallo x N ──► CAIDO ──┘ éxito → RECUPERADO
//      └─────────── fallo x N ─────────────────►
//
// Para evitar falsas alarmas, un servidor solo pasa a CAIDO tras N fallos
// consecutivos (3 por defecto). Un único fallo lo deja en FALLANDO.
//
// No depende de Arduino ni de la red: se puede probar de forma aislada.

#include <stdint.h>

enum class EstadoServidor : uint8_t {
    DESCONOCIDO,  // Aún sin datos
    EN_LINEA,     // Disponible
    FALLANDO,     // Ha fallado alguna vez, pendiente de confirmar
    CAIDO         // Caída confirmada
};

// Qué ha cambiado tras una comprobación (para generar el evento adecuado).
enum class Transicion : uint8_t {
    NINGUNA,
    PASA_A_EN_LINEA,  // DESCONOCIDO -> EN_LINEA      => SERVIDOR_EN_LINEA
    RECUPERADO,       // CAIDO -> EN_LINEA            => SERVIDOR_RECUPERADO
    SOSPECHA,         // EN_LINEA -> FALLANDO         (aviso, sin alerta)
    FALSA_ALARMA,     // FALLANDO -> EN_LINEA         (se evitó una falsa alarma)
    PASA_A_CAIDO      // FALLANDO/DESCONOCIDO -> CAIDO => SERVIDOR_CAIDO
};

inline const char* aTexto(EstadoServidor s) {
    switch (s) {
        case EstadoServidor::DESCONOCIDO: return "DESCONOCIDO";
        case EstadoServidor::EN_LINEA:      return "EN_LINEA";
        case EstadoServidor::FALLANDO: return "FALLANDO";
        case EstadoServidor::CAIDO:    return "CAIDO";
    }
    return "?";
}

class MaquinaEstados {
public:
    explicit MaquinaEstados(uint8_t umbralFallos = 3) : umbral_(umbralFallos) {}

    Transicion registrarExito() {
        fallos_ = 0;
        switch (estado_) {
            case EstadoServidor::DESCONOCIDO: estado_ = EstadoServidor::EN_LINEA; return Transicion::PASA_A_EN_LINEA;
            case EstadoServidor::CAIDO:    estado_ = EstadoServidor::EN_LINEA; return Transicion::RECUPERADO;
            case EstadoServidor::FALLANDO: estado_ = EstadoServidor::EN_LINEA; return Transicion::FALSA_ALARMA;
            case EstadoServidor::EN_LINEA:      return Transicion::NINGUNA;
        }
        return Transicion::NINGUNA;
    }

    Transicion registrarFallo() {
        if (fallos_ < 255) fallos_++;
        switch (estado_) {
            case EstadoServidor::EN_LINEA:
                if (fallos_ >= umbral_) { estado_ = EstadoServidor::CAIDO; return Transicion::PASA_A_CAIDO; }
                estado_ = EstadoServidor::FALLANDO;
                return Transicion::SOSPECHA;
            case EstadoServidor::FALLANDO:
            case EstadoServidor::DESCONOCIDO:
                if (fallos_ >= umbral_) { estado_ = EstadoServidor::CAIDO; return Transicion::PASA_A_CAIDO; }
                return Transicion::NINGUNA;
            case EstadoServidor::CAIDO:
                return Transicion::NINGUNA;
        }
        return Transicion::NINGUNA;
    }

    EstadoServidor estado() const { return estado_; }
    uint8_t fallos() const { return fallos_; }
    uint8_t umbral() const { return umbral_; }
    void setUmbral(uint8_t n) { umbral_ = n < 1 ? 1 : n; }

private:
    EstadoServidor estado_ = EstadoServidor::DESCONOCIDO;
    uint8_t fallos_ = 0;
    uint8_t umbral_;
};
