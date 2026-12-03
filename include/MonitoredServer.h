#pragma once
// Un servicio a monitorizar (la clase "Server" de la hoja de ruta).
//
// Se llama MonitoredServer y no Server porque el framework Arduino ya define
// una clase Server (base de WiFiServer) en un archivo Server.h; usar el mismo
// nombre provocaría choques de nombres y de #include.
//
// El host puede ser una IP (red local) o un nombre de dominio (servidores
// remotos en Internet), que se resuelve por DNS antes de cada comprobación.

#include <Arduino.h>
#include <IPAddress.h>

enum class CheckType {
    TCP,    // El puerto acepta conexiones
    HTTP,   // GET a la ruta y código 2xx/3xx
    HTTPS   // Igual que HTTP pero cifrado (TLS)
};

enum class ServerStatus {
    UNKNOWN,  // Aún no comprobado (o sin red para comprobarlo)
    ONLINE,
    OFFLINE
};

enum class CheckError {
    NONE,
    DNS_FAILED,     // No se pudo resolver el dominio
    NO_RESPONSE,    // Timeout o conexión rechazada
    HTTP_ERROR      // Respondió, pero con un código HTTP de error
};

const char* toString(CheckType type);
const char* toString(ServerStatus status);
const char* toString(CheckError error);

class MonitoredServer {
public:
    MonitoredServer(int id, const String& nombre, const String& host, uint16_t puerto,
                    CheckType tipo = CheckType::TCP, const String& ruta = "/",
                    uint32_t timeoutMs = 3000);

    // Realiza la comprobación (bloqueante, como máximo ~timeoutMs) y
    // actualiza estado, latencia y error. Devuelve true si está disponible.
    bool comprobarEstado();

    int getId() const { return id_; }
    const String& getNombre() const { return nombre_; }
    const String& getHost() const { return host_; }
    uint16_t getPuerto() const { return puerto_; }
    CheckType getTipo() const { return tipo_; }
    const String& getRuta() const { return ruta_; }
    ServerStatus getEstado() const { return estado_; }
    unsigned long getLatencia() const { return latencia_; }
    CheckError getUltimoError() const { return error_; }
    int getUltimoCodigoHttp() const { return codigoHttp_; }

    // Pone el estado en UNKNOWN (p. ej. al perder el WiFi: no sabemos nada).
    void marcarDesconocido() { estado_ = ServerStatus::UNKNOWN; }

    // Latencia a partir de la cual se genera HIGH_LATENCY.
    uint32_t getUmbralLatencia() const { return umbralLatencia_; }
    void setUmbralLatencia(uint32_t ms) { umbralLatencia_ = ms; }
    bool getLatenciaAlta() const { return latenciaAlta_; }
    void setLatenciaAlta(bool alta) { latenciaAlta_ = alta; }

private:
    bool resolver(IPAddress& ip);
    bool comprobarTcp(const IPAddress& ip);
    bool comprobarHttp(bool seguro);

    int id_;
    String nombre_;
    String host_;
    uint16_t puerto_;
    CheckType tipo_;
    String ruta_;
    uint32_t timeoutMs_;

    ServerStatus estado_ = ServerStatus::UNKNOWN;
    unsigned long latencia_ = 0;
    CheckError error_ = CheckError::NONE;
    int codigoHttp_ = 0;
    uint32_t umbralLatencia_ = 500;
    bool latenciaAlta_ = false;
};
