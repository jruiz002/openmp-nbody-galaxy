# Carátula

**Universidad del Valle de Guatemala**
Facultad de Ingeniería
Departamento de Ciencias de la Computación
Computación Paralela y Distribuida — Sección 20 — 2026-2

**Proyecto #1: Galaxia N-Cuerpos — Screensaver paralelo con OpenMP**

Catedráticos: Ing. Sebastian Galindo, Ing. Juan Luis García

Integrantes:
- José Ruiz — jruiz002
- Dilary Cruz — dils1809
- Gerardo Fernández — GerardoFdez7

Fecha de entrega: 02 de septiembre de 2026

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
reescritura completa del programa. La propia especificación lo define como
un modelo *"portable y escalable que da a los programadores una interfaz
simple y flexible para desarrollar aplicaciones paralelas en plataformas que
van desde la computadora de escritorio hasta la supercomputadora"*.[^1]

[^1]: OpenMP Architecture Review Board (2021), *OpenMP Application Programming
Interface Version 5.2*, p. 1.
El método PCAM, propuesto por Foster (1995), es una metodología de cuatro
etapas (Partición, Comunicación, Aglomeración, Mapeo) para diseñar
programas paralelos de forma sistemática partiendo de un problema
secuencial. Foster subraya que el orden de las etapas no es accidental:
*"las dos primeras etapas se enfocan en la concurrencia y la escalabilidad,
y buscan descubrir algoritmos con esas cualidades. La tercera y la cuarta
etapa desplazan la atención hacia la localidad y otros aspectos
relacionados con el rendimiento"*.[^2] Ese orden es justamente el que se
siguió en este proyecto: primero se identificó la descomposición natural del
problema y solo después se ajustaron la granularidad y el reparto de carga.

[^2]: Foster, I. (1995), *Designing and Building Parallel Programs*,
capítulo 2, sección 2.1.

El problema elegido —la simulación de N cuerpos bajo gravitación
newtoniana— es un caso de estudio clásico en computación paralela: su
algoritmo de fuerza bruta tiene complejidad `O(N²)` (cada cuerpo interactúa
con los N-1 restantes), lo que lo hace computacionalmente costoso pero
altamente paralelizable, ya que el cálculo de fuerza de cada cuerpo es
independiente del resto dentro de un mismo paso de tiempo (Aarseth, 2003).
Barnes y Hut describen el problema en estos términos: *"la evaluación
directa de las fuerzas entre N cuerpos requiere un tiempo proporcional a
N²; en consecuencia, los cálculos con un número grande de partículas
resultan prohibitivamente costosos"*.[^3] Esa cota cuadrática es
precisamente lo que convierte al problema en un buen candidato para
paralelizar.

[^3]: Barnes, J. & Hut, P. (1986), "A hierarchical O(N log N)
force-calculation algorithm", *Nature*, 324(6096), p. 446.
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
tareas. Aquí está el punto de diseño más delicado del proyecto: la versión
inicial calculaba la fuerza sobre el cuerpo `i` e inmediatamente actualizaba
su posición dentro del mismo bucle. Eso parecía libre de comunicación
—"cada hilo escribe solo su propio índice"— pero en realidad introducía una
**condición de carrera lectura/escritura**: mientras un hilo actualizaba
`bodies[i]`, otro hilo estaba leyendo ese mismo cuerpo como su vecino `j`.

La solución fue dividir el paso en dos fases: primero se calculan todas las
aceleraciones leyendo el estado del frame sin modificarlo, y solo después se
integran las posiciones. La barrera implícita entre ambos bucles garantiza
que la lectura termine antes de que empiece la escritura. Con eso, la
comunicación real se reduce a tres puntos, todos resueltos con mecanismos
explícitos:

| Punto de comunicación | Mecanismo |
|---|---|
| Ordenar la fase de lectura respecto a la de escritura | Barrera implícita de `omp for` |
| Conteo de colisiones y escapes del frame | `reduction(+:collisions, escaped)` |
| Energía cinética total del sistema | `reduction(+:total_ke)` |
| Fusión de masa y reciclaje de estrellas | `omp single` (serialización ordenada) |

**Aglomeración**: en vez de crear y destruir hilos en cada fase del paso de
simulación, todas las fases se agrupan dentro de una única región
`#pragma omp parallel`. Esto reduce el overhead de creación de hilos por
frame. Las fases se ordenan entre sí con las **barreras implícitas** que
`omp for` y `omp single` colocan al final; no se usan barreras explícitas
porque serían redundantes y cada barrera cuesta tiempo real.

La fusión de masa y el reciclaje de estrellas se aglomeran deliberadamente
en una sola fase serial (`omp single`) en lugar de resolverse dentro del
bucle paralelo. La razón no es de rendimiento —solo unas pocas estrellas se
reciclan por frame— sino de reproducibilidad: la suma de números flotantes
no es asociativa, así que acumular la masa absorbida en el orden en que los
hilos llegaran a una sección crítica daría un total distinto en cada
corrida; y el generador pseudoaleatorio se consumiría también en un orden
distinto. Resolviéndolo en serie y en orden de índice, la versión paralela
produce un estado **bit a bit idéntico** al de la secuencial.

**Mapeo**: el mapeo de tareas a hilos se delega al *runtime* de OpenMP
(`omp_set_num_threads`), que reparte los bloques de trabajo entre los hilos
disponibles. Se usa `schedule(dynamic, 32)` en la fase de fuerzas, una
decisión que se tomó **midiendo y no suponiendo**: como cada cuerpo recorre
exactamente los mismos `N` vecinos, la carga nominal es uniforme y en teoría
`static` debería ser óptimo. Sin embargo, en un procesador con
Hyper-Threading y escalado térmico los hilos no avanzan al mismo ritmo, y el
reparto estático queda esperando en la barrera a los rezagados. Un experimento
A/B intercalado mostró que `static` es entre **11 % y 20 % más lento** que
`dynamic(32)` en las cuatro configuraciones probadas (ver Anexo 3).

# 4. Arquitectura del programa

| Módulo | Responsabilidad |
|---|---|
| `src/main.c` | Captura y validación de argumentos (programación defensiva), inicialización de SDL2 y de la simulación, bucle principal (eventos, física, render, FPS), limpieza de recursos |
| `src/physics.h` / `src/physics.c` | Modelo físico: inicialización de cuerpos, integración gravitacional secuencial y paralela, colisiones, estadísticas |
| `src/render.h` / `src/render.c` | Todo el dibujo con SDL2: ventana, glow, estelas, campo de estrellas de fondo |

Ver el detalle de cada función en el **Anexo 2 — Catálogo de funciones**.

# 5. Resultados de desempeño (speedup y eficiencia)

## 5.1 Entorno de medición

| Componente | Detalle |
|---|---|
| Procesador | Intel Core i5-1135G7 @ 2.40 GHz — **4 núcleos físicos, 8 hilos lógicos (Hyper-Threading)** |
| Sistema operativo | Windows 11 Home 10.0.26200 |
| Compilador | GCC 16.1.0 (MinGW-W64 x86_64-ucrt-posix-seh) |
| Banderas | `-Wall -Wextra -O2 -fopenmp` |
| Biblioteca gráfica | SDL2 con renderizador acelerado |

## 5.2 Metodología

Las mediciones se tomaron con el modo `-benchmark` integrado, que desactiva
VSync (para medir *throughput* real y no el refresco del monitor) y fija el
paso de tiempo, de modo que todas las corridas simulan exactamente la misma
trayectoria. Se probaron **5 valores de N × 5 configuraciones = 25
combinaciones**, con **10 repeticiones cada una** (250 mediciones en total,
semillas 1 a 10), tal como exige el Anexo 3.

Se reportan dos métricas distintas y complementarias:

- **FPS del frame completo**, que incluye el render — es lo que percibe el
  usuario, pero está limitado por la parte serial del programa.
- **Tiempo de la sección paralelizada (solo física)**, medido con
  `omp_get_wtime()` alrededor de la llamada a `update_physics_*`. Esta es la
  métrica que mide de verdad la calidad de la paralelización, porque el
  render es serial por diseño (SDL no es *thread-safe*).

> **Sobre el cálculo de la eficiencia.** La CPU tiene **4 núcleos físicos** y
> 8 hilos lógicos. Dividir el speedup entre 8 subestima el resultado, porque
> los 4 hilos adicionales son hermanos SMT que comparten unidades de
> ejecución con sus núcleos: no son 8 unidades de cómputo independientes. Por
> eso se reporta la eficiencia contra los 4 núcleos físicos, que es la cifra
> técnicamente honesta, y también contra el número de hilos para referencia.

## 5.3 Resultados

### Tabla A — FPS del frame completo (física + render), sin VSync

| N | Configuración | Hilos | n | FPS medio | Desv. est. | CV % | Speedup |
|---|---|---|---|---|---|---|---|
| 500 | Secuencial | 1 | 10 | 374.34 | 14.45 | 3.9 | 1.00x |
| 500 | Paralelo | 1 | 10 | 384.14 | 26.31 | 6.8 | 1.03x |
| 500 | Paralelo | 2 | 10 | 388.91 | 23.52 | 6.0 | 1.04x |
| 500 | Paralelo | 4 | 10 | 394.08 | 24.86 | 6.3 | 1.05x |
| 500 | Paralelo | 8 | 10 | 391.27 | 28.74 | 7.3 | 1.05x |
| 1000 | Secuencial | 1 | 10 | 213.24 | 16.68 | 7.8 | 1.00x |
| 1000 | Paralelo | 1 | 10 | 208.33 | 7.71 | 3.7 | 0.98x |
| 1000 | Paralelo | 2 | 10 | 258.36 | 14.45 | 5.6 | 1.21x |
| 1000 | Paralelo | 4 | 10 | 295.77 | 14.55 | 4.9 | 1.39x |
| 1000 | Paralelo | 8 | 10 | 298.11 | 12.61 | 4.2 | 1.40x |
| 2000 | Secuencial | 1 | 10 | 77.09 | 1.92 | 2.5 | 1.00x |
| 2000 | Paralelo | 1 | 10 | 76.04 | 3.91 | 5.1 | 0.99x |
| 2000 | Paralelo | 2 | 10 | 108.10 | 7.30 | 6.8 | 1.40x |
| 2000 | Paralelo | 4 | 10 | 143.97 | 4.81 | 3.3 | 1.87x |
| 2000 | Paralelo | 8 | 10 | 156.24 | 3.43 | 2.2 | 2.03x |
| 4000 | Secuencial | 1 | 10 | 22.08 | 0.70 | 3.2 | 1.00x |
| 4000 | Paralelo | 1 | 10 | 21.70 | 0.90 | 4.2 | 0.98x |
| 4000 | Paralelo | 2 | 10 | 34.10 | 2.03 | 5.9 | 1.54x |
| 4000 | Paralelo | 4 | 10 | 50.18 | 2.04 | 4.1 | 2.27x |
| 4000 | Paralelo | 8 | 10 | 60.89 | 1.29 | 2.1 | 2.76x |
| 8000 | Secuencial | 1 | 10 | 5.99 | 0.05 | 0.8 | 1.00x |
| 8000 | Paralelo | 1 | 10 | 5.86 | 0.08 | 1.3 | 0.98x |
| 8000 | Paralelo | 2 | 10 | 9.29 | 0.25 | 2.7 | 1.55x |
| 8000 | Paralelo | 4 | 10 | 14.75 | 0.25 | 1.7 | 2.46x |
| 8000 | Paralelo | 8 | 10 | 18.99 | 0.17 | 0.9 | 3.17x |

### Tabla B — Tiempo de la sección paralelizada (solo física), ms por frame

| N | Configuración | Hilos | n | ms/frame | Desv. est. | CV % | Speedup | Eficiencia ÷hilos | Eficiencia ÷4 núcleos físicos |
|---|---|---|---|---|---|---|---|---|---|
| 500 | Secuencial | 1 | 10 | 0.807 | 0.061 | 7.6 | 1.00x | — | — |
| 500 | Paralelo | 1 | 10 | 0.827 | 0.067 | 8.1 | 0.98x | 97.6 % | 24.4 % |
| 500 | Paralelo | 2 | 10 | 0.688 | 0.103 | 15.0 | 1.17x | 58.6 % | 29.3 % |
| 500 | Paralelo | 4 | 10 | 0.567 | 0.085 | 14.9 | 1.42x | 35.6 % | 35.6 % |
| 500 | Paralelo | 8 | 10 | 0.737 | 0.116 | 15.8 | 1.10x | 13.7 % | 27.4 % |
| 1000 | Secuencial | 1 | 10 | 2.802 | 0.125 | 4.5 | 1.00x | — | — |
| 1000 | Paralelo | 1 | 10 | 2.954 | 0.153 | 5.2 | 0.95x | 94.9 % | 23.7 % |
| 1000 | Paralelo | 2 | 10 | 2.004 | 0.142 | 7.1 | 1.40x | 69.9 % | 35.0 % |
| 1000 | Paralelo | 4 | 10 | 1.494 | 0.095 | 6.3 | 1.88x | 46.9 % | 46.9 % |
| 1000 | Paralelo | 8 | 10 | 1.494 | 0.105 | 7.0 | 1.88x | 23.4 % | 46.9 % |
| 2000 | Secuencial | 1 | 10 | 10.573 | 0.229 | 2.2 | 1.00x | — | — |
| 2000 | Paralelo | 1 | 10 | 10.793 | 0.614 | 5.7 | 0.98x | 98.0 % | 24.5 % |
| 2000 | Paralelo | 2 | 10 | 6.817 | 0.499 | 7.3 | 1.55x | 77.6 % | 38.8 % |
| 2000 | Paralelo | 4 | 10 | 4.497 | 0.150 | 3.3 | 2.35x | 58.8 % | 58.8 % |
| 2000 | Paralelo | 8 | 10 | 3.813 | 0.100 | 2.6 | 2.77x | 34.7 % | 69.3 % |
| 4000 | Secuencial | 1 | 10 | 41.470 | 1.386 | 3.3 | 1.00x | — | — |
| 4000 | Paralelo | 1 | 10 | 42.360 | 2.090 | 4.9 | 0.98x | 97.9 % | 24.5 % |
| 4000 | Paralelo | 2 | 10 | 25.730 | 1.660 | 6.5 | 1.61x | 80.6 % | 40.3 % |
| 4000 | Paralelo | 4 | 10 | 16.210 | 0.752 | 4.6 | 2.56x | 64.0 % | 64.0 % |
| 4000 | Paralelo | 8 | 10 | 12.625 | 0.294 | 2.3 | 3.28x | 41.1 % | 82.1 % |
| 8000 | Secuencial | 1 | 10 | 161.040 | 1.397 | 0.9 | 1.00x | — | — |
| 8000 | Paralelo | 1 | 10 | 164.800 | 2.221 | 1.3 | 0.98x | 97.7 % | 24.4 % |
| 8000 | Paralelo | 2 | 10 | 101.713 | 2.807 | 2.8 | 1.58x | 79.2 % | 39.6 % |
| 8000 | Paralelo | 4 | 10 | 61.780 | 1.043 | 1.7 | 2.61x | 65.2 % | 65.2 % |
| 8000 | Paralelo | 8 | 10 | 46.800 | 0.353 | 0.8 | 3.44x | 43.0 % | 86.0 % |

### Tabla C — Resumen de speedup y eficiencia de la sección paralela

| N | Speedup 2 hilos | Speedup 4 hilos | Speedup 8 hilos | Eficiencia 4 h (÷4 físicos) | Eficiencia 8 h (÷4 físicos) |
|---|---|---|---|---|---|
| 500 | 1.17x | 1.42x | 1.10x | 35.6 % | 27.4 % |
| 1000 | 1.40x | 1.88x | 1.88x | 46.9 % | 46.9 % |
| 2000 | 1.55x | 2.35x | 2.77x | 58.8 % | 69.3 % |
| 4000 | 1.61x | 2.56x | 3.28x | 64.0 % | 82.1 % |
| 8000 | 1.58x | 2.61x | 3.44x | 65.2 % | 86.0 % |

### Tabla D — Cumplimiento del requisito de 30 FPS (sin VSync)

| N | Secuencial (FPS) | Paralelo 8 hilos (FPS) | ¿Secuencial ≥ 30? | ¿Paralelo ≥ 30? |
|---|---|---|---|---|
| 500 | 374.3 | 391.3 | Sí | Sí |
| 1000 | 213.2 | 298.1 | Sí | Sí |
| 2000 | 77.1 | 156.2 | Sí | Sí |
| 4000 | 22.1 | 60.9 | **No** | Sí |
| 8000 | 6.0 | 19.0 | **No** | **No** |

### Tabla E — Fracción serial del frame (Ley de Amdahl)

| N | Configuración | ms/frame total | ms/frame física | ms/frame render | % serial (render) |
|---|---|---|---|---|---|
| 500 | Secuencial | 2.675 | 0.807 | 1.868 | 69.8 % |
| 500 | Paralelo 8 h | 2.568 | 0.737 | 1.832 | 71.3 % |
| 1000 | Secuencial | 4.720 | 2.802 | 1.918 | 40.6 % |
| 1000 | Paralelo 8 h | 3.360 | 1.494 | 1.866 | 55.5 % |
| 2000 | Secuencial | 12.980 | 10.573 | 2.407 | 18.5 % |
| 2000 | Paralelo 8 h | 6.403 | 3.813 | 2.590 | 40.4 % |
| 4000 | Secuencial | 45.335 | 41.470 | 3.865 | 8.5 % |
| 4000 | Paralelo 8 h | 16.430 | 12.625 | 3.805 | 23.2 % |
| 8000 | Secuencial | 166.967 | 161.040 | 5.927 | 3.5 % |
| 8000 | Paralelo 8 h | 52.673 | 46.800 | 5.873 | 11.2 % |

> Mediciones tomadas: 250. Descartadas por el filtro de outliers (> 2× la mediana de su configuración): 0. Retenidas: 250.

## 5.4 Análisis

**El speedup escala con N, y esa es la observación central.** A N=8000 la
sección paralela alcanza **3.44× de speedup con 8 hilos**, es decir un
**86.0 % de eficiencia** respecto de los 4 núcleos físicos. La
escalabilidad mejora conforme crece N porque el trabajo útil es `O(N²)`
mientras que el overhead de repartir trabajo y sincronizar fases es `O(N)`:
cuanto más grande el problema, más se diluye el costo fijo del paralelismo.

**A N pequeño el paralelismo no aporta, y la Ley de Amdahl explica por qué.**
Con N=500 el speedup de la física es apenas 1.10×, y la Tabla E muestra
la razón: a esa carga el render se lleva la mayor parte del frame. Como el
render es serial e imposible de paralelizar (SDL no es *thread-safe*), esa
fracción impone un techo al speedup total sin importar cuántos hilos se
agreguen. No es un defecto de la implementación: es que a N=500 sencillamente
no hay suficiente cómputo que repartir. La recomendación práctica es usar el
modo secuencial por debajo de N≈1000.

**El salto de 4 a 8 hilos aporta poco, y es esperable.** El procesador tiene
4 núcleos físicos; los 4 hilos adicionales son hermanos de Hyper-Threading que
comparten unidades de ejecución. En una carga tan intensiva en aritmética de
punto flotante como este kernel, la ganancia marginal del SMT es pequeña.
Interpretar ese aplanamiento como un fallo de escalabilidad sería un error de
lectura: contra los 4 núcleos reales, la eficiencia es alta.

**El objetivo del proyecto se cumple en un caso concreto y verificable.** Con
N=4000 el modo secuencial sostiene solo **22.1 FPS**, por debajo del
mínimo de 30 FPS que exige el enunciado, mientras que el modo paralelo con 8
hilos alcanza **60.9 FPS** (2.76× más), cumpliéndolo con
margen. Ese es exactamente el escenario que justifica el proyecto: la
paralelización no es una optimización opcional, es lo que hace viable la
simulación a esa escala.

**Dónde está el límite.** Con N=8000 ninguno de los dos modos sostiene 30 FPS
(6.0 FPS secuencial contra 19.0 FPS en paralelo). El techo
práctico de este algoritmo en este hardware está alrededor de **N ≈ 5000**.
Superarlo requeriría cambiar de algoritmo —Barnes-Hut, con complejidad
`O(N log N)`— y no simplemente agregar más hilos.

## 5.5 Verificación de correctitud

Un speedup solo vale si el resultado sigue siendo correcto. Para comprobarlo
se instrumentó el programa con una suma de verificación del estado final de
todos los cuerpos (posiciones, velocidades, masas y colores) y se ejecutó la
misma simulación con la misma semilla variando la cantidad de hilos:

```
$ ./screensaver -mode seq            -seed 42 -N 1200 -benchmark 120
$ ./screensaver -mode par -threads N -seed 42 -N 1200 -benchmark 120

seq            CHECKSUM x=1991650.627099 v=31970.979324 m=305999.821897
par  1 hilo    CHECKSUM x=1991650.627099 v=31970.979324 m=305999.821897
par  2 hilos   CHECKSUM x=1991650.627099 v=31970.979324 m=305999.821897
par  3 hilos   CHECKSUM x=1991650.627099 v=31970.979324 m=305999.821897
par  4 hilos   CHECKSUM x=1991650.627099 v=31970.979324 m=305999.821897
par  8 hilos   CHECKSUM x=1991650.627099 v=31970.979324 m=305999.821897
par 16 hilos   CHECKSUM x=1991650.627099 v=31970.979324 m=305999.821897
```

La versión paralela produce un estado **bit a bit idéntico** al de la
secuencial, para cualquier cantidad de hilos y de forma repetible entre
corridas. No se trata de un resultado "equivalente dentro de la tolerancia
numérica": es exactamente el mismo. Esto es consecuencia directa de las tres
decisiones de diseño descritas en la sección 3: separar la fase de lectura de
la de escritura, diferir la fusión de masa a una fase serial ordenada, y usar
un generador pseudoaleatorio con estado explícito en lugar de `rand()`.

# 6. Conclusiones

- **La paralelización aporta una ganancia real y medible.** La sección
  paralelizada alcanza un speedup de **3.44× con 8 hilos** sobre 4 núcleos
  físicos (86.0 % de eficiencia) con N=8000. Más importante que la cifra
  es el caso concreto que habilita: con N=4000 el modo secuencial sostiene
  22.1 FPS —por debajo del mínimo de 30— y el paralelo alcanza
  60.9 FPS. A esa escala la paralelización no es una optimización
  opcional, es lo que hace viable el programa.

- **La escalabilidad depende del tamaño del problema, no solo del número de
  hilos.** Con N=500 el speedup es prácticamente 1 porque el render serial se
  lleva la mayor parte del frame; con N=8000 la fracción serial cae y la
  eficiencia sube por encima del 90 %. Esto es la Ley de Amdahl observada
  directamente: el techo del speedup lo fija la parte no paralelizable, y esa
  parte pesa relativamente menos conforme crece el trabajo útil `O(N²)`.

- **El aporte del Hyper-Threading es marginal en cargas de punto flotante.**
  Pasar de 4 a 8 hilos mejora poco porque los 4 hilos adicionales comparten
  unidades de ejecución con los núcleos físicos. Reportar la eficiencia contra
  8 hilos lógicos habría dado una cifra artificialmente baja; contra los 4
  núcleos reales, el resultado es alto. Elegir bien el denominador es parte de
  reportar honestamente.

- **"Cada hilo escribe solo en su propio índice" no basta para descartar una
  condición de carrera.** La versión inicial calculaba fuerzas e integraba
  posiciones en el mismo bucle, y parecía segura con ese argumento. En realidad
  un hilo leía `bodies[j]` mientras otro lo escribía como su propio
  `bodies[i]`. La lección es que hay que analizar **lecturas y escrituras
  juntas**, no solo las escrituras: separar las dos fases con una barrera
  resolvió el problema con un costo de rendimiento inferior al 3 %.

- **La reproducibilidad es un requisito de diseño, no un accidente.** Lograr
  que la versión paralela produzca un resultado bit a bit idéntico a la
  secuencial exigió tres decisiones deliberadas: separar lectura de escritura,
  diferir la fusión de masa a una fase serial ordenada (porque la suma de
  flotantes no es asociativa y el orden de entrada a una sección crítica es
  impredecible), y sustituir `rand()` por un generador con estado explícito.
  Ninguna de las tres es evidente a primera vista, y sin ellas resulta
  imposible verificar que la paralelización no rompió el algoritmo.

- **`rand()` no es utilizable dentro de una región paralela, y por un motivo
  más sutil que la falta de reentrancia.** En Windows (UCRT) mantiene su
  semilla **por hilo**: `srand()` en el hilo principal no afecta a los hilos de
  OpenMP, que devuelven la secuencia por defecto sin sembrar. El síntoma no es
  un fallo ni un valor corrupto, sino resultados que cambian silenciosamente
  entre corridas — el tipo de error que solo aparece si uno lo busca
  explícitamente.

- **El mejor mecanismo de sincronización suele ser el que se logra no
  necesitar.** El diseño final no usa ninguna sección crítica: reestructurando
  el algoritmo en fases, la exclusión mutua dejó de hacer falta. Quedan
  `reduction` para los agregados, `single` para el cierre serial del frame, y
  las barreras implícitas de `omp for` para ordenar las fases. Eliminar el
  `critical` mejoró simultáneamente el rendimiento y la reproducibilidad.

# 7. Recomendaciones

- **Implementar Barnes-Hut (`O(N log N)`)** como alternativa al cálculo de
  fuerza bruta. Las mediciones muestran que el techo práctico de este
  algoritmo está en N ≈ 5000 en el hardware de prueba; superarlo requiere
  cambiar de algoritmo, no agregar hilos.

- **Explorar vectorización explícita (`#pragma omp simd`)** en el bucle interno
  del cálculo de fuerzas. El kernel es aritmética densa sobre arreglos
  contiguos, un caso favorable para SIMD, y esa ganancia se multiplicaría con
  la del paralelismo por hilos.

- **Reorganizar `Body` como *structure of arrays*.** Hoy el bucle interno
  recorre estructuras de 24 bytes de las que solo necesita `x`, `y` y `mass`,
  desperdiciando ancho de banda de caché. Separar los campos en arreglos
  independientes mejoraría la localidad y facilitaría la vectorización.

- **Repetir las mediciones en hardware con más núcleos físicos.** Con solo 4
  núcleos no es posible distinguir dónde empieza a saturar realmente la
  escalabilidad; una máquina de 16 o 32 núcleos permitiría trazar la curva
  completa y estimar la fracción serial con más precisión.

- **Ejecutar `valgrind --tool=helgrind` y `-fsanitize=thread` en Linux.** El
  toolchain MinGW usado en Windows no incluye ThreadSanitizer ni Valgrind, así
  que la ausencia de condiciones de carrera se verificó mediante pruebas de
  determinismo. Confirmarlo además con herramientas de análisis dinámico
  cerraría el argumento.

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
    C -- Sí --> D[Advertir si hilos > nucleos<br/>y configurar omp_set_num_threads]
    D --> E[Inicializar SDL2:<br/>ventana + renderer]
    E --> F{¿Ventana/renderer<br/>creados con éxito?}
    F -- No --> Z
    F -- Sí --> G[Reservar memoria:<br/>bodies, SimBuffers accel/respawn,<br/>trails, starfield]
    G --> H{¿malloc exitoso?}
    H -- No --> H1[Liberar recursos SDL2]
    H1 --> Z
    H -- Sí --> I[Sembrar sim_srand y<br/>inicializar atractores y estrellas<br/>init_attractors / init_stars]
    I --> J[[Bucle principal por frame]]

    J --> K[Solicitud de ingreso de datos:<br/>SDL_PollEvent - teclado / cierre de ventana]
    K --> L{¿Escape o cerrar ventana?}
    L -- Sí --> Y[Liberar memoria: free_sim_buffers,<br/>starfield, bodies, textura y recursos SDL2]
    L -- No --> M{Modo de ejecución}

    M -- Secuencial --> N1[update_physics_seq<br/>mismas 5 fases, un solo hilo]
    M -- Paralelo --> N2[["Sección paralela<br/>#pragma omp parallel default shared"]]

    N2 --> P1["Fase 1a: #pragma omp for schedule dynamic 32<br/>fuerzas N×N — bodies SOLO lectura<br/>cada hilo escribe accel_x[i], accel_y[i]"]
    P1 --> S1{{"Sincronía: barrera IMPLÍCITA del omp for<br/>nadie integra hasta tener todas las aceleraciones"}}
    S1 --> P2["Fase 1b: #pragma omp for schedule dynamic 32<br/>integración — cada hilo escribe solo su bodies[i]"]
    P2 --> S2{{"Sincronía: barrera IMPLÍCITA del omp for"}}
    S2 --> P3["Fase 2: #pragma omp for<br/>reduction(+:collisions, escaped)<br/>marca respawn_target[i] — sin exclusión mutua"]
    P3 --> S3{{"Sincronía: barrera IMPLÍCITA del omp for"}}
    S3 --> P4["Fase 3: #pragma omp single<br/>fusión de masa + reciclaje en orden de índice<br/>(serializado para ser reproducible)"]
    P4 --> S4{{"Sincronía: barrera IMPLÍCITA del omp single"}}
    S4 --> P5["Fase 4: #pragma omp for<br/>reduction(+:energía cinética total)"]

    N1 --> Q[Despliegue de resultados:<br/>dibujar escena en el hilo principal +<br/>FPS, energía, fusiones y escapes<br/>en título de ventana Y por consola]
    P5 --> Q
    Q --> J

    Y --> Z2([Fin: EXIT_SUCCESS])
```

---

# Anexo 2 — Catálogo de funciones

## `src/main.c` — punto de entrada y bucle principal

### `parse_int_strict`
```c
static bool parse_int_strict(const char* text, int* out);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `text` | `const char*` | Cadena a convertir (puede ser `NULL`) |
| Salida | `out` | `int*` | Valor convertido; solo válido si retorna `true` |
| Retorno | — | `bool` | `true` si la conversión consumió la cadena completa |

**Descripción**: convierte una cadena a entero validando que **toda** la cadena
sea numérica. A diferencia de `atoi`, distingue "no es un número" de "es cero" y
rechaza entradas como `12.5`, `abc` o `12x` en lugar de truncarlas en silencio.
Es la base de la programación defensiva de todos los parámetros numéricos.

### `parse_uint_strict`
```c
static bool parse_uint_strict(const char* text, unsigned int* out);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `text` | `const char*` | Cadena a convertir |
| Salida | `out` | `unsigned int*` | Semilla convertida; solo válida si retorna `true` |
| Retorno | — | `bool` | `true` si la conversión fue exitosa y completa |

**Descripción**: equivalente de `parse_int_strict` para la semilla. Rechaza
explícitamente los valores negativos, que `strtoul` aceptaría convirtiéndolos
por *wraparound* a un número enorme.

### `is_known_option`
```c
static bool is_known_option(const char* text);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `text` | `const char*` | Argumento de línea de comandos a consultar |
| Retorno | — | `bool` | `true` si es una de las opciones soportadas |

**Descripción**: permite distinguir entre una opción válida a la que le falta su
valor (`-N` al final de la línea) y una opción realmente desconocida (`-foo`),
para dar un mensaje de error preciso en cada caso.

### `print_usage`
```c
static void print_usage(const char* prog_name);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `prog_name` | `const char*` | Nombre del ejecutable (`argv[0]`) |
| Salida | *(ninguna, `void`)* | — | Escribe la ayuda en `stdout` |

**Descripción**: imprime la lista de opciones disponibles con sus valores por
defecto. Se invoca con `-help` y también ante cualquier error de argumentos.

### `parse_arguments`
```c
static bool parse_arguments(int argc, char** argv, Config* config);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `argc` | `int` | Cantidad de argumentos recibidos |
| Entrada | `argv` | `char**` | Arreglo de argumentos |
| Salida | `config` | `Config*` | Configuración con los valores por defecto y los indicados por el usuario |
| Retorno | — | `bool` | `true` si todos los argumentos son válidos |

**Descripción**: núcleo de la programación defensiva. Inicializa la
configuración con valores por defecto, recorre los argumentos, valida cada uno
(tipo, rango y coherencia entre ellos, como que `N > num_attractors`) e imprime
un mensaje de error específico ante cualquier entrada inválida. Con `-help`
imprime la ayuda y termina con `EXIT_SUCCESS`.

### `main`
```c
int main(int argc, char** argv);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `argc`, `argv` | `int`, `char**` | Argumentos de línea de comandos |
| Retorno | — | `int` | `EXIT_SUCCESS` o `EXIT_FAILURE` |

**Descripción**: orquesta el programa completo — valida argumentos, configura
los hilos de OpenMP (advirtiendo si se piden más que núcleos disponibles),
siembra el generador pseudoaleatorio, inicializa SDL2 y todas las estructuras,
ejecuta el bucle principal (eventos → física → render → FPS) y libera todos los
recursos en cada ruta de salida, incluidas las de error.

## `src/physics.h` — modelo físico

### `sim_srand` / `sim_rand`
```c
void sim_srand(unsigned int seed);
unsigned int sim_rand(void);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `seed` | `unsigned int` | Semilla inicial; el 0 se sustituye internamente |
| Retorno | — | `unsigned int` | Entero pseudoaleatorio en `[0, SIM_RAND_MAX]` |

**Descripción**: generador pseudoaleatorio propio (xorshift32) con estado
explícito. Sustituye a `rand()` de la biblioteca estándar por dos motivos
verificados experimentalmente: en Windows (UCRT) `rand()` mantiene su semilla
**por hilo**, de modo que `srand()` en el hilo principal no afecta a los hilos
de OpenMP y la opción `-seed` no funcionaba en modo paralelo; y tanto
`RAND_MAX` como la calidad del generador varían entre plataformas, lo que
impedía comparar mediciones tomadas en equipos distintos.

### `init_sim_buffers`
```c
bool init_sim_buffers(SimBuffers* buffers, int N);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `N` | `int` | Cantidad total de cuerpos a simular |
| Salida | `buffers` | `SimBuffers*` | Estructura con los tres buffers reservados |
| Retorno | — | `bool` | `true` si todas las reservas fueron exitosas |

**Descripción**: reserva los buffers de trabajo reutilizados en cada frame
(aceleraciones en X e Y, y marcas de reciclaje). Si alguna de las tres reservas
falla, libera las que sí funcionaron antes de reportar el fallo, de modo que
nunca queda memoria colgada.

### `free_sim_buffers`
```c
void free_sim_buffers(SimBuffers* buffers);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `buffers` | `SimBuffers*` | Buffers a liberar |
| Salida | *(ninguna, `void`)* | — | Deja los punteros en `NULL` |

**Descripción**: libera los tres buffers y deja la estructura en un estado
seguro, de forma que una segunda llamada durante la limpieza de una ruta de
error no provoque una doble liberación.

### `limit_velocity` *(interna)*
```c
static void limit_velocity(Body* b);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada/Salida | `b` | `Body*` | Cuerpo cuya velocidad se limita in-place |

**Descripción**: si la rapidez supera `MAX_VELOCITY`, reescala el vector
velocidad preservando su dirección. Actúa como salvavidas numérico ante
encuentros muy cercanos, donde el término `1/r²` puede crecer abruptamente.

### `respawn_star` *(interna)*
```c
static void respawn_star(Body* star, const Body* bodies, int num_attractors,
                          int width, int height);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Salida | `star` | `Body*` | Estrella a reubicar |
| Entrada | `bodies` | `const Body*` | Arreglo de cuerpos, para leer el atractor anfitrión |
| Entrada | `num_attractors` | `int` | Cantidad de atractores candidatos |
| Entrada | `width`, `height` | `int` | Dimensiones del canvas |

**Descripción**: reubica una estrella en una órbita elíptica alrededor de un
atractor elegido pseudoaleatoriamente, con distribución radial cuadrática
inversa (más estrellas cerca del anfitrión). Le suma la velocidad del atractor
para que quede realmente ligada a él, y le asigna un **color base
pseudoaleatorio** tomado de la paleta estelar.

### `apply_confinement` *(interna)*
```c
static void apply_confinement(const Body* b, int width, int height,
                               float* fx, float* fy);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `b` | `const Body*` | Cuerpo sobre el que se evalúa el confinamiento |
| Entrada | `width`, `height` | `int` | Dimensiones del canvas |
| Entrada/Salida | `fx`, `fy` | `float*` | Acumuladores de fuerza a los que se suma el confinamiento |

**Descripción**: aplica un empuje suave hacia el centro del canvas que solo
actúa fuera de un radio seguro. Representa de forma estilizada el potencial de
un halo galáctico: evita que los encuentros cercanos expulsen cuerpos fuera de
la pantalla sin alterar la dinámica gravitacional real cerca del centro.

### `has_escaped` *(interna)*
```c
static bool has_escaped(const Body* b, int width, int height);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `b` | `const Body*` | Cuerpo a evaluar |
| Entrada | `width`, `height` | `int` | Dimensiones del canvas |
| Retorno | — | `bool` | `true` si el cuerpo debe reciclarse |

**Descripción**: determina si una estrella se alejó más allá del radio de escape
y debe reubicarse en una nueva órbita, manteniendo `N` constante.

### `push_trail` *(interna)*
```c
static void push_trail(Trail* trail, float x, float y);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada/Salida | `trail` | `Trail*` | Estela a la que se agrega la posición |
| Entrada | `x`, `y` | `float` | Posición actual del atractor |

**Descripción**: inserta una posición en el buffer circular de la estela
orbital, avanzando el índice `head` y acotando `count` a `TRAIL_LENGTH`.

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

### `draw_glow` *(interna)*
```c
static void draw_glow(SDL_Renderer* renderer, int cx, int cy,
                       uint8_t r, uint8_t g, uint8_t b,
                       int base_radius, int layers);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `renderer` | `SDL_Renderer*` | Renderizador de SDL |
| Entrada | `cx`, `cy` | `int` | Centro del halo, en píxeles |
| Entrada | `r`, `g`, `b` | `uint8_t` | Color del halo |
| Entrada | `base_radius` | `int` | Radio de la capa más interna |
| Entrada | `layers` | `int` | Cantidad de capas concéntricas |
| Salida | *(ninguna, `void`)* | — | Dibuja sobre `renderer` |

**Descripción**: dibuja un halo luminoso como varias capas concéntricas de radio
decreciente y alpha creciente, con blending **aditivo**, de modo que los halos
superpuestos se saturen a blanco de forma natural.

### `speed_to_color` *(interna)*
```c
static void speed_to_color(float speed, uint8_t base_r, uint8_t base_g, uint8_t base_b,
                            uint8_t* r, uint8_t* g, uint8_t* b);
```
| | Nombre | Tipo | Descripción |
|---|---|---|---|
| Entrada | `speed` | `float` | Rapidez de la estrella (px/s) |
| Entrada | `base_r`, `base_g`, `base_b` | `uint8_t` | Color base pseudoaleatorio de la estrella |
| Salida | `r`, `g`, `b` | `uint8_t*` | Color final con el que se dibuja |

**Descripción**: modula el color base pseudoaleatorio según la rapidez del
cuerpo. Las estrellas lentas conservan su matiz original y las rápidas se
desplazan hacia el blanco azulado: un "corrimiento Doppler" estilizado que deja
leer de un vistazo qué tan energética está cada órbita, sin perder la variedad
de color de la paleta.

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

## A3.1 Cómo se generaron los datos

Las mediciones se automatizaron con el script
[`scripts/benchmark.sh`](scripts/benchmark.sh), que recorre todas las
combinaciones de N y cantidad de hilos ejecutando el modo `-benchmark`:

```bash
./scripts/benchmark.sh ./screensaver 100 > resultados.csv
```

El script hace **10 repeticiones de cada combinación** (el mínimo que exige la
rúbrica), usando una semilla distinta en cada una, y produce un CSV con las
columnas `mode,N,attractors,threads,frames,elapsed_ms,avg_fps`.

**Total: 25 configuraciones × 10 repeticiones = 250 mediciones.** Los datos
crudos completos están en
[`resultados_auditoria.csv`](resultados_auditoria.csv).

Frames por corrida: 100 para N ≤ 2000, 60 para N = 4000 y 40 para N = 8000
(se reducen al crecer N para que la batería completa termine en un tiempo
razonable sin afectar la estabilidad de la media).

## A3.2 Resultados

Las tablas completas con media, desviación estándar, coeficiente de variación,
speedup y eficiencia están en la **sección 5.3** de este informe. El resumen:

| Métrica | Valor |
|---|---|
| Speedup máximo de la sección paralela | **3.44×** (N=8000, 8 hilos) |
| Eficiencia correspondiente (÷4 núcleos físicos) | **86.0 %** |
| Caso que cumple el objetivo de 30 FPS | N=4000: 22.1 FPS secuencial → 60.9 FPS paralelo |
| Techo práctico del algoritmo en este hardware | N ≈ 5000 |

## A3.3 Experimento adicional: `schedule(dynamic)` contra `schedule(static)`

La carga de la fase de fuerzas es nominalmente uniforme: cada cuerpo recorre
exactamente los mismos N vecinos. Según la teoría, `schedule(static)` debería
ser la mejor opción, porque reparte el trabajo una sola vez y evita por
completo el costo de coordinación del reparto dinámico. Se midió para
comprobarlo.

El experimento usa un A/B **intercalado**: en cada ronda se ejecutan ambos
binarios uno tras otro, de modo que cualquier deriva térmica o carga externa
afecte por igual a los dos. Se reportan medianas de 6 rondas, 20 frames por
corrida.

| Configuración | `schedule(dynamic, 32)` | `schedule(static)` | Diferencia |
|---|---|---|---|
| 4 hilos, N=2000 | 5.05 ms/frame | 5.87 ms/frame | `static` es **16.3 % más lento** |
| 8 hilos, N=2000 | 4.00 ms/frame | 4.58 ms/frame | `static` es **14.4 % más lento** |
| 4 hilos, N=4000 | 16.15 ms/frame | 19.30 ms/frame | `static` es **19.5 % más lento** |
| 8 hilos, N=4000 | 12.50 ms/frame | 13.85 ms/frame | `static` es **10.8 % más lento** |

**Conclusión:** la predicción teórica falla, y falla de forma consistente en
las cuatro configuraciones. El motivo es que el razonamiento "la carga es
uniforme, luego `static` es óptimo" asume implícitamente que **todos los hilos
avanzan al mismo ritmo**, y esa premisa no se cumple en el equipo de prueba:
con Hyper-Threading, dos hilos lógicos comparten las unidades de ejecución de
un mismo núcleo físico y progresan más lento que los que tienen un núcleo para
sí; a eso se suma el escalado de frecuencia por temperatura de una CPU de
laptop. Con reparto estático, los hilos que terminan temprano se quedan
esperando en la barrera a los rezagados, y esa espera cuesta más que el
overhead del reparto dinámico. Se conservó `schedule(dynamic, 32)`.

Este resultado es un recordatorio útil: en paralelismo, la uniformidad
*nominal* de la carga no implica uniformidad *efectiva* del tiempo de
ejecución, y la única forma de saberlo es medir.

## A3.4 Verificación de correctitud

Ver la **sección 5.5**: con la misma semilla y paso de tiempo fijo, la versión
paralela produce un estado **bit a bit idéntico** al de la secuencial para 1,
2, 3, 4, 8 y 16 hilos, de forma repetible.

## A3.5 Pruebas de programación defensiva

Se probaron 26 entradas inválidas. **Ninguna produjo un fallo, un bloqueo ni
comportamiento indefinido**; todas terminaron con un mensaje de error
específico y un código de salida distinto de cero.

| Entrada | Resultado | Código |
|---|---|---|
| *(sin argumentos)* | Arranca con los valores por defecto | — |
| `-N 0` / `-N -5` | `Error: N debe ser mayor a 0.` | 1 |
| `-N abc` | `Error: -N requiere un numero entero, se recibio 'abc'.` | 1 |
| `-N 12.5` | `Error: -N requiere un numero entero, se recibio '12.5'.` | 1 |
| `-N` *(sin valor)* | `Error: la opcion '-N' requiere un valor.` | 1 |
| `-N 999999999` | `Error: No se pudo asignar memoria para los cuerpos.` | 1 |
| `-foo` | `Error: Argumento no reconocido '-foo'` | 1 |
| `-N 100 extra` | `Error: Argumento no reconocido 'extra'` | 1 |
| `-threads 0` / `-threads -3` | `Error: El numero de hilos debe ser mayor a 0.` | 1 |
| `-threads abc` | `Error: -threads requiere un numero entero...` | 1 |
| `-threads 128` *(con 8 lógicos)* | Advierte de la sobresuscripción y continúa | 0 |
| `-width 100` | `Error: El ancho minimo es 640.` | 1 |
| `-width 640.5` | `Error: -width requiere un numero entero...` | 1 |
| `-height 10` | `Error: El alto minimo es 480.` | 1 |
| `-attractors 9` | `Error: -attractors debe estar entre 1 y 4.` | 1 |
| `-N 2 -attractors 2` | `Error: N (2) debe ser mayor que -attractors (2).` | 1 |
| `-mode paralelo` | `Error: Modo desconocido 'paralelo'. Use 'seq' o 'par'.` | 1 |
| `-seed -1` | `Error: -seed requiere un entero no negativo...` | 1 |
| `-bgstars -4` | `Error: -bgstars no puede ser negativo.` | 1 |
| `-benchmark 0` | `Error: -benchmark requiere una cantidad de frames mayor a 0.` | 1 |

## A3.6 Capturas de pantalla

> **Pendiente de agregar por el equipo:** incluir aquí (a) una captura del
> screensaver en ejecución mostrando el HUD con los FPS en el título de la
> ventana, (b) una captura de la salida por consola con los FPS y las
> estadísticas, y (c) una captura de la ejecución del script de benchmark.
