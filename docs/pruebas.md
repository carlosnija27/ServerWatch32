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
| 1 | Apagar Apache | `sudo bash caos.sh caer apache` | `FALLANDO` → a los 3 fallos `SERVIDOR_CAIDO - Apache`, `[ALERTA]`, LED rojo, aviso en la web | ☐ |
| 2 | Encender Apache | `sudo bash caos.sh levantar apache` | `SERVIDOR_RECUPERADO - Apache (xx ms)`, LED verde | ☐ |
| 3 | Fallo puntual | `sudo bash caos.sh parpadeo mysql 12` | `FALLANDO` y luego "falsa alarma evitada", **sin** `SERVIDOR_CAIDO` | ☐ |
| 4 | Desactivar WiFi | Apagar el router o cambiar la contraseña | `WIFI_DESCONECTADO`, LED azul, ningún `SERVIDOR_CAIDO` | ☐ |
| 5 | Recuperar WiFi | Volver a encender | Reintentos 2 s, 4 s, 8 s… → `WIFI_RECONECTADO` y comprobación inmediata | ☐ |
| 6 | Sin Internet | Quitar el cable WAN del router (WiFi sigue) | `INTERNET_CAIDO`, remotos `EN_PAUSA`, locales siguen | ☐ |
| 7 | Añadir un servidor | Formulario del dashboard | `SERVIDOR_ANADIDO`, se comprueba al momento, aparece en todos los navegadores | ☐ |
| 8 | Eliminar un servidor | Botón ✕ | `SERVIDOR_ELIMINADO`, deja de comprobarse | ☐ |
| 9 | Reiniciar ESP32 | Botón RST | `SISTEMA_ARRANCADO`, mismos servidores, configuración e historial | ☐ |
| 10 | Varios navegadores | PC + móvil a la vez | Ambos se actualizan solos; `clientesWeb` = 2 | ☐ |
| 11 | Puerto incorrecto | Puerto 70000 en el formulario | Mensaje "El puerto debe estar entre 1 y 65535" | ☐ |
| 12 | Puerto cerrado | Añadir `VM:9999` TCP | `CAIDO (sin respuesta)` tras 3 fallos | ☐ |
| 13 | Latencia elevada | `sudo bash caos.sh latencia 400` | `LATENCIA_ALTA`, LED amarillo; `sin-latencia` → `LATENCIA_NORMAL` | ☐ |
| 14 | Dominio inexistente | Añadir `noexiste.invalid` | `CAIDO` + `DNS_FALLIDO` | ☐ |
| 15 | Servidor remoto | `example.com` HTTPS | `EN_LINEA` con latencia > locales, etiqueta REMOTO | ☐ |
| 16 | Servidor en otra red | Túnel `ngrok`/`cloudflared` a la VM | Se monitoriza por su URL pública | ☐ |
| 17 | Cambiar configuración | Intervalo 20 s en el dashboard | `CONFIG_CAMBIADA`; persiste tras reiniciar | ☐ |
| 18 | Telegram: prueba | `POST /api/telegram/prueba` | `202` y llega el mensaje ✅ al móvil | ☐ |
| 19 | Telegram: caída | `sudo bash caos.sh caer apache` y luego `levantar` | Llegan 🔴 *Apache está caído* y 🟢 *vuelve a funcionar* con la duración | ☐ |
| 20 | Telegram: reinicio | Botón RST de la placa | Llega 🔄 *se ha reiniciado*, motivo "pin de reset" | ☐ |

## Comprobaciones de robustez

- `GET /api/estado` → `eventos.descartados` debe seguir en 0 (la cola no se llena).
- `memoria.minimo` no debe bajar de forma continua durante horas (fugas).
- Dejarlo funcionando una noche y revisar que el historial rota (`eventos.antiguo.jsonl`).
