#===============================================#
#  makefile                                      #
#  build folder-box sorter (SDL2)                #
#===============================================#

CC=gcc
CFLAGS=-std=c11 -O2 -Wall -Wextra -Wno-unused-parameter
SDL_CFLAGS=$(shell pkg-config --cflags sdl2 2>/dev/null || sdl2-config --cflags 2>/dev/null || echo -I/usr/include/SDL2 -D_REENTRANT)
SDL_LIBS=$(shell pkg-config --libs sdl2 2>/dev/null || sdl2-config --libs 2>/dev/null || echo -lSDL2)

HAVE_PNG=$(shell pkg-config --exists libpng && echo 1 || echo 0)
PNG_CFLAGS=$(shell pkg-config --cflags libpng 2>/dev/null)
PNG_LIBS=$(shell pkg-config --libs libpng 2>/dev/null)

CFLAGS+=$(SDL_CFLAGS)
ifeq ($(HAVE_PNG),1)
CFLAGS+=$(PNG_CFLAGS)
LDFLAGS=$(SDL_LIBS) -lSDL2_ttf -lpthread -lm $(PNG_LIBS)
else
CFLAGS+=-DFOLDERBOX_NO_PNG
LDFLAGS=$(SDL_LIBS) -lSDL2_ttf -lpthread -lm
endif

BIN=treedirdrop
SRC=src/main.c src/ui.c src/scan.c src/fileops.c src/util.c src/embedded_font.c src/embedded_icons.c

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
