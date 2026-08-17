# Galaxia N-Cuerpos — Screensaver paralelo con OpenMP

Proyecto #1 del curso de Computación Paralela y Distribuida (UVG). Consiste
en un algoritmo secuencial parametrizable transformado gradualmente a una
versión paralela con OpenMP, aplicando el método PCAM (Partición,
Comunicación, Aglomeración, Mapeo) sobre un problema con potencial real de
paralelización: la simulación gravitacional de N cuerpos.

## ¿En qué consiste?

El programa dibuja un **screensaver**: 1 a 4 "agujeros negros" (atractores)
que se orbitan entre sí formando un sistema binario o trinario caótico,
mientras cientos o miles de "estrellas" son atraídas gravitacionalmente por
ellos, formando una galaxia en movimiento constante. Cada estrella que cae
demasiado cerca de un atractor es "absorbida" (fusiona su masa con la de
este) y se recicla en una nueva órbita, así que la simulación nunca se
detiene ni pierde partículas.

Toda la física (posición, velocidad, colisiones, energía del sistema) se
calcula con la ley de gravitación universal de Newton mediante un algoritmo
N-Cuerpos de complejidad `O(N²)`: por cada frame, cada uno de los N cuerpos
necesita la fuerza ejercida por los N-1 restantes. Ese costo cuadrático es
justamente lo que hace de este problema un buen candidato para
paralelizar — el trabajo es independiente por cuerpo, y con N grande el
programa secuencial no logra sostener 30 FPS, mientras que la versión
paralela con OpenMP sí.

El proyecto entrega dos binarios de física intercambiables desde línea de
comandos (`-mode seq` / `-mode par`), pensados para comparar *speedup* y
*eficiencia* entre ambos.

Corre en **macOS** y **Windows** (ver instrucciones de compilación abajo).

## Inicio rápido

```bash
# 1. Instala dependencias (ver "Requisitos previos" según tu sistema operativo)
# 2. Compila
make                       # macOS/Linux
# 3. Ejecuta
./screensaver              # modo secuencial, valores por defecto
./screensaver -mode par -threads 8 -N 4000 -attractors 3   # modo paralelo
```
Presiona **Escape** o cierra la ventana para salir en cualquier momento.

## Características

- **Física real**: ley de gravitación universal (`F = G·m₁·m₂/r²`), integración
  de Euler, velocidad orbital tangencial derivada de la aceleración
  centrípeta, y un término de confinamiento tipo "halo galáctico" que evita
  que el sistema se disperse fuera del canvas en encuentros cercanos.
- **Sistema multi-atractor**: 1 a 4 agujeros negros que se atraen entre sí
  (no están fijos), formando órbitas binarias/trinarias caóticas. La
  velocidad orbital inicial se calcula resolviendo la aceleración
  gravitacional neta del sistema, no un valor fijo.
- **Colisiones con fusión de masa**: cuando una estrella cae dentro del
  "horizonte de eventos" de un atractor, su masa se fusiona (parcialmente)
  con la de este y la estrella se recicla en una nueva órbita, manteniendo
  N constante indefinidamente.
- **Visual**: glow aditivo (bloom) en atractores y estrellas, estelas
  orbitales de los agujeros negros, campo de estrellas de fondo titilando,
  rastro de movimiento por desvanecimiento alfa.
- **HUD en tiempo real**: FPS, energía cinética total del sistema (calculada
  con `reduction`) y cantidad de fusiones, mostrados en el título de la
  ventana.
- **Programación defensiva**: validación de todos los argumentos de entrada,
  chequeo de reservas de memoria, manejo de errores de SDL2.
- **Modo benchmark integrado** (`-benchmark <frames>`) para medir FPS reales
  sin límite de VSync, útil para la bitácora de pruebas del informe.

## Mecanismos de paralelismo y sincronía (OpenMP)

Toda la física de un frame corre dentro de **una sola región `#pragma omp
parallel`** (evita el costo de crear/destruir hilos por fase), dividida en
4 fases separadas por barreras explícitas — ver [src/physics.c](src/physics.c):

1. **`#pragma omp for schedule(dynamic, 32)`** — cálculo de fuerzas
   gravitacionales N×N e integración. Cada hilo escribe solo en su propio
   índice `bodies[i]`: no hay condición de carrera.
2. **`#pragma omp barrier`** — garantiza que todas las posiciones del frame
   ya estén actualizadas antes de evaluar colisiones.
3. **`#pragma omp for reduction(+:collisions, escaped)`** con
   **`#pragma omp critical(attractor_merge)`** — detección de colisiones
   estrella-atractor; la fusión de masa (variable compartida) y el respawn
   (que usa `rand()`, no reentrante) se serializan explícitamente.
4. **`#pragma omp single`** — aplica la masa fusionada a cada atractor
   (solo 1-4 elementos, no vale la pena paralelizarlo).
5. **`#pragma omp for reduction(+:total_ke)`** — energía cinética total del
   sistema.

## Requisitos previos

### macOS

1. Compilador con soporte OpenMP (AppleClang **no** trae OpenMP por defecto):
   ```bash
   brew install gcc libomp sdl2 pkg-config
   ```
2. El `Makefile` usa `gcc-14` por defecto; ajusta la variable `CC` si tu
   versión de Homebrew instaló otro binario (`gcc-13`, `gcc-15`, etc.).

### Windows (MSVC + vcpkg)

1. Instala **Visual Studio 2022** con la carga de trabajo *"Desktop
   development with C++"* (incluye soporte de OpenMP vía `/openmp`).
2. Instala [vcpkg](https://github.com/microsoft/vcpkg) y SDL2:
   ```powershell
   git clone https://github.com/microsoft/vcpkg
   .\vcpkg\bootstrap-vcpkg.bat
   .\vcpkg\vcpkg install sdl2:x64-windows
   ```
3. Configura y compila con CMake (usa el "Developer PowerShell for VS 2022"):
   ```powershell
   cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=C:\ruta\a\vcpkg\scripts\buildsystems\vcpkg.cmake
   cmake --build build --config Release
   ```
4. Ejecuta:
   ```powershell
   .\build\Release\screensaver.exe
   ```
   vcpkg copia automáticamente `SDL2.dll` junto al ejecutable
   (`VCPKG_APPLOCAL_DEPS`, activado por defecto).

### Linux (Ubuntu/Debian)

```bash
sudo apt-get install build-essential libomp-dev libsdl2-dev pkg-config cmake
```

## Compilación

**macOS / Linux (Makefile, rápido para desarrollo diario):**
```bash
make
```
Genera el ejecutable `screensaver`.

**Cualquier plataforma (CMake, recomendado para Windows):**
```bash
cmake -B build -S .          # en macOS, agrega -DCMAKE_C_COMPILER=gcc-14 si AppleClang no tiene OpenMP
cmake --build build --config Release
```

## Uso y parámetros

El programa implementa **programación defensiva**: valida cada argumento e
indica el error específico si algo es inválido.

```bash
./screensaver [opciones]
```

| Opción             | Descripción                                                              | Default   |
|--------------------|---------------------------------------------------------------------------|-----------|
| `-N <num>`         | Cantidad total de cuerpos (atractores + estrellas)                        | 1500      |
| `-mode <seq\|par>` | Modo de ejecución de la física                                            | seq       |
| `-threads <num>`   | Hilos OpenMP a usar en modo `par`                                         | disponibles |
| `-width <num>`     | Ancho de ventana (mínimo 640)                                             | 1024      |
| `-height <num>`    | Alto de ventana (mínimo 480)                                              | 768       |
| `-attractors <num>`| Cantidad de agujeros negros, 1 a 4                                        | 2         |
| `-seed <num>`      | Semilla pseudoaleatoria fija (reproducibilidad)                          | hora del sistema |
| `-benchmark <num>` | Corre `<num>` frames sin VSync, imprime resultados en CSV y termina       | desactivado |
| `-help`            | Muestra la ayuda                                                          | —         |

### Ejemplos

```bash
# Sistema binario clásico, modo secuencial
./screensaver -N 2000 -mode seq -attractors 2

# Sistema trinario caótico, modo paralelo con 8 hilos
./screensaver -N 5000 -mode par -threads 8 -attractors 3

# Medición reproducible para la bitácora de pruebas
./screensaver -N 4000 -mode par -threads 4 -seed 123 -benchmark 600
```

## Controles

- **Cerrar ventana** o presionar **Escape**: termina el programa limpiamente.

## Bitácora de pruebas (Anexo 3)

El script [scripts/benchmark.sh](scripts/benchmark.sh) automatiza la
recolección de mediciones de FPS variando N (500 a 8000) y cantidad de
hilos (1, 2, 4, 8), tanto en modo secuencial como paralelo:

```bash
./scripts/benchmark.sh ./screensaver 600 > resultados.csv
```

Genera un CSV con columnas `mode,N,attractors,threads,frames,elapsed_ms,avg_fps`,
listo para calcular *speedup* (`FPS_par / FPS_seq`) y *eficiencia*
(`speedup / threads`) en el informe.

## Detalles técnicos

El algoritmo N-Cuerpos clásico tiene complejidad `O(N²)`: cada uno de los N
cuerpos necesita sumar la fuerza gravitacional ejercida por los N-1
restantes. Este costo crece cuadráticamente con N, lo que lo hace un caso de
estudio clásico para paralelismo de datos: el trabajo de cada cuerpo `i` es
independiente del de los demás dentro de una misma fase, por lo que se
reparte entre hilos con `#pragma omp for schedule(dynamic, 32)` (schedule
dinámico porque, tras las fusiones de masa, la distribución de trabajo deja
de ser uniforme). Las fases que sí requieren comunicación entre hilos
(fusión de masa compartida, agregación de energía cinética) usan
`critical` y `reduction` explícitamente, separadas por `barrier` para
garantizar el orden correcto de lectura/escritura — ver la sección
"Mecanismos de paralelismo y sincronía" arriba.
