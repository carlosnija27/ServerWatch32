// Pruebas unitarias de la lógica de ServerWatch32 (Unity).
// Se ejecutan en la placa:  pio test -e test
// No necesitan WiFi: prueban el framework de eventos, la máquina de estados,
// las validaciones y la conversión a JSON.

#include <Arduino.h>
#include <unity.h>

#include "ServerStateMachine.h"
#include "NetUtils.h"
#include "EventQueue.h"
#include "EventManager.h"
#include "LogManager.h"
#include "ServerMonitor.h"
#include "JsonCodec.h"

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// Máquina de estados
// ---------------------------------------------------------------------------

void test_estado_inicial_unknown() {
    ServerStateMachine sm;
    TEST_ASSERT_EQUAL(ServerState::UNKNOWN, sm.state());
}

void test_primer_exito_es_server_up() {
    ServerStateMachine sm;
    TEST_ASSERT_EQUAL(Transition::BECAME_UP, sm.onSuccess());
    TEST_ASSERT_EQUAL(ServerState::UP, sm.state());
}

void test_caida_solo_tras_tres_fallos() {
    ServerStateMachine sm(3);
    sm.onSuccess();
    TEST_ASSERT_EQUAL(Transition::SUSPECT, sm.onFailure());
    TEST_ASSERT_EQUAL(ServerState::FAILING, sm.state());
    TEST_ASSERT_EQUAL(Transition::NONE, sm.onFailure());
    TEST_ASSERT_EQUAL(Transition::BECAME_DOWN, sm.onFailure());
    TEST_ASSERT_EQUAL(ServerState::DOWN, sm.state());
    TEST_ASSERT_EQUAL(Transition::NONE, sm.onFailure());  // No repite el aviso
}

void test_fallo_puntual_es_falsa_alarma() {
    ServerStateMachine sm(3);
    sm.onSuccess();
    sm.onFailure();
    TEST_ASSERT_EQUAL(Transition::FALSE_ALARM, sm.onSuccess());
    TEST_ASSERT_EQUAL(ServerState::UP, sm.state());
    TEST_ASSERT_EQUAL(0, sm.failures());
}

void test_recuperacion() {
    ServerStateMachine sm(1);
    sm.onSuccess();
    TEST_ASSERT_EQUAL(Transition::BECAME_DOWN, sm.onFailure());
    TEST_ASSERT_EQUAL(Transition::RECOVERED, sm.onSuccess());
}

void test_caido_desde_el_arranque() {
    ServerStateMachine sm(3);
    sm.onFailure();
    sm.onFailure();
    TEST_ASSERT_EQUAL(ServerState::UNKNOWN, sm.state());
    TEST_ASSERT_EQUAL(Transition::BECAME_DOWN, sm.onFailure());
}

// ---------------------------------------------------------------------------
// Utilidades de red
// ---------------------------------------------------------------------------

void test_hosts_locales_y_remotos() {
    TEST_ASSERT_TRUE(netutils::isLocalHost("192.168.1.10"));
    TEST_ASSERT_TRUE(netutils::isLocalHost("10.0.0.5"));
    TEST_ASSERT_TRUE(netutils::isLocalHost("172.20.1.1"));
    TEST_ASSERT_TRUE(netutils::isLocalHost("servidor.local"));
    TEST_ASSERT_FALSE(netutils::isLocalHost("172.32.0.1"));
    TEST_ASSERT_FALSE(netutils::isLocalHost("1.1.1.1"));
    TEST_ASSERT_FALSE(netutils::isLocalHost("example.com"));
}

void test_validacion_host() {
    TEST_ASSERT_TRUE(netutils::isValidHost("example.com"));
    TEST_ASSERT_TRUE(netutils::isValidHost("192.168.1.10"));
    TEST_ASSERT_FALSE(netutils::isValidHost(""));
    TEST_ASSERT_FALSE(netutils::isValidHost("http://example.com"));
    TEST_ASSERT_FALSE(netutils::isValidHost("con espacio.com"));
    TEST_ASSERT_FALSE(netutils::isValidHost("-malo.com"));
}

// ---------------------------------------------------------------------------
// Framework de eventos
// ---------------------------------------------------------------------------

void test_cola_fifo() {
    EventQueue q;
    TEST_ASSERT_TRUE(q.begin(4));
    q.push(Event::make(EventType::SERVER_UP, 1));
    q.push(Event::make(EventType::SERVER_DOWN, 2));
    Event e;
    TEST_ASSERT_TRUE(q.pop(e));
    TEST_ASSERT_EQUAL(EventType::SERVER_UP, e.type);
    TEST_ASSERT_TRUE(q.pop(e));
    TEST_ASSERT_EQUAL(EventType::SERVER_DOWN, e.type);
    TEST_ASSERT_FALSE(q.pop(e));
}

void test_cola_llena_descarta() {
    EventQueue q;
    q.begin(2);
    TEST_ASSERT_TRUE(q.push(Event::make(EventType::SERVER_UP)));
    TEST_ASSERT_TRUE(q.push(Event::make(EventType::SERVER_UP)));
    TEST_ASSERT_FALSE(q.push(Event::make(EventType::SERVER_UP)));
    TEST_ASSERT_EQUAL(1, q.dropped());
}

void test_observer_varios_suscriptores() {
    EventManager em;
    em.begin(8);
    int alertas = 0, incidencias = 0, otros = 0;
    em.subscribe(EventType::SERVER_DOWN, [&](const Event&) { alertas++; });
    em.subscribe(EventType::SERVER_DOWN, [&](const Event&) { incidencias++; });
    em.subscribe(EventType::SERVER_UP, [&](const Event&) { otros++; });

    em.publish(EventType::SERVER_DOWN, 3, 0, "SSH");
    TEST_ASSERT_EQUAL(0, alertas);  // Publicar no ejecuta: solo encola
    TEST_ASSERT_EQUAL(1, em.processAll());
    TEST_ASSERT_EQUAL(1, alertas);
    TEST_ASSERT_EQUAL(1, incidencias);
    TEST_ASSERT_EQUAL(0, otros);
}

void test_handler_recibe_datos_del_evento() {
    EventManager em;
    em.begin(4);
    Event recibido{};
    em.subscribe(EventType::HIGH_LATENCY, [&](const Event& e) { recibido = e; });
    em.publish(EventType::HIGH_LATENCY, 7, 850, "Apache");
    em.processAll();
    TEST_ASSERT_EQUAL(7, recibido.serverId);
    TEST_ASSERT_EQUAL(850, recibido.value);
    TEST_ASSERT_EQUAL_STRING("Apache", recibido.text);
}

void test_orden_de_procesado() {
    EventManager em;
    em.begin(8);
    String orden;
    em.subscribeAll([&](const Event& e) { orden += String(e.serverId); });
    for (int i = 1; i <= 4; i++) em.publish(EventType::SERVER_UP, i);
    em.processAll();
    TEST_ASSERT_EQUAL_STRING("1234", orden.c_str());
}

void test_log_guarda_solo_incidencias() {
    EventManager em;
    em.begin(8);
    LogManager log;
    log.begin(em);
    em.publish(EventType::TIMER_EXPIRED);
    em.publish(EventType::SERVER_DOWN, 1, 0, "SSH");
    em.publish(EventType::CHECK_COMPLETED);
    em.processAll();
    TEST_ASSERT_EQUAL(1, log.count());
    TEST_ASSERT_EQUAL(EventType::SERVER_DOWN, log.getRecent(1)[0].type);
}

// ---------------------------------------------------------------------------
// Validación y JSON
// ---------------------------------------------------------------------------

static bool parse(const char* txt, ServerConfig& c, String& err) {
    JsonDocument doc;
    deserializeJson(doc, txt);
    return json::configFromJson(doc.as<JsonVariantConst>(), c, err) && ServerMonitor::validate(c, err);
}

void test_json_servidor_valido() {
    ServerConfig c;
    String err;
    TEST_ASSERT_TRUE(parse(R"({"nombre":"Web","host":"example.com","puerto":443,"tipo":"HTTPS"})", c, err));
    TEST_ASSERT_EQUAL(CheckType::HTTPS, c.tipo);
    TEST_ASSERT_EQUAL(443, c.puerto);
}

void test_json_puerto_incorrecto() {
    ServerConfig c;
    String err;
    TEST_ASSERT_FALSE(parse(R"({"nombre":"X","host":"1.2.3.4","puerto":70000})", c, err));
    TEST_ASSERT_TRUE(err.indexOf("puerto") >= 0);
    TEST_ASSERT_FALSE(parse(R"({"nombre":"X","host":"1.2.3.4","puerto":"ochenta"})", c, err));
    TEST_ASSERT_FALSE(parse(R"({"nombre":"X","host":"1.2.3.4","puerto":0})", c, err));
}

void test_json_tipo_incorrecto() {
    ServerConfig c;
    String err;
    TEST_ASSERT_FALSE(parse(R"({"nombre":"X","host":"1.2.3.4","puerto":80,"tipo":"FTP"})", c, err));
}

void test_evento_ida_y_vuelta_json() {
    Event e = Event::make(EventType::SERVER_RECOVERED, 4, 31, "MySQL");
    JsonDocument doc;
    json::eventToJson(doc.to<JsonObject>(), e);
    Event r;
    TEST_ASSERT_TRUE(json::eventFromJson(doc.as<JsonVariantConst>(), r));
    TEST_ASSERT_EQUAL(EventType::SERVER_RECOVERED, r.type);
    TEST_ASSERT_EQUAL(4, r.serverId);
    TEST_ASSERT_EQUAL(31, r.value);
    TEST_ASSERT_EQUAL_STRING("MySQL", r.text);
}

void setup() {
    delay(2000);  // Dar tiempo al monitor serie
    UNITY_BEGIN();
    RUN_TEST(test_estado_inicial_unknown);
    RUN_TEST(test_primer_exito_es_server_up);
    RUN_TEST(test_caida_solo_tras_tres_fallos);
    RUN_TEST(test_fallo_puntual_es_falsa_alarma);
    RUN_TEST(test_recuperacion);
    RUN_TEST(test_caido_desde_el_arranque);
    RUN_TEST(test_hosts_locales_y_remotos);
    RUN_TEST(test_validacion_host);
    RUN_TEST(test_cola_fifo);
    RUN_TEST(test_cola_llena_descarta);
    RUN_TEST(test_observer_varios_suscriptores);
    RUN_TEST(test_handler_recibe_datos_del_evento);
    RUN_TEST(test_orden_de_procesado);
    RUN_TEST(test_log_guarda_solo_incidencias);
    RUN_TEST(test_json_servidor_valido);
    RUN_TEST(test_json_puerto_incorrecto);
    RUN_TEST(test_json_tipo_incorrecto);
    RUN_TEST(test_evento_ida_y_vuelta_json);
    UNITY_END();
}

void loop() {}
