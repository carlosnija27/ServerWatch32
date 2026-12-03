#include "ServidorMonitorizado.h"
#include "UtilRed.h"

#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>

// Nombre del tipo de comprobación, tal como aparece en el JSON.
const char* aTexto(TipoComprobacion tipo) {
    switch (tipo) {
        case TipoComprobacion::TCP:   return "TCP";
        case TipoComprobacion::HTTP:  return "HTTP";
        case TipoComprobacion::HTTPS: return "HTTPS";
    }
    return "?";
}

// Motivo de un fallo en texto legible (dashboard y Telegram).
const char* aTexto(ErrorComprobacion error) {
    switch (error) {
        case ErrorComprobacion::NINGUNO:        return "sin error";
        case ErrorComprobacion::DNS_FALLIDO:  return "no se pudo resolver el dominio";
        case ErrorComprobacion::SIN_RESPUESTA: return "sin respuesta";
        case ErrorComprobacion::ERROR_HTTP:  return "error HTTP";
    }
    return "?";
}

// Convierte "TCP", "HTTP" o "HTTPS" (sin distinguir mayúsculas) al enum.
bool analizarTipoComprobacion(const String& s, TipoComprobacion& salida) {
    if (s.equalsIgnoreCase("TCP"))   { salida = TipoComprobacion::TCP;   return true; }
    if (s.equalsIgnoreCase("HTTP"))  { salida = TipoComprobacion::HTTP;  return true; }
    if (s.equalsIgnoreCase("HTTPS")) { salida = TipoComprobacion::HTTPS; return true; }
    return false;
}

// Crea el servidor a partir de su configuración.
ServidorMonitorizado::ServidorMonitorizado(const ConfigServidor& cfg, uint8_t umbralFallos)
    : cfg_(cfg), maquina_(umbralFallos) {}

// Constructor cómodo con los datos sueltos (se usa en las pruebas).
ServidorMonitorizado::ServidorMonitorizado(int id, const String& nombre, const String& host,
                                 uint16_t puerto, TipoComprobacion tipo, const String& ruta,
                                 uint32_t timeoutMs) {
    cfg_.id = id;
    cfg_.nombre = nombre;
    cfg_.host = host;
    cfg_.puerto = puerto;
    cfg_.tipo = tipo;
    cfg_.ruta = ruta;
    cfg_.timeoutMs = timeoutMs;
}

// Remoto = fuera de la red local (se llega por Internet).
bool ServidorMonitorizado::esRemoto() const {
    return !utilred::esHostLocal(cfg_.host.c_str());
}

// ---------------------------------------------------------------------------
// Comprobación de red
// ---------------------------------------------------------------------------

// Hace una comprobación completa y mide la latencia. Es estática y no toca
// el estado del servidor: así TareaMonitor puede llamarla sin tener el mutex.
ResultadoComprobacion ServidorMonitorizado::comprobar(const ConfigServidor& cfg) {
    ResultadoComprobacion r;
    // Resolvemos primero para distinguir un fallo de DNS de una caída real;
    // HTTPClient vuelve a resolver pero usa la caché.
    IPAddress ip;
    if (!resolver(cfg.host, ip)) {
        r.error = ErrorComprobacion::DNS_FALLIDO;
        return r;
    }
    if (cfg.tipo == TipoComprobacion::TCP) {
        comprobarTcp(cfg, ip, r);
    } else {
        comprobarHttp(cfg, r);
    }
    return r;
}

// Pasa un dominio a IP con el DNS (si ya es una IP, no hace nada).
bool ServidorMonitorizado::resolver(const String& host, IPAddress& ip) {
    if (ip.fromString(host)) {
        return true;  // Ya era una IP
    }
    return WiFi.hostByName(host.c_str(), ip) == 1;
}

// TCP: el servidor está disponible si acepta la conexión en el puerto.
void ServidorMonitorizado::comprobarTcp(const ConfigServidor& cfg, const IPAddress& ip, ResultadoComprobacion& r) {
    WiFiClient cliente;
    unsigned long inicio = millis();
    bool conectado = cliente.connect(ip, cfg.puerto, cfg.timeoutMs);
    unsigned long fin = millis();
    cliente.stop();

    if (!conectado) {
        r.error = ErrorComprobacion::SIN_RESPUESTA;
        return;
    }
    r.ok = true;
    r.latencia = fin - inicio;
}

// HTTP/HTTPS: hace un GET a la ruta y acepta los códigos 2xx y 3xx.
void ServidorMonitorizado::comprobarHttp(const ConfigServidor& cfg, ResultadoComprobacion& r) {
    const bool seguro = cfg.tipo == TipoComprobacion::HTTPS;
    WiFiClient clientePlano;
    WiFiClientSecure clienteSeguro;
    WiFiClient& cliente = seguro ? static_cast<WiFiClient&>(clienteSeguro) : clientePlano;
    if (seguro) {
        // No verificamos el certificado: queremos saber si el servicio
        // responde, no autenticarlo. Además así funcionan los autofirmados.
        clienteSeguro.setInsecure();
        clienteSeguro.setHandshakeTimeout(cfg.timeoutMs / 1000 + 1);
    }

    HTTPClient http;
    http.setConnectTimeout(cfg.timeoutMs);
    http.setTimeout(cfg.timeoutMs);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);  // un 3xx ya indica que responde
    http.setReuse(false);
    http.setUserAgent("ServerWatch32");

    unsigned long inicio = millis();
    if (!http.begin(cliente, cfg.host, cfg.puerto, cfg.ruta, seguro)) {
        r.error = ErrorComprobacion::SIN_RESPUESTA;
        return;
    }
    int codigo = http.GET();  // Solo lee las cabeceras, no descarga el cuerpo
    unsigned long fin = millis();
    http.end();

    if (codigo <= 0) {
        // Códigos negativos de HTTPClient: conexión rechazada, timeout...
        r.error = ErrorComprobacion::SIN_RESPUESTA;
        return;
    }
    r.codigoHttp = codigo;
    r.latencia = fin - inicio;
    if (codigo >= 200 && codigo < 400) {
        r.ok = true;
    } else {
        r.error = ErrorComprobacion::ERROR_HTTP;
    }
}

// ---------------------------------------------------------------------------
// Estado
// ---------------------------------------------------------------------------

// Guarda el resultado, lo añade al historial y avanza la máquina de estados.
// Devuelve la transición para que el monitor publique el evento adecuado.
Transicion ServidorMonitorizado::aplicarResultado(const ResultadoComprobacion& r) {
    ultimo_ = r;
    enPausa_ = false;
    time_t ahora = time(nullptr);
    ultimaComprobacion_ = ahora > 1700000000 ? static_cast<uint32_t>(ahora) : 0;

    historial_[cabezaHistorial_] = r.ok ? static_cast<uint16_t>(min<uint32_t>(r.latencia, 0xFFFE)) : HISTORIAL_FALLO;
    cabezaHistorial_ = (cabezaHistorial_ + 1) % HISTORIAL;
    if (cantidadHistorial_ < HISTORIAL) cantidadHistorial_++;

    return r.ok ? maquina_.registrarExito() : maquina_.registrarFallo();
}

// Copia el historial de latencias, del más antiguo al más reciente.
size_t ServidorMonitorizado::getHistorial(uint16_t* salida, size_t max) const {
    size_t n = min(max, cantidadHistorial_);
    size_t start = (cabezaHistorial_ + HISTORIAL - n) % HISTORIAL;
    for (size_t i = 0; i < n; i++) {
        salida[i] = historial_[(start + i) % HISTORIAL];
    }
    return n;
}
