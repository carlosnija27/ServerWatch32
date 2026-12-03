#pragma once
// Manejador "guardarIncidencia": registra los eventos.
//
// - Todos los eventos se escriben por el monitor serie.
// - Las incidencias (caídas, recuperaciones, WiFi...) se guardan en un búfer
//   circular en RAM para que la web pueda consultarlas.

#include <Arduino.h>
#include <vector>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "GestorEventos.h"

class GestorRegistro {
public:
    static constexpr size_t CAPACIDAD = 50;

    void iniciar(GestorEventos& eventos);

    // Manejador suscrito a todos los eventos.
    void guardarIncidencia(const Evento& evento);

    // Copia las últimas 'max' incidencias, de la más reciente a la más antigua.
    std::vector<Evento> obtenerRecientes(size_t max = CAPACIDAD) const;
    size_t cantidad() const;

    // Añade un evento al búfer sin imprimirlo (para cargar el historial).
    void restaurar(const Evento& evento);

    // Texto legible de un evento: "SERVIDOR_CAIDO - SSH (sin respuesta)".
    static String describir(const Evento& evento);

    // Oculta por serie los eventos muy frecuentes (TEMPORIZADOR_VENCIDO...).
    void setDetallado(bool activo) { detallado_ = activo; }

private:
    void meter(const Evento& evento);

    Evento bufer_[CAPACIDAD];
    size_t cabeza_ = 0;    // Próxima posición a escribir
    size_t cantidad_ = 0;
    mutable SemaphoreHandle_t mutex_ = nullptr;
    bool detallado_ = false;
};
