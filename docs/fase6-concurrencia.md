# Fase 6. Temporizadores, concurrencia y estados

## Tareas de FreeRTOS

| Tarea          | Núcleo | Prioridad | Responsabilidad                                    |
| -------------- | ------ | --------- | -------------------------------------------------- |
| `EventTask`    | 1      | 3         | Event loop: saca eventos de la cola y los reparte  |
| `MonitorTask`  | 1      | 2         | Hace las comprobaciones de red (puede tardar)      |
| `loopTask`     | 1      | 1         | `loop()` de Arduino: vigila y reconecta el WiFi    |
| `Tmr Svc`      | -      | -         | Tarea de temporizadores de FreeRTOS (`CheckScheduler`) |
| WiFi / lwIP    | 0      | -         | Pila de red del ESP32 (genera los eventos de WiFi) |
| `WebTask`      | -      | -         | Se añade en la Fase 7 (servidor web asíncrono)     |

```mermaid
sequenceDiagram
    participant T as CheckScheduler (timer)
    participant Q as EventQueue
    participant E as EventTask
    participant M as MonitorTask
    T->>Q: TIMER_EXPIRED
    Q->>E: processNext()
    E->>Q: CHECK_REQUESTED (si hay WiFi)
    Q->>E: processNext()
    E-->>M: xTaskNotifyGive (no bloquea)
    Note over E: El event loop sigue libre
    M->>M: comprobar servidores (red)
    M->>Q: SERVER_DOWN / SERVER_RECOVERED / ...
    M->>Q: CHECK_COMPLETED
```

**Por qué así:** una comprobación puede tardar varios segundos (timeouts,
HTTPS). Si se hiciera en el event loop, ningún otro evento se atendería
mientras tanto. Ahora el handler de `CHECK_REQUESTED` solo despierta a
`MonitorTask` y vuelve.

**Sincronización:**
- La cola de eventos es de FreeRTOS: segura entre tareas.
- La lista de servidores está protegida por un mutex (`MutexLock`, RAII).
- `MonitorTask` copia la configuración y **suelta el mutex durante la
  comprobación de red**, así la web puede leer la lista sin esperar.
- Si un servidor se borra mientras se comprueba, su resultado se descarta.

## Máquina de estados de cada servidor

```mermaid
stateDiagram-v2
    [*] --> UNKNOWN
    UNKNOWN --> UP: éxito / SERVER_UP
    UNKNOWN --> DOWN: N fallos / SERVER_DOWN
    UP --> FAILING: fallo
    FAILING --> UP: éxito (falsa alarma evitada)
    FAILING --> DOWN: N fallos seguidos / SERVER_DOWN
    DOWN --> UP: éxito / SERVER_RECOVERED
```

Con N = 3 y comprobaciones cada 10 s, una caída se confirma en unos 30 s y
un fallo puntual no genera alerta. Está en `include/ServerStateMachine.h`, sin
dependencias de Arduino, para poder probarla de forma aislada.

## Diferenciar problemas propios de caídas reales

| Situación                         | Qué se hace                                         |
| --------------------------------- | --------------------------------------------------- |
| Sin WiFi                          | No se comprueba nada (`TIMER_EXPIRED` se ignora)    |
| WiFi perdido durante una ronda    | Se descartan los resultados de esa ronda            |
| WiFi sí, Internet no              | `INTERNET_DOWN`; los servidores remotos quedan *en pausa* y los locales se siguen comprobando |
| Dominio que no resuelve           | Cuenta como fallo y, al confirmarse, `DNS_FAILED`   |

La salida a Internet se comprueba antes de cada ronda conectando a un host de
referencia (`1.1.1.1:53` por defecto). Un host es *local* si es una IP privada
(10.x, 172.16-31.x, 192.168.x, 100.64-127.x), de enlace local o `.local`.
