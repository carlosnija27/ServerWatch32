# Fase 10. Plan de pruebas

Hay tres niveles de prueba:

| Nivel         | Herramienta                         | Necesita        |
| ------------- | ----------------------------------- | --------------- |
| Unitarias     | `test/test_logica` (Unity)          | La placa por USB |
| API           | `tools/probar_api.py`               | Placa o simulador |
| Integración   | Tabla de abajo, a mano              | Placa + VM      |

## 1. Pruebas unitarias (en la placa)

```powershell
pio test -e test
```

18 pruebas sin red: máquina de estados (3 fallos, falsa alarma, recuperación),
hosts locales/remotos, cola FIFO, cola llena, Observer con varios suscriptores,
orden de procesado, historial solo con incidencias, validación de JSON
(puerto incorrecto, tipo desconocido) y conversión de eventos a JSON y vuelta.

## 2. Pruebas de la API

```powershell
python tools/probar_api.py http://192.168.1.50     # IP de tu ESP32
python tools/probar_api.py http://localhost:8032   # o el simulador
```

15 pruebas: consultas, alta y monitorización de un servidor, errores 400
(puerto fuera de rango, no numérico, tipo, host con `http://`, campos que
faltan), comprobación forzada, historial, configuración, borrado y 404.

Resultado con el simulador (v1.0.0): **15/15**.

## 3. Pruebas de integración

Abre el monitor serie (`pio device monitor`) y el dashboard a la vez. Los
comandos de la VM usan `scripts/vm/caos.sh`. Con la configuración por defecto
(10 s, 3 fallos) una caída se confirma en unos 30 s.

| # | Prueba | Cómo | Resultado esperado | OK |
|---|--------|------|--------------------|----|
| 1 | Apagar Apache | `sudo bash caos.sh caer apache` | `FAILING` → a los 3 fallos `SERVER_DOWN - Apache`, `[ALERT]`, LED rojo, aviso en la web | ☐ |
| 2 | Encender Apache | `sudo bash caos.sh levantar apache` | `SERVER_RECOVERED - Apache (xx ms)`, LED verde | ☐ |
| 3 | Fallo puntual | `sudo bash caos.sh parpadeo mysql 12` | `FAILING` y luego "falsa alarma evitada", **sin** `SERVER_DOWN` | ☐ |
| 4 | Desactivar WiFi | Apagar el router o cambiar la contraseña | `WIFI_DISCONNECTED`, LED azul, ningún `SERVER_DOWN` | ☐ |
| 5 | Recuperar WiFi | Volver a encender | Reintentos 2 s, 4 s, 8 s… → `WIFI_RECONNECTED` y comprobación inmediata | ☐ |
| 6 | Sin Internet | Quitar el cable WAN del router (WiFi sigue) | `INTERNET_DOWN`, remotos `PAUSED`, locales siguen | ☐ |
| 7 | Añadir un servidor | Formulario del dashboard | `SERVER_ADDED`, se comprueba al momento, aparece en todos los navegadores | ☐ |
| 8 | Eliminar un servidor | Botón ✕ | `SERVER_REMOVED`, deja de comprobarse | ☐ |
| 9 | Reiniciar ESP32 | Botón RST | `SYSTEM_BOOT`, mismos servidores, configuración e historial | ☐ |
| 10 | Varios navegadores | PC + móvil a la vez | Ambos se actualizan solos; `clientesWeb` = 2 | ☐ |
| 11 | Puerto incorrecto | Puerto 70000 en el formulario | Mensaje "El puerto debe estar entre 1 y 65535" | ☐ |
| 12 | Puerto cerrado | Añadir `VM:9999` TCP | `OFFLINE (sin respuesta)` tras 3 fallos | ☐ |
| 13 | Latencia elevada | `sudo bash caos.sh latencia 400` | `HIGH_LATENCY`, LED amarillo; `sin-latencia` → `LATENCY_NORMAL` | ☐ |
| 14 | Dominio inexistente | Añadir `noexiste.invalid` | `OFFLINE` + `DNS_FAILED` | ☐ |
| 15 | Servidor remoto | `example.com` HTTPS | `ONLINE` con latencia > locales, etiqueta REMOTO | ☐ |
| 16 | Servidor en otra red | Túnel `ngrok`/`cloudflared` a la VM | Se monitoriza por su URL pública | ☐ |
| 17 | Cambiar configuración | Intervalo 20 s en el dashboard | `CONFIG_CHANGED`; persiste tras reiniciar | ☐ |
| 18 | Telegram: prueba | `POST /api/telegram/test` | `202` y llega el mensaje ✅ al móvil | ☐ |
| 19 | Telegram: caída | `sudo bash caos.sh caer apache` y luego `levantar` | Llegan 🔴 *Apache está caído* y 🟢 *vuelve a funcionar* con la duración | ☐ |
| 20 | Telegram: reinicio | Botón RST de la placa | Llega 🔄 *se ha reiniciado*, motivo "pin de reset" | ☐ |

## Comprobaciones de robustez

- `GET /api/status` → `eventos.descartados` debe seguir en 0 (la cola no se llena).
- `memoria.minimo` no debe bajar de forma continua durante horas (fugas).
- Dejarlo funcionando una noche y revisar que el historial rota (`events.old.jsonl`).
