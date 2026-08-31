#include "physics.h"
#include <stdlib.h>
#include <math.h>
#include <stdbool.h>
#include <omp.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define G 50.0f              // Constante gravitacional arbitraria para la simulación
#define SOFTENING 200.0f     // Suavizado (px^2) para evitar fuerzas infinitas en encuentros cercanos

// NOTA DE DISEÑO: el límite de velocidad original (5.0f) era mucho menor que
// las velocidades orbitales que produce sqrt(G*M/r) para las masas/distancias
// usadas aquí (~100-500). Eso anulaba en la práctica la 3ra ley de Kepler
// (las órbitas internas deben ser más rápidas que las externas) porque TODAS
// las estrellas terminaban ancladas al mismo tope. Se sube el límite para que
// solo actúe como salvavidas numérico ante encuentros muy cercanos.
#define MAX_VELOCITY 650.0f

#define ATTRACTOR_INITIAL_MASS 150000.0f // Masa inicial de cada atractor
#define ATTRACTOR_BASE_RADIUS 10.0f      // Radio mínimo del "horizonte de eventos" (px)
#define ATTRACTOR_RADIUS_SCALE 0.00006f  // Crecimiento del radio de colisión con la masa acumulada
#define ABSORPTION_FACTOR 0.06f          // Fracción de la masa absorbida que el atractor conserva realmente

#define CONFINEMENT_STRENGTH 0.8f  // Fuerza artificial ("halo") que evita que el sistema escape del canvas
#define CONFINEMENT_FRACTION 0.48f // Fracción del lado menor del canvas donde empieza a actuar el confinamiento
#define ESCAPE_FRACTION 1.6f       // Distancia (relativa al confinamiento) a la que una estrella se recicla

// ---------------------------------------------------------------------------
// Generador pseudoaleatorio propio (xorshift32)
// ---------------------------------------------------------------------------
//
// Se implementa aquí en vez de usar rand() de la biblioteca estándar por dos
// razones concretas, ambas verificadas experimentalmente durante el desarrollo:
//
//   1. En Windows (UCRT) rand() guarda su semilla POR HILO. Un srand() en el
//      hilo principal no afecta a los hilos que crea OpenMP, así que llamar
//      rand() desde una región paralela devolvía la secuencia por defecto
//      (sin sembrar) y el resultado cambiaba según qué hilo ejecutara la
//      sección: la opción -seed simplemente no funcionaba en modo paralelo.
//   2. rand() no es reentrante y tanto su calidad como su RAND_MAX varían
//      entre plataformas, lo que impide comparar corridas de distintos
//      equipos en la bitácora de pruebas.
//
// Con estado explícito, la secuencia es idéntica en cualquier sistema
// operativo y para cualquier cantidad de hilos.

static unsigned int rng_state = 1u;

void sim_srand(unsigned int seed) {
    // xorshift no admite estado cero (se quedaría atascado en 0), así que
    // sustituimos ese caso por una constante arbitraria distinta de cero.
    rng_state = (seed == 0u) ? 0x9E3779B9u : seed;
}

unsigned int sim_rand(void) {
    unsigned int x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x & SIM_RAND_MAX;
}

// ---------------------------------------------------------------------------
// Utilidades internas
// ---------------------------------------------------------------------------

// Limita la magnitud de la velocidad para evitar inestabilidad numérica en
// encuentros muy cercanos (donde 1/r^2 puede crecer de forma abrupta).
static void limit_velocity(Body* b) {
    float speed_sq = b->vx * b->vx + b->vy * b->vy;
    if (speed_sq > MAX_VELOCITY * MAX_VELOCITY) {
        float speed = sqrtf(speed_sq);
        b->vx = (b->vx / speed) * MAX_VELOCITY;
        b->vy = (b->vy / speed) * MAX_VELOCITY;
    }
}

// Reubica una estrella en una nueva órbita elíptica alrededor de un atractor
// elegido al azar. Se usa tanto en la inicialización como al reciclar una
// estrella (absorbida por un atractor o perdida fuera del canvas). Su
// velocidad se suma a la del atractor anfitrión para que quede realmente
// ligada a él en vez de "olvidar" que el atractor también se mueve.
static void respawn_star(Body* star, const Body* bodies, int num_attractors,
                          int width, int height) {
    int host = sim_rand() % num_attractors;
    const Body* attractor = &bodies[host];

    float angle = ((float)sim_rand() / (float)SIM_RAND_MAX) * 2.0f * (float)M_PI;

    // Distribución cuadrática inversa: concentra más estrellas cerca del
    // anfitrión, dejando algunas en órbitas lejanas para dar profundidad.
    float r_rand = (float)sim_rand() / (float)SIM_RAND_MAX;
    float min_dim = (float)(width < height ? width : height);
    float radius = r_rand * r_rand * (min_dim * 0.45f) + 40.0f;

    star->x = attractor->x + radius * cosf(angle);
    star->y = attractor->y + radius * sinf(angle);

    // Velocidad tangencial de una órbita circular (v = sqrt(G*M/r)), reducida
    // ligeramente para producir órbitas elípticas en vez de perfectamente
    // circulares (más caótico y visualmente interesante).
    float orbital_speed = sqrtf(G * attractor->mass / radius) * 0.75f;

    star->vx = attractor->vx - sinf(angle) * orbital_speed;
    star->vy = attractor->vy + cosf(angle) * orbital_speed;

    star->mass = ((float)(sim_rand() % 100) / 10.0f) + 0.1f;

    star->r = 255;
    star->g = 255;
    star->b = 255; // El color real se deriva de la velocidad al renderizar
}

// Empuje suave hacia el centro del canvas que solo actúa fuera de un radio
// de confinamiento. Representa, de forma estilizada, el potencial de un halo
// galáctico: evita que encuentros cercanos o sistemas de 3+ cuerpos expulsen
// definitivamente los cuerpos fuera de la pantalla, sin alterar la dinámica
// gravitacional real cerca del centro de acción.
static void apply_confinement(const Body* b, int width, int height, float* fx, float* fy) {
    float cx = width / 2.0f;
    float cy = height / 2.0f;
    float dx = cx - b->x;
    float dy = cy - b->y;
    float dist = sqrtf(dx * dx + dy * dy);

    float safe_radius = (float)(width < height ? width : height) * CONFINEMENT_FRACTION;
    if (dist > safe_radius && dist > 0.0001f) {
        float excess = dist - safe_radius;
        float inv_dist = 1.0f / dist;
        *fx += dx * inv_dist * CONFINEMENT_STRENGTH * excess;
        *fy += dy * inv_dist * CONFINEMENT_STRENGTH * excess;
    }
}

// Determina si una estrella se alejó demasiado del sistema (más allá del
// confinamiento) y debe reciclarse en una nueva órbita.
static bool has_escaped(const Body* b, int width, int height) {
    float cx = width / 2.0f;
    float cy = height / 2.0f;
    float dx = b->x - cx;
    float dy = b->y - cy;
    float dist_sq = dx * dx + dy * dy;
    float limit = (float)(width < height ? width : height) * CONFINEMENT_FRACTION * ESCAPE_FRACTION;
    return dist_sq > limit * limit;
}

// ---------------------------------------------------------------------------
// Inicialización
// ---------------------------------------------------------------------------

void init_attractors(Body* bodies, int num_attractors, int width, int height) {
    if (num_attractors <= 0) return;
    if (num_attractors > MAX_ATTRACTORS) num_attractors = MAX_ATTRACTORS;

    float cx = width / 2.0f;
    float cy = height / 2.0f;

    if (num_attractors == 1) {
        // Caso clásico: un único agujero negro fijo en el centro.
        bodies[0].x = cx;
        bodies[0].y = cy;
        bodies[0].vx = 0.0f;
        bodies[0].vy = 0.0f;
        bodies[0].mass = ATTRACTOR_INITIAL_MASS;
        bodies[0].r = bodies[0].g = bodies[0].b = 255;
        return;
    }

    // Colocamos los atractores en un polígono regular alrededor del centro,
    // todos con la misma masa, para formar un sistema binario/trinario.
    float R = (float)(width < height ? width : height) * 0.12f;

    for (int k = 0; k < num_attractors; ++k) {
        float angle = (2.0f * (float)M_PI * k) / num_attractors;
        bodies[k].x = cx + R * cosf(angle);
        bodies[k].y = cy + R * sinf(angle);
        bodies[k].mass = ATTRACTOR_INITIAL_MASS;
        bodies[k].r = bodies[k].g = bodies[k].b = 255;
    }

    // Velocidad orbital exacta: calculamos la aceleración gravitacional neta
    // que cada atractor recibe de los demás en esta configuración inicial y
    // derivamos la velocidad tangencial que mantiene una órbita mutua
    // circular (aceleración centrípeta v^2/R = |aceleración neta|).
    for (int k = 0; k < num_attractors; ++k) {
        float ax = 0.0f, ay = 0.0f;
        for (int j = 0; j < num_attractors; ++j) {
            if (j == k) continue;
            float dx = bodies[j].x - bodies[k].x;
            float dy = bodies[j].y - bodies[k].y;
            float dist_sq = dx * dx + dy * dy + SOFTENING;
            float inv_dist = 1.0f / sqrtf(dist_sq);
            float inv_dist3 = inv_dist * inv_dist * inv_dist;
            float accel = G * bodies[j].mass * inv_dist3;
            ax += dx * accel;
            ay += dy * accel;
        }

        float a_mag = sqrtf(ax * ax + ay * ay);
        float v = sqrtf(a_mag * R);

        float angle = (2.0f * (float)M_PI * k) / num_attractors;
        bodies[k].vx = -sinf(angle) * v;
        bodies[k].vy = cosf(angle) * v;
    }
}

void init_stars(Body* bodies, int N, int num_attractors, int width, int height) {
    for (int i = num_attractors; i < N; ++i) {
        respawn_star(&bodies[i], bodies, num_attractors, width, height);
    }
}

void init_trails(Trail* trails, int num_attractors) {
    for (int k = 0; k < num_attractors; ++k) {
        trails[k].head = 0;
        trails[k].count = 0;
    }
}

static void push_trail(Trail* trail, float x, float y) {
    trail->x[trail->head] = x;
    trail->y[trail->head] = y;
    trail->head = (trail->head + 1) % TRAIL_LENGTH;
    if (trail->count < TRAIL_LENGTH) trail->count++;
}

// ---------------------------------------------------------------------------
// Simulación secuencial (referencia para medir speedup/eficiencia)
// ---------------------------------------------------------------------------

void update_physics_seq(Body* bodies, int N, int num_attractors, float dt,
                         int width, int height, Trail* trails, SimStats* stats) {
    float pending_mass[MAX_ATTRACTORS] = {0};
    int collisions = 0;
    int escaped = 0;
    float total_ke = 0.0f;

    // Fase 1: ley de gravitación universal (N x N) + confinamiento + integración de Euler.
    for (int i = 0; i < N; ++i) {
        float fx = 0.0f, fy = 0.0f;

        for (int j = 0; j < N; ++j) {
            if (i == j) continue;
            float dx = bodies[j].x - bodies[i].x;
            float dy = bodies[j].y - bodies[i].y;
            float dist_sq = dx * dx + dy * dy + SOFTENING;
            float inv_dist = 1.0f / sqrtf(dist_sq);
            float inv_dist3 = inv_dist * inv_dist * inv_dist;
            float accel = G * bodies[j].mass * inv_dist3;
            fx += dx * accel;
            fy += dy * accel;
        }

        apply_confinement(&bodies[i], width, height, &fx, &fy);

        bodies[i].vx += fx * dt;
        bodies[i].vy += fy * dt;
        limit_velocity(&bodies[i]);
        bodies[i].x += bodies[i].vx * dt;
        bodies[i].y += bodies[i].vy * dt;
    }

    // Fase 2: colisiones estrella-atractor (fusión de masa) y reciclaje de estrellas perdidas.
    for (int i = num_attractors; i < N; ++i) {
        bool recycled = false;
        for (int k = 0; k < num_attractors && !recycled; ++k) {
            float dx = bodies[i].x - bodies[k].x;
            float dy = bodies[i].y - bodies[k].y;
            float dist = sqrtf(dx * dx + dy * dy);
            float merge_radius = ATTRACTOR_BASE_RADIUS + bodies[k].mass * ATTRACTOR_RADIUS_SCALE;
            if (dist < merge_radius) {
                pending_mass[k] += bodies[i].mass;
                collisions++;
                respawn_star(&bodies[i], bodies, num_attractors, width, height);
                recycled = true;
            }
        }
        if (!recycled && has_escaped(&bodies[i], width, height)) {
            respawn_star(&bodies[i], bodies, num_attractors, width, height);
            escaped++;
        }
    }

    // Fase 3: aplicar la masa fusionada y actualizar la estela de cada atractor.
    for (int k = 0; k < num_attractors; ++k) {
        bodies[k].mass += pending_mass[k] * ABSORPTION_FACTOR;
        push_trail(&trails[k], bodies[k].x, bodies[k].y);
    }

    // Fase 4: energía cinética total del sistema (0.5 * m * v^2), para el HUD.
    for (int i = 0; i < N; ++i) {
        float speed_sq = bodies[i].vx * bodies[i].vx + bodies[i].vy * bodies[i].vy;
        total_ke += 0.5f * bodies[i].mass * speed_sq;
    }

    stats->total_kinetic_energy = total_ke;
    stats->collisions_this_frame = collisions;
    stats->escaped_this_frame = escaped;
}

// ---------------------------------------------------------------------------
// Simulación paralela (OpenMP)
// ---------------------------------------------------------------------------

void update_physics_par(Body* bodies, int N, int num_attractors, float dt,
                         int width, int height, Trail* trails, SimStats* stats) {
    float pending_mass[MAX_ATTRACTORS] = {0};
    int collisions = 0;
    int escaped = 0;
    float total_ke = 0.0f;

    // Una única región paralela con varias fases separadas por barreras
    // explícitas evita el costo de crear/destruir hilos en cada fase
    // (como pasaría con varios 'omp parallel for' seguidos).
    #pragma omp parallel default(shared)
    {
        // ---- Fase 1: fuerzas gravitacionales N x N + confinamiento + integración ----
        // Cada hilo escribe únicamente en bodies[i] (su propio índice) y solo
        // lee del resto: no hay condición de carrera posible en esta fase.
        #pragma omp for schedule(dynamic, 32)
        for (int i = 0; i < N; ++i) {
            float fx = 0.0f, fy = 0.0f;

            for (int j = 0; j < N; ++j) {
                if (i == j) continue;
                float dx = bodies[j].x - bodies[i].x;
                float dy = bodies[j].y - bodies[i].y;
                float dist_sq = dx * dx + dy * dy + SOFTENING;
                float inv_dist = 1.0f / sqrtf(dist_sq);
                float inv_dist3 = inv_dist * inv_dist * inv_dist;
                float accel = G * bodies[j].mass * inv_dist3;
                fx += dx * accel;
                fy += dy * accel;
            }

            apply_confinement(&bodies[i], width, height, &fx, &fy);

            bodies[i].vx += fx * dt;
            bodies[i].vy += fy * dt;
            limit_velocity(&bodies[i]);
            bodies[i].x += bodies[i].vx * dt;
            bodies[i].y += bodies[i].vy * dt;
        }

        // Barrera explícita: garantiza que TODAS las posiciones del frame ya
        // estén actualizadas antes de evaluar colisiones (si no, un hilo
        // podría comparar contra una posición "a medio actualizar").
        #pragma omp barrier

        // ---- Fase 2: colisiones estrella-atractor y reciclaje de estrellas perdidas ----
        #pragma omp for schedule(dynamic, 32) reduction(+:collisions, escaped)
        for (int i = num_attractors; i < N; ++i) {
            bool recycled = false;
            for (int k = 0; k < num_attractors && !recycled; ++k) {
                float dx = bodies[i].x - bodies[k].x;
                float dy = bodies[i].y - bodies[k].y;
                float dist = sqrtf(dx * dx + dy * dy);
                float merge_radius = ATTRACTOR_BASE_RADIUS + bodies[k].mass * ATTRACTOR_RADIUS_SCALE;
                if (dist < merge_radius) {
                    // Sección crítica: varias estrellas de distintos hilos
                    // pueden colisionar con el MISMO atractor en el mismo
                    // frame, así que la escritura en pending_mass[] (memoria
                    // compartida) y el uso de sim_rand() (no reentrante) dentro
                    // de respawn_star() deben serializarse.
                    #pragma omp critical(attractor_merge)
                    {
                        pending_mass[k] += bodies[i].mass;
                        respawn_star(&bodies[i], bodies, num_attractors, width, height);
                    }
                    collisions++;
                    recycled = true;
                }
            }
            if (!recycled && has_escaped(&bodies[i], width, height)) {
                #pragma omp critical(attractor_merge)
                {
                    respawn_star(&bodies[i], bodies, num_attractors, width, height);
                }
                escaped++;
            }
        }

        #pragma omp barrier

        // ---- Fase 3: aplicar la masa fusionada (num_attractors es pequeño: <= 4) ----
        #pragma omp single
        {
            for (int k = 0; k < num_attractors; ++k) {
                bodies[k].mass += pending_mass[k] * ABSORPTION_FACTOR;
                push_trail(&trails[k], bodies[k].x, bodies[k].y);
            }
        }

        // ---- Fase 4: energía cinética total del sistema (reducción) ----
        #pragma omp for reduction(+:total_ke) schedule(static)
        for (int i = 0; i < N; ++i) {
            float speed_sq = bodies[i].vx * bodies[i].vx + bodies[i].vy * bodies[i].vy;
            total_ke += 0.5f * bodies[i].mass * speed_sq;
        }
    }

    stats->total_kinetic_energy = total_ke;
    stats->collisions_this_frame = collisions;
    stats->escaped_this_frame = escaped;
}
