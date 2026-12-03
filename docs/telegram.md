# Avisos por Telegram (v1.1.0)

La placa manda un mensaje a Telegram cuando pasa algo importante, para
enterarse sin tener el panel abierto.

| Evento             | Mensaje                                                        |
| ------------------ | -------------------------------------------------------------- |
| `SERVIDOR_CAIDO`      | 🔴 *Apache está caído*: host:puerto, tipo, local/remoto, motivo y hora |
| `SERVIDOR_RECUPERADO` | 🟢 *Apache vuelve a funcionar*: cuánto tiempo estuvo caído y latencia |
| `SISTEMA_ARRANCADO`      | 🔄 *ServerWatch32 se ha reiniciado*: motivo (corte de luz, watchdog, error…), IP y servidores en línea |
| `WIFI_RECONECTADO` | 📶 *WiFi recuperado*: cuánto duró el corte                      |
| `INTERNET_RECUPERADO`      | 🌐 *Internet recuperado*: cuánto duró el corte                  |
| `LATENCIA_ALTA`     | 🐢 *va lento* (solo con `TELEGRAM_AVISAR_LATENCIA 1`)           |

Ejemplo:

```
🔴 Apache está caído
192.168.1.10:80 (HTTP, local)
Motivo: sin respuesta
Hora: 03/12 11:57:46
```

Sin WiFi no se puede avisar de que no hay WiFi: el corte se apunta y se avisa
al volver, con su duración. Lo mismo con Internet. El aviso de reinicio se
manda después de la primera ronda de comprobaciones, con el resumen.

## Configuración

1. En Telegram, abre **@BotFather**, envía `/newbot` y sigue los pasos. Te da
   un token como `123456789:ABCdef...`.
2. Abre el chat con tu bot nuevo y envíale cualquier mensaje (si no, el bot no
   puede escribirte).
3. Averigua tu `chat_id`: abre en el navegador
   `https://api.telegram.org/bot<TOKEN>/getUpdates` y busca
   `"chat":{"id":123456789`. Para un grupo, añade el bot al grupo; el id
   empieza por `-`.
4. En `include/secrets.h`:

   ```cpp
   #define TELEGRAM_BOT_TOKEN "123456789:ABCdef..."
   #define TELEGRAM_CHAT_ID   "123456789"
   // #define TELEGRAM_AVISAR_LATENCIA 1
   ```

5. Sube el firmware. En el monitor serie sale `Telegram activado`.
6. Prueba: `POST /api/telegram/prueba`

   ```powershell
   Invoke-RestMethod "http://IP-DEL-ESP32/api/telegram/prueba" -Method Post
   ```

   | Respuesta | Significado                                      |
   | --------- | ------------------------------------------------ |
   | `202`     | Mensaje en cola; llega en unos segundos           |
   | `503`     | Avisos desactivados (falta token o chat) o cola llena |

Si no se definen el token y el chat, la función queda desactivada y el resto
funciona igual.

El token es secreto: `secrets.h` no se sube a GitHub. Si se filtra, en
@BotFather usa `/revoke` para generar otro.

## Probar sin la placa

El simulador muestra los avisos en la consola (`[TELEGRAM] ...`). Con el token
y el chat los manda de verdad al móvil:

```powershell
python tools/simulador.py --telegram-token "123456789:ABCdef..." --telegram-chat "123456789"
```

Después, `POST /sim/caer/1` y en unos segundos llega el aviso de caída.

## Diseño

`NotificadorTelegram` es **un suscriptor más** del `GestorEventos`: ni el monitor
ni el resto de módulos saben que existe. Es el mismo patrón Observer que
`generarAlerta` o `guardarIncidencia`.

```
SERVIDOR_CAIDO ──► GestorEventos ──► avisarTelegram (TareaEventos)
                                      │ compone el texto
                                      ▼
                           cola de FreeRTOS (10 mensajes)
                                      │
                                      ▼
                     TareaAvisos ──HTTPS──► api.telegram.org
```

- El handler solo compone el texto y lo encola: **nunca bloquea el event loop**
  (una petición HTTPS tarda 1-2 s).
- `TareaAvisos` (prioridad 1, la más baja, núcleo 0) mira el primer mensaje sin
  sacarlo (`xQueuePeek`). Solo lo saca cuando Telegram responde 200. Sin red o
  con error del servidor, reintenta cada 30 s. Si Telegram responde 4xx (token o
  chat mal puestos), lo descarta, porque reintentar no lo arreglaría.
- Envía como mucho 1 mensaje por segundo (límite de Telegram por chat).
- Los nombres se escapan (`&`, `<`, `>`) porque el mensaje usa formato HTML.

### Seguridad: certificado

La conexión HTTPS **verifica el certificado** de `api.telegram.org` con su CA
raíz, *Go Daddy Root Certificate Authority - G2* (`include/CertificadoTelegram.h`,
válida hasta 2037). Así el token del bot nunca se manda a un servidor que se
haga pasar por Telegram.

Por eso, al contrario que las comprobaciones HTTPS de los servidores (que solo
miran si el servicio responde y usan `setInsecure()`), aquí no se acepta
cualquier certificado. Si algún día Telegram cambia de CA, los envíos fallan
con un error TLS en el monitor serie. Para actualizarla:

```powershell
openssl s_client -connect api.telegram.org:443 -showcerts
```

La última CA de la cadena es la raíz; se copia en `CertificadoTelegram.h`.
