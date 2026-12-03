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
        WM[GestorWiFi]
        SM[MonitorServidores<br/>TareaMonitor]
        EM[GestorEventos<br/>TareaEventos]
        WEB[GestorWeb<br/>API + WebSocket]
        ST[GestorAlmacenamiento<br/>LittleFS]
        AL[GestorAlertas<br/>LED RGB]
        LG[GestorRegistro]
    end
    INET[(Internet<br/>servidores remotos)]

    SM -- TCP/HTTP --> AP & SSH & DB
    SM -- TCP/HTTPS --> INET
    WM & SM & WEB -- publicar --> EM
    EM -- despachar --> AL & LG & WEB & ST
    B1 & B2 <-- HTTP / WebSocket --> WEB
```

Toda la lógica está en el ESP32; el PC solo aloja los servidores de prueba y
abre el dashboard.

## Diagrama de clases (UML)

```mermaid
classDiagram
    direction LR

    class Evento {
        +TipoEvento tipo
        +uint32 uptimeMs
        +uint32 horaUnix
        +int16 idServidor
        +int32 valor
        +char texto[48]
        +crear(tipo, id, valor, texto)$ Evento
    }
    class ColaEventos {
        -QueueHandle_t cola
        +iniciar(capacidad) bool
        +meter(Evento) bool
        +sacar(Evento&, espera) bool
        +descartados() uint32
    }
    class Despachador {
        -vector~Suscripcion~ suscripciones
        +suscribir(tipo, Manejador, nombre)
        +suscribirTodos(Manejador, nombre)
        +despachar(Evento) size_t
    }
    class GestorEventos {
        +suscribir(tipo, Manejador)
        +suscribirTodos(Manejador)
        +publicar(Evento) bool
        +procesarSiguiente(espera) bool
    }
    GestorEventos *-- ColaEventos
    GestorEventos *-- Despachador
    ColaEventos o-- Evento

    class MaquinaEstados {
        -EstadoServidor estado
        -uint8 fallos
        +registrarExito() Transicion
        +registrarFallo() Transicion
    }
    class ServidorMonitorizado {
        -ConfigServidor cfg
        -ResultadoComprobacion ultimo
        -uint16 historial[30]
        +comprobar(ConfigServidor)$ ResultadoComprobacion
        +aplicarResultado(ResultadoComprobacion) Transicion
        +esRemoto() bool
    }
    ServidorMonitorizado *-- MaquinaEstados

    class MonitorServidores {
        -vector~ServidorMonitorizado~ servidores
        -SemaphoreHandle_t mutex
        -TaskHandle_t TareaMonitor
        +solicitarComprobacion()
        +anadirServidor(ConfigServidor) bool
        +eliminarServidor(id) bool
        +instantanea() vector
        +validar(ConfigServidor, error)$ bool
    }
    MonitorServidores o-- ServidorMonitorizado
    MonitorServidores ..> GestorEventos : publicar

    class GestorWiFi {
        +iniciar(ssid, pass)
        +actualizar()
        +alEvento(Oyente)
        +estaConectado() bool
    }
    class Planificador {
        -TimerHandle_t timer
        +setIntervalo(ms)
    }
    class GestorAlertas {
        +generarAlerta(Evento)
    }
    class GestorRegistro {
        -Evento buffer[50]
        +guardarIncidencia(Evento)
        +obtenerRecientes(n) vector
    }
    class GestorWeb {
        -AsyncWebServer server
        -AsyncWebSocket ws
        +actualizarWeb(Evento)
    }
    class GestorAlmacenamiento {
        +cargarServidores(MonitorServidores)
        +cargarConfig(...)
        +volcarEventos()
    }
    GestorWiFi ..> GestorEventos : publicar
    Planificador ..> GestorEventos : TEMPORIZADOR_VENCIDO
    GestorAlertas ..> GestorEventos : suscribir
    GestorRegistro ..> GestorEventos : suscribir
    GestorWeb ..> GestorEventos : suscribir / publicar
    GestorAlmacenamiento ..> GestorEventos : suscribir
    GestorWeb --> MonitorServidores
    GestorAlmacenamiento --> MonitorServidores
```

## Responsabilidades

| Clase | Papel en PDE | Responsabilidad |
| ----- | ------------ | --------------- |
| `Evento`, `TipoEvento` | Evento | Qué ha pasado, cuándo y a quién |
| `ColaEventos` | Cola FIFO | Eventos pendientes, segura entre tareas |
| `Despachador` | Despachador | Reparte cada evento a sus handlers (Observer) |
| `GestorEventos` | Event loop | `suscribir` / `publicar` / `procesarSiguiente` (inversión de control) |
| `GestorWiFi` | Listener | Traduce los avisos del WiFi a eventos; reconexión |
| `Planificador` | Temporizador | Genera `TEMPORIZADOR_VENCIDO` periódicamente |
| `MonitorServidores` | Listener | Comprueba servidores en `TareaMonitor`, publica cambios |
| `MaquinaEstados` | Máquina de estados | DESCONOCIDO/UP/FALLANDO/DOWN, evita falsas alarmas |
| `ServidorMonitorizado` | Modelo | Configuración, último resultado e historial |
| `GestorAlertas` | Handler | `generarAlerta`: serie + LED RGB |
| `GestorRegistro` | Handler | `guardarIncidencia`: serie + búfer circular |
| `GestorWeb` | Handler + Listener | `actualizarWeb` (WebSocket), API REST |
| `GestorAlmacenamiento` | Handler | Persistencia en LittleFS |

## Tareas y concurrencia

Ver [fase6-concurrencia.md](fase6-concurrencia.md). En resumen:
`TareaEventos` (event loop), `TareaMonitor` (red), `TareaWeb` + AsyncTCP (web),
`loopTask` (WiFi) y la tarea de temporizadores de FreeRTOS. Comunicación
entre ellas: cola de eventos y notificaciones de tarea; datos compartidos
protegidos con mutex.

## Ciclo de vida de una caída

```mermaid
sequenceDiagram
    participant VM as Apache (VM)
    participant M as TareaMonitor
    participant Q as ColaEventos
    participant E as TareaEventos
    participant A as GestorAlertas
    participant L as GestorRegistro
    participant W as GestorWeb
    participant S as GestorAlmacenamiento
    VM--xM: no responde (3 veces seguidas)
    M->>Q: publicar(SERVIDOR_CAIDO, Apache)
    Q->>E: procesarSiguiente()
    E->>A: generarAlerta → [ALERTA], LED rojo
    E->>L: guardarIncidencia → búfer
    E->>W: actualizarWeb → WebSocket a todos los navegadores
    E->>S: incidencia → eventos.jsonl (por lotes)
```
