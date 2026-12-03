#!/usr/bin/env python3
"""
ServerWatch32 - pruebas automáticas de la API REST.

Funcionan igual contra la placa y contra el simulador:

    python tools/probar_api.py http://192.168.1.50     (ESP32)
    python tools/probar_api.py http://localhost:8032   (simulador)

Prueban: consultas, alta de servidor y su monitorización, validación de
datos incorrectos (puerto, tipo, host), borrado, configuración y
comprobación forzada. Dejan el sistema como estaba.
"""

import json
import sys
import time
import urllib.error
import urllib.request

sys.stdout.reconfigure(encoding="utf-8")
BASE = (sys.argv[1] if len(sys.argv) > 1 else "http://localhost:8032").rstrip("/")
resultados = []


def peticion(metodo, ruta, cuerpo=None):
    data = json.dumps(cuerpo).encode() if cuerpo is not None else None
    req = urllib.request.Request(BASE + ruta, data=data, method=metodo,
                                 headers={"Content-Type": "application/json"} if data else {})
    try:
        with urllib.request.urlopen(req, timeout=10) as r:
            txt = r.read().decode()
            return r.status, json.loads(txt) if txt else None
    except urllib.error.HTTPError as e:
        txt = e.read().decode()
        return e.code, json.loads(txt) if txt else None


def prueba(nombre):
    def deco(fn):
        try:
            fn()
            resultados.append((nombre, True, ""))
            print(f"  OK    {nombre}")
        except AssertionError as e:
            resultados.append((nombre, False, str(e)))
            print(f"  FALLO {nombre}: {e}")
        except Exception as e:  # noqa: BLE001
            resultados.append((nombre, False, repr(e)))
            print(f"  ERROR {nombre}: {e!r}")
        return fn
    return deco


print(f"Probando la API de {BASE}\n")
creado = {}


@prueba("GET /api/status devuelve el estado")
def _():
    c, d = peticion("GET", "/api/status")
    assert c == 200, c
    for k in ("version", "uptime", "wifi", "monitor", "memoria"):
        assert k in d, f"falta {k}"


@prueba("GET /api/servers devuelve una lista")
def _():
    c, d = peticion("GET", "/api/servers")
    assert c == 200 and isinstance(d, list), (c, d)
    for s in d:
        for k in ("id", "nombre", "host", "puerto", "tipo", "estado"):
            assert k in s, f"falta {k} en {s}"


@prueba("POST /api/servers añade un servidor (201)")
def _():
    c, d = peticion("POST", "/api/servers",
                    {"nombre": "Prueba", "host": "example.org", "puerto": 443, "tipo": "HTTPS"})
    assert c == 201, (c, d)
    assert d["nombre"] == "Prueba" and d["id"] > 0, d
    creado.update(d)


@prueba("El servidor nuevo empieza a monitorizarse")
def _():
    assert creado, "no se creó"
    for _ in range(20):
        _, lista = peticion("GET", "/api/servers")
        s = next((x for x in lista if x["id"] == creado["id"]), None)
        assert s, "no aparece en la lista"
        if s["estado"] != "UNKNOWN":
            return
        time.sleep(1.5)
    raise AssertionError("sigue en UNKNOWN tras 30 s")


@prueba("Puerto incorrecto -> 400 con mensaje")
def _():
    c, d = peticion("POST", "/api/servers", {"nombre": "Malo", "host": "1.2.3.4", "puerto": 70000})
    assert c == 400 and "puerto" in d["error"].lower(), (c, d)


@prueba("Puerto no numérico -> 400")
def _():
    c, _ = peticion("POST", "/api/servers", {"nombre": "Malo", "host": "1.2.3.4", "puerto": "ochenta"})
    assert c == 400, c


@prueba("Tipo desconocido -> 400")
def _():
    c, _ = peticion("POST", "/api/servers", {"nombre": "Malo", "host": "1.2.3.4", "puerto": 21, "tipo": "FTP"})
    assert c == 400, c


@prueba("Host con http:// -> 400")
def _():
    c, _ = peticion("POST", "/api/servers", {"nombre": "Malo", "host": "http://x.com", "puerto": 80})
    assert c == 400, c


@prueba("Faltan campos -> 400")
def _():
    c, _ = peticion("POST", "/api/servers", {"puerto": 80})
    assert c == 400, c


@prueba("POST /api/check -> 202")
def _():
    c, _ = peticion("POST", "/api/check")
    assert c == 202, c


@prueba("GET /api/events devuelve incidencias (con SERVER_ADDED)")
def _():
    c, d = peticion("GET", "/api/events?limit=50")
    assert c == 200 and isinstance(d, list), c
    assert any(e["tipo"] == "SERVER_ADDED" and e.get("texto") == "Prueba" for e in d), "no está SERVER_ADDED"


@prueba("PUT /api/config cambia y valida")
def _():
    _, antes = peticion("GET", "/api/config")
    c, d = peticion("PUT", "/api/config", {"intervalo": 15000, "umbralFallos": 2})
    assert c == 200 and d["intervalo"] == 15000 and d["umbralFallos"] == 2, (c, d)
    c, _ = peticion("PUT", "/api/config", {"intervalo": 100})
    assert c == 400, f"intervalo 100 ms aceptado ({c})"
    peticion("PUT", "/api/config", {"intervalo": antes["intervalo"], "umbralFallos": antes["umbralFallos"]})


@prueba("DELETE /api/servers/{id} -> 204 y desaparece")
def _():
    assert creado, "no se creó"
    c, _ = peticion("DELETE", f"/api/servers/{creado['id']}")
    assert c == 204, c
    _, lista = peticion("GET", "/api/servers")
    assert all(s["id"] != creado["id"] for s in lista), "sigue en la lista"


@prueba("DELETE de un id inexistente -> 404")
def _():
    c, _ = peticion("DELETE", "/api/servers/9999")
    assert c == 404, c


@prueba("Ruta desconocida -> 404")
def _():
    c, _ = peticion("GET", "/api/no-existe")
    assert c == 404, c


ok = sum(1 for _, r, _ in resultados if r)
print(f"\n{ok}/{len(resultados)} pruebas superadas")
sys.exit(0 if ok == len(resultados) else 1)
