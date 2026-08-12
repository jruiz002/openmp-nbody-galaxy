#ifndef RENDER_H
#define RENDER_H

#include "physics.h"
#include <SDL.h>
#include <stdbool.h>

// Estrella de fondo decorativa (no participa de la física, solo ambienta la
// escena). Titila con el tiempo mediante una fase individual.
typedef struct {
    float x, y;
    float phase;      // Desfase de la oscilación de brillo (radianes)
    uint8_t brightness; // Brillo base (0-255)
} BackgroundStar;

/**
 * Inicializa SDL2 y crea la ventana y el renderizador.
 * @param width Ancho de la ventana.
 * @param height Alto de la ventana.
 * @param vsync Si es true, limita el framerate al refresco del monitor
 *              (recomendado para uso normal); si es false, renderiza sin
 *              límite (usado en modo -benchmark para medir throughput real).
 * @param window Puntero doble a la ventana (salida).
 * @param renderer Puntero doble al renderizador (salida).
 * @return true si la inicialización fue exitosa, false en caso contrario.
 */
bool init_render(int width, int height, bool vsync, SDL_Window** window, SDL_Renderer** renderer);

/**
 * Genera un campo de estrellas de fondo distribuidas aleatoriamente.
 * @param count Cantidad de estrellas de fondo a generar.
 * @param width Ancho del canvas.
 * @param height Alto del canvas.
 * @return Puntero a un arreglo reservado con malloc (el llamador debe liberarlo con free).
 */
BackgroundStar* create_starfield(int count, int width, int height);

/**
 * Dibuja el campo de estrellas de fondo con un efecto de titileo suave.
 * @param renderer El renderizador de SDL.
 * @param stars Arreglo de estrellas de fondo.
 * @param count Cantidad de estrellas de fondo.
 * @param elapsed_seconds Tiempo total transcurrido, usado para el titileo.
 */
void draw_starfield(SDL_Renderer* renderer, const BackgroundStar* stars, int count, float elapsed_seconds);

/**
 * Dibuja la escena completa: rastro de desvanecimiento, estelas orbitales de
 * los atractores, atractores (con glow) y estrellas (con glow según velocidad).
 * @param renderer El renderizador de SDL.
 * @param bodies El arreglo de cuerpos (atractores + estrellas).
 * @param N Cantidad total de cuerpos.
 * @param num_attractors Cantidad de atractores al inicio del arreglo.
 * @param trails Estelas orbitales de los atractores.
 */
void draw_bodies(SDL_Renderer* renderer, const Body* bodies, int N, int num_attractors, const Trail* trails);

/**
 * Libera los recursos de SDL2.
 * @param window La ventana a destruir.
 * @param renderer El renderizador a destruir.
 */
void clean_render(SDL_Window* window, SDL_Renderer* renderer);

#endif // RENDER_H
