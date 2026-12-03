# Arquitectura de ServerWatch32

## Visión general

```mermaid
flowchart TB
    subgraph PC["Ordenador"]
        B1[Navegador 1]
        B2[Navegador 2]
        subgraph VM["VirtualBox · Ubuntu Server"]
            AP[Apache :80]
            SSH[SSH :22]
            DB[MySQL :3306]
        end
    end
    subgraph ESP["ESP32-S3"]
        WM[WiFiManager]
        SM[ServerMonitor<br/>MonitorTask]
        EM[EventManager<br/>EventTask]
        WEB[WebManager<br/>API + WebSocket]
        ST[StorageManager<br/>LittleFS]
        AL[AlertManager<br/>LED RGB]
        LG[LogManager]
    end
    INET[(Internet<br/>servidores remotos)]

    SM -- TCP/HTTP --> AP & SSH & DB
    SM -- TCP/HTTPS --> INET
    WM & SM & WEB -- publish --> EM
    EM -- dispatch --> AL & LG & WEB & ST
    B1 & B2 <-- HTTP / WebSocket --> WEB
```

Toda la lógica está en el ESP32; el PC solo aloja los servidores de prueba y
abre el dashboard.

## Diagrama de clases (UML)

```mermaid
classDiagram
    direction LR

    class Event {
        +EventType type
        +uint32 uptimeMs
        +uint32 epoch
        +int16 serverId
        +int32 value
        +char text[48]
        +make(type, id, value, text)$ Event
    }
    class EventQueue {
        -QueueHandle_t queue
        +begin(capacity) bool
        +push(Event) bool
        +pop(Event&, wait) bool
        +dropped() uint32
    }
    class Dispatcher {
        -vector~Subscription~ subscriptions
        +subscribe(type, Handler, name)
        +subscribeAll(Handler, name)
        +dispatch(Event) size_t
    }
    class EventManager {
        +subscribe(type, Handler)
        +subscribeAll(Handler)
        +publish(Event) bool
        +processNext(wait) bool
    }
    EventManager *-- EventQueue
    EventManager *-- Dispatcher
    EventQueue o-- Event

    class ServerStateMachine {
        -ServerState state
        -uint8 failures
        +onSuccess() Transition
        +onFailure() Transition
    }
    class MonitoredServer {
        -ServerConfig cfg
        -CheckResult last
        -uint16 historial[30]
        +comprobar(ServerConfig)$ CheckResult
        +aplicarResultado(CheckResult) Transition
        +esRemoto() bool
    }
    MonitoredServer *-- ServerStateMachine

    class ServerMonitor {
        -vector~MonitoredServer~ servers
        -SemaphoreHandle_t mutex
        -TaskHandle_t MonitorTask
        +requestCheck()
        +addServer(ServerConfig) bool
        +removeServer(id) bool
        +snapshot() vector
        +validate(ServerConfig, error)$ bool
    }
    ServerMonitor o-- MonitoredServer
    ServerMonitor ..> EventManager : publish

    class WiFiManager {
        +begin(ssid, pass)
        +update()
        +onEvent(Listener)
        +isConnected() bool
    }
    class CheckScheduler {
        -TimerHandle_t timer
        +setInterval(ms)
    }
    class AlertManager {
        +generarAlerta(Event)
    }
    class LogManager {
        -Event buffer[50]
        +guardarIncidencia(Event)
        +getRecent(n) vector
    }
    class WebManager {
        -AsyncWebServer server
        -AsyncWebSocket ws
        +actualizarWeb(Event)
    }
    class StorageManager {
        +loadServers(ServerMonitor)
        +loadConfig(...)
        +flushEvents()
    }
    WiFiManager ..> EventManager : publish
    CheckScheduler ..> EventManager : TIMER_EXPIRED
    AlertManager ..> EventManager : subscribe
    LogManager ..> EventManager : subscribe
    WebManager ..> EventManager : subscribe / publish
    StorageManager ..> EventManager : subscribe
    WebManager --> ServerMonitor
    StorageManager --> ServerMonitor
```

## Responsabilidades

| Clase | Papel en PDE | Responsabilidad |
| ----- | ------------ | --------------- |
| `Event`, `EventType` | Evento | Qué ha pasado, cuándo y a quién |
| `EventQueue` | Cola FIFO | Eventos pendientes, segura entre tareas |
| `Dispatcher` | Despachador | Reparte cada evento a sus handlers (Observer) |
| `EventManager` | Event loop | `subscribe` / `publish` / `processNext` (inversión de control) |
| `WiFiManager` | Listener | Traduce los avisos del WiFi a eventos; reconexión |
| `CheckScheduler` | Temporizador | Genera `TIMER_EXPIRED` periódicamente |
| `ServerMonitor` | Listener | Comprueba servidores en `MonitorTask`, publica cambios |
| `ServerStateMachine` | Máquina de estados | UNKNOWN/UP/FAILING/DOWN, evita falsas alarmas |
| `MonitoredServer` | Modelo | Configuración, último resultado e historial |
| `AlertManager` | Handler | `generarAlerta`: serie + LED RGB |
| `LogManager` | Handler | `guardarIncidencia`: serie + búfer circular |
| `WebManager` | Handler + Listener | `actualizarWeb` (WebSocket), API REST |
| `StorageManager` | Handler | Persistencia en LittleFS |

## Tareas y concurrencia

Ver [fase6-concurrencia.md](fase6-concurrencia.md). En resumen:
`EventTask` (event loop), `MonitorTask` (red), `WebTask` + AsyncTCP (web),
`loopTask` (WiFi) y la tarea de temporizadores de FreeRTOS. Comunicación
entre ellas: cola de eventos y notificaciones de tarea; datos compartidos
protegidos con mutex.

## Ciclo de vida de una caída

```mermaid
sequenceDiagram
    participant VM as Apache (VM)
    participant M as MonitorTask
    participant Q as EventQueue
    participant E as EventTask
    participant A as AlertManager
    participant L as LogManager
    participant W as WebManager
    participant S as StorageManager
    VM--xM: no responde (3 veces seguidas)
    M->>Q: publish(SERVER_DOWN, Apache)
    Q->>E: processNext()
    E->>A: generarAlerta → [ALERT], LED rojo
    E->>L: guardarIncidencia → búfer
    E->>W: actualizarWeb → WebSocket a todos los navegadores
    E->>S: incidencia → events.jsonl (por lotes)
```
