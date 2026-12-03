#include "TelegramNotifier.h"
#include "TelegramCert.h"
#include "Version.h"
#include "Log.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_system.h>

void TelegramNotifier::begin(EventManager& events, const char* token, const char* chatId,
                             bool avisarLatencia) {
    token_ = token ? token : "";
    chatId_ = chatId ? chatId : "";
    avisarLatencia_ = avisarLatencia;
    if (token_.isEmpty() || chatId_.isEmpty()) {
        LOG_INFO("Telegram desactivado (define TELEGRAM_BOT_TOKEN y TELEGRAM_CHAT_ID en secrets.h)");
        return;
    }

    queue_ = xQueueCreate(QUEUE_LEN, sizeof(Message));
    if (!queue_) {
        LOG_ERROR("Telegram: no hay memoria para la cola");
        return;
    }
    enabled_ = true;

    auto h = [this](const Event& e) { avisarTelegram(e); };
    const EventType tipos[] = {
        EventType::SERVER_DOWN,     EventType::SERVER_RECOVERED, EventType::SYSTEM_BOOT,
        EventType::CHECK_COMPLETED, EventType::WIFI_DISCONNECTED, EventType::WIFI_RECONNECTED,
        EventType::INTERNET_DOWN,   EventType::INTERNET_UP,      EventType::HIGH_LATENCY,
    };
    for (EventType t : tipos) events.subscribe(t, h, "avisarTelegram");

    // Prioridad baja: enviar un aviso nunca debe retrasar las comprobaciones.
    // La pila es grande porque el saludo TLS de mbedTLS la necesita.
    xTaskCreatePinnedToCore(notifyTask, "NotifyTask", 10240, this, 1, nullptr, 0);
    LOG_INFO("Telegram activado (chat %s)", chatId_.c_str());
}

// ---------------------------------------------------------------------------
// Handler: decide qué avisar y con qué texto. Se ejecuta en EventTask.
// ---------------------------------------------------------------------------
void TelegramNotifier::avisarTelegram(const Event& e) {
    String msg;
    switch (e.type) {
        case EventType::SYSTEM_BOOT:
            // Aún no hay WiFi: se avisa tras la primera ronda, con el resumen.
            bootPending_ = true;
            return;

        case EventType::CHECK_COMPLETED: {
            if (!bootPending_) return;
            bootPending_ = false;
            msg = "🔄 <b>ServerWatch32 se ha reiniciado</b>\n";
            msg += "Motivo: " + String(motivoReinicio()) + "\n";
            msg += "Versión " SW_VERSION " · IP " + wifi_.getIp().toString() + "\n";
            msg += "En línea: " + String(e.value) + " de " + String(monitor_.count()) + " servidores";
            break;
        }

        case EventType::SERVER_DOWN: {
            caidoDesde_[e.serverId] = e.uptimeMs;
            String detalle;
            String nombre = nombreServidor(e.serverId, e.text, &detalle);
            msg = "🔴 <b>" + nombre + " está caído</b>\n" + detalle;
            msg += "Hora: " + hora(e);
            break;
        }

        case EventType::SERVER_RECOVERED: {
            String nombre = nombreServidor(e.serverId, e.text, nullptr);
            msg = "🟢 <b>" + nombre + " vuelve a funcionar</b>\n";
            auto it = caidoDesde_.find(e.serverId);
            if (it != caidoDesde_.end()) {
                msg += "Estuvo caído " + duracion(e.uptimeMs - it->second) + "\n";
                caidoDesde_.erase(it);
            }
            msg += "Latencia: " + String(e.value) + " ms · " + hora(e);
            break;
        }

        case EventType::HIGH_LATENCY: {
            if (!avisarLatencia_) return;
            String nombre = nombreServidor(e.serverId, e.text, nullptr);
            msg = "🐢 <b>" + nombre + " va lento</b>\nLatencia: " + String(e.value) + " ms";
            break;
        }

        // Sin red no se puede avisar del corte: se apunta la hora y se
        // avisa al volver, con la duración.
        case EventType::WIFI_DISCONNECTED:
            if (wifiLostMs_ == 0) wifiLostMs_ = e.uptimeMs ? e.uptimeMs : 1;
            return;
        case EventType::WIFI_RECONNECTED:
            if (wifiLostMs_ == 0) return;
            msg = "📶 <b>WiFi recuperado</b>\nEstuvo sin conexión " +
                  duracion(e.uptimeMs - wifiLostMs_);
            wifiLostMs_ = 0;
            break;
        case EventType::INTERNET_DOWN:
            if (internetLostMs_ == 0) internetLostMs_ = e.uptimeMs ? e.uptimeMs : 1;
            return;
        case EventType::INTERNET_UP:
            if (internetLostMs_ == 0) return;
            msg = "🌐 <b>Internet recuperado</b>\nEstuvo sin salida " +
                  duracion(e.uptimeMs - internetLostMs_) +
                  " (los servidores remotos estaban en pausa)";
            internetLostMs_ = 0;
            break;

        default:
            return;
    }
    enqueue(msg);
}

bool TelegramNotifier::enqueue(const String& html) {
    if (!enabled_) return false;
    Message m;
    strlcpy(m.text, html.c_str(), sizeof(m.text));
    if (xQueueSend(queue_, &m, 0) != pdTRUE) {
        failed_++;
        LOG_WARN("Telegram: cola llena, se pierde un aviso");
        return false;
    }
    return true;
}

bool TelegramNotifier::sendTest() {
    return enqueue("✅ <b>Prueba de ServerWatch32</b>\nLos avisos por Telegram funcionan.\n"
                   "IP " + wifi_.getIp().toString() + " · versión " SW_VERSION);
}

// ---------------------------------------------------------------------------
// NotifyTask: saca los mensajes de la cola y los envía. Si falla por la red,
// el mensaje se queda en la cola y se reintenta más tarde.
// ---------------------------------------------------------------------------
void TelegramNotifier::notifyTask(void* arg) {
    auto* self = static_cast<TelegramNotifier*>(arg);
    Message m;
    for (;;) {
        // Mirar el primero sin sacarlo: solo se saca cuando se ha enviado.
        xQueuePeek(self->queue_, &m, portMAX_DELAY);

        if (!self->wifi_.isConnected()) {
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        int code = 0;
        if (self->post(m.text, code)) {
            xQueueReceive(self->queue_, &m, 0);
            self->sent_++;
            LOG_INFO("Telegram: aviso enviado");
            vTaskDelay(pdMS_TO_TICKS(1100));  // Telegram limita a ~1 mensaje/s por chat
        } else if (code >= 400 && code < 500 && code != 429) {
            // Token o chat mal configurados: reintentar no lo arreglaría.
            xQueueReceive(self->queue_, &m, 0);
            self->failed_++;
            LOG_ERROR("Telegram rechaza el mensaje (HTTP %d): revisa el token y el chat_id", code);
        } else {
            LOG_WARN("Telegram: no se pudo enviar (código %d), reintento en %lu s", code,
                     (unsigned long)(RETRY_MS / 1000));
            vTaskDelay(pdMS_TO_TICKS(RETRY_MS));
        }
    }
}

bool TelegramNotifier::post(const char* text, int& httpCode) {
    WiFiClientSecure client;
    client.setCACert(TELEGRAM_ROOT_CA);  // Verifica que es el Telegram de verdad
    client.setTimeout(10);

    HTTPClient http;
    http.setConnectTimeout(8000);
    http.setTimeout(10000);
    if (!http.begin(client, "https://api.telegram.org/bot" + token_ + "/sendMessage")) {
        httpCode = -1;
        return false;
    }
    http.addHeader("Content-Type", "application/json");

    JsonDocument doc;
    doc["chat_id"] = chatId_;
    doc["text"] = text;
    doc["parse_mode"] = "HTML";
    doc["disable_web_page_preview"] = true;
    String body;
    serializeJson(doc, body);

    httpCode = http.POST(body);
    http.end();
    return httpCode == 200;
}

// ---------------------------------------------------------------------------
// Utilidades para componer los mensajes
// ---------------------------------------------------------------------------

// Nombre (escapado) y, si se pide, host:puerto y motivo del último fallo.
String TelegramNotifier::nombreServidor(int id, const char* fallback, String* detalle) {
    for (const auto& s : monitor_.snapshot()) {
        if (s.getId() != id) continue;
        if (detalle) {
            *detalle = "<code>" + escapeHtml(s.getHost().c_str()) + ":" + String(s.getPuerto()) +
                       "</code> (" + toString(s.getTipo()) + (s.esRemoto() ? ", remoto" : ", local") +
                       ")\nMotivo: " + toString(s.getUltimoResultado().error);
            int http = s.getUltimoResultado().codigoHttp;
            if (http > 0) *detalle += " " + String(http);
            *detalle += "\n";
        }
        return escapeHtml(s.getNombre().c_str());
    }
    return escapeHtml(fallback);
}

String TelegramNotifier::escapeHtml(const char* s) {
    String out;
    for (; s && *s; ++s) {
        switch (*s) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            default: out += *s;
        }
    }
    return out;
}

String TelegramNotifier::duracion(uint32_t ms) {
    uint32_t s = ms / 1000;
    if (s < 60) return String(s) + " s";
    if (s < 3600) return String(s / 60) + " min " + String(s % 60) + " s";
    return String(s / 3600) + " h " + String((s % 3600) / 60) + " min";
}

String TelegramNotifier::hora(const Event& e) {
    if (e.epoch == 0) return "uptime " + duracion(e.uptimeMs);  // Sin NTP todavía
    time_t t = e.epoch;
    struct tm tm;
    localtime_r(&t, &tm);
    char buf[24];
    strftime(buf, sizeof(buf), "%d/%m %H:%M:%S", &tm);
    return buf;
}

const char* TelegramNotifier::motivoReinicio() {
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
