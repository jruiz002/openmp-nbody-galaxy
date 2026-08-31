#!/usr/bin/env bash
#
# Genera mediciones de FPS para distintas combinaciones de N (cantidad de
# cuerpos) y cantidad de hilos, en modo secuencial y paralelo. Pensado para
# producir los datos crudos del Anexo 3 (Bitacora de pruebas): minimo 10
# mediciones por prueba.
#
# Uso:
#   ./scripts/benchmark.sh [ruta_al_ejecutable] [frames_por_corrida]
#
# Salida: CSV por stdout con columnas mode,N,attractors,threads,frames,elapsed_ms,avg_fps
# Redirige la salida a un archivo para guardar los resultados, por ejemplo:
#   ./scripts/benchmark.sh ./screensaver 100 > resultados.csv

set -euo pipefail

BIN="${1:-./screensaver}"
FRAMES="${2:-100}"   # 100 frames bastan para una media estable;
                     # con 600 y N=8000 la bateria completa tarda mas de una hora

if [ ! -x "$BIN" ]; then
    echo "Error: no se encontro el ejecutable '$BIN'. Compila primero con 'make' o CMake." >&2
    exit 1
fi

N_VALUES=(500 1000 2000 4000 8000)
THREAD_VALUES=(1 2 4 8)
ATTRACTORS=2
# La rubrica (Anexo 3) exige un minimo de 10 mediciones por prueba.
# 5 valores de N x (1 seq + 4 configuraciones de hilos) x 10 = 250 mediciones.
REPETITIONS=10

echo "mode,N,attractors,threads,frames,elapsed_ms,avg_fps"

for N in "${N_VALUES[@]}"; do
    for rep in $(seq 1 "$REPETITIONS"); do
        line=$("$BIN" -N "$N" -mode seq -attractors "$ATTRACTORS" -benchmark "$FRAMES" -seed "$rep" 2>/dev/null | grep '^mode=')
        echo "$line" | sed 's/mode=//; s/N=//; s/attractors=//; s/threads=//; s/frames=//; s/elapsed_ms=//; s/avg_fps=//'
    done

    for T in "${THREAD_VALUES[@]}"; do
        for rep in $(seq 1 "$REPETITIONS"); do
            line=$("$BIN" -N "$N" -mode par -threads "$T" -attractors "$ATTRACTORS" -benchmark "$FRAMES" -seed "$rep" 2>/dev/null | grep '^mode=')
            echo "$line" | sed 's/mode=//; s/N=//; s/attractors=//; s/threads=//; s/frames=//; s/elapsed_ms=//; s/avg_fps=//'
        done
    done
done
