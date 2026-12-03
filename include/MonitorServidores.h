#pragma once
// Gestiona la lista de servidores y las comprobaciones.
//
// Es un "oyente": observa los servidores y, cuando detecta un cambio,
// publica el evento correspondiente (SERVIDOR_CAIDO, SERVIDOR_RECUPERADO...).
//
// Fase 6 - concurrencia:
// - Las comprobaciones se hacen en su propia tarea de FreeRTOS (TareaMonitor),
//   que duerme hasta que alguien llama a solicitarComprobacion() (lo hace el manejador
//   de COMPROBACION_SOLICITADA). Así el bucle de eventos nunca se bloquea.
// - La lista de servidores la pueden tocar varias tareas (monitor, web...),
//   así que está protegida por un mutex. Durante la comprobación de red NO se
//   tiene el mutex: se trabaja con una copia de la configuración.
// - Antes de cada ronda se comprueba un host de referencia para distinguir
//   "no hay Internet" de "los servidores remotos están caídos".

#include <Arduino.h>
#include <vector>
#include <functional>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "ServidorMonitorizado.h"
#include "GestorEventos.h"

struct ConfigMonitor {
    uint32_t intervaloMs = 10000;   // Cada cuánto se comprueba
    uint8_t umbralFallos = 3;     // Fallos seguidos para declarar caída
    String hostReferencia = "1.1.1.1";    // Referencia para saber si hay Internet
    uint16_t puertoReferencia = 53;
};

class MonitorServidores {
public:
    static constexpr size_t MAX_SERVIDORES = 20;

    // hayRed: función que indica si hay WiFi (inyectada para no depender
    // directamente de GestorWiFi).
    void iniciar(GestorEventos& eventos, std::function<bool()> hayRed);

    // Despierta a TareaMonitor para hacer una ronda (no bloquea).
    void solicitarComprobacion();

    // Gestión de servidores (seguras entre tareas).
    // publicar=false al cargar de la Flash (no es un alta nueva).
    bool anadirServidor(const ConfigServidor& cfg, String* error = nullptr, bool publicar = true);
    bool eliminarServidor(int id);
    int siguienteId() const;
    size_t cantidad() const;

    // Copia de la lista para consultarla sin bloquear al monitor.
    std::vector<ServidorMonitorizado> instantanea() const;

    ConfigMonitor getConfig() const;
    void setUmbralFallos(uint8_t n);
    void setIntervaloMs(uint32_t ms);

    bool estaComprobando() const { return comprobando_; }
    bool hayInternet() const { return hayInternet_; }
    uint32_t rondas() const { return rondas_; }

    // Valida una configuración introducida por el usuario.
    static bool validar(const ConfigServidor& cfg, String& error);

private:
    static void entradaTarea(void* arg);
    void ejecutarRonda();
    bool comprobarInternet();
    void publicarTransicion(const ServidorMonitorizado& s, Transicion t);
    void publicarLatencia(ServidorMonitorizado& s);

    GestorEventos* eventos_ = nullptr;
    std::function<bool()> hayRed_;
    std::vector<ServidorMonitorizado> servidores_;
    ConfigMonitor config_;
    mutable SemaphoreHandle_t mutex_ = nullptr;
    TaskHandle_t tarea_ = nullptr;

    volatile bool comprobando_ = false;
    volatile bool hayInternet_ = true;
    volatile uint32_t rondas_ = 0;
};

// Bloqueo RAII del mutex: se libera solo al salir del bloque.
class BloqueoMutex {
public:
    explicit BloqueoMutex(SemaphoreHandle_t m) : m_(m) { xSemaphoreTakeRecursive(m_, portMAX_DELAY); }
    ~BloqueoMutex() { xSemaphoreGiveRecursive(m_); }
private:
    SemaphoreHandle_t m_;
};
