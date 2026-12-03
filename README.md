# ServerWatch32

Monitor de servidores basado en **programación dirigida por eventos** que
funciona entero en un **ESP32-S3**: comprueba servicios de la red local y de
Internet, detecta caídas y recuperaciones, mide latencias, avisa en tiempo real
y guarda el historial. Incluye su propio panel web.

- Framework de eventos propio: `ColaEventos` → `Despachador` → handlers (Observer, inversión de control)
- Comprobaciones TCP, HTTP y HTTPS, con IP o dominio (servidores remotos)
- Máquina de estados por servidor: caída confirmada tras 3 fallos (sin falsas alarmas)
- Distingue sin WiFi / sin Internet / servidor caído
- FreeRTOS: `TareaEventos`, `TareaMonitor`, `TareaWeb`
- Dashboard en tiempo real (WebSockets) y API REST
- Persistencia en LittleFS y LED RGB de la placa como semáforo
- Avisos por Telegram cuando se cae un servidor o se reinicia la placa

## Puesta en marcha

1. Instala **VS Code** y la extensión **PlatformIO**. Abre esta carpeta.
2. Copia `include/secrets.example.h` como `include/secrets.h` y escribe tu WiFi
   (2,4 GHz) y la IP de la máquina virtual.
3. Edita la IP de la VM en `data/servidores.json`.
4. Conecta la placa por USB y en PlatformIO:
   - **Upload Filesystem Image** (sube el dashboard de `data/`)
   - **Upload and Monitor** (sube el firmware y abre el monitor serie)
5. El monitor serie muestra `Panel web: http://192.168.x.x/`. Ábrelo.
6. Opcional: avisos por Telegram, ver [docs/telegram.md](docs/telegram.md).

Servidores de prueba: [docs/fase3-servidores.md](docs/fase3-servidores.md).

### Sin placa

```powershell
python tools/simulador.py
```

Abre `http://localhost:8032/` para ver el dashboard con datos simulados.

## Pruebas

```powershell
pio test -e test                                  # unitarias, en la placa
python tools/probar_api.py http://IP-DEL-ESP32    # API (o contra el simulador)
```

Plan completo: [docs/pruebas.md](docs/pruebas.md).

## Estructura

```
include/  src/        Firmware (C++)
data/                 Dashboard y configuración inicial (LittleFS)
test/                 Pruebas unitarias (Unity)
tools/                Simulador y pruebas de la API (Python)
scripts/vm/           Instalación de servicios y provocación de fallos en la VM
docs/                 Documentación por fase, arquitectura, pruebas y memoria
```

## Versiones

Cada fase es una rama y una etiqueta; cada una contiene todo lo anterior.

| Versión | Rama | Fase |
| ------- | ---- | ---- |
| v0.1.0 | `main` | 1. Entorno |
| v0.2.0 | `fase-2-wifi` | 2. WiFi y eventos de conexión |
| v0.3.0 | `fase-3-servidores` | 3. Servidores de prueba |
| v0.4.0 | `fase-4-monitor` | 4. Monitor TCP / HTTP / HTTPS |
| v0.5.0 | `fase-5-eventos` | 5. Framework de eventos |
| v0.6.0 | `fase-6-concurrencia` | 6. FreeRTOS, temporizadores y estados |
| v0.7.0 | `fase-7-api` | 7. Servidor web y API REST |
| v0.8.0 | `fase-8-dashboard` | 8. Dashboard y WebSockets |
| v0.9.0 | `fase-9-persistencia` | 9. Persistencia con LittleFS |
| v1.0.0 | `fase-10-pruebas` | 10. Pruebas y documentación |
| v1.1.0 | `fase-11-telegram` | Extra: avisos por Telegram |
| v1.2.0 | `fase-12-espanol` | Código en español y comentado |

## Documentación

- [Arquitectura y UML](docs/arquitectura.md)
- [Framework de eventos](docs/fase5-eventos.md) · [Concurrencia y estados](docs/fase6-concurrencia.md)
- [API REST](docs/fase7-api.md) · [Dashboard](docs/fase8-dashboard.md) · [Persistencia](docs/fase9-persistencia.md)
- [Servidores remotos](docs/servidores-remotos.md) · [Avisos por Telegram](docs/telegram.md)
- [Plan de pruebas](docs/pruebas.md) · [Memoria (borrador)](docs/memoria.md)
