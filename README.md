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
- **Visual**: cada estrella recibe un **color base pseudoaleatorio** de una
  paleta estelar (rojos, ámbares, blancos, azules, violetas y turquesas) que
  luego se modula según su rapidez, glow aditivo (bloom) en atractores y
  estrellas, estelas orbitales de los agujeros negros, campo de estrellas de
  fondo titilando y rastro de movimiento por desvanecimiento alfa.
- **HUD en tiempo real**: FPS, energía cinética total del sistema (calculada
  con `reduction`), fusiones y escapes, mostrados tanto en el título de la
  ventana como por consola (dos veces por segundo).
- **Programación defensiva**: validación estricta de todos los argumentos
  (rechaza `12.5`, `abc` o valores faltantes en vez de truncarlos en
  silencio), advertencia si se piden más hilos que núcleos disponibles,
  chequeo de todas las reservas de memoria y manejo de errores de SDL2 con
  reintento por software si no hay GPU acelerada.
- **Modo benchmark integrado** (`-benchmark <frames>`) para medir FPS reales
  sin límite de VSync, útil para la bitácora de pruebas del informe.

## Mecanismos de paralelismo y sincronía (OpenMP)

Toda la física de un frame corre dentro de **una sola región `#pragma omp
parallel`** (evita el costo de crear y destruir el equipo de hilos en cada
fase), dividida en 5 fases ordenadas entre sí por las **barreras implícitas**
que cada `omp for` y cada `omp single` colocan al final — ver
[src/physics.c](src/physics.c):

1. **Fase 1a — `#pragma omp for schedule(dynamic, 32)`**: cálculo de las
   fuerzas gravitacionales N×N. El arreglo `bodies[]` se usa **solo en
   lectura** y cada hilo escribe únicamente en `accel_x[i]` / `accel_y[i]`.
2. **Fase 1b — `#pragma omp for schedule(dynamic, 32)`**: integración de
   velocidades y posiciones. Cada hilo escribe solo su propio `bodies[i]`.
3. **Fase 2 — `#pragma omp for reduction(+:collisions, escaped)`**: detección
   de colisiones estrella-atractor y de estrellas perdidas. Solo se *marca*
   qué hacer con cada estrella (`respawn_target[i]`, índice propio), así que
   esta fase no necesita exclusión mutua; los contadores agregados sí son
   memoria compartida y se protegen con `reduction`.
4. **Fase 3 — `#pragma omp single`**: fusión de masa y reciclaje de las
   estrellas marcadas, recorriendo los índices en orden ascendente.
5. **Fase 4 — `#pragma omp for reduction(+:total_ke)`**: energía cinética
   total del sistema.

### Por qué las fases están partidas así

Separar 1a de 1b **no es una optimización, es una corrección**. Si el mismo
bucle calculara las fuerzas *y* moviera los cuerpos, un hilo estaría leyendo
`bodies[j]` mientras otro hilo escribe ese mismo cuerpo como su propio
`bodies[i]`: una condición de carrera lectura/escritura. Con las fases
separadas por una barrera, la fase de lectura termina por completo antes de
que empiece la de escritura.

Del mismo modo, hacer la fusión de masa y el reciclaje en la fase 3 (en serie
y en orden de índice) en vez de dentro de la fase 2 elimina dos fuentes de
resultados irreproducibles: la suma de flotantes no es asociativa (el orden en
que se acumula la masa absorbida cambia el total) y el generador
pseudoaleatorio se consumiría en un orden distinto en cada corrida.

**Resultado:** con la misma semilla y el mismo paso de tiempo (`-seed` junto
con `-benchmark`), la versión paralela produce un estado **bit a bit idéntico**
al de la versión secuencial, sin importar cuántos hilos se usen.

### Nota sobre `rand()` y OpenMP

El proyecto **no usa `rand()`** de la biblioteca estándar, sino un generador
xorshift32 propio (`sim_rand`, en [src/physics.c](src/physics.c)). La razón se
verificó experimentalmente: en Windows (UCRT) `rand()` mantiene su semilla
**por hilo**, de modo que un `srand()` en el hilo principal no afecta a los
hilos que crea OpenMP. Llamar `rand()` desde una región paralela devolvía la
secuencia por defecto, sin sembrar, y el resultado cambiaba según qué hilo
ejecutara la sección — es decir, la opción `-seed` no funcionaba en modo
paralelo. Un generador con estado explícito resuelve además el problema de que
`RAND_MAX` y la calidad de `rand()` varíen entre plataformas, lo que impedía
comparar mediciones tomadas en equipos distintos.

## Requisitos previos

### macOS

1. Compilador con soporte OpenMP (AppleClang **no** trae OpenMP por defecto):
   ```bash
   brew install gcc libomp sdl2 pkg-config
   ```
2. El `Makefile` usa `gcc` por defecto. En macOS hay que apuntarlo al GCC de
   Homebrew, porque AppleClang no trae OpenMP:
   ```bash
   make CC=gcc-14      # o gcc-13 / gcc-15, según lo que instalo Homebrew
   ```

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
make                # Linux
make CC=gcc-14      # macOS: AppleClang no trae OpenMP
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
| `-bgstars <num>`   | Estrellas decorativas de fondo (0 las desactiva)                          | 250       |
| `-seed <num>`      | Semilla pseudoaleatoria fija. La reproducibilidad exacta se garantiza al combinarla con `-benchmark`, que además fija el paso de tiempo | hora del sistema |
| `-benchmark <num>` | Corre `<num>` frames sin VSync y con paso de tiempo fijo, imprime resultados en CSV y termina | desactivado |
| `-help`            | Muestra la ayuda                                                          | —         |

### Ejemplos

```bash
# Sistema binario clásico, modo secuencial
./screensaver -N 2000 -mode seq -attractors 2

# Sistema trinario caótico, modo paralelo con 8 hilos
./screensaver -N 5000 -mode par -threads 8 -attractors 3

# Medición reproducible para la bitácora de pruebas
./screensaver -N 4000 -mode par -threads 4 -seed 123 -benchmark 100

# Comprobar que el modo paralelo da el MISMO resultado que el secuencial:
# ambas corridas producen exactamente el mismo estado final
./screensaver -N 2000 -mode seq            -seed 42 -benchmark 120
./screensaver -N 2000 -mode par -threads 8 -seed 42 -benchmark 120
```

## Controles

- **Cerrar ventana** o presionar **Escape**: termina el programa limpiamente.

## Bitácora de pruebas (Anexo 3)

El script [scripts/benchmark.sh](scripts/benchmark.sh) automatiza la
recolección de mediciones de FPS variando N (500 a 8000) y cantidad de
hilos (1, 2, 4, 8), tanto en modo secuencial como paralelo:

```bash
./scripts/benchmark.sh ./screensaver 100 > resultados.csv
```

Genera un CSV con columnas `mode,N,attractors,threads,frames,elapsed_ms,avg_fps`,
listo para calcular *speedup* (`FPS_par / FPS_seq`) y *eficiencia*
(`speedup / threads`) en el informe. Por defecto hace **10 repeticiones** de
cada combinación, el mínimo que exige el Anexo 3 de la rúbrica.

## Detalles técnicos

El algoritmo N-Cuerpos clásico tiene complejidad `O(N²)`: cada uno de los N
cuerpos necesita sumar la fuerza gravitacional ejercida por los N-1
restantes. Este costo crece cuadráticamente con N, lo que lo hace un caso de
estudio clásico para paralelismo de datos: el trabajo de cada cuerpo `i` es
independiente del de los demás dentro de una misma fase, por lo que se
reparte entre hilos con `#pragma omp for schedule(dynamic, 32)`.

La elección de `schedule(dynamic, 32)` se tomó **midiendo, no suponiendo**. La
carga nominal es perfectamente uniforme (cada cuerpo `i` recorre los mismos
`N` vecinos), así que en teoría `static` debería bastar. En la práctica, sobre
un procesador con Hyper-Threading y escalado térmico los hilos no avanzan al
mismo ritmo, y con reparto estático los que terminan temprano se quedan
esperando en la barrera a los rezagados. En un A/B intercalado, `static`
resultó entre **11 % y 20 % más lento** que `dynamic(32)` en las cuatro
configuraciones probadas (4 y 8 hilos, N=2000 y N=4000). Ver el Anexo 3 del
informe.

Las fases que sí requieren comunicación entre hilos (conteo de colisiones y
escapes, agregación de energía cinética) usan `reduction`, y el cierre del
frame —fusión de masa y reciclaje— se serializa con `single`. Las barreras
implícitas de `omp for` y `omp single` bastan para ordenar las fases entre sí;
no se usan barreras explícitas porque serían redundantes. Ver la sección
"Mecanismos de paralelismo y sincronía" arriba.
