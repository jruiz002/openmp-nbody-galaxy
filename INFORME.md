<!--
Este documento es un BORRADOR de contenido para el informe del Proyecto #1.
Cópialo a Word/Google Docs y aplica el formato oficial de informes UVG
(carátula con escudo, márgenes, tipografía, numeración de página, etc.),
ya que Markdown no puede replicar ese formato exacto.
-->

# Carátula

**Universidad del Valle de Guatemala**
Facultad de Ingeniería
Departamento de Ciencias de la Computación
Computación Paralela y Distribuida — Sección 20 — 2024-2

**Proyecto #1: Galaxia N-Cuerpos — Screensaver paralelo con OpenMP**

Catedráticos: Ing. Sebastian Galindo, Ing. Juan Luis García

Integrantes:
- [Tu nombre completo] — jruiz002
- Dilary Cruz — dils1809
- Gerardo Fernández — GerardoFdez7

Fecha de entrega: [dd/mm/aaaa]

---

# Índice

1. Introducción
2. Antecedentes
3. Descripción del problema y diseño de la solución (PCAM)
4. Arquitectura del programa
5. Resultados de desempeño (speedup y eficiencia)
6. Conclusiones
7. Recomendaciones
8. Citas bibliográficas
9. Anexo 1 — Diagrama de flujo
10. Anexo 2 — Catálogo de funciones
11. Anexo 3 — Bitácora de pruebas

---

# 1. Introducción

Este informe documenta el diseño e implementación de un *screensaver*
basado en una simulación gravitacional de N cuerpos (*N-Body simulation*),
desarrollado en C con la biblioteca gráfica SDL2 y paralelizado mediante
OpenMP. El objetivo del proyecto es aplicar los conceptos de paralelismo de
memoria compartida y el método PCAM (Partición, Comunicación,
Aglomeración, Mapeo) para transformar un algoritmo secuencial en una
versión paralela, midiendo su incremento real de desempeño (*speedup*) y
eficiencia.

# 2. Antecedentes

OpenMP es una API de programación paralela para sistemas de memoria
compartida que permite paralelizar código C/C++/Fortran existente de forma
incremental mediante directivas de compilador (`#pragma`), sin requerir una
reescritura completa del programa (OpenMP Architecture Review Board, 2021).
El método PCAM, propuesto por Foster (1995), es una metodología de cuatro
etapas (Partición, Comunicación, Aglomeración, Mapeo) para diseñar
programas paralelos de forma sistemática partiendo de un problema
secuencial.

El problema elegido —la simulación de N cuerpos bajo gravitación
newtoniana— es un caso de estudio clásico en computación paralela: su
algoritmo de fuerza bruta tiene complejidad `O(N²)` (cada cuerpo interactúa
con los N-1 restantes), lo que lo hace computacionalmente costoso pero
altamente paralelizable, ya que el cálculo de fuerza de cada cuerpo es
independiente del resto dentro de un mismo paso de tiempo (Aarseth, 2003).
Existen algoritmos más eficientes como Barnes-Hut, de complejidad
`O(N log N)` (Barnes & Hut, 1986), que quedan fuera del alcance de este
proyecto pero se mencionan como trabajo futuro en las recomendaciones.

# 3. Descripción del problema y diseño de la solución (PCAM)

**Partición**: el trabajo se particiona por cuerpo. Cada uno de los N
cuerpos (agujeros negros + estrellas) requiere el mismo cálculo
independiente: sumar la fuerza gravitacional ejercida por los demás N-1
cuerpos e integrar su posición/velocidad. Esta es una partición de datos
(*data decomposition*) de grano fino, ideal para `#pragma omp for`.

**Comunicación**: la mayor parte del cálculo no requiere comunicación entre
tareas (cada hilo lee el arreglo completo pero escribe solo su propio
índice). La única comunicación real ocurre en dos puntos: (a) cuando una
estrella colisiona con un atractor, su masa debe sumarse a una variable
compartida (la masa del atractor), y (b) al agregar la energía cinética
total del sistema. Ambos casos se resuelven con mecanismos explícitos de
sincronización (`critical` y `reduction`, respectivamente).

**Aglomeración**: en vez de crear y destruir hilos en cada una de las 4
fases del paso de simulación (fuerzas, colisiones, fusión de masa, energía
cinética), las 4 fases se agrupan dentro de una única región
`#pragma omp parallel`, separadas por `#pragma omp barrier`. Esto reduce el
overhead de creación de hilos por frame. Además, se usa
`schedule(dynamic, 32)` en vez de `static` porque, tras las fusiones de
masa, la carga de trabajo deja de ser uniforme entre cuerpos.

**Mapeo**: el mapeo de tareas a hilos físicos se delega al *runtime* de
OpenMP (`omp_set_num_threads`), que distribuye los bloques dinámicos de
trabajo entre los hilos disponibles del sistema operativo.

# 4. Arquitectura del programa

| Módulo | Responsabilidad |
|---|---|
| `src/main.c` | Captura y validación de argumentos (programación defensiva), inicialización de SDL2 y de la simulación, bucle principal (eventos, física, render, FPS), limpieza de recursos |
| `src/physics.h` / `src/physics.c` | Modelo físico: inicialización de cuerpos, integración gravitacional secuencial y paralela, colisiones, estadísticas |
| `src/render.h` / `src/render.c` | Todo el dibujo con SDL2: ventana, glow, estelas, campo de estrellas de fondo |

Ver el detalle de cada función en el **Anexo 2 — Catálogo de funciones**.

# 5. Resultados de desempeño (speedup y eficiencia)

Medición de ejemplo (macOS, Apple Silicon, 10 hilos disponibles), obtenida
con `-benchmark`:

| N | Modo | Hilos | FPS promedio |
|---|---|---|---|
| 6000 | Secuencial | 1 | 19.84 |
| 6000 | Paralelo | 10 | 86.66 |

Speedup = FPS_paralelo / FPS_secuencial = 86.66 / 19.84 ≈ **4.37x**
Eficiencia = Speedup / N.º de hilos = 4.37 / 10 ≈ **43.7%**

La eficiencia por debajo del 100% es esperable: no todo el trabajo es
paralelizable (las fases de colisión/fusión de masa se serializan
parcialmente con `critical`), y existe *overhead* de sincronización
(barreras) en cada frame. Aun así, el resultado confirma que, para valores
de N donde el modo secuencial no sostiene 30 FPS, el modo paralelo sí lo
logra — el objetivo central del proyecto.

> Reemplaza esta tabla con tus propias mediciones: usa
> `./scripts/benchmark.sh ./screensaver 600 > resultados.csv` para generar
> como mínimo 10 mediciones por prueba (ver Anexo 3).

# 6. Conclusiones

- El algoritmo N-Cuerpos de fuerza bruta escala `O(N²)`, por lo que a
  partir de cierto valor de N el modo secuencial deja de sostener 30 FPS;
  la paralelización con OpenMP es indispensable, no solo una optimización
  opcional, para mantener una experiencia de usuario fluida a esa escala.
- El *speedup* obtenido es sub-lineal respecto a la cantidad de hilos
  porque una fracción del trabajo (detección de colisiones y fusión de
  masa) requiere sincronización explícita (`critical`), lo cual es
  consistente con la Ley de Amdahl.
- Separar las fases de la simulación con `barrier` dentro de una única
  región `parallel` (en vez de abrir/cerrar regiones paralelas por fase)
  reduce el overhead de creación de hilos y fue clave para sostener FPS
  altos incluso con N grande.
- El uso de `reduction` para la energía cinética total y `critical` para la
  fusión de masa demuestra dos mecanismos distintos de protección de
  memoria compartida aplicados al mismo problema, cada uno adecuado a un
  patrón de acceso distinto (agregación vs. actualización de estado
  compartido).

# 7. Recomendaciones

- Implementar el algoritmo de Barnes-Hut (`O(N log N)`) como alternativa al
  cálculo de fuerza bruta para escalar a valores de N mucho mayores.
- Explorar vectorización explícita (`#pragma omp simd`) en el bucle interno
  del cálculo de fuerzas para aprovechar unidades SIMD del procesador.
- Medir el desempeño en hardware adicional (Windows/Linux, distintas
  cantidades de núcleos) para robustecer la bitácora de pruebas.

# 8. Citas bibliográficas

1. Foster, I. (1995). *Designing and Building Parallel Programs: Concepts
   and Tools for Parallel Software Engineering*. Addison-Wesley.
2. OpenMP Architecture Review Board. (2021). *OpenMP Application
   Programming Interface Version 5.2*. https://www.openmp.org/
3. Barnes, J., & Hut, P. (1986). A hierarchical O(N log N)
   force-calculation algorithm. *Nature*, 324(6096), 446–449.
   https://doi.org/10.1038/324446a0
4. Aarseth, S. J. (2003). *Gravitational N-Body Simulations: Tools and
   Algorithms*. Cambridge University Press.
5. Lantinga, S. (n.d.). *Simple DirectMedia Layer (SDL2)* [Documentación de
   software]. https://www.libsdl.org/

---

# Anexo 1 — Diagrama de flujo

```mermaid
flowchart TD
    A([Inicio]) --> B[Captura de argumentos<br/>argc / argv]
    B --> C{Programación defensiva:<br/>-N, -mode, -threads, -width,<br/>-height, -attractors válidos?}
    C -- No --> C1[Imprimir error específico<br/>+ uso del programa]
    C1 --> Z([Fin: EXIT_FAILURE])
    C -- Sí --> D[Configurar hilos OpenMP<br/>omp_set_num_threads]
    D --> E[Inicializar SDL2:<br/>ventana + renderer]
    E --> F{¿Ventana/renderer<br/>creados con éxito?}
    F -- No --> Z
    F -- Sí --> G[Reservar memoria:<br/>bodies, trails, starfield]
    G --> H{¿malloc exitoso?}
    H -- No --> H1[Liberar recursos SDL2]
    H1 --> Z
    H -- Sí --> I[Inicializar atractores y estrellas<br/>init_attractors / init_stars]
    I --> J[[Bucle principal por frame]]

    J --> K[Solicitud de ingreso de datos:<br/>SDL_PollEvent - teclado / cierre de ventana]
    K --> L{¿Escape o cerrar ventana?}
    L -- Sí --> Y[Liberar memoria y recursos SDL2]
    L -- No --> M{Modo de ejecución}

    M -- Secuencial --> N1[update_physics_seq<br/>4 fases sin paralelismo]
    M -- Paralelo --> N2[["Sección paralela<br/>#pragma omp parallel"]]

    N2 --> P1["Fase 1: #pragma omp for<br/>fuerzas N×N + integración"]
    P1 --> S1["#pragma omp barrier"]
    S1 --> P2["Fase 2: #pragma omp for<br/>colisiones + #pragma omp critical<br/>(fusión de masa compartida)"]
    P2 --> S2["#pragma omp barrier"]
    S2 --> P3["Fase 3: #pragma omp single<br/>aplicar masa fusionada"]
    P3 --> P4["Fase 4: #pragma omp for<br/>reduction(+:energía cinética)"]

    N1 --> Q[Despliegue de resultados:<br/>dibujar escena + FPS + energía<br/>en título de ventana]
    P4 --> Q
    Q --> J

    Y --> Z2([Fin: EXIT_SUCCESS])
```

---

# Anexo 2 — Catálogo de funciones

## `src/physics.h` — modelo físico

### `init_attractors`
```c
void init_attractors(Body* bodies, int num_attractors, int width, int height);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `bodies` | `Body*` | Arreglo de cuerpos a inicializar (se escriben los índices `[0, num_attractors)`) |
| Entrada | `num_attractors` | `int` | Cantidad de atractores del sistema (1 a `MAX_ATTRACTORS`) |
| Entrada | `width` | `int` | Ancho del canvas, en píxeles |
| Entrada | `height` | `int` | Alto del canvas, en píxeles |
| Salida | *(ninguna, `void`)* | — | Modifica `bodies` in-place |

**Descripción**: coloca los atractores en un polígono regular alrededor del
centro del canvas y calcula la aceleración gravitacional neta que cada uno
recibe de los demás en esa configuración inicial, derivando la velocidad
tangencial exacta para una órbita mutua circular (sistema binario/trinario
físicamente plausible). Si `num_attractors == 1`, coloca un único atractor
fijo en el centro (caso clásico).

### `init_stars`
```c
void init_stars(Body* bodies, int N, int num_attractors, int width, int height);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `bodies` | `Body*` | Arreglo de cuerpos, ya con los atractores inicializados |
| Entrada | `N` | `int` | Cantidad total de cuerpos (atractores + estrellas) |
| Entrada | `num_attractors` | `int` | Cantidad de atractores al inicio del arreglo |
| Entrada | `width`, `height` | `int` | Dimensiones del canvas |
| Salida | *(ninguna, `void`)* | — | Modifica `bodies[num_attractors, N)` in-place |

**Descripción**: inicializa cada estrella en una órbita elíptica alrededor
de un atractor elegido pseudoaleatoriamente, con velocidad tangencial
derivada de `v = sqrt(G·M/r)`.

### `init_trails`
```c
void init_trails(Trail* trails, int num_attractors);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `trails` | `Trail*` | Arreglo de estelas orbitales, tamaño ≥ `num_attractors` |
| Entrada | `num_attractors` | `int` | Cantidad de atractores |
| Salida | *(ninguna, `void`)* | — | Resetea `head`/`count` de cada estela |

**Descripción**: inicializa las estelas orbitales de los atractores como
buffers circulares vacíos.

### `update_physics_seq`
```c
void update_physics_seq(Body* bodies, int N, int num_attractors, float dt,
                         int width, int height, Trail* trails, SimStats* stats);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `bodies` | `Body*` | Arreglo de cuerpos |
| Entrada | `N` | `int` | Cantidad total de cuerpos |
| Entrada | `num_attractors` | `int` | Cantidad de atractores (índices `[0, num_attractors)`) |
| Entrada | `dt` | `float` | Delta de tiempo del frame, en segundos |
| Entrada | `width`, `height` | `int` | Dimensiones del canvas (confinamiento y reciclaje) |
| Entrada/Salida | `trails` | `Trail*` | Estelas de los atractores, actualizadas in-place |
| Salida | `stats` | `SimStats*` | Estadísticas del frame: energía cinética total y colisiones |

**Descripción**: versión **secuencial** (referencia para medir
speedup/eficiencia). Integra fuerzas gravitacionales N×N, detecta
colisiones estrella-atractor con fusión de masa, recicla estrellas
absorbidas o perdidas fuera del canvas, y calcula la energía cinética
total del sistema.

### `update_physics_par`
```c
void update_physics_par(Body* bodies, int N, int num_attractors, float dt,
                         int width, int height, Trail* trails, SimStats* stats);
```
Misma firma y propósito que `update_physics_seq`, pero paralelizada con
OpenMP: una única región `#pragma omp parallel` dividida en 4 fases
separadas por `barrier` — (1) integración con `for schedule(dynamic, 32)`,
(2) colisiones con `critical`, (3) aplicación de masa fusionada con
`single`, y (4) energía cinética con `reduction`. Ver Anexo 1.

## `src/render.h` — dibujo con SDL2

### `init_render`
```c
bool init_render(int width, int height, bool vsync, SDL_Window** window, SDL_Renderer** renderer);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `width`, `height` | `int` | Dimensiones de la ventana |
| Entrada | `vsync` | `bool` | `true` limita FPS al refresco del monitor; `false` (modo `-benchmark`) renderiza sin límite |
| Salida | `window` | `SDL_Window**` | Puntero doble a la ventana creada |
| Salida | `renderer` | `SDL_Renderer**` | Puntero doble al renderizador creado |
| Retorno | — | `bool` | `true` si la inicialización fue exitosa |

**Descripción**: inicializa SDL2 y crea la ventana y el renderizador.

### `create_starfield`
```c
BackgroundStar* create_starfield(int count, int width, int height);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `count` | `int` | Cantidad de estrellas de fondo a generar |
| Entrada | `width`, `height` | `int` | Dimensiones del canvas |
| Retorno | — | `BackgroundStar*` | Arreglo reservado con `malloc` (el llamador debe liberarlo con `free`), o `NULL` si falla |

**Descripción**: genera un campo de estrellas de fondo decorativas
distribuidas aleatoriamente.

### `draw_starfield`
```c
void draw_starfield(SDL_Renderer* renderer, const BackgroundStar* stars, int count, float elapsed_seconds);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `renderer` | `SDL_Renderer*` | Renderizador de SDL |
| Entrada | `stars` | `const BackgroundStar*` | Arreglo de estrellas de fondo |
| Entrada | `count` | `int` | Cantidad de estrellas de fondo |
| Entrada | `elapsed_seconds` | `float` | Tiempo total transcurrido, usado para el titileo |
| Salida | *(ninguna, `void`)* | — | Dibuja sobre `renderer` |

**Descripción**: dibuja el campo de estrellas de fondo con un efecto de
titileo suave (oscilación senoidal de brillo).

### `draw_bodies`
```c
void draw_bodies(SDL_Renderer* renderer, const Body* bodies, int N, int num_attractors, const Trail* trails);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `renderer` | `SDL_Renderer*` | Renderizador de SDL |
| Entrada | `bodies` | `const Body*` | Arreglo de cuerpos (atractores + estrellas) |
| Entrada | `N` | `int` | Cantidad total de cuerpos |
| Entrada | `num_attractors` | `int` | Cantidad de atractores al inicio del arreglo |
| Entrada | `trails` | `const Trail*` | Estelas orbitales de los atractores |
| Salida | *(ninguna, `void`)* | — | Dibuja sobre `renderer` |

**Descripción**: dibuja la escena completa: rastro de desvanecimiento
(motion blur), estelas orbitales, atractores con glow y estrellas con glow
según su velocidad.

### `clean_render`
```c
void clean_render(SDL_Window* window, SDL_Renderer* renderer);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `window` | `SDL_Window*` | Ventana a destruir |
| Entrada | `renderer` | `SDL_Renderer*` | Renderizador a destruir |
| Salida | *(ninguna, `void`)* | — | Libera todos los recursos de SDL2 |

**Descripción**: libera los recursos de SDL2 (renderer, ventana y
`SDL_Quit`).

---

# Anexo 3 — Bitácora de pruebas

Genera un mínimo de 10 mediciones por prueba con el script incluido en el
repositorio:

```bash
./scripts/benchmark.sh ./screensaver 600 > resultados.csv
```

Esto produce un CSV con columnas
`mode,N,attractors,threads,frames,elapsed_ms,avg_fps` variando N (500 a
8000) y cantidad de hilos (1, 2, 4, 8), en modo secuencial y paralelo (50
mediciones en total con la configuración por defecto del script).

**Pendiente**: pega aquí la tabla de resultados real obtenida en tu equipo,
calcula *speedup* (`FPS_par / FPS_seq`) y *eficiencia* (`speedup / hilos`)
por fila, e incluye una captura de pantalla de la ejecución del script como
pide el rubro de evaluación.
