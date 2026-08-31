#ifndef PHYSICS_H
#define PHYSICS_H

#include <stdint.h>
#include <stdbool.h>

// Cantidad máxima de atractores (agujeros negros) soportados por la simulación.
#define MAX_ATTRACTORS 4

// Longitud del historial de posiciones usado para dibujar la estela orbital
// de cada atractor (ver Trail más abajo).
#define TRAIL_LENGTH 60

// Estructura que representa un cuerpo en la simulación N-Cuerpos.
// Los primeros `num_attractors` elementos de un arreglo de Body son
// "atractores" (agujeros negros, masivos); el resto son "estrellas" (masa
// pequeña). Ambos tipos participan del mismo cálculo gravitacional N x N,
// por lo que los atractores también se atraen entre sí (sistema binario o
// trinario caótico) en vez de permanecer fijos.
typedef struct {
    float x, y;       // Posición en 2D (píxeles)
    float vx, vy;     // Velocidad en 2D (píxeles / segundo)
    float mass;       // Masa del cuerpo (unidades arbitrarias de simulación)
    uint8_t r, g, b;  // Color base (RGB) usado al renderizar
} Body;

// Historial circular de posiciones de un atractor, usado únicamente para
// dibujar su trayectoria orbital (estela) en pantalla.
typedef struct {
    float x[TRAIL_LENGTH];
    float y[TRAIL_LENGTH];
    int head;   // Índice donde se escribirá la próxima posición
    int count;  // Cantidad de posiciones válidas almacenadas (<= TRAIL_LENGTH)
} Trail;

// Estadísticas agregadas de un paso de simulación, calculadas con mecanismos
// de sincronización (`reduction`) y usadas para el HUD.
typedef struct {
    float total_kinetic_energy; // Suma de 0.5 * m * v^2 de todos los cuerpos
    int collisions_this_frame;  // Estrellas absorbidas por un atractor en este frame
    int escaped_this_frame;     // Estrellas recicladas por salir demasiado lejos del canvas
} SimStats;

// Buffers de trabajo reutilizados en cada paso de simulación. Se reservan una
// sola vez al inicio del programa (no por frame) y son propiedad del llamador.
//
// Existen por una razón de correctitud, no de rendimiento: el cálculo de
// fuerzas debe leer el estado del frame SIN que nadie lo esté modificando al
// mismo tiempo. Guardando primero las aceleraciones aquí, la fase de lectura
// (N x N) y la de escritura (integración) quedan separadas por una barrera,
// lo que elimina la condición de carrera lectura/escritura sobre `bodies[]`
// y hace que la versión paralela produzca exactamente el mismo resultado que
// la secuencial.

// Valores posibles de SimBuffers.respawn_target para una estrella i:
//   RESPAWN_NONE                    -> la estrella sigue su curso
//   1 .. MAX_ATTRACTORS             -> fue absorbida por el atractor (valor - 1)
//   RESPAWN_ESCAPED                 -> se alejó demasiado y hay que reciclarla
#define RESPAWN_NONE    0
#define RESPAWN_ESCAPED 255

typedef struct {
    float* accel_x;               // Aceleración en X de cada cuerpo, para este frame
    float* accel_y;               // Aceleración en Y de cada cuerpo, para este frame
    unsigned char* respawn_target; // Qué hacer con cada estrella al cerrar el frame
    int capacity;                 // Cantidad de cuerpos para la que se reservaron los buffers
} SimBuffers;

// Valor máximo que puede devolver sim_rand(), análogo a RAND_MAX.
#define SIM_RAND_MAX 0x7FFFFFFFu

/**
 * Siembra el generador pseudoaleatorio propio de la simulación.
 *
 * La simulación NO usa rand() de la biblioteca estándar. En Windows (UCRT)
 * rand() mantiene su semilla POR HILO: srand() en el hilo principal no afecta
 * a los hilos que crea OpenMP, así que el resultado dependía de qué hilo
 * ejecutara cada sección y la opción -seed no era reproducible en modo
 * paralelo. Con un generador propio y explícito la simulación es reproducible
 * en cualquier sistema operativo y para cualquier cantidad de hilos.
 *
 * @param seed Semilla inicial (cualquier valor; el 0 se reemplaza internamente
 *             porque el algoritmo xorshift no admite estado cero).
 */
void sim_srand(unsigned int seed);

/**
 * Devuelve el siguiente entero pseudoaleatorio de la secuencia.
 * No es reentrante: debe llamarse desde un solo hilo a la vez (en la versión
 * paralela solo se usa dentro de la sección `omp single`).
 * @return Entero pseudoaleatorio en el rango [0, SIM_RAND_MAX].
 */
unsigned int sim_rand(void);

/**
 * Reserva los buffers de trabajo de la simulación para `N` cuerpos.
 * @param buffers Salida: estructura a inicializar (queda en ceros si falla).
 * @param N Cantidad total de cuerpos que se simularán.
 * @return true si todas las reservas fueron exitosas; false si faltó memoria
 *         (en ese caso no queda nada reservado, no hace falta liberar).
 */
bool init_sim_buffers(SimBuffers* buffers, int N);

/**
 * Libera los buffers de trabajo de la simulación y deja la estructura en un
 * estado seguro (punteros nulos), de modo que llamarla dos veces no cause
 * una doble liberación.
 * @param buffers Buffers a liberar.
 */
void free_sim_buffers(SimBuffers* buffers);

/**
 * Inicializa un atractor en índice `index`, colocándolo en órbita circular
 * alrededor del centro de masa del sistema de atractores (si hay más de
 * uno) para producir un sistema binario/trinario físicamente plausible.
 * @param bodies Arreglo de cuerpos.
 * @param index Índice del atractor a inicializar (0..num_attractors-1).
 * @param num_attractors Cantidad total de atractores del sistema.
 * @param width Ancho del canvas.
 * @param height Alto del canvas.
 */
void init_attractors(Body* bodies, int num_attractors, int width, int height);

/**
 * Inicializa el arreglo de estrellas (índices [num_attractors, N)) en
 * órbitas elípticas alrededor de un atractor elegido pseudoaleatoriamente.
 * @param bodies Arreglo de cuerpos (ya con los atractores inicializados).
 * @param N Cantidad total de cuerpos (atractores + estrellas).
 * @param num_attractors Cantidad de atractores al inicio del arreglo.
 * @param width Ancho del canvas.
 * @param height Alto del canvas.
 */
void init_stars(Body* bodies, int N, int num_attractors, int width, int height);

/**
 * Inicializa las estelas orbitales de los atractores (buffers vacíos).
 * @param trails Arreglo de estelas, tamaño >= num_attractors.
 * @param num_attractors Cantidad de atractores.
 */
void init_trails(Trail* trails, int num_attractors);

/**
 * Actualiza la física de todos los cuerpos de forma secuencial: integra
 * fuerzas gravitacionales N x N, detecta colisiones estrella-atractor
 * (con fusión de masa) y recicla estrellas absorbidas o que escapan del
 * canvas. Calcula además la energía cinética total del sistema.
 * @param bodies Arreglo de cuerpos.
 * @param N Cantidad total de cuerpos.
 * @param num_attractors Cantidad de atractores (índices [0, num_attractors)).
 * @param dt Delta de tiempo del frame, en segundos.
 * @param width Ancho del canvas (para confinamiento y reciclaje de estrellas).
 * @param height Alto del canvas.
 * @param trails Estelas de los atractores, actualizadas in-place.
 * @param stats Salida: estadísticas del frame (energía, colisiones).
 * @param buffers Buffers de trabajo (aceleraciones y marcas de reciclaje),
 *                reservados previamente con init_sim_buffers para al menos N.
 */
void update_physics_seq(Body* bodies, int N, int num_attractors, float dt,
                         int width, int height, Trail* trails, SimStats* stats,
                         SimBuffers* buffers);

/**
 * Versión paralela (OpenMP) de update_physics_seq. Usa una única región
 * `#pragma omp parallel` dividida en 5 fases, separadas por las barreras
 * implícitas de cada `omp for`:
 *   1a. Cálculo de aceleraciones (`omp for`): solo LEE `bodies[]`.
 *   1b. Integración de posiciones (`omp for`): cada hilo escribe solo su
 *       propio `bodies[i]`.
 *   2.  Detección de colisiones y escapes (`omp for` con `reduction`): cada
 *       hilo solo marca su propio índice, así que no requiere exclusión mutua.
 *   3.  Aplicación serial (`omp single`) de la masa fusionada y del reciclaje
 *       de estrellas, en orden de índice.
 *   4.  Reducción de la energía cinética total (`omp for reduction`).
 *
 * Separar 1a de 1b es lo que elimina la condición de carrera lectura/escritura
 * sobre `bodies[]`; hacer el reciclaje en la fase 3 (en orden de índice) es lo
 * que hace que el generador pseudoaleatorio se consuma en el mismo orden que
 * en la versión secuencial. Gracias a ambas cosas, con la misma semilla y el
 * mismo paso de tiempo esta función produce EXACTAMENTE el mismo estado que
 * update_physics_seq, sin importar cuántos hilos se usen.
 *
 * @param bodies Arreglo de cuerpos.
 * @param N Cantidad total de cuerpos.
 * @param num_attractors Cantidad de atractores (índices [0, num_attractors)).
 * @param dt Delta de tiempo del frame, en segundos.
 * @param width Ancho del canvas.
 * @param height Alto del canvas.
 * @param trails Estelas de los atractores, actualizadas in-place.
 * @param stats Salida: estadísticas del frame (energía, colisiones).
 * @param buffers Buffers de trabajo (aceleraciones y marcas de reciclaje),
 *                reservados previamente con init_sim_buffers para al menos N.
 */
void update_physics_par(Body* bodies, int N, int num_attractors, float dt,
                         int width, int height, Trail* trails, SimStats* stats,
                         SimBuffers* buffers);

#endif // PHYSICS_H
