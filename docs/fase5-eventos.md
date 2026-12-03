# Fase 5. Framework de eventos

```mermaid
flowchart LR
    subgraph Listeners
        W[GestorWiFi]
        T[Temporizador FreeRTOS]
        M[MonitorServidores]
    end
    W -- publicar --> Q[(ColaEventos<br/>FIFO)]
    T -- publicar --> Q
    M -- publicar --> Q
    Q -- procesarSiguiente --> D{Despachador}
    D --> H1[GestorRegistro::guardarIncidencia]
    D --> H2[GestorAlertas::generarAlerta]
    D --> H3[alSolicitarComprobacion]
    D --> H4[alVencerTemporizador]
```

| Componente     | Clase / archivo                         |
| -------------- | --------------------------------------- |
| `Evento`        | `include/Evento.h` (struct copiable)     |
| `TipoEvento`    | `include/TipoEvento.h`                   |
| `ColaEventos`   | `ColaEventos.h/.cpp` (cola de FreeRTOS)  |
| `GestorEventos` | `GestorEventos.h/.cpp`                   |
| `Despachador`   | `Despachador.h/.cpp`                     |
| `Manejador`      | `std::function<void(const Evento&)>`     |
| `Oyente`     | `GestorWiFi`, `MonitorServidores`, temporizador |

## Ejemplo de uso (patrón Observer)

```cpp
eventos.suscribir(TipoEvento::SERVIDOR_CAIDO, generarAlerta);
eventos.suscribir(TipoEvento::SERVIDOR_CAIDO, guardarIncidencia);

// En otro punto del programa, sin saber quién escucha:
eventos.publicar(TipoEvento::SERVIDOR_CAIDO, id, 0, "SSH");
```

## Cadena de eventos de una comprobación

1. El temporizador vence → `TEMPORIZADOR_VENCIDO`.
2. `alVencerTemporizador` comprueba que hay WiFi → `COMPROBACION_SOLICITADA`.
3. `alSolicitarComprobacion` lanza `MonitorServidores::checkAll()`.
4. El monitor publica los cambios: `SERVIDOR_EN_LINEA`, `SERVIDOR_CAIDO`,
   `SERVIDOR_RECUPERADO`, `LATENCIA_ALTA`, `LATENCIA_NORMAL`, `DNS_FALLIDO`,
   y al final `COMPROBACION_COMPLETADA`.
5. `GestorAlertas` y `GestorRegistro` reaccionan a esos eventos.

**Inversión de control:** ningún módulo llama a otro directamente; todos
publican y se suscriben, y el bucle de eventos (`loop()` → `procesarSiguiente()`)
decide cuándo se ejecuta cada handler.

## LED de estado

La placa ESP32-S3-DevKitC-1 trae un LED RGB (GPIO 48) que `GestorAlertas` usa
como semáforo: verde todo bien, amarillo latencia alta, rojo servidor caído,
magenta sin Internet, azul sin WiFi. Si tu placa lo tiene en otro pin, añade
`-D PIN_LED_ESTADO=38` a `build_flags` en `platformio.ini`.
