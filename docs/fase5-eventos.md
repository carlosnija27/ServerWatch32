# Fase 5. Framework de eventos

```mermaid
flowchart LR
    subgraph Listeners
        W[WiFiManager]
        T[Temporizador FreeRTOS]
        M[ServerMonitor]
    end
    W -- publish --> Q[(EventQueue<br/>FIFO)]
    T -- publish --> Q
    M -- publish --> Q
    Q -- processNext --> D{Dispatcher}
    D --> H1[LogManager::guardarIncidencia]
    D --> H2[AlertManager::generarAlerta]
    D --> H3[onCheckRequested]
    D --> H4[onTimerExpired]
```

| Componente     | Clase / archivo                         |
| -------------- | --------------------------------------- |
| `Event`        | `include/Event.h` (struct copiable)     |
| `EventType`    | `include/EventType.h`                   |
| `EventQueue`   | `EventQueue.h/.cpp` (cola de FreeRTOS)  |
| `EventManager` | `EventManager.h/.cpp`                   |
| `Dispatcher`   | `Dispatcher.h/.cpp`                     |
| `Handler`      | `std::function<void(const Event&)>`     |
| `Listener`     | `WiFiManager`, `ServerMonitor`, temporizador |

## Ejemplo de uso (patrón Observer)

```cpp
events.subscribe(EventType::SERVER_DOWN, generarAlerta);
events.subscribe(EventType::SERVER_DOWN, guardarIncidencia);

// En otro punto del programa, sin saber quién escucha:
events.publish(EventType::SERVER_DOWN, id, 0, "SSH");
```

## Cadena de eventos de una comprobación

1. El temporizador vence → `TIMER_EXPIRED`.
2. `onTimerExpired` comprueba que hay WiFi → `CHECK_REQUESTED`.
3. `onCheckRequested` lanza `ServerMonitor::checkAll()`.
4. El monitor publica los cambios: `SERVER_UP`, `SERVER_DOWN`,
   `SERVER_RECOVERED`, `HIGH_LATENCY`, `LATENCY_NORMAL`, `DNS_FAILED`,
   y al final `CHECK_COMPLETED`.
5. `AlertManager` y `LogManager` reaccionan a esos eventos.

**Inversión de control:** ningún módulo llama a otro directamente; todos
publican y se suscriben, y el bucle de eventos (`loop()` → `processNext()`)
decide cuándo se ejecuta cada handler.

## LED de estado

La placa ESP32-S3-DevKitC-1 trae un LED RGB (GPIO 48) que `AlertManager` usa
como semáforo: verde todo bien, amarillo latencia alta, rojo servidor caído,
magenta sin Internet, azul sin WiFi. Si tu placa lo tiene en otro pin, añade
`-D STATUS_LED_PIN=38` a `build_flags` en `platformio.ini`.
