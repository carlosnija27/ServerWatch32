#pragma once
// Máquina de estados de un servidor.
//
//            éxito                      éxito
//   UNKNOWN ───────► UP ◄─────────────────────────┐
//      │             │ fallo                      │ éxito
//      │             ▼                            │ (falsa alarma)
//      │          FAILING ── fallo x N ──► DOWN ──┘ éxito → RECOVERED
//      └─────── fallo x N ───────────────────►
//
// Para evitar falsas alarmas, un servidor solo pasa a DOWN tras N fallos
// consecutivos (3 por defecto). Un único fallo lo deja en FAILING.
//
// No depende de Arduino ni de la red: se puede probar de forma aislada.

#include <stdint.h>

enum class ServerState : uint8_t {
    UNKNOWN,  // Aún sin datos
    UP,       // Disponible
    FAILING,  // Ha fallado alguna vez, pendiente de confirmar
    DOWN      // Caída confirmada
};

// Qué ha cambiado tras una comprobación (para generar el evento adecuado).
enum class Transition : uint8_t {
    NONE,
    BECAME_UP,      // UNKNOWN -> UP          => SERVER_UP
    RECOVERED,      // DOWN -> UP             => SERVER_RECOVERED
    SUSPECT,        // UP -> FAILING          (aviso, sin alerta)
    FALSE_ALARM,    // FAILING -> UP          (se evitó una falsa alarma)
    BECAME_DOWN     // FAILING/UNKNOWN -> DOWN => SERVER_DOWN
};

inline const char* toString(ServerState s) {
    switch (s) {
        case ServerState::UNKNOWN: return "UNKNOWN";
        case ServerState::UP:      return "ONLINE";
        case ServerState::FAILING: return "FAILING";
        case ServerState::DOWN:    return "OFFLINE";
    }
    return "?";
}

class ServerStateMachine {
public:
    explicit ServerStateMachine(uint8_t failThreshold = 3) : threshold_(failThreshold) {}

    Transition onSuccess() {
        failures_ = 0;
        switch (state_) {
            case ServerState::UNKNOWN: state_ = ServerState::UP; return Transition::BECAME_UP;
            case ServerState::DOWN:    state_ = ServerState::UP; return Transition::RECOVERED;
            case ServerState::FAILING: state_ = ServerState::UP; return Transition::FALSE_ALARM;
            case ServerState::UP:      return Transition::NONE;
        }
        return Transition::NONE;
    }

    Transition onFailure() {
        if (failures_ < 255) failures_++;
        switch (state_) {
            case ServerState::UP:
                if (failures_ >= threshold_) { state_ = ServerState::DOWN; return Transition::BECAME_DOWN; }
                state_ = ServerState::FAILING;
                return Transition::SUSPECT;
            case ServerState::FAILING:
            case ServerState::UNKNOWN:
                if (failures_ >= threshold_) { state_ = ServerState::DOWN; return Transition::BECAME_DOWN; }
                return Transition::NONE;
            case ServerState::DOWN:
                return Transition::NONE;
        }
        return Transition::NONE;
    }

    ServerState state() const { return state_; }
    uint8_t failures() const { return failures_; }
    uint8_t threshold() const { return threshold_; }
    void setThreshold(uint8_t n) { threshold_ = n < 1 ? 1 : n; }

private:
    ServerState state_ = ServerState::UNKNOWN;
    uint8_t failures_ = 0;
    uint8_t threshold_;
};
