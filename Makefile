# Compilador con soporte OpenMP. En macOS con Homebrew suele ser gcc-14 o
# gcc-15 (AppleClang no trae OpenMP); en Linux y MinGW basta con 'gcc'.
# Se puede sobreescribir desde la linea de comandos:  make CC=gcc-14
CC ?= gcc
CFLAGS = -Wall -Wextra -O3 -fopenmp
LDFLAGS = -fopenmp -lm

# Intentamos usar pkg-config para SDL2
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null)
SDL_LDFLAGS := $(shell pkg-config --libs sdl2 2>/dev/null)

# Fallback si pkg-config no encuentra sdl2
ifeq ($(SDL_LDFLAGS),)
	SDL_CFLAGS = -I/opt/homebrew/include/SDL2 -I/usr/local/include/SDL2 -I/opt/homebrew/include -I/usr/local/include
	SDL_LDFLAGS = -L/opt/homebrew/lib -L/usr/local/lib -lSDL2
endif

CFLAGS += $(SDL_CFLAGS)
LDFLAGS += $(SDL_LDFLAGS)

SRC_DIR = src
OBJ_DIR = obj

SRCS = $(wildcard $(SRC_DIR)/*.c)
OBJS = $(patsubst $(SRC_DIR)/%.c, $(OBJ_DIR)/%.o, $(SRCS))

TARGET = screensaver

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $@ $(LDFLAGS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR):
	mkdir -p $(OBJ_DIR)

clean:
	rm -rf $(OBJ_DIR) $(TARGET)

.PHONY: all clean
