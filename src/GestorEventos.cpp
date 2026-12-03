#include "GestorEventos.h"
#include "Registro.h"

// Crea la cola por la que pasarán todos los eventos del sistema.
bool GestorEventos::iniciar(size_t capacidadCola) {
    if (!cola_.iniciar(capacidadCola)) {
        LOG_ERROR("No se pudo crear la cola de eventos");
        return false;
    }
    return true;
}

// Las suscripciones se delegan en el despachador (patrón Observer).
void GestorEventos::suscribir(TipoEvento tipo, Manejador manejador, const char* nombre) {
    despachador_.suscribir(tipo, manejador, nombre);
}

void GestorEventos::suscribirTodos(Manejador manejador, const char* nombre) {
    despachador_.suscribirTodos(manejador, nombre);
}

// Publicar solo deja el evento en la cola y vuelve enseguida: quien publica
// no sabe quién lo atenderá ni espera a que se procese (desacoplamiento).
bool GestorEventos::publicar(const Evento& evento) {
    if (!cola_.meter(evento)) {
        // No usamos LOG aquí: publicar puede llamarse desde contextos delicados
        // (callbacks del WiFi o del temporizador) donde conviene no imprimir.
        return false;
    }
    publicados_ = publicados_ + 1;
    return true;
}

// Atajo: construye el evento con la hora actual y lo publica.
bool GestorEventos::publicar(TipoEvento tipo, int16_t idServidor, int32_t valor, const char* texto) {
    return publicar(Evento::crear(tipo, idServidor, valor, texto));
}

// Un paso del bucle de eventos: saca el siguiente evento (esperando como
// mucho 'espera' ticks) y lo reparte a sus manejadores. Aquí está la
// inversión de control: es el gestor quien decide cuándo se ejecuta cada uno.
bool GestorEventos::procesarSiguiente(TickType_t espera) {
    Evento evento;
    if (!cola_.sacar(evento, espera)) {
        return false;  // No había eventos
    }
    despachador_.despachar(evento);
    procesados_ = procesados_ + 1;
    return true;
}

// Procesa todo lo pendiente sin esperar (útil en las pruebas).
size_t GestorEventos::procesarTodos() {
    size_t n = 0;
    while (procesarSiguiente(0)) {
        n++;
    }
    return n;
}
