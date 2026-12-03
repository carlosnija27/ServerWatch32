#include <Arduino.h>

#include "Version.h"
#include "Registro.h"
#include "GestorEventos.h"
#include "GestorWiFi.h"
#include "MonitorServidores.h"
#include "Planificador.h"
#include "GestorAlertas.h"
#include "GestorRegistro.h"
#include "GestorWeb.h"
#include "GestorAlmacenamiento.h"
#include "NotificadorTelegram.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "Falta include/secrets.h: copia secrets.example.h y pon tus datos del WiFi"
#include "secrets.example.h"
#endif

#ifndef VM_HOST
#define VM_HOST "192.168.1.10"
#endif
// Avisos por Telegram (opcionales): sin token ni chat quedan desactivados.
#ifndef TELEGRAM_BOT_TOKEN
#define TELEGRAM_BOT_TOKEN ""
#endif
#ifndef TELEGRAM_CHAT_ID
#define TELEGRAM_CHAT_ID ""
#endif
#ifndef TELEGRAM_AVISAR_LATENCIA
#define TELEGRAM_AVISAR_LATENCIA 0
#endif

GestorEventos eventos;
GestorWiFi wifi;
MonitorServidores monitor;
Planificador planificador;
GestorAlertas alertas;
GestorRegistro registro;
GestorAlmacenamiento almacen;
GestorWeb web({eventos, monitor, registro, planificador, wifi});
NotificadorTelegram telegram(monitor, wifi);

// ---------------------------------------------------------------------------
// Handlers de main. Cada uno hace una sola cosa y lo registra el GestorEventos:
// nunca se llaman directamente entre ellos.
// ---------------------------------------------------------------------------

// TEMPORIZADOR_VENCIDO -> COMPROBACION_SOLICITADA (solo si hay red: sin WiFi no tiene
// sentido comprobar y daríamos falsas caídas).
void alVencerTemporizador(const Evento&) {
    if (wifi.estaConectado()) {
        eventos.publicar(TipoEvento::COMPROBACION_SOLICITADA);
    } else {
        LOG_AVISO("Sin WiFi: se omite la comprobación periódica");
    }
}

// COMPROBACION_SOLICITADA -> despierta a TareaMonitor (no bloquea el bucle de eventos).
void alSolicitarComprobacion(const Evento&) {
    monitor.solicitarComprobacion();
}

// Al tener IP: mostrarla, sincronizar la hora y comprobar enseguida.
void alTenerRed(const Evento& e) {
    LOG_INFO("IP: %s", wifi.getIp().toString().c_str());
    LOG_INFO("Panel web: http://%s/", wifi.getIp().toString().c_str());
    if (e.tipo == TipoEvento::IP_OBTENIDA) {
        configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.google.com");
    } else {
        LOG_INFO("Se reanuda la monitorización");
    }
    eventos.publicar(TipoEvento::COMPROBACION_SOLICITADA);
}

// COMPROBACION_COMPLETADA -> resumen de la ronda en el monitor serie.
void alCompletarComprobacion(const Evento& e) {
    LOG_INFO("Ronda completada: %ld de %u en línea", (long)e.valor, (unsigned)monitor.cantidad());
}

// ---------------------------------------------------------------------------
// TareaEventos: el bucle de eventos, en su propia tarea de FreeRTOS.
// ---------------------------------------------------------------------------
void tareaEventos(void*) {
    for (;;) {
        eventos.procesarSiguiente(portMAX_DELAY);  // Duerme hasta que haya un evento
    }
}

// Servidores por defecto del primer arranque: los de la máquina virtual
// (red local) y dos de Internet (servidores remotos).
void registrarServidoresIniciales() {
    auto add = [](const char* nombre, const char* host, uint16_t puerto, TipoComprobacion tipo,
                  const char* ruta, uint32_t timeout, uint32_t umbral) {
        ConfigServidor c;
        c.nombre = nombre;
        c.host = host;
        c.puerto = puerto;
        c.tipo = tipo;
        c.ruta = ruta;
        c.timeoutMs = timeout;
        c.umbralLatencia = umbral;
        String err;
        if (!monitor.anadirServidor(c, &err)) LOG_ERROR("%s: %s", nombre, err.c_str());
    };
    // Servicios de la máquina virtual (Fase 3), en la red local.
    add("Apache", VM_HOST, 80, TipoComprobacion::HTTP, "/health", 3000, 300);
    add("SSH", VM_HOST, 22, TipoComprobacion::TCP, "/", 3000, 300);
    add("MySQL", VM_HOST, 3306, TipoComprobacion::TCP, "/", 3000, 300);
    // Servidores remotos, fuera de nuestra red (por Internet).
    add("example.com", "example.com", 443, TipoComprobacion::HTTPS, "/", 5000, 1500);
    add("DNS Cloudflare", "1.1.1.1", 53, TipoComprobacion::TCP, "/", 5000, 300);
}

// Arranque: crea los módulos, registra los manejadores (el comportamiento
// del sistema se ve aquí de un vistazo) y lanza las tareas.
void setup() {
    Serial.begin(115200);
    delay(1000);  // Tiempo para abrir el monitor serie (USB CDC del S3)
    LOG_INFO("Iniciando ServerWatch32 v%s", SW_VERSION);

    eventos.iniciar(32);
    almacen.iniciar();  // Montar LittleFS

    // Suscripciones: aquí se ve el comportamiento del sistema de un vistazo.
    registro.iniciar(eventos);    // Todos los eventos -> guardarIncidencia
    alertas.iniciar(eventos);  // Caídas, latencia, WiFi -> generarAlerta
    eventos.suscribir(TipoEvento::TEMPORIZADOR_VENCIDO, alVencerTemporizador, "alVencerTemporizador");
    eventos.suscribir(TipoEvento::COMPROBACION_SOLICITADA, alSolicitarComprobacion, "alSolicitarComprobacion");
    eventos.suscribir(TipoEvento::IP_OBTENIDA, alTenerRed, "alTenerRed");
    eventos.suscribir(TipoEvento::WIFI_RECONECTADO, alTenerRed, "alTenerRed");
    eventos.suscribir(TipoEvento::COMPROBACION_COMPLETADA, alCompletarComprobacion, "alCompletarComprobacion");
    web.registrarManejadores();  // Eventos -> actualizarWeb (WebSockets)
    almacen.registrarManejadores(eventos, monitor, planificador);  // Persistencia
    telegram.iniciar(eventos, TELEGRAM_BOT_TOKEN, TELEGRAM_CHAT_ID,
                   TELEGRAM_AVISAR_LATENCIA);  // Caídas y reinicios -> avisarTelegram
    web.setPruebaAviso([] { return telegram.activo() ? (telegram.enviarPrueba() ? 1 : 0) : -1; });

    // Oyente de WiFi: traduce sus avisos a eventos publicados en la cola.
    wifi.alEvento([](TipoEvento tipo) { eventos.publicar(tipo); });

    // Tareas
    xTaskCreatePinnedToCore(tareaEventos, "TareaEventos", 8192, nullptr, 3, nullptr, 1);
    monitor.iniciar(eventos, [] { return wifi.estaConectado(); });  // Crea TareaMonitor

    // Recuperar lo guardado en la Flash (o valores por defecto la primera vez).
    uint32_t intervalo = monitor.getConfig().intervaloMs;
    almacen.cargarConfig(monitor, intervalo);
    if (!almacen.cargarServidores(monitor)) {
        LOG_INFO("Primer arranque: se registran los servidores por defecto");
        registrarServidoresIniciales();
    }
    almacen.cargarEventos(registro);
    eventos.publicar(TipoEvento::SISTEMA_ARRANCADO, -1, 0, SW_VERSION);
    planificador.iniciar(eventos, intervalo);

    LOG_INFO("Conectando al WiFi...");
    wifi.iniciar(WIFI_SSID, WIFI_PASSWORD);
    web.iniciar();  // Después de iniciar el WiFi (necesita la pila de red)
}

// loop() es la tarea "loopTask" de Arduino: aquí solo vigila el WiFi.
void loop() {
    wifi.actualizar();
    vTaskDelay(pdMS_TO_TICKS(100));
}
