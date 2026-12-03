# Memoria del proyecto: ServerWatch32

> Borrador para la asignatura de Programación Dirigida por Eventos. Completa
> los apartados marcados con ✎ con tus datos, capturas y resultados reales.

## 1. Introducción

ServerWatch32 es un sistema de monitorización de servidores que funciona
íntegramente en un microcontrolador ESP32-S3. Comprueba periódicamente la
disponibilidad y el tiempo de respuesta de servicios de red, tanto de la red
local como de Internet, detecta caídas y recuperaciones, avisa en tiempo real
y guarda un historial de incidencias. Se consulta y configura desde un panel web
que aloja la propia placa.

El objetivo académico es diseñar e implementar **un framework propio de
programación dirigida por eventos** y aplicarlo a un problema real, sin
depender de frameworks externos para la lógica de eventos.

## 2. Objetivos

- Monitorizar servidores por TCP, HTTP y HTTPS, locales y remotos.
- Detectar caídas, recuperaciones y latencias elevadas.
- Distinguir un fallo propio (sin WiFi, sin Internet) de una caída real.
- Desarrollar un sistema de eventos con colas, dispatcher y handlers.
- Atender varias tareas a la vez sin bloqueos (FreeRTOS).
- Ofrecer una interfaz web en tiempo real y una API REST.
- Conservar la configuración y el historial tras un reinicio.

## 3. Tecnologías

ESP32-S3 · C++ · Arduino Framework · FreeRTOS · PlatformIO · ESPAsyncWebServer ·
ArduinoJson · LittleFS · HTML/CSS/JavaScript · WebSockets · VirtualBox · Ubuntu
Server (Apache, OpenSSH, MySQL) · Python (simulador y pruebas) · Git y GitHub.

## 4. Arquitectura

Ver [arquitectura.md](arquitectura.md) (diagrama de componentes, clases UML y
secuencia de una caída).

El sistema sigue el esquema **listeners → cola → dispatcher → handlers**:

- **Listeners** (`GestorWiFi`, `MonitorServidores`, `Planificador`, `GestorWeb`)
  detectan acontecimientos y publican eventos.
- La **cola** (`ColaEventos`, sobre una cola de FreeRTOS) los guarda en orden FIFO.
- El **event loop** (`TareaEventos`) los saca uno a uno y el **dispatcher** los
  entrega a los **handlers** suscritos.

## 5. Conceptos de PDE aplicados

| Concepto | Dónde se aplica |
| -------- | --------------- |
| Eventos | `Evento` / `TipoEvento`: 20 tipos (caídas, WiFi, temporizador, web...) |
| Listeners | `GestorWiFi` (callbacks de `WiFi.alEvento`), `MonitorServidores`, `Planificador` |
| Handlers | `generarAlerta`, `guardarIncidencia`, `actualizarWeb`, `alSolicitarComprobacion`... |
| Callbacks | `std::function<void(const Evento&)>` registradas con `suscribir` |
| Inversión de control | Los módulos no se llaman entre sí; el `GestorEventos` decide cuándo ejecutar cada handler |
| Event loop | `TareaEventos`: `procesarSiguiente(portMAX_DELAY)` |
| Colas FIFO | `ColaEventos` (cola de FreeRTOS, segura entre tareas) |
| Patrón Observer | Varios suscriptores para `SERVIDOR_CAIDO` (alerta, log, web, almacenamiento) |
| Temporizadores | Software timer de FreeRTOS → `TEMPORIZADOR_VENCIDO` |
| Concurrencia | `TareaEventos`, `TareaMonitor`, `TareaWeb`, `loopTask`; mutex y notificaciones |
| Máquinas de estados | `MaquinaEstados`: DESCONOCIDO → UP → FALLANDO → DOWN |
| Comunicación asíncrona | WebSockets y servidor web asíncrono; en el navegador, `onmessage` |

### Ejemplo: inversión de control

```cpp
eventos.suscribir(TipoEvento::SERVIDOR_CAIDO, generarAlerta);
eventos.suscribir(TipoEvento::SERVIDOR_CAIDO, guardarIncidencia);
eventos.suscribir(TipoEvento::SERVIDOR_CAIDO, actualizarWeb);
// ...
eventos.publicar(TipoEvento::SERVIDOR_CAIDO, id, 0, "SSH");  // el monitor no sabe quién escucha
```

## 6. Desarrollo por fases

Cada fase es una rama y una versión etiquetada en Git:

| Versión | Rama | Contenido |
| ------- | ---- | --------- |
| v0.1.0 | `main` | Entorno PlatformIO |
| v0.2.0 | `fase-2-wifi` | WiFi con eventos y reconexión |
| v0.3.0 | `fase-3-servidores` | Scripts de la VM |
| v0.4.0 | `fase-4-monitor` | Comprobaciones TCP/HTTP/HTTPS |
| v0.5.0 | `fase-5-eventos` | Framework de eventos |
| v0.6.0 | `fase-6-concurrencia` | FreeRTOS y máquina de estados |
| v0.7.0 | `fase-7-api` | API REST |
| v0.8.0 | `fase-8-dashboard` | Dashboard y WebSockets |
| v0.9.0 | `fase-9-persistencia` | LittleFS |
| v1.0.0 | `fase-10-pruebas` | Pruebas y documentación |

## 7. Decisiones de diseño

- **`ServidorMonitorizado` en vez de `Server`**: Arduino ya define una clase `Server`.
- **`Evento` sin `String`**: las colas de FreeRTOS copian bytes; un `String`
  (con memoria dinámica) no se puede copiar así de forma segura.
- **Comprobaciones fuera del event loop**: una comprobación HTTPS puede tardar
  segundos; si se hiciera en el event loop, el sistema dejaría de reaccionar.
- **Mutex sin red**: `TareaMonitor` copia la configuración y suelta el mutex
  mientras comprueba, para no bloquear la web.
- **3 fallos para declarar caída**: evita falsas alarmas por un paquete perdido.
- **Host de referencia (1.1.1.1:53)**: distingue "no hay Internet" de "el
  servidor remoto ha caído".
- **Escritura por lotes en Flash**: reduce el desgaste de la memoria.
- **Servidores remotos**: se aceptan dominios (con DNS) y HTTPS; para redes
  privadas ajenas, túnel o redirección de puertos (ver
  [servidores-remotos.md](servidores-remotos.md)).

## 8. Pruebas

Ver [pruebas.md](pruebas.md).

- Unitarias (Unity, en la placa): ✎ resultado `pio test -e test`.
- API (`tools/probar_api.py`): 15/15 con el simulador; ✎ resultado con la placa.
- Integración: ✎ marcar la tabla y añadir capturas del dashboard y del monitor serie.

## 9. Resultados

✎ Capturas: dashboard con todo en verde, una caída de Apache, la recuperación,
la gráfica de latencias, el LED de la placa, el monitor serie.

✎ Datos: memoria libre, eventos procesados/descartados tras X horas, latencias
típicas local vs. remota.

## 10. Conclusiones y mejoras futuras

✎ Qué has aprendido. Posibles mejoras:

- Notificaciones externas (Telegram, correo) como un handler más.
- Comprobaciones específicas por protocolo (handshake de MySQL, banner de SSH).
- VPN WireGuard en el ESP32 para monitorizar redes privadas remotas.
- Configurar el WiFi desde un portal cautivo en vez de `secrets.h`.
- Autenticación en el dashboard.
