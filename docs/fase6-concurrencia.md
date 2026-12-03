# Fase 6. Temporizadores, concurrencia y estados

## Tareas de FreeRTOS

| Tarea          | Núcleo | Prioridad | Responsabilidad                                    |
| -------------- | ------ | --------- | -------------------------------------------------- |
| `TareaEventos`    | 1      | 3         | Event loop: saca eventos de la cola y los reparte  |
| `TareaMonitor`  | 1      | 2         | Hace las comprobaciones de red (puede tardar)      |
| `loopTask`     | 1      | 1         | `loop()` de Arduino: vigila y reconecta el WiFi    |
| `Tmr Svc`      | -      | -         | Tarea de temporizadores de FreeRTOS (`Planificador`) |
| WiFi / lwIP    | 0      | -         | Pila de red del ESP32 (genera los eventos de WiFi) |
| `TareaWeb`      | -      | -         | Se añade en la Fase 7 (servidor web asíncrono)     |

```mermaid
sequenceDiagram
    participant T as Planificador (timer)
    participant Q as ColaEventos
    participant E as TareaEventos
    participant M as TareaMonitor
    T->>Q: TEMPORIZADOR_VENCIDO
    Q->>E: procesarSiguiente()
    E->>Q: COMPROBACION_SOLICITADA (si hay WiFi)
    Q->>E: procesarSiguiente()
    E-->>M: xTaskNotifyGive (no bloquea)
    Note over E: El evento loop sigue libre
    M->>M: comprobar servidores (red)
    M->>Q: SERVIDOR_CAIDO / SERVIDOR_RECUPERADO / ...
    M->>Q: COMPROBACION_COMPLETADA
```

**Por qué así:** una comprobación puede tardar varios segundos (timeouts,
HTTPS). Si se hiciera en el event loop, ningún otro evento se atendería
mientras tanto. Ahora el handler de `COMPROBACION_SOLICITADA` solo despierta a
`TareaMonitor` y vuelve.

**Sincronización:**
- La cola de eventos es de FreeRTOS: segura entre tareas.
- La lista de servidores está protegida por un mutex (`BloqueoMutex`, RAII).
- `TareaMonitor` copia la configuración y **suelta el mutex durante la
  comprobación de red**, así la web puede leer la lista sin esperar.
- Si un servidor se borra mientras se comprueba, su resultado se descarta.

## Máquina de estados de cada servidor

```mermaid
stateDiagram-v2
    [*] --> DESCONOCIDO
    DESCONOCIDO --> EN_LINEA: éxito / SERVIDOR_EN_LINEA
    DESCONOCIDO --> CAIDO: N fallos / SERVIDOR_CAIDO
    EN_LINEA --> FALLANDO: fallo
    FALLANDO --> EN_LINEA: éxito (falsa alarma evitada)
    FALLANDO --> CAIDO: N fallos seguidos / SERVIDOR_CAIDO
    CAIDO --> EN_LINEA: éxito / SERVIDOR_RECUPERADO
```

Con N = 3 y comprobaciones cada 10 s, una caída se confirma en unos 30 s y
un fallo puntual no genera alerta. Está en `include/MaquinaEstados.h`, sin
dependencias de Arduino, para poder probarla de forma aislada.

## Diferenciar problemas propios de caídas reales

| Situación                         | Qué se hace                                         |
| --------------------------------- | --------------------------------------------------- |
| Sin WiFi                          | No se comprueba nada (`TEMPORIZADOR_VENCIDO` se ignora)    |
| WiFi perdido durante una ronda    | Se descartan los resultados de esa ronda            |
| WiFi sí, Internet no              | `INTERNET_CAIDO`; los servidores remotos quedan *en pausa* y los locales se siguen comprobando |
| Dominio que no resuelve           | Cuenta como fallo y, al confirmarse, `DNS_FALLIDO`   |

La salida a Internet se comprueba antes de cada ronda conectando a un host de
referencia (`1.1.1.1:53` por defecto). Un host es *local* si es una IP privada
(10.x, 172.16-31.x, 192.168.x, 100.64-127.x), de enlace local o `.local`.
