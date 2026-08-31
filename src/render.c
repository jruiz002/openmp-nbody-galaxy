#include "render.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

// Radio visual base de una estrella (px). El glow se dibuja como varias
// capas concéntricas con blending aditivo para simular un halo luminoso
// sin depender de librerías externas de gráficos.
#define STAR_CORE_RADIUS 1
#define STAR_GLOW_LAYERS 2

#define ATTRACTOR_GLOW_LAYERS 5

// Tamaño del lote de puntos enviado a SDL_RenderDrawPoints por llamada. No
// limita cuántas estrellas de fondo pueden dibujarse: el lote se vacía y se
// reutiliza tantas veces como haga falta.
#define STARFIELD_BATCH 512

// Rapidez (px/s) a partir de la cual una estrella se considera "máximamente
// energética" al calcular su color. Debe ir en línea con MAX_VELOCITY.
#define COLOR_SPEED_SCALE 600.0f

bool init_render(int width, int height, bool vsync, SDL_Window** window, SDL_Renderer** renderer) {
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        fprintf(stderr, "Error al inicializar SDL2: %s\n", SDL_GetError());
        return false;
    }

    *window = SDL_CreateWindow("Galaxia N-Cuerpos - Screensaver",
                               SDL_WINDOWPOS_CENTERED,
                               SDL_WINDOWPOS_CENTERED,
                               width, height,
                               SDL_WINDOW_SHOWN);
    if (!*window) {
        fprintf(stderr, "Error al crear la ventana: %s\n", SDL_GetError());
        SDL_Quit();
        return false;
    }

    Uint32 renderer_flags = SDL_RENDERER_ACCELERATED | SDL_RENDERER_TARGETTEXTURE;
    if (vsync) renderer_flags |= SDL_RENDERER_PRESENTVSYNC;

    *renderer = SDL_CreateRenderer(*window, -1, renderer_flags);
    if (!*renderer) {
        // En máquinas virtuales, escritorio remoto o equipos sin aceleración
        // por GPU no existe un driver acelerado. Antes de rendirnos,
        // reintentamos con el renderizador por software: la simulación sigue
        // siendo válida, solo baja el rendimiento del dibujo.
        fprintf(stderr, "Aviso: no hay renderizador acelerado (%s). Reintentando por software.\n",
                SDL_GetError());
        renderer_flags = SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE;
        if (vsync) renderer_flags |= SDL_RENDERER_PRESENTVSYNC;
        *renderer = SDL_CreateRenderer(*window, -1, renderer_flags);
    }

    if (!*renderer) {
        fprintf(stderr, "Error al crear el renderizador: %s\n", SDL_GetError());
        SDL_DestroyWindow(*window);
        SDL_Quit();
        return false;
    }

    return true;
}

BackgroundStar* create_starfield(int count, int width, int height) {
    if (count <= 0) return NULL;

    BackgroundStar* stars = (BackgroundStar*)malloc((size_t)count * sizeof(BackgroundStar));
    if (!stars) return NULL;

    for (int i = 0; i < count; ++i) {
        stars[i].x = (float)(sim_rand() % width);
        stars[i].y = (float)(sim_rand() % height);
        stars[i].phase = ((float)sim_rand() / (float)SIM_RAND_MAX) * 2.0f * (float)M_PI;
        stars[i].brightness = (uint8_t)(40 + sim_rand() % 90); // Brillo tenue, no compiten con la galaxia
    }
    return stars;
}

void draw_starfield(SDL_Renderer* renderer, const BackgroundStar* stars, int count, float elapsed_seconds) {
    if (!stars || count <= 0) return;

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    // Agrupamos las estrellas de fondo en lotes de puntos por cada "cubeta" de
    // brillo para minimizar llamadas a SDL (SDL_RenderDrawPoints dibuja un lote
    // completo en una sola llamada). Cuando el lote se llena se vacía y se
    // sigue acumulando, de modo que el dibujo es correcto para cualquier
    // cantidad de estrellas de fondo, no solo hasta el tamaño del lote.
    SDL_Point bucket[STARFIELD_BATCH];

    for (int level = 0; level < 3; ++level) {
        int n = 0;
        Uint8 alpha = (Uint8)(60 + level * 60);
        SDL_SetRenderDrawColor(renderer, 200, 210, 255, alpha);

        for (int i = 0; i < count; ++i) {
            // El titileo modula qué "cubeta" de brillo ocupa cada estrella en este instante.
            float twinkle = 0.5f + 0.5f * sinf(elapsed_seconds * 1.5f + stars[i].phase);
            int bucket_level = (int)(twinkle * 3.0f);
            if (bucket_level > 2) bucket_level = 2;
            if (bucket_level == level) {
                bucket[n].x = (int)stars[i].x;
                bucket[n].y = (int)stars[i].y;
                n++;
                if (n == STARFIELD_BATCH) {
                    SDL_RenderDrawPoints(renderer, bucket, n);
                    n = 0;
                }
            }
        }
        if (n > 0) {
            SDL_RenderDrawPoints(renderer, bucket, n);
        }
    }
}

// Dibuja un halo luminoso concéntrico en (cx, cy): varias capas de radio
// decreciente y alpha creciente, con blending ADITIVO. Aditivo (en vez de
// alpha normal) hace que muchos glows superpuestos se saturen a blanco de
// forma natural, dando la sensación de "brillo" típica de una nebulosa.
static void draw_glow(SDL_Renderer* renderer, int cx, int cy, uint8_t r, uint8_t g, uint8_t b,
                       int base_radius, int layers) {
    for (int layer = layers; layer >= 1; --layer) {
        int radius = base_radius * layer;
        Uint8 alpha = (Uint8)(220 / (layer * layer));
        SDL_SetRenderDrawColor(renderer, r, g, b, alpha);
        SDL_Rect rect = { cx - radius, cy - radius, radius * 2, radius * 2 };
        SDL_RenderFillRect(renderer, &rect);
    }
    // Núcleo sólido y brillante en el centro.
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    SDL_Rect core = { cx - base_radius / 2, cy - base_radius / 2, base_radius, base_radius };
    SDL_RenderFillRect(renderer, &core);
}

// Modula el color base pseudoaleatorio de una estrella (asignado al crearla o
// reciclarla, ver STAR_PALETTE en physics.c) según su rapidez: las estrellas
// lentas conservan su matiz original y las rápidas se desplazan hacia el
// blanco azulado. Es un "corrimiento Doppler" estilizado que deja leer de un
// vistazo qué tan energética está cada órbita sin perder la variedad de color.
static void speed_to_color(float speed, uint8_t base_r, uint8_t base_g, uint8_t base_b,
                            uint8_t* r, uint8_t* g, uint8_t* b) {
    float t = speed / COLOR_SPEED_SCALE; // 0 = lenta, 1 = muy rápida
    if (t > 1.0f) t = 1.0f;

    // El canal rojo se satura más despacio que el verde y el azul, para que la
    // transición pase por tonos cálidos antes de llegar al blanco.
    *r = (uint8_t)(base_r + (255.0f - base_r) * t * 0.5f);
    *g = (uint8_t)(base_g + (255.0f - base_g) * t);
    *b = (uint8_t)(base_b + (255.0f - base_b) * t);
}

void draw_bodies(SDL_Renderer* renderer, const Body* bodies, int N, int num_attractors, const Trail* trails) {
    int w, h;
    SDL_GetRendererOutputSize(renderer, &w, &h);

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    // En vez de limpiar a negro sólido, dibujamos un rectángulo negro
    // semitransparente: el frame anterior se desvanece gradualmente,
    // produciendo un rastro de movimiento (motion blur) muy barato de calcular.
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 35);
    SDL_Rect bg = {0, 0, w, h};
    SDL_RenderFillRect(renderer, &bg);

    // Estelas orbitales de los atractores (una única llamada por atractor).
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    static SDL_Point trail_points[TRAIL_LENGTH];
    for (int k = 0; k < num_attractors; ++k) {
        const Trail* trail = &trails[k];
        if (trail->count < 2) continue;

        int start = (trail->head - trail->count + TRAIL_LENGTH) % TRAIL_LENGTH;
        for (int p = 0; p < trail->count; ++p) {
            int idx = (start + p) % TRAIL_LENGTH;
            trail_points[p].x = (int)trail->x[idx];
            trail_points[p].y = (int)trail->y[idx];
        }
        SDL_SetRenderDrawColor(renderer, 140, 170, 255, 110);
        SDL_RenderDrawLines(renderer, trail_points, trail->count);
    }

    // Cuerpos: primero las estrellas (aditivo, para el efecto de bloom),
    // luego los atractores encima para que siempre sean visibles.
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
    for (int i = num_attractors; i < N; ++i) {
        float speed = sqrtf(bodies[i].vx * bodies[i].vx + bodies[i].vy * bodies[i].vy);
        uint8_t r, g, b;
        speed_to_color(speed, bodies[i].r, bodies[i].g, bodies[i].b, &r, &g, &b);

        SDL_SetRenderDrawColor(renderer, r, g, b, 220);
        SDL_Rect core = { (int)bodies[i].x, (int)bodies[i].y, STAR_CORE_RADIUS + 1, STAR_CORE_RADIUS + 1 };
        SDL_RenderFillRect(renderer, &core);

        // Halo tenue de un solo tamaño extra: barato (2 draws/estrella en total)
        // pero suficiente para dar sensación de brillo cuando se superponen muchas.
        SDL_SetRenderDrawColor(renderer, r, g, b, 60);
        int glow_r = STAR_GLOW_LAYERS + 1;
        SDL_Rect halo = { (int)bodies[i].x - glow_r, (int)bodies[i].y - glow_r, glow_r * 2, glow_r * 2 };
        SDL_RenderFillRect(renderer, &halo);
    }

    for (int k = 0; k < num_attractors; ++k) {
        int radius = (int)(6.0f + bodies[k].mass * 0.00004f);
        draw_glow(renderer, (int)bodies[k].x, (int)bodies[k].y, 255, 255, 255, radius, ATTRACTOR_GLOW_LAYERS);
    }

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
}

void clean_render(SDL_Window* window, SDL_Renderer* renderer) {
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
}
