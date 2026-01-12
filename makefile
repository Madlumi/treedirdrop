#===============================================#
#  makefile                                      #
#  build folder-box sorter (SDL2)                #
#===============================================#

CC=gcc
CFLAGS=-std=c11 -O2 -Wall -Wextra -Wno-unused-parameter
SDL_CFLAGS=$(shell pkg-config --cflags sdl2 2>/dev/null || sdl2-config --cflags 2>/dev/null || echo -I/usr/include/SDL2 -D_REENTRANT)
SDL_LIBS=$(shell pkg-config --libs sdl2 2>/dev/null || sdl2-config --libs 2>/dev/null || echo -lSDL2)

CFLAGS+=$(SDL_CFLAGS)
LDFLAGS=$(SDL_LIBS) -lSDL2_ttf -lpthread -lm

BIN=folderbox
SRC=src/main.c src/ui.c src/scan.c src/fileops.c src/util.c

all: $(BIN)

$(BIN): $(SRC)
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDFLAGS)

clean:
	rm -f $(BIN)

run: $(BIN)
	./$(BIN)

#===============================================#
#  makefile                                      #
#===============================================#
