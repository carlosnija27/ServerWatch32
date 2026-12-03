#!/usr/bin/env bash
# ServerWatch32 - Fase 3
# Provoca fallos controlados para probar el monitor.
#
# Uso:
#   sudo bash caos.sh caer <apache|ssh|mysql|todo>      Detiene el servicio
#   sudo bash caos.sh levantar <apache|ssh|mysql|todo>  Lo vuelve a iniciar
#   sudo bash caos.sh latencia <ms>                     Añade retardo a la red
#   sudo bash caos.sh sin-latencia                      Quita el retardo
#   sudo bash caos.sh parpadeo <servicio> <segundos>    Cae y vuelve tras N s
#   bash caos.sh estado                                 Estado de los servicios
set -euo pipefail

servicio() {
    case "$1" in
        apache) echo apache2 ;;
        ssh)    echo ssh ;;
        mysql)  echo mysql ;;
        todo)   echo "apache2 ssh mysql" ;;
        *) echo "Servicio desconocido: $1 (apache|ssh|mysql|todo)" >&2; exit 1 ;;
    esac
}

interfaz() {
    ip route show default | awk '{print $5; exit}'
}

case "${1:-}" in
    caer)
        # Ojo: si estás conectado por SSH, "caer ssh" no corta tu sesión actual
        # pero sí impide conexiones nuevas (que es lo que comprueba el ESP32).
        systemctl stop $(servicio "${2:?Falta el servicio}")
        echo "Detenido: $2"
        ;;
    levantar)
        systemctl start $(servicio "${2:?Falta el servicio}")
        echo "Iniciado: $2"
        ;;
    latencia)
        ms="${2:?Indica los milisegundos}"
        tc qdisc replace dev "$(interfaz)" root netem delay "${ms}ms"
        echo "Añadidos ${ms} ms de retardo en $(interfaz)"
        ;;
    sin-latencia)
        tc qdisc del dev "$(interfaz)" root 2>/dev/null || true
        echo "Retardo eliminado"
        ;;
    parpadeo)
        svc=$(servicio "${2:?Falta el servicio}")
        segs="${3:-15}"
        systemctl stop $svc
        echo "Detenido $2 durante ${segs} s..."
        sleep "$segs"
        systemctl start $svc
        echo "Iniciado $2"
        ;;
    estado)
        for s in apache2 ssh mysql; do
            printf '%-8s %s\n' "$s" "$(systemctl is-active $s)"
        done
        tc qdisc show dev "$(interfaz)" | grep -q netem && echo "Latencia artificial: ACTIVA" || true
        ;;
    *)
        sed -n '2,12p' "$0"
        exit 1
        ;;
esac
