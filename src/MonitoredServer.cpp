#include "MonitoredServer.h"
#include "NetUtils.h"

#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>

const char* toString(CheckType type) {
    switch (type) {
        case CheckType::TCP:   return "TCP";
        case CheckType::HTTP:  return "HTTP";
        case CheckType::HTTPS: return "HTTPS";
    }
    return "?";
}

const char* toString(CheckError error) {
    switch (error) {
        case CheckError::NONE:        return "sin error";
        case CheckError::DNS_FAILED:  return "no se pudo resolver el dominio";
        case CheckError::NO_RESPONSE: return "sin respuesta";
        case CheckError::HTTP_ERROR:  return "error HTTP";
    }
    return "?";
}

bool parseCheckType(const String& s, CheckType& out) {
    if (s.equalsIgnoreCase("TCP"))   { out = CheckType::TCP;   return true; }
    if (s.equalsIgnoreCase("HTTP"))  { out = CheckType::HTTP;  return true; }
    if (s.equalsIgnoreCase("HTTPS")) { out = CheckType::HTTPS; return true; }
    return false;
}

MonitoredServer::MonitoredServer(const ServerConfig& cfg, uint8_t failThreshold)
    : cfg_(cfg), sm_(failThreshold) {}

MonitoredServer::MonitoredServer(int id, const String& nombre, const String& host,
                                 uint16_t puerto, CheckType tipo, const String& ruta,
                                 uint32_t timeoutMs) {
    cfg_.id = id;
    cfg_.nombre = nombre;
    cfg_.host = host;
    cfg_.puerto = puerto;
    cfg_.tipo = tipo;
    cfg_.ruta = ruta;
    cfg_.timeoutMs = timeoutMs;
}

bool MonitoredServer::esRemoto() const {
    return !netutils::isLocalHost(cfg_.host.c_str());
}

// ---------------------------------------------------------------------------
// Comprobación de red
// ---------------------------------------------------------------------------

CheckResult MonitoredServer::comprobar(const ServerConfig& cfg) {
    CheckResult r;
    // Resolvemos primero para distinguir un fallo de DNS de una caída real;
    // HTTPClient vuelve a resolver pero usa la caché.
    IPAddress ip;
    if (!resolver(cfg.host, ip)) {
        r.error = CheckError::DNS_FAILED;
        return r;
    }
    if (cfg.tipo == CheckType::TCP) {
        comprobarTcp(cfg, ip, r);
    } else {
        comprobarHttp(cfg, r);
    }
    return r;
}

bool MonitoredServer::resolver(const String& host, IPAddress& ip) {
    if (ip.fromString(host)) {
        return true;  // Ya era una IP
    }
    return WiFi.hostByName(host.c_str(), ip) == 1;
}

void MonitoredServer::comprobarTcp(const ServerConfig& cfg, const IPAddress& ip, CheckResult& r) {
    WiFiClient client;
    unsigned long inicio = millis();
    bool conectado = client.connect(ip, cfg.puerto, cfg.timeoutMs);
    unsigned long fin = millis();
    client.stop();

    if (!conectado) {
        r.error = CheckError::NO_RESPONSE;
        return;
    }
    r.ok = true;
    r.latencia = fin - inicio;
}

void MonitoredServer::comprobarHttp(const ServerConfig& cfg, CheckResult& r) {
    const bool seguro = cfg.tipo == CheckType::HTTPS;
    WiFiClient clientPlano;
    WiFiClientSecure clientSeguro;
    WiFiClient& client = seguro ? static_cast<WiFiClient&>(clientSeguro) : clientPlano;
    if (seguro) {
        // No verificamos el certificado: queremos saber si el servicio
        // responde, no autenticarlo. Además así funcionan los autofirmados.
        clientSeguro.setInsecure();
        clientSeguro.setHandshakeTimeout(cfg.timeoutMs / 1000 + 1);
    }

    HTTPClient http;
    http.setConnectTimeout(cfg.timeoutMs);
    http.setTimeout(cfg.timeoutMs);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);  // un 3xx ya indica que responde
    http.setReuse(false);
    http.setUserAgent("ServerWatch32");

    unsigned long inicio = millis();
    if (!http.begin(client, cfg.host, cfg.puerto, cfg.ruta, seguro)) {
        r.error = CheckError::NO_RESPONSE;
        return;
    }
    int codigo = http.GET();  // Solo lee las cabeceras, no descarga el cuerpo
    unsigned long fin = millis();
    http.end();

    if (codigo <= 0) {
        // Códigos negativos de HTTPClient: conexión rechazada, timeout...
        r.error = CheckError::NO_RESPONSE;
        return;
    }
    r.codigoHttp = codigo;
    r.latencia = fin - inicio;
    if (codigo >= 200 && codigo < 400) {
        r.ok = true;
    } else {
        r.error = CheckError::HTTP_ERROR;
    }
}

// ---------------------------------------------------------------------------
// Estado
// ---------------------------------------------------------------------------

Transition MonitoredServer::aplicarResultado(const CheckResult& r) {
    last_ = r;
    enPausa_ = false;
    time_t now = time(nullptr);
    lastCheckEpoch_ = now > 1700000000 ? static_cast<uint32_t>(now) : 0;

    hist_[histHead_] = r.ok ? static_cast<uint16_t>(min<uint32_t>(r.latencia, 0xFFFE)) : HISTORY_FAIL;
    histHead_ = (histHead_ + 1) % HISTORY;
    if (histCount_ < HISTORY) histCount_++;

    return r.ok ? sm_.onSuccess() : sm_.onFailure();
}

size_t MonitoredServer::getHistorial(uint16_t* out, size_t max) const {
    size_t n = min(max, histCount_);
    size_t start = (histHead_ + HISTORY - n) % HISTORY;
    for (size_t i = 0; i < n; i++) {
        out[i] = hist_[(start + i) % HISTORY];
    }
    return n;
}
