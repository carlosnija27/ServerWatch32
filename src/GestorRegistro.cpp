#include "GestorRegistro.h"
#include "Registro.h"

// Crea el mutex del búfer y se suscribe a todos los eventos.
void GestorRegistro::iniciar(GestorEventos& eventos) {
    mutex_ = xSemaphoreCreateMutex();
    eventos.suscribirTodos([this](const Evento& e) { guardarIncidencia(e); },
                           "GestorRegistro::guardarIncidencia");
}

// Texto legible de un evento, por ejemplo "SERVIDOR_CAIDO - Apache".
// Lo usan el monitor serie, la API y el historial del dashboard.
String GestorRegistro::describir(const Evento& e) {
    String s = aTexto(e.tipo);
    if (e.texto[0]) {
        s += " - ";
        s += e.texto;
    }
    // Según el tipo, el campo 'valor' significa una cosa u otra.
    switch (e.tipo) {
        case TipoEvento::SERVIDOR_EN_LINEA:
        case TipoEvento::SERVIDOR_RECUPERADO:
        case TipoEvento::LATENCIA_ALTA:
        case TipoEvento::LATENCIA_NORMAL:
            s += " (" + String(e.valor) + " ms)";  // Latencia
            break;
        case TipoEvento::COMPROBACION_COMPLETADA:
            s += " (" + String(e.valor) + " en línea)";  // Servidores disponibles
            break;
        case TipoEvento::CONFIG_CAMBIADA:
            s += " (intervalo " + String(e.valor / 1000) + " s)";  // Nuevo intervalo
            break;
        default:
            break;
    }
    return s;
}

// Manejador suscrito a todos los eventos:
// - los escribe en el monitor serie (los muy frecuentes, solo en modo detallado);
// - guarda en memoria las incidencias para la API y el dashboard.
void GestorRegistro::guardarIncidencia(const Evento& e) {
    bool frecuente = e.tipo == TipoEvento::TEMPORIZADOR_VENCIDO ||
                     e.tipo == TipoEvento::COMPROBACION_SOLICITADA ||
                     e.tipo == TipoEvento::PETICION_HTTP;
    if (detallado_ || !frecuente) {
        LOG_EVENTO("%s", describir(e).c_str());
    }
    if (esIncidencia(e.tipo)) {
        meter(e);
    }
}

// Recupera un evento guardado en la Flash al arrancar.
void GestorRegistro::restaurar(const Evento& e) {
    meter(e);
}

// Búfer circular: al llenarse, el evento nuevo sobrescribe al más antiguo.
// Lleva mutex porque escribe TareaEventos y leen la web y el almacenamiento.
void GestorRegistro::meter(const Evento& e) {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    bufer_[cabeza_] = e;
    cabeza_ = (cabeza_ + 1) % CAPACIDAD;
    if (cantidad_ < CAPACIDAD) cantidad_++;
    xSemaphoreGive(mutex_);
}

// Copia de los últimos 'max' eventos, del más reciente al más antiguo.
std::vector<Evento> GestorRegistro::obtenerRecientes(size_t max) const {
    std::vector<Evento> salida;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    size_t n = min(max, cantidad_);
    salida.reserve(n);
    for (size_t i = 0; i < n; i++) {
        // Se recorre hacia atrás desde la última posición escrita.
        size_t indice = (cabeza_ + CAPACIDAD - 1 - i) % CAPACIDAD;
        salida.push_back(bufer_[indice]);
    }
    xSemaphoreGive(mutex_);
    return salida;
}

// Número de incidencias guardadas (como mucho CAPACIDAD).
size_t GestorRegistro::cantidad() const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    size_t n = cantidad_;
    xSemaphoreGive(mutex_);
    return n;
}
