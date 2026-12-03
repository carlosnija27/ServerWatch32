# Fase 9. Almacenamiento persistente (LittleFS)

La Flash del ESP32-S3 tiene una partición para archivos (LittleFS). La usamos
para el dashboard y para que la configuración sobreviva a los reinicios.

| Archivo             | Contenido                         | Cuándo se escribe                       |
| ------------------- | --------------------------------- | --------------------------------------- |
| `servidores.json`      | Servidores registrados            | Al añadir o eliminar un servidor        |
| `config.json`       | Intervalo y umbral de fallos      | Al cambiar la configuración (`PUT`)     |
| `eventos.jsonl`      | Historial, un evento JSON por línea | Por lotes (10 eventos o 60 s)        |
| `eventos.antiguo.jsonl`  | Historial anterior                | Al rotar (cuando pasa de 32 KB)         |
| `index.html` / `style.css` / `script.js` | Dashboard  | Solo al subir `data/`                   |

`GestorAlmacenamiento` es un suscriptor más del `GestorEventos`:

```cpp
eventos.suscribirTodos(GestorAlmacenamiento::alEvento);
//   SERVIDOR_ANADIDO / SERVIDOR_ELIMINADO -> guardar servidores.json
//   CONFIG_CAMBIADA                -> guardar config.json
//   incidencias                   -> a la cola de escritura del historial
```

## Arranque

1. Se monta LittleFS (si no existe, se formatea).
2. Se lee `config.json` → intervalo y umbral de fallos.
3. Se lee `servidores.json`. Si no existe (primer arranque) se usan los servidores
   por defecto de `main.cpp` (con la IP `VM_HOST` de `secrets.h`).
4. Se recuperan las últimas 50 incidencias para el dashboard.
5. Se publica `SISTEMA_ARRANCADO`, que queda en el historial.

## Cuidar la Flash

La Flash soporta un número limitado de borrados por sector (unos 100 000).
Por eso:

- Solo se guardan las **incidencias** (caídas, recuperaciones, WiFi...), no
  `TEMPORIZADOR_VENCIDO` ni `COMPROBACION_COMPLETADA`, que ocurren cada pocos segundos.
- El historial se escribe **por lotes**: como mucho una vez por minuto, salvo
  que se acumulen 10 incidencias.
- `servidores.json` solo se reescribe si su contenido ha cambiado.
- El historial **rota** a los 32 KB: como máximo ocupa unos 64 KB.
- Las escrituras se hacen en un `.tmp` y luego se renombra, para no dejar un
  archivo a medias si se va la corriente.

## Ojo al subir `data/`

*Upload Filesystem Image* reemplaza **toda** la partición: borra los servidores
añadidos desde la web y el historial. Tras subirla, los servidores iniciales
son los de `data/servidores.json` (edita ahí la IP de tu máquina virtual).
