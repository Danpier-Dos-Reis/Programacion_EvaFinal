#!/usr/bin/env bash
# Detiene los procesos que inicio la aplicacion (socat y cargarEnSQLite.py)
# cuando se interrumpio con Ctrl+C y no alcanzo a limpiar.
#
# Solo mata un PID si el archivo /proc/<pid>/cmdline corresponde al proceso
# esperado, para no tocar procesos ajenos.

set -u

cd "$(dirname "$0")" || exit 1

detener() {
    archivo="$1"
    patrono="$2"
    pid=""

    [ -f "$archivo" ] || return 0
    pid="$(cat "$archivo" 2>/dev/null)" || return 0
    case "$pid" in
        '' | *[!0-9]*) return 0 ;;
    esac
    if [ -r "/proc/$pid/cmdline" ] && grep -qa "$patrono" "/proc/$pid/cmdline"; then
        kill "$pid" 2>/dev/null || true
        echo "Detenido $patrono (PID $pid)."
    fi
}

detener ".cargarEnSQLite.pid" "cargarEnSQLite"
detener ".socat.pid" "socat"

sleep 0.3

rm -f "$HOME/tunn1" "$HOME/tunn2" \
      .cargarEnSQLite.pid .cargarEnSQLite.ready .socat.pid

echo "Enlaces de los tuneles y archivos de estado eliminados."
