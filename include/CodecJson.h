#pragma once
// Conversión de los objetos del sistema a JSON (y de JSON a configuración).
// Lo usan la API REST, los WebSockets y el almacenamiento.

#include <Arduino.h>
#include <ArduinoJson.h>
#include "ServidorMonitorizado.h"
#include "Evento.h"

namespace json {

// Servidor completo (configuración + estado). Con history=true añade las
// últimas latencias para las gráficas.
void servidorAJson(JsonObject o, const ServidorMonitorizado& s, bool conHistorial = true);

// Solo la configuración (lo que se guarda en servidores.json).
void configAJson(JsonObject o, const ConfigServidor& c);

// Lee y valida una configuración. Devuelve false y rellena 'error' si algo
// no es válido (tipo de dato, puerto fuera de rango...).
bool configDesdeJson(JsonVariantConst v, ConfigServidor& c, String& error);

void eventoAJson(JsonObject o, const Evento& e);
bool eventoDesdeJson(JsonVariantConst v, Evento& e);

}  // namespace json
