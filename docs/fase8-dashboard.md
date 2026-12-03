# Fase 8. Dashboard web y WebSockets

El dashboard está en `data/` (`index.html`, `style.css`, `script.js`), sin
frameworks ni librerías externas: funciona aunque el navegador no tenga
Internet.

## Subirlo a la placa

Los archivos de `data/` van a la memoria Flash (LittleFS), aparte del programa:

1. VS Code → PlatformIO → *Platform* → **Upload Filesystem Image**
   (o `pio run -t uploadfs`).
2. Sube el firmware como siempre.
3. Abre `http://<IP-del-ESP32>/`.

Si no subes `data/`, la placa muestra una página de aviso con las rutas de la API.

## Tiempo real con WebSockets

```mermaid
sequenceDiagram
    participant B as Navegador
    participant W as GestorWeb (/ws)
    participant E as TareaEventos
    B->>W: conecta a ws://ESP32/ws
    W-->>B: {"tipo":"hola", estado, servidores, eventos}
    E->>W: actualizarWeb(SERVIDOR_CAIDO)
    W-->>B: {"tipo":"evento", ...}  (a todos los navegadores)
    E->>W: actualizarWeb(COMPROBACION_COMPLETADA)
    W-->>B: {"tipo":"servidores", ...} y {"tipo":"estado", ...}
```

`actualizarWeb` es un handler más del `GestorEventos`: la web se entera de las
caídas igual que `GestorAlertas` o `GestorRegistro`, sin que el monitor sepa que
existe. El navegador también es dirigido por eventos: `ws.onmessage` reparte
cada mensaje a su handler según su `tipo`.

Si el WebSocket se corta, el dashboard reintenta con espera creciente y mientras
tanto consulta la API cada 10 s.

| Mensaje       | Cuándo                                  |
| ------------- | --------------------------------------- |
| `hola`        | Al conectar: foto completa del sistema  |
| `evento`      | Cada evento relevante                   |
| `servidores`  | Tras cada ronda, alta o baja            |
| `estado`      | Tras cada ronda y cada 15 s (TareaWeb)   |

## Probar sin la placa: simulador

`tools/simulador.py` imita la API y el WebSocket con datos simulados (solo
necesita Python):

```powershell
python tools/simulador.py --intervalo 5
```

Abre `http://localhost:8032/`. Para provocar situaciones:

```powershell
Invoke-RestMethod -Method Post http://localhost:8032/sim/caer/1      # Apache cae
Invoke-RestMethod -Method Post http://localhost:8032/sim/levantar/1  # se recupera
Invoke-RestMethod -Method Post http://localhost:8032/sim/lento/3     # latencia alta
Invoke-RestMethod -Method Post http://localhost:8032/sim/internet    # corta/vuelve Internet
Invoke-RestMethod -Method Post http://localhost:8032/sim/wifi        # corte de WiFi de 15 s
```

## Dashboard del PC contra la placa

Para editar el dashboard sin tener que subirlo a la placa cada vez, ábrelo desde
el PC indicando la IP del ESP32 (la API envía cabeceras CORS):

```
http://localhost:8032/?esp=192.168.1.50
```
