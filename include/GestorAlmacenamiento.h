#pragma once
// Almacenamiento persistente en la Flash del ESP32 (LittleFS).
//
//   /servidores.json   Servidores registrados
//   /config.json    Configuración del monitor (intervalo, umbral de fallos)
//   /eventos.jsonl   Historial de incidencias, un evento JSON por línea
//   /eventos.old.jsonl  Historial anterior (rotación)
//   /index.html, /style.css, /script.js   Dashboard (subido desde data/)
//
// Es otro suscriptor del GestorEventos: guarda cuando algo cambia
// (SERVIDOR_ANADIDO, SERVIDOR_ELIMINADO, CONFIG_CAMBIADA) y acumula las incidencias.
//
// Para cuidar la Flash (tiene un número limitado de escrituras):
// - Las incidencias se escriben por lotes: cada 10 o cada 60 s como mucho.
// - Solo se guardan las incidencias, no los eventos internos frecuentes.
// - El historial rota al llegar a 32 KB (se conserva el anterior).
// - servidores.json solo se reescribe si su contenido cambia.

#include <Arduino.h>
#include <vector>
#include "GestorEventos.h"
#include "MonitorServidores.h"
#include "Planificador.h"
#include "GestorRegistro.h"

class GestorAlmacenamiento {
public:
    static constexpr size_t MAX_ARCHIVO_EVENTOS = 32 * 1024;
    static constexpr size_t VOLCAR_CADA = 10;
    static constexpr uint32_t VOLCAR_MS = 60000;

    bool iniciar();
    bool estaMontado() const { return montado_; }

    // Carga al arrancar (antes de crear las tareas).
    bool cargarConfig(MonitorServidores& monitor, uint32_t& intervaloMs);
    bool cargarServidores(MonitorServidores& monitor);   // false si no hay archivo
    size_t cargarEventos(GestorRegistro& registro);

    void registrarManejadores(GestorEventos& eventos, MonitorServidores& monitor, Planificador& planificador);

    // Guarda ya las incidencias pendientes.
    void volcarEventos();

    size_t bytesTotales() const;
    size_t bytesUsados() const;

private:
    void alEvento(const Evento& e);
    void guardarServidores();
    void guardarConfig();
    bool escribirArchivo(const char* ruta, const String& contenido);

    bool montado_ = false;
    MonitorServidores* monitor_ = nullptr;
    Planificador* planificador_ = nullptr;
    std::vector<Evento> pendientes_;
    uint32_t ultimoVolcado_ = 0;
    String ultimoJsonServidores_;
};
