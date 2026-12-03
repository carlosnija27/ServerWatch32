# Fase 7. Servidor web y API REST

El ESP32 sirve una API en JSON en `http://<IP-del-ESP32>/` (la IP sale por el
monitor serie al conectar). El servidor es **asíncrono** (ESPAsyncWebServer):
cada petición es un callback que se ejecuta en la tarea de AsyncTCP, nuestra
*WebTask*, y además se publica como evento `HTTP_REQUEST`.

| Método | Ruta                | Respuesta                                  |
| ------ | ------------------- | ------------------------------------------ |
| GET    | `/`                 | Página principal                           |
| GET    | `/api/servers`      | `200` lista de servidores                  |
| POST   | `/api/servers`      | `201` servidor creado · `400` datos no válidos |
| DELETE | `/api/servers/{id}` | `204` eliminado · `404` no existe          |
| GET    | `/api/events`       | `200` últimas incidencias (`?limit=N`)     |
| POST   | `/api/check`        | `202` comprobación solicitada · `503` sin WiFi |
| GET    | `/api/status`       | `200` estado del ESP32                     |
| GET    | `/api/config`       | `200` configuración                        |
| PUT    | `/api/config`       | `200` configuración cambiada · `400`       |
| POST   | `/api/telegram/test` | `202` mensaje de prueba en cola · `503` desactivado ([telegram.md](telegram.md)) |

## Formato de un servidor

```json
{
  "id": 1,
  "nombre": "Apache",
  "host": "192.168.1.10",
  "ip": "192.168.1.10",
  "puerto": 80,
  "tipo": "HTTP",
  "ruta": "/health",
  "timeout": 3000,
  "umbralLatencia": 300,
  "remoto": false,
  "estado": "ONLINE",
  "fallos": 0,
  "latencia": 24,
  "codigoHttp": 200,
  "latenciaAlta": false,
  "ultimaComprobacion": 1764763812,
  "historial": [22, 25, 24, null, 23]
}
```

`estado`: `UNKNOWN`, `ONLINE`, `FAILING` (fallando, sin confirmar), `OFFLINE`
o `PAUSED` (no se pudo comprobar por falta de Internet). En `historial`,
`null` es una comprobación fallida.

## Probar desde PowerShell

```powershell
$esp = "http://192.168.1.50"   # IP de tu ESP32

Invoke-RestMethod "$esp/api/servers"
Invoke-RestMethod "$esp/api/status"

# Añadir un servidor remoto
$body = '{"nombre":"Google","host":"www.google.com","puerto":443,"tipo":"HTTPS","umbralLatencia":1500}'
Invoke-RestMethod "$esp/api/servers" -Method Post -Body $body -ContentType "application/json"

# Puerto incorrecto -> 400 con el motivo
Invoke-RestMethod "$esp/api/servers" -Method Post -ContentType "application/json" `
  -Body '{"nombre":"Malo","host":"1.2.3.4","puerto":70000}'

Invoke-RestMethod "$esp/api/servers/6" -Method Delete
Invoke-RestMethod "$esp/api/check" -Method Post
Invoke-RestMethod "$esp/api/config" -Method Put -ContentType "application/json" `
  -Body '{"intervalo":15000,"umbralFallos":2}'
```

## Validaciones

- `nombre`: 1-40 caracteres. `host`: IP o dominio sin `http://`.
- `puerto`: 1-65535. `tipo`: `TCP`, `HTTP` o `HTTPS`. `ruta` empieza por `/`.
- `timeout`: 500-10000 ms. Máximo 20 servidores.
- `intervalo`: 5 s - 1 h. `umbralFallos`: 1-10.

Se envían cabeceras CORS para poder abrir el dashboard desde el PC durante el
desarrollo.
