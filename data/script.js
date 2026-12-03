// ServerWatch32 - dashboard
// También es programación dirigida por eventos: el navegador reacciona a los
// mensajes del WebSocket (onmessage), a los clics y a los envíos de formulario.

'use strict';

// Para abrir el dashboard desde el PC contra la placa: index.html?esp=192.168.1.50
const params = new URLSearchParams(location.search);
const HOST = params.get('esp') || location.host;
const API = `${location.protocol}//${HOST}`;
const WS_URL = `${location.protocol === 'https:' ? 'wss' : 'ws'}://${HOST}/ws`;

const COLORES = ['#58a6ff', '#3fb950', '#d29922', '#f778ba', '#a371f7', '#39c5cf', '#ff7b72', '#e3b341'];

const estadoApp = {
  servidores: [],
  eventos: [],
  sistema: null,
  ws: null,
  esperaWs: 1000,
  temporizadorSondeo: null,
};

const $ = (selector) => document.querySelector(selector);

// ---------------------------------------------------------------------------
// API REST
// ---------------------------------------------------------------------------
async function api(ruta, opciones = {}) {
  const resp = await fetch(API + ruta, {
    headers: opciones.body ? { 'Content-Type': 'application/json' } : {},
    ...options,
  });
  const texto = await resp.text();
  const datos = texto ? JSON.parse(texto) : null;
  if (!resp.ok) throw new Error((datos && datos.error) || `Error ${resp.status}`);
  return datos;
}

// Pide servidores, eventos y estado a la vez y repinta todo.
async function cargarTodo() {
  try {
    const [servidores, eventos, sistema] = await Promise.all([
      api('/api/servidores'), api('/api/eventos?limite=30'), api('/api/estado'),
    ]);
    estadoApp.servidores = servidores;
    estadoApp.eventos = eventos;
    estadoApp.sistema = sistema;
    pintarTodo();
  } catch (e) {
    console.warn('No se pudo cargar el estado', e);
  }
}

// ---------------------------------------------------------------------------
// WebSocket: actualizaciones en tiempo real
// ---------------------------------------------------------------------------
function conectarWs() {
  ponerPildora('#pildora-ws', 'Conectando…', 'atencion');
  const ws = new WebSocket(WS_URL);
  estadoApp.ws = ws;

  ws.onopen = () => {
    estadoApp.esperaWs = 1000;
    ponerPildora('#pildora-ws', 'Tiempo real', 'ok');
    pararSondeo();
  };

  ws.onmessage = (mensaje) => {
    let m;
    try { m = JSON.parse(mensaje.data); } catch { return; }
    atenderMensaje(m);
  };

  ws.onclose = () => {
    ponerPildora('#pildora-ws', 'Sin conexión', 'mal');
    iniciarSondeo();  // Mientras tanto, consultar la API periódicamente
    setTimeout(conectarWs, estadoApp.esperaWs);
    estadoApp.esperaWs = Math.min(estadoApp.esperaWs * 2, 15000);
  };
}

// Despachador del lado del navegador: cada tipo de mensaje tiene su manejador.
const manejadoresMensaje = {
  hola(m) {
    estadoApp.sistema = m.estado;
    estadoApp.servidores = m.servidores;
    estadoApp.eventos = m.eventos;
    pintarTodo();
  },
  servidores(m) {
    estadoApp.servidores = m.datos;
    pintarServidores();
    pintarResumen();
    pintarGrafica();
  },
  estado(m) {
    estadoApp.sistema = m.datos;
    pintarEstado();
  },
  evento(m) {
    alEventoSistema(m.datos);
  },
};

// Busca el manejador del tipo de mensaje y lo ejecuta.
function atenderMensaje(m) {
  const manejador = manejadoresMensaje[m.tipo];
  if (manejador) manejador(m);
}

// Un evento del ESP32: actualiza el botón de comprobar, añade el evento a la
// lista y, si es importante, muestra un aviso emergente.
function alEventoSistema(ev) {
  if (ev.tipo === 'COMPROBACION_SOLICITADA') {
    $('#boton-comprobar').disabled = true;
    $('#boton-comprobar').textContent = 'Comprobando…';
    return;
  }
  if (ev.tipo === 'COMPROBACION_COMPLETADA') {
    $('#boton-comprobar').disabled = false;
    $('#boton-comprobar').textContent = 'Comprobar ahora';
    return;
  }
  estadoApp.eventos.unshift(ev);
  estadoApp.eventos = estadoApp.eventos.slice(0, 50);
  pintarEventos(true);

  const avisos = {
    SERVIDOR_CAIDO: ['mal', `${ev.texto} está caído`],
    SERVIDOR_RECUPERADO: ['ok', `${ev.texto} se ha recuperado`],
    LATENCIA_ALTA: ['atencion', `${ev.texto} responde lento (${ev.valor} ms)`],
    INTERNET_CAIDO: ['mal', 'El ESP32 no tiene acceso a Internet'],
    INTERNET_RECUPERADO: ['ok', 'Vuelve el acceso a Internet'],
    DNS_FALLIDO: ['mal', `No se resuelve ${ev.texto}`],
  };
  if (avisos[ev.tipo]) aviso(...avisos[ev.tipo]);
}

// Plan B sin WebSocket: consultar la API periódicamente.
function iniciarSondeo() {
  if (estadoApp.temporizadorSondeo) return;
  estadoApp.temporizadorSondeo = setInterval(cargarTodo, 10000);
}

// Al volver el WebSocket ya no hace falta el sondeo.
function pararSondeo() {
  clearInterval(estadoApp.temporizadorSondeo);
  estadoApp.temporizadorSondeo = null;
}

// ---------------------------------------------------------------------------
// Pintado
// ---------------------------------------------------------------------------
function pintarTodo() {
  pintarEstado();
  pintarResumen();
  pintarServidores();
  pintarEventos(false);
  pintarGrafica();
}

// Cambia el texto y el color de una de las píldoras de la barra superior.
function ponerPildora(selector, texto, claseCss) {
  const el = $(selector);
  el.textContent = texto;
  el.className = `pildora ${claseCss || ''}`;
}

// Segundos -> "1h 5m" o "3m 20s".
function formatoUptime(s) {
  const d = Math.floor(s / 86400), h = Math.floor((s % 86400) / 3600), m = Math.floor((s % 3600) / 60);
  return d ? `${d}d ${h}h` : h ? `${h}h ${m}m` : `${m}m ${s % 60}s`;
}

// Barra superior y formulario de configuración con el estado del sistema.
function pintarEstado() {
  const st = estadoApp.sistema;
  if (!st) return;
  $('#version').textContent = `v${st.version}`;
  const w = st.wifi || {};
  ponerPildora('#pildora-wifi', w.conectado ? `WiFi ${w.ssid || ''} (${w.rssi} dBm)` : 'Sin WiFi', w.conectado ? 'ok' : 'mal');
  ponerPildora('#pildora-internet', st.internet ? 'Internet' : 'Sin Internet', st.internet ? 'ok' : 'mal');
  ponerPildora('#pildora-uptime', `Encendido ${formatoUptime(st.uptime)}`, 'tenue');

  const cfg = $('#form-config');
  if (document.activeElement.form !== cfg) {
    cfg.intervalo.value = Math.round(st.monitor.intervalo / 1000);
    cfg.umbralFallos.value = st.monitor.umbralFallos;
  }
  const ev = st.eventos;
  $('#sistema').textContent =
    `IP ${w.ip} · memoria libre ${(st.memoria.libre / 1024).toFixed(0)} KB · ` +
    `eventos publicados ${ev.publicados}, procesados ${ev.procesados}, descartados ${ev.descartados} · ` +
    `rondas ${st.monitor.rondas} · navegadores conectados ${st.clientesWeb}`;
}

// Tarjetas con el número de servidores en línea, fallando y caídos.
function pintarResumen() {
  const s = estadoApp.servidores;
  const contar = (...estados) => s.filter((x) => estados.includes(x.estado)).length;
  const caidos = contar('CAIDO');
  $('#dato-total').textContent = s.length;
  $('#dato-en-linea').textContent = contar('EN_LINEA');
  $('#dato-atencion').textContent = contar('FALLANDO', 'EN_PAUSA');
  $('#dato-caidos').textContent = caidos;
  $('.logo').classList.toggle('mal', caidos > 0);
  document.title = caidos ? `(${caidos} caídos) ServerWatch32` : 'ServerWatch32';
}

const ESTADOS = { EN_LINEA: 'En línea', CAIDO: 'Caído', FALLANDO: 'Fallando', EN_PAUSA: 'En pausa', DESCONOCIDO: 'Sin datos' };

// Escapa el HTML de los textos que vienen del servidor (evita inyecciones).
function esc(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}

// Lista de servidores con su estado, latencia y botón de eliminar.
function pintarServidores() {
  const caja = $('#servidores');
  if (!estadoApp.servidores.length) {
    caja.innerHTML = '<p class="vacio">No hay servidores. Añade uno abajo.</p>';
    return;
  }
  caja.innerHTML = estadoApp.servidores.map((s) => {
    let detalle;
    if (s.estado === 'EN_PAUSA') detalle = 'sin Internet';
    else if (s.latencia != null) detalle = `<span class="${s.latenciaAlta ? 'lento' : ''}">${s.latencia} ms</span>`;
    else detalle = esc(s.error || 'sin respuesta');
    if (s.estado === 'FALLANDO') detalle += ` · fallo ${s.fallos}`;
    const ruta = s.tipo !== 'TCP' ? esc(s.ruta) : '';
    return `
      <div class="servidor ${s.estado}">
        <div>
          <div class="servidor-nombre">${esc(s.nombre)}${s.remoto ? '<span class="etiqueta">REMOTO</span>' : ''}</div>
          <div class="servidor-detalle">${s.tipo} ${esc(s.host)}:${s.puerto}${ruta} · ${detalle}</div>
        </div>
        <span class="insignia ${s.estado}">${ESTADOS[s.estado] || s.estado}</span>
        <button class="boton peligro" data-eliminar="${s.id}" title="Eliminar">✕</button>
      </div>`;
  }).join('');
}

// Momento de un evento: hora real si el ESP32 tiene NTP, si no, tiempo encendido.
function formatoHora(ev) {
  if (ev.hora) return new Date(ev.hora * 1000).toLocaleTimeString('es-ES');
  return `+${formatoUptime(Math.floor(ev.uptime / 1000))}`;
}

// Historial de eventos; el más nuevo se resalta un momento.
function pintarEventos(resaltarPrimero) {
  const lista = $('#eventos');
  if (!estadoApp.eventos.length) {
    lista.innerHTML = '<li class="vacio">Sin eventos todavía</li>';
    return;
  }
  lista.innerHTML = estadoApp.eventos.map((e, i) =>
    `<li class="${esc(e.tipo)}${resaltarPrimero && i === 0 ? ' nuevo' : ''}">` +
    `<time>${formatoHora(e)}</time><span>${esc(e.descripcion)}</span></li>`).join('');
}

// Gráfica de latencias dibujada a mano en un <canvas> (sin librerías).
function pintarGrafica() {
  const canvas = $('#grafica');
  const dpr = window.devicePixelRatio || 1;
  const W = canvas.clientWidth, H = 220;
  canvas.width = W * dpr;
  canvas.height = H * dpr;
  const ctx = canvas.getContext('2d');
  ctx.scale(dpr, dpr);
  ctx.clearRect(0, 0, W, H);

  const series = estadoApp.servidores.filter((s) => s.historial && s.historial.length);
  const margen = { l: 48, r: 12, t: 10, b: 24 };
  const pw = W - margen.l - margen.r, ph = H - margen.t - margen.b;
  const N = 30;

  let max = 50;
  series.forEach((s) => s.historial.forEach((v) => { if (v != null && v > max) max = v; }));
  max = Math.ceil(max / 25) * 25;

  // Rejilla
  ctx.font = '11px system-ui';
  ctx.fillStyle = '#8b98a8';
  ctx.strokeStyle = '#2a3544';
  ctx.lineWidth = 1;
  for (let i = 0; i <= 4; i++) {
    const y = margen.t + ph - (ph * i) / 4;
    ctx.beginPath(); ctx.moveTo(margen.l, y); ctx.lineTo(W - margen.r, y); ctx.stroke();
    ctx.fillText(`${Math.round((max * i) / 4)} ms`, 4, y + 4);
  }
  const intervalo = estadoApp.sistema ? estadoApp.sistema.monitor.intervalo / 1000 : 10;
  ctx.fillText(`hace ${Math.round(((N - 1) * intervalo) / 60)} min`, margen.l, H - 6);
  ctx.fillText('ahora', W - margen.r - 30, H - 6);

  const x = (i, len) => margen.l + (pw * (N - len + i)) / (N - 1);
  const y = (v) => margen.t + ph - (ph * Math.min(v, max)) / max;

  series.forEach((s, idx) => {
    const color = COLORES[idx % COLORES.length];
    const h = s.historial;
    ctx.strokeStyle = color;
    ctx.lineWidth = 2;
    ctx.beginPath();
    let drawing = false;
    h.forEach((v, i) => {
      if (v == null) { drawing = false; return; }
      if (!drawing) { ctx.moveTo(x(i, h.length), y(v)); drawing = true; } else ctx.lineTo(x(i, h.length), y(v));
    });
    ctx.stroke();
    // Fallos: puntos rojos en la base
    ctx.fillStyle = '#f85149';
    h.forEach((v, i) => {
      if (v == null) { ctx.beginPath(); ctx.arc(x(i, h.length), margen.t + ph, 3, 0, Math.PI * 2); ctx.fill(); }
    });
  });

  $('#leyenda').innerHTML = series.map((s, idx) =>
    `<span><i style="background:${COLORES[idx % COLORES.length]}"></i>${esc(s.nombre)}</span>`).join('');
}

// Aviso emergente que desaparece solo a los pocos segundos.
function aviso(clase, texto) {
  const el = document.createElement('div');
  el.className = `aviso ${clase}`;
  el.textContent = texto;
  $('#avisos').appendChild(el);
  setTimeout(() => el.remove(), 6000);
}

// ---------------------------------------------------------------------------
// Acciones del usuario
// ---------------------------------------------------------------------------
$('#boton-comprobar').addEventListener('click', async () => {
  try {
    await api('/api/comprobar', { method: 'POST' });
    if (!estadoApp.ws || estadoApp.ws.readyState !== WebSocket.OPEN) setTimeout(cargarTodo, 3000);
  } catch (e) {
    aviso('mal', e.message);
  }
});

$('#servidores').addEventListener('click', async (ev) => {
  const id = ev.target.dataset.eliminar;
  if (!id) return;
  const s = estadoApp.servidores.find((x) => String(x.id) === id);
  if (!confirm(`¿Eliminar ${s ? s.nombre : 'el servidor'}?`)) return;
  try {
    await api(`/api/servidores/${id}`, { method: 'DELETE' });
    estadoApp.servidores = estadoApp.servidores.filter((x) => String(x.id) !== id);
    pintarServidores(); pintarResumen(); pintarGrafica();
  } catch (e) {
    aviso('mal', e.message);
  }
});

const formAnadir = $('#form-anadir');
formAnadir.tipo.addEventListener('change', () => {
  $('.solo-http').style.display = formAnadir.tipo.value === 'TCP' ? 'none' : '';
  const puertosPorDefecto = { TCP: 22, HTTP: 80, HTTPS: 443 };
  formAnadir.puerto.value = puertosPorDefecto[formAnadir.tipo.value];
});

formAnadir.addEventListener('submit', async (ev) => {
  ev.preventDefault();
  const f = formAnadir;
  const nuevo = {
    nombre: f.nombre.value.trim(),
    host: f.host.value.trim().replace(/^https?:\/\//, '').replace(/\/.*$/, ''),
    puerto: Number(f.puerto.value),
    tipo: f.tipo.value,
    ruta: f.ruta.value || '/',
    umbralLatencia: Number(f.umbralLatencia.value),
    timeout: Number(f.timeout.value),
  };
  const mensaje = $('#mensaje-anadir');
  try {
    const s = await api('/api/servidores', { method: 'POST', body: JSON.stringify(nuevo) });
    mensaje.textContent = `Añadido: ${s.nombre}`;
    mensaje.className = 'form-mensaje ok';
    f.nombre.value = '';
    f.host.value = '';
    if (!estadoApp.ws || estadoApp.ws.readyState !== WebSocket.OPEN) cargarTodo();
  } catch (e) {
    mensaje.textContent = e.message;
    mensaje.className = 'form-mensaje error';
  }
});

$('#form-config').addEventListener('submit', async (ev) => {
  ev.preventDefault();
  const f = ev.target;
  const mensaje = $('#mensaje-config');
  try {
    await api('/api/config', {
      method: 'PUT',
      body: JSON.stringify({ intervalo: Number(f.intervalo.value) * 1000, umbralFallos: Number(f.umbralFallos.value) }),
    });
    mensaje.textContent = 'Guardado';
    mensaje.className = 'form-mensaje ok';
    f.querySelector('button').focus();
    cargarTodo();
  } catch (e) {
    mensaje.textContent = e.message;
    mensaje.className = 'form-mensaje error';
  }
});

window.addEventListener('resize', pintarGrafica);

// Arranque
cargarTodo();
conectarWs();
