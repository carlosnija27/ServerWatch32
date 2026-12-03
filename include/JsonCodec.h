#pragma once
// Conversión de los objetos del sistema a JSON (y de JSON a configuración).
// Lo usan la API REST, los WebSockets y el almacenamiento.

#include <Arduino.h>
#include <ArduinoJson.h>
#include "MonitoredServer.h"
#include "Event.h"

namespace json {

// Servidor completo (configuración + estado). Con history=true añade las
// últimas latencias para las gráficas.
void serverToJson(JsonObject o, const MonitoredServer& s, bool history = true);

// Solo la configuración (lo que se guarda en servers.json).
void configToJson(JsonObject o, const ServerConfig& c);

// Lee y valida una configuración. Devuelve false y rellena 'error' si algo
// no es válido (tipo de dato, puerto fuera de rango...).
bool configFromJson(JsonVariantConst v, ServerConfig& c, String& error);

void eventToJson(JsonObject o, const Event& e);
bool eventFromJson(JsonVariantConst v, Event& e);

}  // namespace json
