// ServerWatch32 - dashboard
// También es programación dirigida por eventos: el navegador reacciona a los
// mensajes del WebSocket (onmessage), a los clics y a los envíos de formulario.

'use strict';

// Para abrir el dashboard desde el PC contra la placa: index.html?esp=192.168.1.50
const params = new URLSearchParams(location.search);
const HOST = params.get('esp') || location.host;
const API = `${location.protocol}//${HOST}`;
const WS_URL = `${location.protocol === 'https:' ? 'wss' : 'ws'}://${HOST}/ws`;

const COLORS = ['#58a6ff', '#3fb950', '#d29922', '#f778ba', '#a371f7', '#39c5cf', '#ff7b72', '#e3b341'];

const state = {
  servers: [],
  events: [],
  status: null,
  ws: null,
  wsRetry: 1000,
  pollTimer: null,
};

const $ = (sel) => document.querySelector(sel);

// ---------------------------------------------------------------------------
// API REST
// ---------------------------------------------------------------------------
async function api(path, options = {}) {
  const res = await fetch(API + path, {
    headers: options.body ? { 'Content-Type': 'application/json' } : {},
    ...options,
  });
  const text = await res.text();
  const data = text ? JSON.parse(text) : null;
  if (!res.ok) throw new Error((data && data.error) || `Error ${res.status}`);
  return data;
}

async function loadAll() {
  try {
    const [servers, events, status] = await Promise.all([
      api('/api/servers'), api('/api/events?limit=30'), api('/api/status'),
    ]);
    state.servers = servers;
    state.events = events;
    state.status = status;
    renderAll();
  } catch (e) {
    console.warn('No se pudo cargar el estado', e);
  }
}

// ---------------------------------------------------------------------------
// WebSocket: actualizaciones en tiempo real
// ---------------------------------------------------------------------------
function connectWs() {
  setPill('#pill-ws', 'Conectando…', 'warn');
  const ws = new WebSocket(WS_URL);
  state.ws = ws;

  ws.onopen = () => {
    state.wsRetry = 1000;
    setPill('#pill-ws', 'Tiempo real', 'ok');
    stopPolling();
  };

  ws.onmessage = (msg) => {
    let m;
    try { m = JSON.parse(msg.data); } catch { return; }
    handleMessage(m);
  };

  ws.onclose = () => {
    setPill('#pill-ws', 'Sin conexión', 'bad');
    startPolling();  // Mientras tanto, consultar la API periódicamente
    setTimeout(connectWs, state.wsRetry);
    state.wsRetry = Math.min(state.wsRetry * 2, 15000);
  };
}

// Dispatcher del lado del navegador: cada tipo de mensaje tiene su handler.
const messageHandlers = {
  hola(m) {
    state.status = m.estado;
    state.servers = m.servidores;
    state.events = m.eventos;
    renderAll();
  },
  servidores(m) {
    state.servers = m.datos;
    renderServers();
    renderSummary();
    renderChart();
  },
  estado(m) {
    state.status = m.datos;
    renderStatus();
  },
  evento(m) {
    onSystemEvent(m.datos);
  },
};

function handleMessage(m) {
  const handler = messageHandlers[m.tipo];
  if (handler) handler(m);
}

function onSystemEvent(ev) {
  if (ev.tipo === 'CHECK_REQUESTED') {
    $('#btn-check').disabled = true;
    $('#btn-check').textContent = 'Comprobando…';
    return;
  }
  if (ev.tipo === 'CHECK_COMPLETED') {
    $('#btn-check').disabled = false;
    $('#btn-check').textContent = 'Comprobar ahora';
    return;
  }
  state.events.unshift(ev);
  state.events = state.events.slice(0, 50);
  renderEvents(true);

  const toasts = {
    SERVER_DOWN: ['bad', `${ev.texto} está caído`],
    SERVER_RECOVERED: ['ok', `${ev.texto} se ha recuperado`],
    HIGH_LATENCY: ['warn', `${ev.texto} responde lento (${ev.valor} ms)`],
    INTERNET_DOWN: ['bad', 'El ESP32 no tiene acceso a Internet'],
    INTERNET_UP: ['ok', 'Vuelve el acceso a Internet'],
    DNS_FAILED: ['bad', `No se resuelve ${ev.texto}`],
  };
  if (toasts[ev.tipo]) toast(...toasts[ev.tipo]);
}

function startPolling() {
  if (state.pollTimer) return;
  state.pollTimer = setInterval(loadAll, 10000);
}

function stopPolling() {
  clearInterval(state.pollTimer);
  state.pollTimer = null;
}

// ---------------------------------------------------------------------------
// Pintado
// ---------------------------------------------------------------------------
function renderAll() {
  renderStatus();
  renderSummary();
  renderServers();
  renderEvents(false);
  renderChart();
}

function setPill(sel, text, cls) {
  const el = $(sel);
  el.textContent = text;
  el.className = `pill ${cls || ''}`;
}

function fmtUptime(s) {
  const d = Math.floor(s / 86400), h = Math.floor((s % 86400) / 3600), m = Math.floor((s % 3600) / 60);
  return d ? `${d}d ${h}h` : h ? `${h}h ${m}m` : `${m}m ${s % 60}s`;
}

function renderStatus() {
  const st = state.status;
  if (!st) return;
  $('#version').textContent = `v${st.version}`;
  const w = st.wifi || {};
  setPill('#pill-wifi', w.conectado ? `WiFi ${w.ssid || ''} (${w.rssi} dBm)` : 'Sin WiFi', w.conectado ? 'ok' : 'bad');
  setPill('#pill-internet', st.internet ? 'Internet' : 'Sin Internet', st.internet ? 'ok' : 'bad');
  setPill('#pill-uptime', `Encendido ${fmtUptime(st.uptime)}`, 'muted');

  const cfg = $('#form-config');
  if (document.activeElement.form !== cfg) {
    cfg.intervalo.value = Math.round(st.monitor.intervalo / 1000);
    cfg.umbralFallos.value = st.monitor.umbralFallos;
  }
  const ev = st.eventos;
  $('#sys').textContent =
    `IP ${w.ip} · memoria libre ${(st.memoria.libre / 1024).toFixed(0)} KB · ` +
    `eventos publicados ${ev.publicados}, procesados ${ev.procesados}, descartados ${ev.descartados} · ` +
    `rondas ${st.monitor.rondas} · navegadores conectados ${st.clientesWeb}`;
}

function renderSummary() {
  const s = state.servers;
  const count = (...states) => s.filter((x) => states.includes(x.estado)).length;
  const down = count('OFFLINE');
  $('#stat-total').textContent = s.length;
  $('#stat-up').textContent = count('ONLINE');
  $('#stat-warn').textContent = count('FAILING', 'PAUSED');
  $('#stat-down').textContent = down;
  $('.logo').classList.toggle('bad', down > 0);
  document.title = down ? `(${down} caídos) ServerWatch32` : 'ServerWatch32';
}

const ESTADOS = { ONLINE: 'Online', OFFLINE: 'Offline', FAILING: 'Fallando', PAUSED: 'En pausa', UNKNOWN: 'Sin datos' };

function esc(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}

function renderServers() {
  const box = $('#servers');
  if (!state.servers.length) {
    box.innerHTML = '<p class="empty">No hay servidores. Añade uno abajo.</p>';
    return;
  }
  box.innerHTML = state.servers.map((s) => {
    let detalle;
    if (s.estado === 'PAUSED') detalle = 'sin Internet';
    else if (s.latencia != null) detalle = `<span class="${s.latenciaAlta ? 'slow' : ''}">${s.latencia} ms</span>`;
    else detalle = esc(s.error || 'sin respuesta');
    if (s.estado === 'FAILING') detalle += ` · fallo ${s.fallos}`;
    const ruta = s.tipo !== 'TCP' ? esc(s.ruta) : '';
    return `
      <div class="server ${s.estado}">
        <div>
          <div class="server-name">${esc(s.nombre)}${s.remoto ? '<span class="tag">REMOTO</span>' : ''}</div>
          <div class="server-meta">${s.tipo} ${esc(s.host)}:${s.puerto}${ruta} · ${detalle}</div>
        </div>
        <span class="badge ${s.estado}">${ESTADOS[s.estado] || s.estado}</span>
        <button class="btn danger" data-delete="${s.id}" title="Eliminar">✕</button>
      </div>`;
  }).join('');
}

function fmtTime(ev) {
  if (ev.hora) return new Date(ev.hora * 1000).toLocaleTimeString('es-ES');
  return `+${fmtUptime(Math.floor(ev.uptime / 1000))}`;
}

function renderEvents(highlightFirst) {
  const list = $('#events');
  if (!state.events.length) {
    list.innerHTML = '<li class="empty">Sin eventos todavía</li>';
    return;
  }
  list.innerHTML = state.events.map((e, i) =>
    `<li class="${esc(e.tipo)}${highlightFirst && i === 0 ? ' new' : ''}">` +
    `<time>${fmtTime(e)}</time><span>${esc(e.descripcion)}</span></li>`).join('');
}

// Gráfica de latencias dibujada a mano en un <canvas> (sin librerías).
function renderChart() {
  const canvas = $('#chart');
  const dpr = window.devicePixelRatio || 1;
  const W = canvas.clientWidth, H = 220;
  canvas.width = W * dpr;
  canvas.height = H * dpr;
  const ctx = canvas.getContext('2d');
  ctx.scale(dpr, dpr);
  ctx.clearRect(0, 0, W, H);

  const series = state.servers.filter((s) => s.historial && s.historial.length);
  const pad = { l: 48, r: 12, t: 10, b: 24 };
  const pw = W - pad.l - pad.r, ph = H - pad.t - pad.b;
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
    const y = pad.t + ph - (ph * i) / 4;
    ctx.beginPath(); ctx.moveTo(pad.l, y); ctx.lineTo(W - pad.r, y); ctx.stroke();
    ctx.fillText(`${Math.round((max * i) / 4)} ms`, 4, y + 4);
  }
  const interval = state.status ? state.status.monitor.intervalo / 1000 : 10;
  ctx.fillText(`hace ${Math.round(((N - 1) * interval) / 60)} min`, pad.l, H - 6);
  ctx.fillText('ahora', W - pad.r - 30, H - 6);

  const x = (i, len) => pad.l + (pw * (N - len + i)) / (N - 1);
  const y = (v) => pad.t + ph - (ph * Math.min(v, max)) / max;

  series.forEach((s, idx) => {
    const color = COLORS[idx % COLORS.length];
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
      if (v == null) { ctx.beginPath(); ctx.arc(x(i, h.length), pad.t + ph, 3, 0, Math.PI * 2); ctx.fill(); }
    });
  });

  $('#legend').innerHTML = series.map((s, idx) =>
    `<span><i style="background:${COLORS[idx % COLORS.length]}"></i>${esc(s.nombre)}</span>`).join('');
}

function toast(kind, text) {
  const el = document.createElement('div');
  el.className = `toast ${kind}`;
  el.textContent = text;
  $('#toasts').appendChild(el);
  setTimeout(() => el.remove(), 6000);
}

// ---------------------------------------------------------------------------
// Acciones del usuario
// ---------------------------------------------------------------------------
$('#btn-check').addEventListener('click', async () => {
  try {
    await api('/api/check', { method: 'POST' });
    if (!state.ws || state.ws.readyState !== WebSocket.OPEN) setTimeout(loadAll, 3000);
  } catch (e) {
    toast('bad', e.message);
  }
});

$('#servers').addEventListener('click', async (ev) => {
  const id = ev.target.dataset.delete;
  if (!id) return;
  const s = state.servers.find((x) => String(x.id) === id);
  if (!confirm(`¿Eliminar ${s ? s.nombre : 'el servidor'}?`)) return;
  try {
    await api(`/api/servers/${id}`, { method: 'DELETE' });
    state.servers = state.servers.filter((x) => String(x.id) !== id);
    renderServers(); renderSummary(); renderChart();
  } catch (e) {
    toast('bad', e.message);
  }
});

const formAdd = $('#form-add');
formAdd.tipo.addEventListener('change', () => {
  $('.only-http').style.display = formAdd.tipo.value === 'TCP' ? 'none' : '';
  const defaults = { TCP: 22, HTTP: 80, HTTPS: 443 };
  formAdd.puerto.value = defaults[formAdd.tipo.value];
});

formAdd.addEventListener('submit', async (ev) => {
  ev.preventDefault();
  const f = formAdd;
  const body = {
    nombre: f.nombre.value.trim(),
    host: f.host.value.trim().replace(/^https?:\/\//, '').replace(/\/.*$/, ''),
    puerto: Number(f.puerto.value),
    tipo: f.tipo.value,
    ruta: f.ruta.value || '/',
    umbralLatencia: Number(f.umbralLatencia.value),
    timeout: Number(f.timeout.value),
  };
  const msg = $('#add-msg');
  try {
    const s = await api('/api/servers', { method: 'POST', body: JSON.stringify(body) });
    msg.textContent = `Añadido: ${s.nombre}`;
    msg.className = 'form-msg ok';
    f.nombre.value = '';
    f.host.value = '';
    if (!state.ws || state.ws.readyState !== WebSocket.OPEN) loadAll();
  } catch (e) {
    msg.textContent = e.message;
    msg.className = 'form-msg error';
  }
});

$('#form-config').addEventListener('submit', async (ev) => {
  ev.preventDefault();
  const f = ev.target;
  const msg = $('#config-msg');
  try {
    await api('/api/config', {
      method: 'PUT',
      body: JSON.stringify({ intervalo: Number(f.intervalo.value) * 1000, umbralFallos: Number(f.umbralFallos.value) }),
    });
    msg.textContent = 'Guardado';
    msg.className = 'form-msg ok';
    f.querySelector('button').focus();
    loadAll();
  } catch (e) {
    msg.textContent = e.message;
    msg.className = 'form-msg error';
  }
});

window.addEventListener('resize', renderChart);

// Arranque
loadAll();
connectWs();
