#pragma once
// Un servicio a monitorizar (la clase "Server" de la hoja de ruta).
//
// Se llama ServidorMonitorizado y no Server porque el framework Arduino ya define
// una clase Server (base de WiFiServer) en un archivo Server.h; usar el mismo
// nombre provocaría choques de nombres y de #include.
//
// Separa tres cosas:
//   ConfigServidor  qué hay que comprobar (lo que introduce el usuario)
//   ResultadoComprobacion   resultado de una comprobación de red
//   estado        máquina de estados, latencia, historial...
//
// La comprobación de red (comprobar) es estática y no toca el estado, para que
// la tarea de monitorización pueda hacerla sin bloquear al resto del sistema.

#include <Arduino.h>
#include <IPAddress.h>
#include "MaquinaEstados.h"

enum class TipoComprobacion : uint8_t {
    TCP,    // El puerto acepta conexiones
    HTTP,   // GET a la ruta y código 2xx/3xx
    HTTPS   // Igual que HTTP pero cifrado (TLS)
};

enum class ErrorComprobacion : uint8_t {
    NINGUNO,
    DNS_FALLIDO,     // No se pudo resolver el dominio
    SIN_RESPUESTA,    // Timeout o conexión rechazada
    ERROR_HTTP      // Respondió, pero con un código HTTP de error
};

const char* aTexto(TipoComprobacion tipo);
const char* aTexto(ErrorComprobacion error);
bool analizarTipoComprobacion(const String& s, TipoComprobacion& salida);

struct ConfigServidor {
    int id = 0;
    String nombre;
    String host;           // IP o dominio
    uint16_t puerto = 80;
    TipoComprobacion tipo = TipoComprobacion::TCP;
    String ruta = "/";     // Solo HTTP/HTTPS
    uint32_t timeoutMs = 3000;
    uint32_t umbralLatencia = 500;  // ms para LATENCIA_ALTA
};

struct ResultadoComprobacion {
    bool ok = false;
    uint32_t latencia = 0;
    ErrorComprobacion error = ErrorComprobacion::NINGUNO;
    int codigoHttp = 0;
};

class ServidorMonitorizado {
public:
    static constexpr size_t HISTORIAL = 30;            // Últimas latencias guardadas
    static constexpr uint16_t HISTORIAL_FALLO = 0xFFFF;  // Marca de comprobación fallida

    ServidorMonitorizado() = default;
    explicit ServidorMonitorizado(const ConfigServidor& cfg, uint8_t umbralFallos = 3);
    // Atajo compatible con las fases anteriores.
    ServidorMonitorizado(int id, const String& nombre, const String& host, uint16_t puerto,
                    TipoComprobacion tipo = TipoComprobacion::TCP, const String& ruta = "/",
                    uint32_t timeoutMs = 3000);

    // Hace la comprobación de red (bloqueante, máx. ~timeoutMs). No modifica nada.
    static ResultadoComprobacion comprobar(const ConfigServidor& cfg);

    // Aplica un resultado: actualiza la máquina de estados, latencia e historial.
    Transicion aplicarResultado(const ResultadoComprobacion& r);

    const ConfigServidor& config() const { return cfg_; }
    int getId() const { return cfg_.id; }
    const String& getNombre() const { return cfg_.nombre; }
    const String& getHost() const { return cfg_.host; }
    uint16_t getPuerto() const { return cfg_.puerto; }
    TipoComprobacion getTipo() const { return cfg_.tipo; }
    bool esRemoto() const;

    EstadoServidor getEstado() const { return maquina_.estado(); }
    uint8_t getFallos() const { return maquina_.fallos(); }
    void setUmbralFallos(uint8_t n) { maquina_.setUmbral(n); }
    const ResultadoComprobacion& getUltimoResultado() const { return ultimo_; }
    uint32_t getLatencia() const { return ultimo_.latencia; }
    uint32_t getUltimaComprobacion() const { return ultimaComprobacion_; }
    uint32_t getUmbralLatencia() const { return cfg_.umbralLatencia; }
    void setUmbralLatencia(uint32_t ms) { cfg_.umbralLatencia = ms; }

    bool getLatenciaAlta() const { return latenciaAlta_; }
    void setLatenciaAlta(bool alta) { latenciaAlta_ = alta; }

    // En pausa: no se ha podido comprobar por falta de red (no es una caída).
    bool getEnPausa() const { return enPausa_; }
    void setEnPausa(bool p) { enPausa_ = p; }

    // Historial de latencias en orden cronológico (HISTORIAL_FALLO = fallo).
    size_t getHistorial(uint16_t* salida, size_t max) const;

private:
    static bool resolver(const String& host, IPAddress& ip);
    static void comprobarTcp(const ConfigServidor& cfg, const IPAddress& ip, ResultadoComprobacion& r);
    static void comprobarHttp(const ConfigServidor& cfg, ResultadoComprobacion& r);

    ConfigServidor cfg_;
    MaquinaEstados maquina_;
    ResultadoComprobacion ultimo_;
    uint32_t ultimaComprobacion_ = 0;
    bool latenciaAlta_ = false;
    bool enPausa_ = false;

    uint16_t historial_[HISTORIAL] = {};
    size_t cabezaHistorial_ = 0;
    size_t cantidadHistorial_ = 0;
};
