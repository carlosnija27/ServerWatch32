// Pruebas unitarias de la lógica de ServerWatch32 (Unity).
// Se ejecutan en la placa:  pio test -e test
// No necesitan WiFi: prueban el framework de eventos, la máquina de estados,
// las validaciones y la conversión a JSON.

#include <Arduino.h>
#include <unity.h>

#include "MaquinaEstados.h"
#include "UtilRed.h"
#include "ColaEventos.h"
#include "GestorEventos.h"
#include "GestorRegistro.h"
#include "MonitorServidores.h"
#include "CodecJson.h"

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------------------
// Máquina de estados
// ---------------------------------------------------------------------------

void test_estado_inicial_desconocido() {
    MaquinaEstados sm;
    TEST_ASSERT_EQUAL(EstadoServidor::DESCONOCIDO, sm.estado());
}

void test_primer_exito_es_en_linea() {
    MaquinaEstados sm;
    TEST_ASSERT_EQUAL(Transicion::PASA_A_EN_LINEA, sm.registrarExito());
    TEST_ASSERT_EQUAL(EstadoServidor::EN_LINEA, sm.estado());
}

void test_caida_solo_tras_tres_fallos() {
    MaquinaEstados sm(3);
    sm.registrarExito();
    TEST_ASSERT_EQUAL(Transicion::SOSPECHA, sm.registrarFallo());
    TEST_ASSERT_EQUAL(EstadoServidor::FALLANDO, sm.estado());
    TEST_ASSERT_EQUAL(Transicion::NINGUNA, sm.registrarFallo());
    TEST_ASSERT_EQUAL(Transicion::PASA_A_CAIDO, sm.registrarFallo());
    TEST_ASSERT_EQUAL(EstadoServidor::CAIDO, sm.estado());
    TEST_ASSERT_EQUAL(Transicion::NINGUNA, sm.registrarFallo());  // No repite el aviso
}

void test_fallo_puntual_es_falsa_alarma() {
    MaquinaEstados sm(3);
    sm.registrarExito();
    sm.registrarFallo();
    TEST_ASSERT_EQUAL(Transicion::FALSA_ALARMA, sm.registrarExito());
    TEST_ASSERT_EQUAL(EstadoServidor::EN_LINEA, sm.estado());
    TEST_ASSERT_EQUAL(0, sm.fallos());
}

void test_recuperacion() {
    MaquinaEstados sm(1);
    sm.registrarExito();
    TEST_ASSERT_EQUAL(Transicion::PASA_A_CAIDO, sm.registrarFallo());
    TEST_ASSERT_EQUAL(Transicion::RECUPERADO, sm.registrarExito());
}

void test_caido_desde_el_arranque() {
    MaquinaEstados sm(3);
    sm.registrarFallo();
    sm.registrarFallo();
    TEST_ASSERT_EQUAL(EstadoServidor::DESCONOCIDO, sm.estado());
    TEST_ASSERT_EQUAL(Transicion::PASA_A_CAIDO, sm.registrarFallo());
}

// ---------------------------------------------------------------------------
// Utilidades de red
// ---------------------------------------------------------------------------

void test_hosts_locales_y_remotos() {
    TEST_ASSERT_TRUE(utilred::esHostLocal("192.168.1.10"));
    TEST_ASSERT_TRUE(utilred::esHostLocal("10.0.0.5"));
    TEST_ASSERT_TRUE(utilred::esHostLocal("172.20.1.1"));
    TEST_ASSERT_TRUE(utilred::esHostLocal("servidor.local"));
    TEST_ASSERT_FALSE(utilred::esHostLocal("172.32.0.1"));
    TEST_ASSERT_FALSE(utilred::esHostLocal("1.1.1.1"));
    TEST_ASSERT_FALSE(utilred::esHostLocal("example.com"));
}

void test_validacion_host() {
    TEST_ASSERT_TRUE(utilred::esHostValido("example.com"));
    TEST_ASSERT_TRUE(utilred::esHostValido("192.168.1.10"));
    TEST_ASSERT_FALSE(utilred::esHostValido(""));
    TEST_ASSERT_FALSE(utilred::esHostValido("http://example.com"));
    TEST_ASSERT_FALSE(utilred::esHostValido("con espacio.com"));
    TEST_ASSERT_FALSE(utilred::esHostValido("-malo.com"));
}

// ---------------------------------------------------------------------------
// Framework de eventos
// ---------------------------------------------------------------------------

void test_cola_fifo() {
    ColaEventos q;
    TEST_ASSERT_TRUE(q.iniciar(4));
    q.meter(Evento::crear(TipoEvento::SERVIDOR_EN_LINEA, 1));
    q.meter(Evento::crear(TipoEvento::SERVIDOR_CAIDO, 2));
    Evento e;
    TEST_ASSERT_TRUE(q.sacar(e));
    TEST_ASSERT_EQUAL(TipoEvento::SERVIDOR_EN_LINEA, e.tipo);
    TEST_ASSERT_TRUE(q.sacar(e));
    TEST_ASSERT_EQUAL(TipoEvento::SERVIDOR_CAIDO, e.tipo);
    TEST_ASSERT_FALSE(q.sacar(e));
}

void test_cola_llena_descarta() {
    ColaEventos q;
    q.iniciar(2);
    TEST_ASSERT_TRUE(q.meter(Evento::crear(TipoEvento::SERVIDOR_EN_LINEA)));
    TEST_ASSERT_TRUE(q.meter(Evento::crear(TipoEvento::SERVIDOR_EN_LINEA)));
    TEST_ASSERT_FALSE(q.meter(Evento::crear(TipoEvento::SERVIDOR_EN_LINEA)));
    TEST_ASSERT_EQUAL(1, q.descartados());
}

void test_observador_varios_suscriptores() {
    GestorEventos em;
    em.iniciar(8);
    int alertas = 0, incidencias = 0, otros = 0;
    em.suscribir(TipoEvento::SERVIDOR_CAIDO, [&](const Evento&) { alertas++; });
    em.suscribir(TipoEvento::SERVIDOR_CAIDO, [&](const Evento&) { incidencias++; });
    em.suscribir(TipoEvento::SERVIDOR_EN_LINEA, [&](const Evento&) { otros++; });

    em.publicar(TipoEvento::SERVIDOR_CAIDO, 3, 0, "SSH");
    TEST_ASSERT_EQUAL(0, alertas);  // Publicar no ejecuta: solo encola
    TEST_ASSERT_EQUAL(1, em.procesarTodos());
    TEST_ASSERT_EQUAL(1, alertas);
    TEST_ASSERT_EQUAL(1, incidencias);
    TEST_ASSERT_EQUAL(0, otros);
}

void test_manejador_recibe_datos_del_evento() {
    GestorEventos em;
    em.iniciar(4);
    Evento recibido{};
    em.suscribir(TipoEvento::LATENCIA_ALTA, [&](const Evento& e) { recibido = e; });
    em.publicar(TipoEvento::LATENCIA_ALTA, 7, 850, "Apache");
    em.procesarTodos();
    TEST_ASSERT_EQUAL(7, recibido.idServidor);
    TEST_ASSERT_EQUAL(850, recibido.valor);
    TEST_ASSERT_EQUAL_STRING("Apache", recibido.texto);
}

void test_orden_de_procesado() {
    GestorEventos em;
    em.iniciar(8);
    String orden;
    em.suscribirTodos([&](const Evento& e) { orden += String(e.idServidor); });
    for (int i = 1; i <= 4; i++) em.publicar(TipoEvento::SERVIDOR_EN_LINEA, i);
    em.procesarTodos();
    TEST_ASSERT_EQUAL_STRING("1234", orden.c_str());
}

void test_registro_guarda_solo_incidencias() {
    GestorEventos em;
    em.iniciar(8);
    GestorRegistro log;
    log.iniciar(em);
    em.publicar(TipoEvento::TEMPORIZADOR_VENCIDO);
    em.publicar(TipoEvento::SERVIDOR_CAIDO, 1, 0, "SSH");
    em.publicar(TipoEvento::COMPROBACION_COMPLETADA);
    em.procesarTodos();
    TEST_ASSERT_EQUAL(1, log.cantidad());
    TEST_ASSERT_EQUAL(TipoEvento::SERVIDOR_CAIDO, log.obtenerRecientes(1)[0].tipo);
}

// ---------------------------------------------------------------------------
// Validación y JSON
// ---------------------------------------------------------------------------

static bool parse(const char* txt, ConfigServidor& c, String& err) {
    JsonDocument doc;
    deserializeJson(doc, txt);
    return json::configDesdeJson(doc.as<JsonVariantConst>(), c, err) && MonitorServidores::validar(c, err);
}

void test_json_servidor_valido() {
    ConfigServidor c;
    String err;
    TEST_ASSERT_TRUE(parse(R"({"nombre":"Web","host":"example.com","puerto":443,"tipo":"HTTPS"})", c, err));
    TEST_ASSERT_EQUAL(TipoComprobacion::HTTPS, c.tipo);
    TEST_ASSERT_EQUAL(443, c.puerto);
}

void test_json_puerto_incorrecto() {
    ConfigServidor c;
    String err;
    TEST_ASSERT_FALSE(parse(R"({"nombre":"X","host":"1.2.3.4","puerto":70000})", c, err));
    TEST_ASSERT_TRUE(err.indexOf("puerto") >= 0);
    TEST_ASSERT_FALSE(parse(R"({"nombre":"X","host":"1.2.3.4","puerto":"ochenta"})", c, err));
    TEST_ASSERT_FALSE(parse(R"({"nombre":"X","host":"1.2.3.4","puerto":0})", c, err));
}

void test_json_tipo_incorrecto() {
    ConfigServidor c;
    String err;
    TEST_ASSERT_FALSE(parse(R"({"nombre":"X","host":"1.2.3.4","puerto":80,"tipo":"FTP"})", c, err));
}

void test_evento_ida_y_vuelta_json() {
    Evento e = Evento::crear(TipoEvento::SERVIDOR_RECUPERADO, 4, 31, "MySQL");
    JsonDocument doc;
    json::eventoAJson(doc.to<JsonObject>(), e);
    Evento r;
    TEST_ASSERT_TRUE(json::eventoDesdeJson(doc.as<JsonVariantConst>(), r));
    TEST_ASSERT_EQUAL(TipoEvento::SERVIDOR_RECUPERADO, r.tipo);
    TEST_ASSERT_EQUAL(4, r.idServidor);
    TEST_ASSERT_EQUAL(31, r.valor);
    TEST_ASSERT_EQUAL_STRING("MySQL", r.texto);
}

void setup() {
    delay(2000);  // Dar tiempo al monitor serie
    UNITY_BEGIN();
    RUN_TEST(test_estado_inicial_desconocido);
    RUN_TEST(test_primer_exito_es_en_linea);
    RUN_TEST(test_caida_solo_tras_tres_fallos);
    RUN_TEST(test_fallo_puntual_es_falsa_alarma);
    RUN_TEST(test_recuperacion);
    RUN_TEST(test_caido_desde_el_arranque);
    RUN_TEST(test_hosts_locales_y_remotos);
    RUN_TEST(test_validacion_host);
    RUN_TEST(test_cola_fifo);
    RUN_TEST(test_cola_llena_descarta);
    RUN_TEST(test_observador_varios_suscriptores);
    RUN_TEST(test_manejador_recibe_datos_del_evento);
    RUN_TEST(test_orden_de_procesado);
    RUN_TEST(test_registro_guarda_solo_incidencias);
    RUN_TEST(test_json_servidor_valido);
    RUN_TEST(test_json_puerto_incorrecto);
    RUN_TEST(test_json_tipo_incorrecto);
    RUN_TEST(test_evento_ida_y_vuelta_json);
    UNITY_END();
}

void loop() {}
