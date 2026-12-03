#include "MonitoredServer.h"

#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

const char* toString(CheckType type) {
    switch (type) {
        case CheckType::TCP:   return "TCP";
        case CheckType::HTTP:  return "HTTP";
        case CheckType::HTTPS: return "HTTPS";
    }
    return "?";
}

const char* toString(ServerStatus status) {
    switch (status) {
        case ServerStatus::UNKNOWN: return "UNKNOWN";
        case ServerStatus::ONLINE:  return "ONLINE";
        case ServerStatus::OFFLINE: return "OFFLINE";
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

MonitoredServer::MonitoredServer(int id, const String& nombre, const String& host,
                                 uint16_t puerto, CheckType tipo, const String& ruta,
                                 uint32_t timeoutMs)
    : id_(id), nombre_(nombre), host_(host), puerto_(puerto),
      tipo_(tipo), ruta_(ruta), timeoutMs_(timeoutMs) {}

bool MonitoredServer::comprobarEstado() {
    error_ = CheckError::NONE;
    codigoHttp_ = 0;
    latencia_ = 0;

    bool ok = false;
    switch (tipo_) {
        case CheckType::TCP: {
            IPAddress ip;
            ok = resolver(ip) && comprobarTcp(ip);
            break;
        }
        case CheckType::HTTP:
        case CheckType::HTTPS: {
            // Resolvemos primero para poder distinguir un fallo de DNS de una
            // caída real; HTTPClient vuelve a resolver pero usa la caché.
            IPAddress ip;
            ok = resolver(ip) && comprobarHttp(tipo_ == CheckType::HTTPS);
            break;
        }
    }

    estado_ = ok ? ServerStatus::ONLINE : ServerStatus::OFFLINE;
    return ok;
}

bool MonitoredServer::resolver(IPAddress& ip) {
    if (ip.fromString(host_)) {
        return true;  // Ya era una IP
    }
    if (WiFi.hostByName(host_.c_str(), ip) == 1) {
        return true;
    }
    error_ = CheckError::DNS_FAILED;
    return false;
}

bool MonitoredServer::comprobarTcp(const IPAddress& ip) {
    WiFiClient client;
    unsigned long inicio = millis();
    bool conectado = client.connect(ip, puerto_, timeoutMs_);
    unsigned long fin = millis();
    client.stop();

    if (!conectado) {
        error_ = CheckError::NO_RESPONSE;
        return false;
    }
    latencia_ = fin - inicio;
    return true;
}

bool MonitoredServer::comprobarHttp(bool seguro) {
    WiFiClient clientPlano;
    WiFiClientSecure clientSeguro;
    WiFiClient& client = seguro ? static_cast<WiFiClient&>(clientSeguro) : clientPlano;
    if (seguro) {
        // No verificamos el certificado: queremos saber si el servicio
        // responde, no autenticarlo. Además así funcionan los autofirmados.
        clientSeguro.setInsecure();
    }

    HTTPClient http;
    http.setConnectTimeout(timeoutMs_);
    http.setTimeout(timeoutMs_);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);  // un 3xx ya indica que responde
    http.setReuse(false);

    unsigned long inicio = millis();
    if (!http.begin(client, host_, puerto_, ruta_, seguro)) {
        error_ = CheckError::NO_RESPONSE;
        return false;
    }
    int codigo = http.GET();  // Solo lee las cabeceras, no descarga el cuerpo
    unsigned long fin = millis();
    http.end();

    if (codigo <= 0) {
        // Códigos negativos de HTTPClient: conexión rechazada, timeout...
        error_ = CheckError::NO_RESPONSE;
        return false;
    }

    codigoHttp_ = codigo;
    latencia_ = fin - inicio;
    if (codigo >= 200 && codigo < 400) {
        return true;
    }
    error_ = CheckError::HTTP_ERROR;
    return false;
}
