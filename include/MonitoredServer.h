#pragma once
// Un servicio a monitorizar (la clase "Server" de la hoja de ruta).
//
// Se llama MonitoredServer y no Server porque el framework Arduino ya define
// una clase Server (base de WiFiServer) en un archivo Server.h; usar el mismo
// nombre provocaría choques de nombres y de #include.
//
// Separa tres cosas:
//   ServerConfig  qué hay que comprobar (lo que introduce el usuario)
//   CheckResult   resultado de una comprobación de red
//   estado        máquina de estados, latencia, historial...
//
// La comprobación de red (comprobar) es estática y no toca el estado, para que
// la tarea de monitorización pueda hacerla sin bloquear al resto del sistema.

#include <Arduino.h>
#include <IPAddress.h>
#include "ServerStateMachine.h"

enum class CheckType : uint8_t {
    TCP,    // El puerto acepta conexiones
    HTTP,   // GET a la ruta y código 2xx/3xx
    HTTPS   // Igual que HTTP pero cifrado (TLS)
};

enum class CheckError : uint8_t {
    NONE,
    DNS_FAILED,     // No se pudo resolver el dominio
    NO_RESPONSE,    // Timeout o conexión rechazada
    HTTP_ERROR      // Respondió, pero con un código HTTP de error
};

const char* toString(CheckType type);
const char* toString(CheckError error);
bool parseCheckType(const String& s, CheckType& out);

struct ServerConfig {
    int id = 0;
    String nombre;
    String host;           // IP o dominio
    uint16_t puerto = 80;
    CheckType tipo = CheckType::TCP;
    String ruta = "/";     // Solo HTTP/HTTPS
    uint32_t timeoutMs = 3000;
    uint32_t umbralLatencia = 500;  // ms para HIGH_LATENCY
};

struct CheckResult {
    bool ok = false;
    uint32_t latencia = 0;
    CheckError error = CheckError::NONE;
    int codigoHttp = 0;
};

class MonitoredServer {
public:
    static constexpr size_t HISTORY = 30;            // Últimas latencias guardadas
    static constexpr uint16_t HISTORY_FAIL = 0xFFFF;  // Marca de comprobación fallida

    MonitoredServer() = default;
    explicit MonitoredServer(const ServerConfig& cfg, uint8_t failThreshold = 3);
    // Atajo compatible con las fases anteriores.
    MonitoredServer(int id, const String& nombre, const String& host, uint16_t puerto,
                    CheckType tipo = CheckType::TCP, const String& ruta = "/",
                    uint32_t timeoutMs = 3000);

    // Hace la comprobación de red (bloqueante, máx. ~timeoutMs). No modifica nada.
    static CheckResult comprobar(const ServerConfig& cfg);

    // Aplica un resultado: actualiza la máquina de estados, latencia e historial.
    Transition aplicarResultado(const CheckResult& r);

    const ServerConfig& config() const { return cfg_; }
    int getId() const { return cfg_.id; }
    const String& getNombre() const { return cfg_.nombre; }
    const String& getHost() const { return cfg_.host; }
    uint16_t getPuerto() const { return cfg_.puerto; }
    CheckType getTipo() const { return cfg_.tipo; }
    bool esRemoto() const;

    ServerState getEstado() const { return sm_.state(); }
    uint8_t getFallos() const { return sm_.failures(); }
    void setUmbralFallos(uint8_t n) { sm_.setThreshold(n); }
    const CheckResult& getUltimoResultado() const { return last_; }
    uint32_t getLatencia() const { return last_.latencia; }
    uint32_t getUltimaComprobacion() const { return lastCheckEpoch_; }
    uint32_t getUmbralLatencia() const { return cfg_.umbralLatencia; }
    void setUmbralLatencia(uint32_t ms) { cfg_.umbralLatencia = ms; }

    bool getLatenciaAlta() const { return latenciaAlta_; }
    void setLatenciaAlta(bool alta) { latenciaAlta_ = alta; }

    // En pausa: no se ha podido comprobar por falta de red (no es una caída).
    bool getEnPausa() const { return enPausa_; }
    void setEnPausa(bool p) { enPausa_ = p; }

    // Historial de latencias en orden cronológico (HISTORY_FAIL = fallo).
    size_t getHistorial(uint16_t* out, size_t max) const;

private:
    static bool resolver(const String& host, IPAddress& ip);
    static void comprobarTcp(const ServerConfig& cfg, const IPAddress& ip, CheckResult& r);
    static void comprobarHttp(const ServerConfig& cfg, CheckResult& r);

    ServerConfig cfg_;
    ServerStateMachine sm_;
    CheckResult last_;
    uint32_t lastCheckEpoch_ = 0;
    bool latenciaAlta_ = false;
    bool enPausa_ = false;

    uint16_t hist_[HISTORY] = {};
    size_t histHead_ = 0;
    size_t histCount_ = 0;
};
