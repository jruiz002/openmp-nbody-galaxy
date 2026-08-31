#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>
#include <omp.h>
#include "physics.h"
#include "render.h"

#define DEFAULT_N 1500
#define DEFAULT_WIDTH 1024
#define DEFAULT_HEIGHT 768
#define DEFAULT_ATTRACTORS 2
#define BENCHMARK_TIMESTEP (1.0f / 60.0f) // Paso fijo usado en modo benchmark
#define BACKGROUND_STAR_COUNT 250

// Modo de ejecución del cálculo físico.
typedef enum {
    MODE_SEQUENTIAL,
    MODE_PARALLEL
} ExecutionMode;

// Argumentos de línea de comandos ya parseados y validados.
typedef struct {
    int N;                 // Cantidad de estrellas + atractores a simular
    ExecutionMode mode;     // Secuencial o paralelo (OpenMP)
    int threads;            // Hilos OpenMP a usar en modo paralelo
    int width;               // Ancho del canvas (px)
    int height;               // Alto del canvas (px)
    int num_attractors;        // Cantidad de agujeros negros (1..MAX_ATTRACTORS)
    unsigned int seed;          // Semilla del generador pseudoaleatorio
    int benchmark_frames;        // > 0: correr en modo benchmark ese número de frames y salir
} Config;

static void print_usage(const char* prog_name) {
    printf("Uso: %s [opciones]\n", prog_name);
    printf("Opciones:\n");
    printf("  -N <num>          Cantidad total de cuerpos a simular (default: %d)\n", DEFAULT_N);
    printf("  -mode <seq|par>   Modo de ejecucion de la fisica (default: seq)\n");
    printf("  -threads <num>    Hilos OpenMP a usar si -mode par (default: hilos disponibles)\n");
    printf("  -width <num>      Ancho de la ventana, minimo 640 (default: %d)\n", DEFAULT_WIDTH);
    printf("  -height <num>     Alto de la ventana, minimo 480 (default: %d)\n", DEFAULT_HEIGHT);
    printf("  -attractors <num> Cantidad de agujeros negros, 1-%d (default: %d)\n", MAX_ATTRACTORS, DEFAULT_ATTRACTORS);
    printf("  -seed <num>       Semilla pseudoaleatoria fija (default: hora del sistema)\n");
    printf("  -benchmark <num>  Ejecuta <num> frames sin limite de FPS, imprime resultados y termina\n");
    printf("  -help             Muestra esta ayuda\n");
}

// Programación defensiva: parsea y valida todos los argumentos antes de usarlos.
static bool parse_arguments(int argc, char** argv, Config* config) {
    config->N = DEFAULT_N;
    config->mode = MODE_SEQUENTIAL;
    config->threads = omp_get_max_threads();
    config->width = DEFAULT_WIDTH;
    config->height = DEFAULT_HEIGHT;
    config->num_attractors = DEFAULT_ATTRACTORS;
    config->seed = (unsigned int)time(NULL);
    config->benchmark_frames = 0;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-help") == 0) {
            print_usage(argv[0]);
            exit(EXIT_SUCCESS);
        } else if (strcmp(argv[i], "-N") == 0 && i + 1 < argc) {
            config->N = atoi(argv[++i]);
            if (config->N <= 0) {
                fprintf(stderr, "Error: N debe ser mayor a 0.\n");
                return false;
            }
        } else if (strcmp(argv[i], "-mode") == 0 && i + 1 < argc) {
            const char* mode_str = argv[++i];
            if (strcmp(mode_str, "seq") == 0) {
                config->mode = MODE_SEQUENTIAL;
            } else if (strcmp(mode_str, "par") == 0) {
                config->mode = MODE_PARALLEL;
            } else {
                fprintf(stderr, "Error: Modo desconocido '%s'. Use 'seq' o 'par'.\n", mode_str);
                return false;
            }
        } else if (strcmp(argv[i], "-threads") == 0 && i + 1 < argc) {
            config->threads = atoi(argv[++i]);
            if (config->threads <= 0) {
                fprintf(stderr, "Error: El numero de hilos debe ser mayor a 0.\n");
                return false;
            }
        } else if (strcmp(argv[i], "-width") == 0 && i + 1 < argc) {
            config->width = atoi(argv[++i]);
            if (config->width < 640) {
                fprintf(stderr, "Error: El ancho minimo es 640.\n");
                return false;
            }
        } else if (strcmp(argv[i], "-height") == 0 && i + 1 < argc) {
            config->height = atoi(argv[++i]);
            if (config->height < 480) {
                fprintf(stderr, "Error: El alto minimo es 480.\n");
                return false;
            }
        } else if (strcmp(argv[i], "-attractors") == 0 && i + 1 < argc) {
            config->num_attractors = atoi(argv[++i]);
            if (config->num_attractors < 1 || config->num_attractors > MAX_ATTRACTORS) {
                fprintf(stderr, "Error: -attractors debe estar entre 1 y %d.\n", MAX_ATTRACTORS);
                return false;
            }
        } else if (strcmp(argv[i], "-seed") == 0 && i + 1 < argc) {
            config->seed = (unsigned int)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-benchmark") == 0 && i + 1 < argc) {
            config->benchmark_frames = atoi(argv[++i]);
            if (config->benchmark_frames <= 0) {
                fprintf(stderr, "Error: -benchmark requiere una cantidad de frames mayor a 0.\n");
                return false;
            }
        } else {
            fprintf(stderr, "Error: Argumento no reconocido '%s'\n", argv[i]);
            print_usage(argv[0]);
            return false;
        }
    }

    if (config->num_attractors >= config->N) {
        fprintf(stderr, "Error: N (%d) debe ser mayor que -attractors (%d).\n",
                config->N, config->num_attractors);
        return false;
    }

    return true;
}

int main(int argc, char** argv) {
    Config config;
    if (!parse_arguments(argc, argv, &config)) {
        return EXIT_FAILURE;
    }

    if (config.mode == MODE_PARALLEL) {
        omp_set_num_threads(config.threads);
        printf("Modo PARALELO | hilos=%d | N=%d | atractores=%d\n",
               config.threads, config.N, config.num_attractors);
    } else {
        printf("Modo SECUENCIAL | N=%d | atractores=%d\n", config.N, config.num_attractors);
    }

    sim_srand(config.seed);

    SDL_Window* window = NULL;
    SDL_Renderer* renderer = NULL;
    bool vsync = (config.benchmark_frames == 0);
    if (!init_render(config.width, config.height, vsync, &window, &renderer)) {
        return EXIT_FAILURE;
    }

    // Reservar memoria para los cuerpos (atractores + estrellas).
    Body* bodies = (Body*)malloc((size_t)config.N * sizeof(Body));
    if (!bodies) {
        fprintf(stderr, "Error: No se pudo asignar memoria para los cuerpos.\n");
        clean_render(window, renderer);
        return EXIT_FAILURE;
    }

    // Buffers de trabajo de la simulacion (aceleraciones y marcas de
    // reciclaje). Se reservan una sola vez, fuera del bucle de frames.
    SimBuffers buffers;
    if (!init_sim_buffers(&buffers, config.N)) {
        fprintf(stderr, "Error: No se pudo asignar memoria para los buffers de simulacion.\n");
        free(bodies);
        clean_render(window, renderer);
        return EXIT_FAILURE;
    }

    Trail trails[MAX_ATTRACTORS];
    init_attractors(bodies, config.num_attractors, config.width, config.height);
    init_stars(bodies, config.N, config.num_attractors, config.width, config.height);
    init_trails(trails, config.num_attractors);

    BackgroundStar* starfield = create_starfield(BACKGROUND_STAR_COUNT, config.width, config.height);
    if (!starfield) {
        fprintf(stderr, "Error: No se pudo asignar memoria para el campo de estrellas de fondo.\n");
        free_sim_buffers(&buffers);
        free(bodies);
        clean_render(window, renderer);
        return EXIT_FAILURE;
    }

    // Crear una textura persistente para el efecto de estela (Motion Blur).
    // Evita el parpadeo y la "estática" que produce el double buffering en macOS.
    SDL_Texture* blur_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, 
                                                  SDL_TEXTUREACCESS_TARGET, 
                                                  config.width, config.height);
    if (!blur_texture) {
        fprintf(stderr, "Error: No se pudo crear textura para blur: %s\n", SDL_GetError());
    } else {
        SDL_SetRenderTarget(renderer, blur_texture);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderTarget(renderer, NULL);
    }

    bool running = true;
    SDL_Event event;

    Uint32 start_time = SDL_GetTicks();
    Uint32 last_time = start_time;
    int frame_count = 0;
    Uint32 fps_last_time = last_time;
    float current_fps = 0.0f;

    char title_buffer[256];
    SimStats stats = {0.0f, 0, 0};

    long long total_frames = 0;
    Uint32 benchmark_start = SDL_GetTicks();

    while (running) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            } else if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) {
                running = false;
            }
        }

        Uint32 current_time = SDL_GetTicks();
        float dt = (current_time - last_time) / 1000.0f;
        last_time = current_time;
        if (dt > 0.05f) dt = 0.05f; // Evita saltos grandes si hubo lag puntual

        // En modo benchmark se usa un paso de tiempo FIJO: el objetivo es
        // comparar el costo de computo entre configuraciones, y un dt tomado
        // del reloj haria que cada corrida simulara una trayectoria distinta,
        // impidiendo verificar que la version paralela y la secuencial
        // producen el mismo resultado.
        if (config.benchmark_frames > 0) dt = BENCHMARK_TIMESTEP;

        if (config.mode == MODE_SEQUENTIAL) {
            update_physics_seq(bodies, config.N, config.num_attractors, dt,
                                config.width, config.height, trails, &stats,
                                &buffers);
        } else {
            update_physics_par(bodies, config.N, config.num_attractors, dt,
                                config.width, config.height, trails, &stats,
                                &buffers);
        }

        float elapsed_seconds = (current_time - start_time) / 1000.0f;
        
        if (blur_texture) {
            SDL_SetRenderTarget(renderer, blur_texture);
        }

        draw_starfield(renderer, starfield, BACKGROUND_STAR_COUNT, elapsed_seconds);
        draw_bodies(renderer, bodies, config.N, config.num_attractors, trails);

        if (blur_texture) {
            SDL_SetRenderTarget(renderer, NULL);
            SDL_RenderCopy(renderer, blur_texture, NULL, NULL);
        }
        SDL_RenderPresent(renderer);

        frame_count++;
        total_frames++;
        if (current_time - fps_last_time >= 500) {
            current_fps = frame_count / ((current_time - fps_last_time) / 1000.0f);
            fps_last_time = current_time;
            frame_count = 0;
        }

        snprintf(title_buffer, sizeof(title_buffer),
                 "Galaxia N-Cuerpos | %s | N=%d | Atractores=%d | FPS=%.1f | E_k=%.2e | Fusiones=%d",
                 config.mode == MODE_PARALLEL ? "Paralelo" : "Secuencial",
                 config.N, config.num_attractors, current_fps,
                 stats.total_kinetic_energy, stats.collisions_this_frame);
        SDL_SetWindowTitle(window, title_buffer);

        if (config.benchmark_frames > 0 && total_frames >= config.benchmark_frames) {
            running = false;
        }
    }

    if (config.benchmark_frames > 0) {
        Uint32 elapsed_ms = SDL_GetTicks() - benchmark_start;
        double avg_fps = elapsed_ms > 0 ? (double)total_frames * 1000.0 / (double)elapsed_ms : 0.0;
        printf("\n--- Resultados de Benchmark ---\n");
        printf("mode=%s,N=%d,attractors=%d,threads=%d,frames=%lld,elapsed_ms=%u,avg_fps=%.3f\n",
               config.mode == MODE_PARALLEL ? "par" : "seq",
               config.N, config.num_attractors,
               config.mode == MODE_PARALLEL ? config.threads : 1,
               total_frames, elapsed_ms, avg_fps);
    }

    free_sim_buffers(&buffers);
    free(starfield);
    free(bodies);
    if (blur_texture) {
        SDL_DestroyTexture(blur_texture);
    }
    clean_render(window, renderer);
    printf("Screensaver finalizado limpiamente.\n");

    return EXIT_SUCCESS;
}
