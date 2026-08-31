#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>
#include <errno.h>
#include <limits.h>
#include <omp.h>
#include "physics.h"
#include "render.h"

#define DEFAULT_N 1500
#define DEFAULT_WIDTH 1024
#define DEFAULT_HEIGHT 768
#define DEFAULT_ATTRACTORS 2
#define DEFAULT_BACKGROUND_STARS 250
#define BENCHMARK_TIMESTEP (1.0f / 60.0f) // Paso fijo usado en modo benchmark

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
    int background_stars;         // Estrellas decorativas de fondo (no participan de la física)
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
    printf("  -bgstars <num>    Estrellas decorativas de fondo, 0 o mas (default: %d)\n", DEFAULT_BACKGROUND_STARS);
    printf("  -seed <num>       Semilla pseudoaleatoria fija (default: hora del sistema)\n");
    printf("  -benchmark <num>  Ejecuta <num> frames sin limite de FPS y con paso de tiempo\n");
    printf("                    fijo (reproducible), imprime resultados y termina\n");
    printf("  -help             Muestra esta ayuda\n");
}

// Convierte una cadena a entero validando que TODA la cadena sea numérica.
// A diferencia de atoi(), distingue "no es un numero" de "es cero" y rechaza
// entradas como "12.5", "abc" o "12x" en vez de truncarlas en silencio.
// @param text Cadena a convertir (puede ser NULL).
// @param out Salida: valor convertido; solo es válido si la función retorna true.
// @return true si la conversión fue exitosa y consumió la cadena completa.
static bool parse_int_strict(const char* text, int* out) {
    if (!text || *text == '\0') return false;

    char* end = NULL;
    errno = 0;
    long value = strtol(text, &end, 10);

    if (errno == ERANGE) return false;   // Fuera del rango de long
    if (end == text) return false;       // No habia ningun digito
    if (*end != '\0') return false;      // Sobraron caracteres ("12.5", "12x")
    if (value < INT_MIN || value > INT_MAX) return false;

    *out = (int)value;
    return true;
}

// Igual que parse_int_strict, pero para la semilla (entero sin signo).
// @param text Cadena a convertir.
// @param out Salida: semilla convertida.
// @return true si la conversión fue exitosa y consumió la cadena completa.
static bool parse_uint_strict(const char* text, unsigned int* out) {
    if (!text || *text == '\0') return false;
    // strtoul acepta "-1" y lo convierte por wraparound a UINT_MAX; aqui
    // queremos rechazarlo explicitamente en vez de aceptar un valor sorpresa.
    if (text[0] == '-') return false;

    char* end = NULL;
    errno = 0;
    unsigned long value = strtoul(text, &end, 10);

    if (errno == ERANGE) return false;
    if (end == text) return false;
    if (*end != '\0') return false;
    if (value > UINT_MAX) return false;

    *out = (unsigned int)value;
    return true;
}

// Indica si `text` es una opcion reconocida por el programa. Sirve para dar un
// mensaje preciso cuando el usuario escribe una opcion valida pero olvida su
// valor ("-N" al final de la linea), en vez de reportarla como desconocida.
// @param text Argumento de la linea de comandos a consultar.
// @return true si es una de las opciones soportadas.
static bool is_known_option(const char* text) {
    static const char* const options[] = {
        "-N", "-mode", "-threads", "-width", "-height",
        "-attractors", "-bgstars", "-seed", "-benchmark", "-help"
    };
    const int count = (int)(sizeof(options) / sizeof(options[0]));
    for (int i = 0; i < count; ++i) {
        if (strcmp(text, options[i]) == 0) return true;
    }
    return false;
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
    config->background_stars = DEFAULT_BACKGROUND_STARS;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-help") == 0) {
            print_usage(argv[0]);
            exit(EXIT_SUCCESS);
        } else if (strcmp(argv[i], "-N") == 0 && i + 1 < argc) {
            if (!parse_int_strict(argv[++i], &config->N)) {
                fprintf(stderr, "Error: -N requiere un numero entero, se recibio '%s'.\n", argv[i]);
                return false;
            }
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
            if (!parse_int_strict(argv[++i], &config->threads)) {
                fprintf(stderr, "Error: -threads requiere un numero entero, se recibio '%s'.\n", argv[i]);
                return false;
            }
            if (config->threads <= 0) {
                fprintf(stderr, "Error: El numero de hilos debe ser mayor a 0.\n");
                return false;
            }
        } else if (strcmp(argv[i], "-width") == 0 && i + 1 < argc) {
            if (!parse_int_strict(argv[++i], &config->width)) {
                fprintf(stderr, "Error: -width requiere un numero entero, se recibio '%s'.\n", argv[i]);
                return false;
            }
            if (config->width < 640) {
                fprintf(stderr, "Error: El ancho minimo es 640.\n");
                return false;
            }
        } else if (strcmp(argv[i], "-height") == 0 && i + 1 < argc) {
            if (!parse_int_strict(argv[++i], &config->height)) {
                fprintf(stderr, "Error: -height requiere un numero entero, se recibio '%s'.\n", argv[i]);
                return false;
            }
            if (config->height < 480) {
                fprintf(stderr, "Error: El alto minimo es 480.\n");
                return false;
            }
        } else if (strcmp(argv[i], "-attractors") == 0 && i + 1 < argc) {
            if (!parse_int_strict(argv[++i], &config->num_attractors)) {
                fprintf(stderr, "Error: -attractors requiere un numero entero, se recibio '%s'.\n", argv[i]);
                return false;
            }
            if (config->num_attractors < 1 || config->num_attractors > MAX_ATTRACTORS) {
                fprintf(stderr, "Error: -attractors debe estar entre 1 y %d.\n", MAX_ATTRACTORS);
                return false;
            }
        } else if (strcmp(argv[i], "-bgstars") == 0 && i + 1 < argc) {
            if (!parse_int_strict(argv[++i], &config->background_stars)) {
                fprintf(stderr, "Error: -bgstars requiere un numero entero, se recibio '%s'.\n", argv[i]);
                return false;
            }
            if (config->background_stars < 0) {
                fprintf(stderr, "Error: -bgstars no puede ser negativo.\n");
                return false;
            }
        } else if (strcmp(argv[i], "-seed") == 0 && i + 1 < argc) {
            if (!parse_uint_strict(argv[++i], &config->seed)) {
                fprintf(stderr, "Error: -seed requiere un entero no negativo, se recibio '%s'.\n", argv[i]);
                return false;
            }
        } else if (strcmp(argv[i], "-benchmark") == 0 && i + 1 < argc) {
            if (!parse_int_strict(argv[++i], &config->benchmark_frames)) {
                fprintf(stderr, "Error: -benchmark requiere un numero entero, se recibio '%s'.\n", argv[i]);
                return false;
            }
            if (config->benchmark_frames <= 0) {
                fprintf(stderr, "Error: -benchmark requiere una cantidad de frames mayor a 0.\n");
                return false;
            }
        } else if (is_known_option(argv[i])) {
            // La opcion existe pero llegamos aqui porque no traia su valor:
            // decirlo explicitamente es mas util que "argumento no reconocido".
            fprintf(stderr, "Error: la opcion '%s' requiere un valor.\n", argv[i]);
            print_usage(argv[0]);
            return false;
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
        // Advertir (sin abortar) si se piden mas hilos que procesadores
        // logicos: es una configuracion valida, pero los hilos extra compiten
        // por los mismos nucleos y normalmente degradan el rendimiento.
        int available = omp_get_max_threads();
        if (config.threads > available) {
            fprintf(stderr,
                    "Advertencia: se solicitaron %d hilos pero el sistema reporta %d "
                    "procesadores logicos.\n"
                    "             El exceso de hilos compite por los mismos nucleos "
                    "y suele reducir el rendimiento.\n",
                    config.threads, available);
        }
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

    // El campo de estrellas de fondo es opcional: con -bgstars 0 se omite.
    BackgroundStar* starfield = NULL;
    if (config.background_stars > 0) {
        starfield = create_starfield(config.background_stars, config.width, config.height);
        if (!starfield) {
            fprintf(stderr, "Error: No se pudo asignar memoria para el campo de estrellas de fondo.\n");
            free_sim_buffers(&buffers);
            free(bodies);
            clean_render(window, renderer);
            return EXIT_FAILURE;
        }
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

        draw_starfield(renderer, starfield, config.background_stars, elapsed_seconds);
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

            // Despliegue de los FPS tambien por consola (ademas del titulo de
            // la ventana), util cuando la barra de titulo no esta visible o
            // cuando se quiere dejar registro de la corrida en un archivo.
            if (config.benchmark_frames == 0) {
                printf("FPS: %6.1f | N=%d | %s | hilos=%d | E_k=%.2e | fusiones=%d | escapes=%d\n",
                       current_fps, config.N,
                       config.mode == MODE_PARALLEL ? "paralelo" : "secuencial",
                       config.mode == MODE_PARALLEL ? config.threads : 1,
                       stats.total_kinetic_energy, stats.collisions_this_frame,
                       stats.escaped_this_frame);
                fflush(stdout);
            }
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
