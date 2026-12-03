#include "NotificadorTelegram.h"
#include "CertificadoTelegram.h"
#include "Version.h"
#include "Registro.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_system.h>

// Si hay token y chat, crea la cola de mensajes, suscribe avisarTelegram
// y arranca TareaAvisos. Sin ellos, la función queda desactivada.
void NotificadorTelegram::iniciar(GestorEventos& eventos, const char* token, const char* chatId,
                             bool avisarLatencia) {
    token_ = token ? token : "";
    chatId_ = chatId ? chatId : "";
    avisarLatencia_ = avisarLatencia;
    if (token_.isEmpty() || chatId_.isEmpty()) {
        LOG_INFO("Telegram desactivado (define TELEGRAM_BOT_TOKEN y TELEGRAM_CHAT_ID en secrets.h)");
        return;
    }

    cola_ = xQueueCreate(LONG_COLA, sizeof(Mensaje));
    if (!cola_) {
        LOG_ERROR("Telegram: no hay memoria para la cola");
        return;
    }
    activo_ = true;

    auto h = [this](const Evento& e) { avisarTelegram(e); };
    const TipoEvento tipos[] = {
        TipoEvento::SERVIDOR_CAIDO,     TipoEvento::SERVIDOR_RECUPERADO, TipoEvento::SISTEMA_ARRANCADO,
        TipoEvento::COMPROBACION_COMPLETADA, TipoEvento::WIFI_DESCONECTADO, TipoEvento::WIFI_RECONECTADO,
        TipoEvento::INTERNET_CAIDO,   TipoEvento::INTERNET_RECUPERADO,      TipoEvento::LATENCIA_ALTA,
    };
    for (TipoEvento t : tipos) eventos.suscribir(t, h, "avisarTelegram");

    // Prioridad baja: enviar un aviso nunca debe retrasar las comprobaciones.
    // La pila es grande porque el saludo TLS de mbedTLS la necesita.
    xTaskCreatePinnedToCore(tareaAvisos, "TareaAvisos", 10240, this, 1, nullptr, 0);
    LOG_INFO("Telegram activado (chat %s)", chatId_.c_str());
}

// ---------------------------------------------------------------------------
// Manejador: decide qué avisar y con qué texto. Se ejecuta en TareaEventos.
// ---------------------------------------------------------------------------
void NotificadorTelegram::avisarTelegram(const Evento& e) {
    String mensaje;
    switch (e.tipo) {
        case TipoEvento::SISTEMA_ARRANCADO:
            // Aún no hay WiFi: se avisa tras la primera ronda, con el resumen.
            arranquePendiente_ = true;
            return;

        case TipoEvento::COMPROBACION_COMPLETADA: {
            if (!arranquePendiente_) return;
            arranquePendiente_ = false;
            mensaje = "🔄 <b>ServerWatch32 se ha reiniciado</b>\n";
            mensaje += "Motivo: " + String(motivoReinicio()) + "\n";
            mensaje += "Versión " SW_VERSION " · IP " + wifi_.getIp().toString() + "\n";
            mensaje += "En línea: " + String(e.valor) + " de " + String(monitor_.cantidad()) + " servidores";
            break;
        }

        case TipoEvento::SERVIDOR_CAIDO: {
            caidoDesde_[e.idServidor] = e.uptimeMs;
            String detalle;
            String nombre = nombreServidor(e.idServidor, e.texto, &detalle);
            mensaje = "🔴 <b>" + nombre + " está caído</b>\n" + detalle;
            mensaje += "Hora: " + hora(e);
            break;
        }

        case TipoEvento::SERVIDOR_RECUPERADO: {
            String nombre = nombreServidor(e.idServidor, e.texto, nullptr);
            mensaje = "🟢 <b>" + nombre + " vuelve a funcionar</b>\n";
            auto it = caidoDesde_.find(e.idServidor);
            if (it != caidoDesde_.end()) {
                mensaje += "Estuvo caído " + duracion(e.uptimeMs - it->second) + "\n";
                caidoDesde_.erase(it);
            }
            mensaje += "Latencia: " + String(e.valor) + " ms · " + hora(e);
            break;
        }

        case TipoEvento::LATENCIA_ALTA: {
            if (!avisarLatencia_) return;
            String nombre = nombreServidor(e.idServidor, e.texto, nullptr);
            mensaje = "🐢 <b>" + nombre + " va lento</b>\nLatencia: " + String(e.valor) + " ms";
            break;
        }

        // Sin red no se puede avisar del corte: se apunta la hora y se
        // avisa al volver, con la duración.
        case TipoEvento::WIFI_DESCONECTADO:
            if (wifiPerdidoMs_ == 0) wifiPerdidoMs_ = e.uptimeMs ? e.uptimeMs : 1;
            return;
        case TipoEvento::WIFI_RECONECTADO:
            if (wifiPerdidoMs_ == 0) return;
            mensaje = "📶 <b>WiFi recuperado</b>\nEstuvo sin conexión " +
                  duracion(e.uptimeMs - wifiPerdidoMs_);
            wifiPerdidoMs_ = 0;
            break;
        case TipoEvento::INTERNET_CAIDO:
            if (internetPerdidoMs_ == 0) internetPerdidoMs_ = e.uptimeMs ? e.uptimeMs : 1;
            return;
        case TipoEvento::INTERNET_RECUPERADO:
            if (internetPerdidoMs_ == 0) return;
            mensaje = "🌐 <b>Internet recuperado</b>\nEstuvo sin salida " +
                  duracion(e.uptimeMs - internetPerdidoMs_) +
                  " (los servidores remotos estaban en pausa)";
            internetPerdidoMs_ = 0;
            break;

        default:
            return;
    }
    encolar(mensaje);
}

// Deja un mensaje en la cola para que lo envíe TareaAvisos.
bool NotificadorTelegram::encolar(const String& html) {
    if (!activo_) return false;
    Mensaje m;
    strlcpy(m.texto, html.c_str(), sizeof(m.texto));
    if (xQueueSend(cola_, &m, 0) != pdTRUE) {
        fallidos_++;
        LOG_AVISO("Telegram: cola llena, se pierde un aviso");
        return false;
    }
    return true;
}

// Mensaje de prueba (POST /api/telegram/prueba).
bool NotificadorTelegram::enviarPrueba() {
    return encolar("✅ <b>Prueba de ServerWatch32</b>\nLos avisos por Telegram funcionan.\n"
                   "IP " + wifi_.getIp().toString() + " · versión " SW_VERSION);
}

// ---------------------------------------------------------------------------
// TareaAvisos: saca los mensajes de la cola y los envía. Si falla por la red,
// el mensaje se queda en la cola y se reintenta más tarde.
// ---------------------------------------------------------------------------
void NotificadorTelegram::tareaAvisos(void* arg) {
    auto* self = static_cast<NotificadorTelegram*>(arg);
    Mensaje m;
    for (;;) {
        // Mirar el primero sin sacarlo: solo se saca cuando se ha enviado.
        xQueuePeek(self->cola_, &m, portMAX_DELAY);

        if (!self->wifi_.estaConectado()) {
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        int codigo = 0;
        if (self->enviar(m.texto, codigo)) {
            xQueueReceive(self->cola_, &m, 0);
            self->enviados_++;
            LOG_INFO("Telegram: aviso enviado");
            vTaskDelay(pdMS_TO_TICKS(1100));  // Telegram limita a ~1 mensaje/s por chat
        } else if (codigo >= 400 && codigo < 500 && codigo != 429) {
            // Token o chat mal configurados: reintentar no lo arreglaría.
            xQueueReceive(self->cola_, &m, 0);
            self->fallidos_++;
            LOG_ERROR("Telegram rechaza el mensaje (HTTP %d): revisa el token y el chat_id", codigo);
        } else {
            LOG_AVISO("Telegram: no se pudo enviar (código %d), reintento en %lu s", codigo,
                     (unsigned long)(REINTENTO_MS / 1000));
            vTaskDelay(pdMS_TO_TICKS(REINTENTO_MS));
        }
    }
}

// Envía un mensaje con la API de Telegram (POST HTTPS a sendMessage),
// comprobando el certificado del servidor. true si Telegram responde 200.
bool NotificadorTelegram::enviar(const char* texto, int& codigoHttp) {
    WiFiClientSecure cliente;
    cliente.setCACert(TELEGRAM_ROOT_CA);  // Verifica que es el Telegram de verdad
    cliente.setTimeout(10);

    HTTPClient http;
    http.setConnectTimeout(8000);
    http.setTimeout(10000);
    if (!http.begin(cliente, "https://api.telegram.org/bot" + token_ + "/sendMessage")) {
        codigoHttp = -1;
        return false;
    }
    http.addHeader("Content-Type", "application/json");

    JsonDocument doc;
    doc["chat_id"] = chatId_;
    doc["text"] = texto;
    doc["parse_mode"] = "HTML";
    doc["disable_web_page_preview"] = true;
    String cuerpo;
    serializeJson(doc, cuerpo);

    codigoHttp = http.POST(cuerpo);
    http.end();
    return codigoHttp == 200;
}

// ---------------------------------------------------------------------------
// Utilidades para componer los mensajes
// ---------------------------------------------------------------------------

// Nombre (escapado) y, si se pide, host:puerto y motivo del último fallo.
String NotificadorTelegram::nombreServidor(int id, const char* alternativo, String* detalle) {
    for (const auto& s : monitor_.instantanea()) {
        if (s.getId() != id) continue;
        if (detalle) {
            *detalle = "<code>" + escaparHtml(s.getHost().c_str()) + ":" + String(s.getPuerto()) +
                       "</code> (" + aTexto(s.getTipo()) + (s.esRemoto() ? ", remoto" : ", local") +
                       ")\nMotivo: " + aTexto(s.getUltimoResultado().error);
            int http = s.getUltimoResultado().codigoHttp;
            if (http > 0) *detalle += " " + String(http);
            *detalle += "\n";
        }
        return escaparHtml(s.getNombre().c_str());
    }
    return escaparHtml(alternativo);
}

// Escapa &, < y > porque el mensaje va en formato HTML.
String NotificadorTelegram::escaparHtml(const char* s) {
    String salida;
    for (; s && *s; ++s) {
        switch (*s) {
            case '&': salida += "&amp;"; break;
            case '<': salida += "&lt;"; break;
            case '>': salida += "&gt;"; break;
            default: salida += *s;
        }
    }
    return salida;
}

// Duración legible: "45 s", "3 min 10 s" o "2 h 5 min".
String NotificadorTelegram::duracion(uint32_t ms) {
    uint32_t s = ms / 1000;
    if (s < 60) return String(s) + " s";
    if (s < 3600) return String(s / 60) + " min " + String(s % 60) + " s";
    return String(s / 3600) + " h " + String((s % 3600) / 60) + " min";
}

// Hora del evento (o el tiempo encendido si aún no hay hora por NTP).
String NotificadorTelegram::hora(const Evento& e) {
    if (e.horaUnix == 0) return "uptime " + duracion(e.uptimeMs);  // Sin NTP todavía
    time_t t = e.horaUnix;
    struct tm tm;
    localtime_r(&t, &tm);
    char bufer[24];
    strftime(bufer, sizeof(bufer), "%d/%m %H:%M:%S", &tm);
    return bufer;
}

// Por qué se reinició la placa, según el ESP32.
const char* NotificadorTelegram::motivoReinicio() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:   return "encendido (se conectó la alimentación)";
        case ESP_RST_SW:        return "reinicio por software";
        case ESP_RST_PANIC:     return "error grave (panic)";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:       return "watchdog (algo se quedó bloqueado)";
        case ESP_RST_BROWNOUT:  return "bajada de tensión (brownout)";
        case ESP_RST_DEEPSLEEP: return "salida de deep sleep";
        case ESP_RST_EXT:       return "pin de reset";
        default:                return "desconocido";
    }
}
