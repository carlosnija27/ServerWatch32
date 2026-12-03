#!/usr/bin/env python3
"""
ServerWatch32 - simulador del ESP32 para el PC.

Imita la API REST y el WebSocket del firmware con datos simulados, para poder
desarrollar y enseñar el dashboard (data/) sin tener la placa.

    python tools/simulador.py            -> http://localhost:8032
    python tools/simulador.py --puerto 9000 --intervalo 3

Además de la API normal, tiene rutas para provocar situaciones:

    POST /sim/caer/<id>        el servidor deja de responder
    POST /sim/levantar/<id>    vuelve a responder
    POST /sim/lento/<id>       latencia alta
    POST /sim/internet         activa/desactiva el acceso a Internet
    POST /sim/wifi             simula un corte de WiFi de 15 s

Avisos por Telegram: por defecto solo se muestran en la consola ([TELEGRAM]).
Para recibirlos de verdad en el móvil, sin tener la placa:

    python tools/simulador.py --telegram-token 123:ABC --telegram-chat 123456

(o con las variables de entorno TELEGRAM_BOT_TOKEN y TELEGRAM_CHAT_ID).

Solo usa la biblioteca estándar de Python (no hay que instalar nada).
"""

import argparse
import base64
import hashlib
import ipaddress
import json
import os
import queue
import urllib.request
import random
import re
import struct
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

VERSION = "sim"
DATA_DIR = Path(__file__).resolve().parent.parent / "data"
HISTORY = 30
WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


# ---------------------------------------------------------------------------
# Avisos por Telegram (equivalente a NotificadorTelegram)
# ---------------------------------------------------------------------------
class Telegram:
    def __init__(self, token, chat):
        self.token, self.chat = token, chat
        self.cola = queue.Queue(maxsize=10)
        self.caido_desde = {}
        self.enviados = 0
        if self.activo():
            threading.Thread(target=self.tarea, daemon=True).start()

    def activo(self):
        return bool(self.token and self.chat)

    def encolar(self, html):
        print("[TELEGRAM] " + re.sub(r"</?\w+>", "", html).replace("\n", " | "))
        if not self.activo():
            return False
        try:
            self.cola.put_nowait(html)
            return True
        except queue.Full:
            print("[AVISO] Telegram: cola llena, se pierde un aviso")
            return False

    def tarea(self):
        while True:
            html = self.cola.get()
            body = json.dumps({"chat_id": self.chat, "text": html, "parse_mode": "HTML",
                               "disable_web_page_preview": True}).encode()
            req = urllib.request.Request(f"https://api.telegram.org/bot{self.token}/sendMessage",
                                         body, {"Content-Type": "application/json"})
            try:
                urllib.request.urlopen(req, timeout=10).read()
                self.enviados += 1
            except Exception as e:  # noqa: BLE001 - solo se informa
                print(f"[AVISO] Telegram: no se pudo enviar ({e})")
            time.sleep(1.1)  # Telegram limita a ~1 mensaje/s por chat

    def avisar(self, sim, ev):
        t = ev["tipo"]
        sid = ev.get("servidor", -1)
        s = sim.buscar(sid) if sid >= 0 else None
        nombre = esc(s.nombre if s else ev["texto"])
        hora = time.strftime("%d/%m %H:%M:%S")
        if t == "SERVIDOR_CAIDO":
            self.caido_desde[sid] = time.time()
            detalle = ""
            if s:
                c = s.cfg
                detalle = (f"<code>{esc(c['host'])}:{c['puerto']}</code> ({c['tipo']}, "
                           f"{'remoto' if s.remoto() else 'local'})\nMotivo: sin respuesta\n")
            self.encolar(f"🔴 <b>{nombre} está caído</b>\n{detalle}Hora: {hora}")
        elif t == "SERVIDOR_RECUPERADO":
            msg = f"🟢 <b>{nombre} vuelve a funcionar</b>\n"
            if sid in self.caido_desde:
                msg += f"Estuvo caído {duracion(time.time() - self.caido_desde.pop(sid))}\n"
            self.encolar(msg + f"Latencia: {ev['valor']} ms · {hora}")
        elif t == "COMPROBACION_COMPLETADA" and not getattr(self, "_arranque_avisado", False):
            self._arranque_avisado = True
            self.encolar(f"🔄 <b>ServerWatch32 se ha reiniciado</b>\nMotivo: simulador · versión {VERSION}\n"
                         f"En línea: {ev['valor']} de {len(sim.servidores)} servidores")
        elif t == "INTERNET_CAIDO":
            self.caido_desde.setdefault("internet", time.time())
        elif t == "INTERNET_RECUPERADO" and "internet" in self.caido_desde:
            self.encolar("🌐 <b>Internet recuperado</b>\nEstuvo sin salida "
                         + duracion(time.time() - self.caido_desde.pop("internet")))
        elif t == "WIFI_DESCONECTADO":
            self.caido_desde.setdefault("wifi", time.time())
        elif t == "WIFI_RECONECTADO" and "wifi" in self.caido_desde:
            self.encolar("📶 <b>WiFi recuperado</b>\nEstuvo sin conexión "
                         + duracion(time.time() - self.caido_desde.pop("wifi")))


def esc(s):
    return str(s).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def duracion(seg):
    seg = int(seg)
    if seg < 60:
        return f"{seg} s"
    if seg < 3600:
        return f"{seg // 60} min {seg % 60} s"
    return f"{seg // 3600} h {seg % 3600 // 60} min"


# ---------------------------------------------------------------------------
# Modelo (equivalente a ServidorMonitorizado + MaquinaEstados)
# ---------------------------------------------------------------------------
def es_local(host):
    try:
        ip = ipaddress.ip_address(host)
        return ip.is_private or ip.is_loopback or ip.is_link_local or ip in ipaddress.ip_network("100.64.0.0/10")
    except ValueError:
        return host.endswith(".local")


class Servidor:
    def __init__(self, id, nombre, host, puerto, tipo="TCP", ruta="/", timeout=3000, umbral=500, base=20):
        self.cfg = dict(id=id, nombre=nombre, host=host, puerto=puerto, tipo=tipo, ruta=ruta,
                        timeout=timeout, umbralLatencia=umbral)
        self.base = base if es_local(host) else base * 6
        self.estado = "DESCONOCIDO"
        self.fallos = 0
        self.latencia = None
        self.error = None
        self.codigo = 0
        self.latencia_alta = False
        self.en_pausa = False
        self.ultima = 0
        self.historial = []
        # Comportamiento simulado
        self.vivo = True
        self.lento = False

    @property
    def id(self):
        return self.cfg["id"]

    @property
    def nombre(self):
        return self.cfg["nombre"]

    def remoto(self):
        return not es_local(self.cfg["host"])

    def comprobar(self):
        """Devuelve (ok, latencia, error, codigo)."""
        if not self.vivo:
            return False, None, "sin respuesta", 0
        lat = max(1, int(random.gauss(self.base, self.base * 0.2)))
        if self.lento:
            lat += self.cfg["umbralLatencia"] + random.randint(50, 400)
        codigo = 200 if self.cfg["tipo"] != "TCP" else 0
        return True, lat, None, codigo

    def aplicar(self, ok, lat, error, codigo, umbral_fallos):
        """Máquina de estados. Devuelve la transición."""
        self.en_pausa = False
        self.ultima = int(time.time())
        self.latencia, self.error, self.codigo = lat, error, codigo
        self.historial = (self.historial + [lat if ok else None])[-HISTORY:]
        if ok:
            self.fallos = 0
            anterior, self.estado = self.estado, "EN_LINEA"
            return {"DESCONOCIDO": "PASA_A_EN_LINEA", "CAIDO": "RECUPERADO", "FALLANDO": "FALSA_ALARMA"}.get(anterior)
        self.fallos += 1
        if self.estado in ("EN_LINEA", "FALLANDO", "DESCONOCIDO"):
            if self.fallos >= umbral_fallos:
                self.estado = "CAIDO"
                return "PASA_A_CAIDO"
            if self.estado == "EN_LINEA":
                self.estado = "FALLANDO"
                return "SOSPECHA"
        return None

    def a_json(self, con_historial=True):
        d = dict(self.cfg)
        if d["tipo"] == "TCP":
            d.pop("ruta")
        d.update(ip=d["host"], remoto=self.remoto(),
                 estado="EN_PAUSA" if self.en_pausa else self.estado,
                 fallos=self.fallos, latencia=self.latencia if self.estado == "EN_LINEA" or self.latencia else None,
                 latenciaAlta=self.latencia_alta, ultimaComprobacion=self.ultima)
        if self.error and self.latencia is None:
            d["error"] = self.error
        if self.codigo:
            d["codigoHttp"] = self.codigo
        if con_historial:
            d["historial"] = list(self.historial)
        return d


class Simulador:
    telegram = None  # Se asigna en main()

    def __init__(self, intervalo):
        self.lock = threading.RLock()
        self.inicio = time.time()
        self.intervalo = intervalo * 1000
        self.umbral_fallos = 3
        self.internet = True
        self.wifi = True
        self.comprobando = False
        self.rondas = 0
        self.publicados = 0
        self.eventos = []
        self.clientes = []
        self.servidores = [
            Servidor(1, "Apache", "192.168.1.10", 80, "HTTP", "/health", umbral=300, base=24),
            Servidor(2, "SSH", "192.168.1.10", 22, umbral=300, base=12),
            Servidor(3, "MySQL", "192.168.1.10", 3306, umbral=300, base=18),
            Servidor(4, "example.com", "example.com", 443, "HTTPS", "/", 5000, 1500, base=40),
            Servidor(5, "DNS Cloudflare", "1.1.1.1", 53, timeout=5000, umbral=300, base=3),
        ]
        self.despertar = threading.Event()
        self.publicar("SISTEMA_ARRANCADO", texto=VERSION, difundir=False)
        for s in self.servidores:
            self.publicar("SERVIDOR_ANADIDO", s.id, s.cfg["puerto"], s.nombre, difundir=False)
        self.publicar("IP_OBTENIDA", difundir=False)

    # -- eventos -------------------------------------------------------------
    def publicar(self, tipo, servidor=-1, valor=0, texto="", difundir=True):
        ev = {"tipo": tipo, "uptime": int((time.time() - self.inicio) * 1000), "hora": int(time.time()),
              "valor": valor, "texto": texto}
        if servidor >= 0:
            ev["servidor"] = servidor
        ev["descripcion"] = describir(ev)
        self.publicados += 1
        print(f"[EVENTO] {ev['descripcion']}")
        if self.telegram:
            self.telegram.avisar(self, ev)
        incidencias = {"COMPROBACION_SOLICITADA", "COMPROBACION_COMPLETADA", "TEMPORIZADOR_VENCIDO", "PETICION_HTTP", "WIFI_CONECTADO"}
        if tipo not in incidencias:
            with self.lock:
                self.eventos = ([ev] + self.eventos)[:50]
        if difundir:
            self.difundir({"tipo": "evento", "datos": ev})
            if tipo in ("COMPROBACION_COMPLETADA", "SERVIDOR_ANADIDO", "SERVIDOR_ELIMINADO"):
                self.difundir({"tipo": "servidores", "datos": self.lista()})
            if tipo in ("COMPROBACION_COMPLETADA", "INTERNET_CAIDO", "INTERNET_RECUPERADO"):
                self.difundir({"tipo": "estado", "datos": self.estado()})

    def difundir(self, msg):
        data = json.dumps(msg).encode()
        for c in list(self.clientes):
            if not c.enviar(data):
                self.quitar_cliente(c)

    def quitar_cliente(self, c):
        with self.lock:
            if c in self.clientes:
                self.clientes.remove(c)

    # -- consultas -------------------------------------------------------------
    def lista(self):
        with self.lock:
            return [s.a_json() for s in self.servidores]

    def estado(self):
        return {
            "version": VERSION, "uptime": int(time.time() - self.inicio), "hora": int(time.time()),
            "wifi": {"conectado": self.wifi, "ssid": "RedSimulada", "ip": "127.0.0.1",
                     "rssi": random.randint(-70, -45)},
            "internet": self.internet,
            "monitor": {"servidores": len(self.servidores), "comprobando": self.comprobando,
                        "rondas": self.rondas, "intervalo": self.intervalo, "umbralFallos": self.umbral_fallos},
            "eventos": {"publicados": self.publicados, "procesados": self.publicados, "descartados": 0, "pendientes": 0},
            "memoria": {"libre": 180000 + random.randint(-5000, 5000), "minimo": 150000},
            "clientesWeb": len(self.clientes),
        }

    # -- bucle de comprobaciones (TareaMonitor) ---------------------------------
    def bucle(self):
        while True:
            self.despertar.wait(self.intervalo / 1000)
            self.despertar.clear()
            if not self.wifi:
                print("[AVISO] Sin WiFi: se omite la comprobación")
                continue
            self.ronda()

    def ronda(self):
        self.publicar("COMPROBACION_SOLICITADA")
        self.comprobando = True
        time.sleep(0.6)
        online = 0
        with self.lock:
            servidores = list(self.servidores)
        for s in servidores:
            if s.remoto() and not self.internet:
                s.en_pausa = True
                continue
            ok, lat, err, cod = s.comprobar()
            with self.lock:
                t = s.aplicar(ok, lat, err, cod, self.umbral_fallos)
            if ok:
                online += 1
            ev = {"PASA_A_EN_LINEA": "SERVIDOR_EN_LINEA", "RECUPERADO": "SERVIDOR_RECUPERADO", "PASA_A_CAIDO": "SERVIDOR_CAIDO"}.get(t)
            if ev:
                self.publicar(ev, s.id, lat or 0, s.nombre)
            if s.estado == "EN_LINEA":
                alta = lat > s.cfg["umbralLatencia"]
                if alta and not s.latencia_alta:
                    self.publicar("LATENCIA_ALTA", s.id, lat, s.nombre)
                elif not alta and s.latencia_alta:
                    self.publicar("LATENCIA_NORMAL", s.id, lat, s.nombre)
                s.latencia_alta = alta
        self.rondas += 1
        self.comprobando = False
        self.publicar("COMPROBACION_COMPLETADA", valor=online)

    # -- gestión --------------------------------------------------------------
    def anadir(self, body):
        err = validar(body)
        if err:
            return None, err
        with self.lock:
            if len(self.servidores) >= 20:
                return None, "Se ha alcanzado el máximo de servidores"
            nid = max([s.id for s in self.servidores] + [0]) + 1
            s = Servidor(nid, body["nombre"].strip(), body["host"].strip(), int(body["puerto"]),
                         body.get("tipo", "TCP").upper(), body.get("ruta", "/"),
                         int(body.get("timeout", 3000)), int(body.get("umbralLatencia", 500)),
                         base=random.randint(8, 40))
            self.servidores.append(s)
        self.publicar("SERVIDOR_ANADIDO", s.id, s.cfg["puerto"], s.nombre)
        self.despertar.set()
        return s, None

    def eliminar(self, sid):
        with self.lock:
            s = next((x for x in self.servidores if x.id == sid), None)
            if not s:
                return False
            self.servidores.remove(s)
        self.publicar("SERVIDOR_ELIMINADO", sid, 0, s.nombre)
        return True

    def buscar(self, sid):
        return next((x for x in self.servidores if x.id == sid), None)


def describir(ev):
    s = ev["tipo"]
    if ev.get("texto"):
        s += " - " + ev["texto"]
    if ev["tipo"] in ("SERVIDOR_EN_LINEA", "SERVIDOR_RECUPERADO", "LATENCIA_ALTA", "LATENCIA_NORMAL"):
        s += f" ({ev['valor']} ms)"
    if ev["tipo"] == "COMPROBACION_COMPLETADA":
        s += f" ({ev['valor']} en línea)"
    if ev["tipo"] == "CONFIG_CAMBIADA":
        s += f" (intervalo {ev['valor'] // 1000} s)"
    return s


def validar(b):
    if not isinstance(b, dict):
        return "Se esperaba un objeto JSON"
    if not isinstance(b.get("nombre"), str) or not isinstance(b.get("host"), str):
        return "Faltan los campos 'nombre' y 'host'"
    if not 1 <= len(b["nombre"].strip()) <= 40:
        return "El nombre debe tener entre 1 y 40 caracteres"
    if not re.fullmatch(r"[A-Za-z0-9](?:[A-Za-z0-9.-]{0,61}[A-Za-z0-9])?", b["host"].strip()):
        return "Host no válido (usa una IP o un dominio, sin http://)"
    if not isinstance(b.get("puerto"), int) or isinstance(b.get("puerto"), bool):
        return "El puerto debe ser un número"
    if not 1 <= b["puerto"] <= 65535:
        return "El puerto debe estar entre 1 y 65535"
    if str(b.get("tipo", "TCP")).upper() not in ("TCP", "HTTP", "HTTPS"):
        return "Tipo no válido (TCP, HTTP o HTTPS)"
    if not 500 <= int(b.get("timeout", 3000)) <= 10000:
        return "El timeout debe estar entre 500 y 10000 ms"
    return None


# ---------------------------------------------------------------------------
# WebSocket mínimo (RFC 6455), solo lo necesario
# ---------------------------------------------------------------------------
class ClienteWS:
    def __init__(self, wfile):
        self.wfile = wfile
        self.lock = threading.Lock()

    def enviar(self, data, opcode=0x1):
        n = len(data)
        if n < 126:
            head = struct.pack("!BB", 0x80 | opcode, n)
        elif n < 65536:
            head = struct.pack("!BBH", 0x80 | opcode, 126, n)
        else:
            head = struct.pack("!BBQ", 0x80 | opcode, 127, n)
        try:
            with self.lock:
                self.wfile.write(head + data)
                self.wfile.flush()
            return True
        except OSError:
            return False


def leer_frame(rfile):
    """Devuelve (opcode, payload) o None si se cierra la conexión."""
    head = rfile.read(2)
    if len(head) < 2:
        return None
    opcode = head[0] & 0x0F
    masked = head[1] & 0x80
    n = head[1] & 0x7F
    if n == 126:
        n = struct.unpack("!H", rfile.read(2))[0]
    elif n == 127:
        n = struct.unpack("!Q", rfile.read(8))[0]
    mask = rfile.read(4) if masked else b"\0\0\0\0"
    data = bytearray(rfile.read(n))
    for i in range(len(data)):
        data[i] ^= mask[i % 4]
    return opcode, bytes(data)


# ---------------------------------------------------------------------------
# Servidor HTTP
# ---------------------------------------------------------------------------
TIPOS = {".html": "text/html; charset=utf-8", ".css": "text/css", ".js": "application/javascript",
         ".json": "application/json", ".ico": "image/x-icon", ".svg": "image/svg+xml"}


class Manejador(BaseHTTPRequestHandler):
    sim: Simulador = None
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        pass  # Silencioso; los eventos ya se imprimen

    # -- utilidades -----------------------------------------------------------
    def responder(self, code, obj=None):
        body = b"" if obj is None else json.dumps(obj, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def error(self, code, msg):
        self.responder(code, {"error": msg})

    def cuerpo(self):
        n = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(n) if n else b""
        try:
            return json.loads(raw or b"null")
        except json.JSONDecodeError:
            return None

    def peticion(self):
        self.sim.publicar("PETICION_HTTP", texto=f"{self.command} {self.path}"[:47], difundir=False)

    # -- métodos --------------------------------------------------------------
    def do_OPTIONS(self):
        self.send_response(204)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/ws" and self.headers.get("Upgrade", "").lower() == "websocket":
            return self.websocket()
        if path.startswith("/api/"):
            self.peticion()
        if path == "/api/servidores":
            return self.responder(200, self.sim.lista())
        if path == "/api/eventos":
            m = re.search(r"limit=(\d+)", self.path)
            limit = min(int(m.group(1)), 50) if m else 50
            return self.responder(200, self.sim.eventos[:limit])
        if path == "/api/estado":
            return self.responder(200, self.sim.estado())
        if path == "/api/config":
            return self.responder(200, {"intervalo": self.sim.intervalo, "umbralFallos": self.sim.umbral_fallos,
                                        "hostReferencia": "1.1.1.1", "puertoReferencia": 53})
        return self.estatico(path)

    def do_POST(self):
        path = self.path.split("?")[0]
        sim = self.sim
        if path.startswith("/api/"):
            self.peticion()
        if path == "/api/servidores":
            s, err = sim.anadir(self.cuerpo())
            return self.error(400, err) if err else self.responder(201, s.a_json(False))
        if path == "/api/comprobar":
            if not sim.wifi:
                return self.error(503, "Sin WiFi")
            sim.despertar.set()
            return self.responder(202, {"mensaje": "Comprobación solicitada"})
        m = re.fullmatch(r"/sim/(caer|levantar|lento)/(\d+)", path)
        if m:
            s = sim.buscar(int(m.group(2)))
            if not s:
                return self.error(404, "No existe")
            s.vivo = m.group(1) != "caer"
            s.lento = m.group(1) == "lento"
            return self.responder(200, {"ok": True, "servidor": s.nombre, "accion": m.group(1)})
        if path == "/api/telegram/prueba":
            if not sim.telegram.activo():
                return self.error(503, "Avisos por Telegram desactivados (faltan token y chat_id)")
            if not sim.telegram.encolar("✅ <b>Prueba de ServerWatch32</b>\nLos avisos por Telegram funcionan."):
                return self.error(503, "Cola de avisos llena, inténtalo más tarde")
            return self.responder(202, {"mensaje": "Mensaje de prueba en cola"})
        if path == "/sim/internet":
            sim.internet = not sim.internet
            sim.publicar("INTERNET_RECUPERADO" if sim.internet else "INTERNET_CAIDO")
            return self.responder(200, {"internet": sim.internet})
        if path == "/sim/wifi":
            threading.Thread(target=corte_wifi, args=(sim,), daemon=True).start()
            return self.responder(200, {"wifi": "cortado 15 s"})
        self.error(404, "Ruta no encontrada: " + path)

    def do_PUT(self):
        if self.path != "/api/config":
            return self.error(404, "Ruta no encontrada: " + self.path)
        self.peticion()
        b = self.cuerpo() or {}
        if "intervalo" in b:
            if not 5000 <= int(b["intervalo"]) <= 3600000:
                return self.error(400, "El intervalo debe estar entre 5000 y 3600000 ms")
            self.sim.intervalo = int(b["intervalo"])
        if "umbralFallos" in b:
            if not 1 <= int(b["umbralFallos"]) <= 10:
                return self.error(400, "El umbral de fallos debe estar entre 1 y 10")
            self.sim.umbral_fallos = int(b["umbralFallos"])
        self.sim.publicar("CONFIG_CAMBIADA", valor=self.sim.intervalo)
        self.sim.despertar.set()
        self.do_GET()

    def do_DELETE(self):
        m = re.fullmatch(r"/api/servidores/(.+)", self.path)
        if not m:
            return self.error(404, "Ruta no encontrada: " + self.path)
        self.peticion()
        if not m.group(1).isdigit() or int(m.group(1)) <= 0:
            return self.error(400, "Id no válido: " + m.group(1))
        if not self.sim.eliminar(int(m.group(1))):
            return self.error(404, "No existe el servidor " + m.group(1))
        self.responder(204)

    # -- archivos y websocket -------------------------------------------------
    def estatico(self, path):
        if path == "/":
            path = "/index.html"
        f = (DATA_DIR / path.lstrip("/")).resolve()
        if DATA_DIR not in f.parents or not f.is_file():
            return self.error(404, "Ruta no encontrada: " + path)
        body = f.read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", TIPOS.get(f.suffix, "application/octet-stream"))
        self.send_header("Cache-Control", "no-cache")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def websocket(self):
        key = self.headers["Sec-WebSocket-Key"]
        accept = base64.b64encode(hashlib.sha1((key + WS_GUID).encode()).digest()).decode()
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", accept)
        self.end_headers()
        self.wfile.flush()

        sim = self.sim
        c = ClienteWS(self.wfile)
        hola = {"tipo": "hola", "estado": sim.estado(), "servidores": sim.lista(), "eventos": sim.eventos[:20]}
        c.enviar(json.dumps(hola).encode())
        with sim.lock:
            sim.clientes.append(c)
        print(f"[INFO] Navegador conectado ({len(sim.clientes)} en total)")
        try:
            while True:
                frame = leer_frame(self.rfile)
                if frame is None or frame[0] == 0x8:
                    break
                if frame[0] == 0x9:  # ping -> pong
                    c.enviar(frame[1], 0xA)
        except OSError:
            pass
        sim.quitar_cliente(c)
        self.close_connection = True
        print(f"[INFO] Navegador desconectado ({len(sim.clientes)} en total)")


def corte_wifi(sim):
    sim.wifi = False
    sim.publicar("WIFI_DESCONECTADO")
    time.sleep(15)
    sim.wifi = True
    sim.publicar("WIFI_RECONECTADO")
    sim.despertar.set()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--puerto", type=int, default=8032)
    ap.add_argument("--intervalo", type=int, default=10, help="segundos entre comprobaciones")
    ap.add_argument("--telegram-token", default=os.environ.get("TELEGRAM_BOT_TOKEN", ""))
    ap.add_argument("--telegram-chat", default=os.environ.get("TELEGRAM_CHAT_ID", ""))
    args = ap.parse_args()
    # Ver los eventos al momento; utf-8 para que los emojis no rompan la consola de Windows
    sys.stdout.reconfigure(line_buffering=True, encoding="utf-8", errors="replace")

    Simulador.telegram = Telegram(args.telegram_token, args.telegram_chat)
    sim = Simulador(args.intervalo)
    Manejador.sim = sim
    threading.Thread(target=sim.bucle, daemon=True).start()
    sim.despertar.set()  # Primera ronda nada más arrancar

    srv = ThreadingHTTPServer(("0.0.0.0", args.puerto), Manejador)
    srv.daemon_threads = True
    print(f"[INFO] Simulador de ServerWatch32 en http://localhost:{args.puerto}/")
    print("[INFO] Ctrl+C para salir")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
