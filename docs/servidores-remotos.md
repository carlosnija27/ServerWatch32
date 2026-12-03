# Monitorizar servidores fuera de la red local

Requisito añadido a la hoja de ruta: ServerWatch32 debe poder vigilar servidores
que **no** están en la misma red que el ESP32-S3.

## Cambios en el modelo de datos

La clase `Server` usará `host` (IP **o** nombre de dominio) en lugar de solo `ip`,
y un tipo de comprobación:

| Campo    | Ejemplo                    | Notas                                   |
| -------- | -------------------------- | --------------------------------------- |
| `host`   | `192.168.1.10`, `example.com` | Si es dominio, se resuelve por DNS   |
| `puerto` | `80`, `443`, `22`          |                                         |
| `tipo`   | `TCP`, `HTTP`, `HTTPS`     | HTTPS con `WiFiClientSecure`            |
| `ruta`   | `/health`                  | Solo para HTTP/HTTPS                    |

Nuevos eventos a añadir en `TipoEvento`:

- `DNS_FALLIDO`: no se puede resolver el dominio (no implica que el servidor esté caído).
- `INTERNET_CAIDO`: el WiFi está bien pero no hay salida a Internet (se detecta
  comprobando un objetivo de referencia, p. ej. `1.1.1.1:53`).

Así distinguimos tres causas distintas: sin WiFi, sin Internet y servidor caído.
Si no hay Internet, los servidores remotos pasan a `DESCONOCIDO`, no a `CAIDO`.

## Casos según dónde esté el servidor

1. **Servidor público** (web, VPS, servicio en la nube): funciona directamente con
   su dominio o IP pública. No hace falta nada más.
2. **Servidor en otra red privada** (casa de otra persona, oficina…): no se puede
   llegar a él desde fuera. Opciones, de más fácil a más compleja:
   - **Redirección de puertos** en el router de esa red (solo puertos que se quieran exponer).
   - **Túnel** (Cloudflare Tunnel, ngrok) que publica el servicio con un dominio.
   - **VPN WireGuard** en el ESP32 (biblioteca `WireGuard-ESP32`): el ESP32 entra
     en la red remota como si estuviera allí. Es la opción más limpia pero la más
     laboriosa; la dejamos como ampliación opcional.

## Cómo probarlo sin comprar nada

- Remotos públicos: `example.com:443` (HTTPS), `1.1.1.1:53` (TCP).
- Simular otra red: usar el túnel gratuito de Cloudflare o ngrok para publicar el
  Apache de la VM y monitorizarlo por su URL pública.

## Impacto en las fases

- **Fase 4:** soportar `host` con DNS y el tipo `HTTPS`.
- **Fase 5:** añadir `DNS_FALLIDO` e `INTERNET_CAIDO`.
- **Fase 6:** timeouts mayores para remotos (la latencia por Internet es más alta) y
  umbral de `LATENCIA_ALTA` configurable por servidor.
- **Fase 10:** nuevas pruebas: dominio inexistente, cortar Internet sin cortar WiFi,
  servidor remoto caído.
