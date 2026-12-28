CC ?= cc
PKG_CONFIG ?= pkg-config
CFLAGS ?= -O2
SDL_CFLAGS := $(shell $(PKG_CONFIG) --cflags sdl2 2>/dev/null)
SDL_LIBS := $(shell $(PKG_CONFIG) --libs sdl2 2>/dev/null)
DATA_DIR ?= ../DATA
ifeq ($(OS),Windows_NT)
EXEEXT := .exe
endif

.PHONY: all clean check
all: mil-sdl$(EXEEXT)

mil-sdl$(EXEEXT): mil_sdl.c MIL_RECONSTRUCTED.c mil_reconstructed.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -Wall -Wextra -Wpedantic $(SDL_CFLAGS) \
		mil_sdl.c MIL_RECONSTRUCTED.c $(LDFLAGS) $(SDL_LIBS) -o $@

test-reconstruction$(EXEEXT): tests/test_reconstruction.c MIL_RECONSTRUCTED.c mil_reconstructed.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -Wall -Wextra -Wpedantic -I. \
		tests/test_reconstruction.c MIL_RECONSTRUCTED.c $(LDFLAGS) -o $@

check: mil-sdl$(EXEEXT) test-reconstruction$(EXEEXT)
	./test-reconstruction$(EXEEXT) "$(DATA_DIR)/RATR-01" "$(DATA_DIR)/RATR-02"
	SDL_VIDEODRIVER=dummy ./mil-sdl$(EXEEXT) --smoke-test "$(DATA_DIR)"

clean:
	rm -f mil-sdl mil-sdl.exe test-reconstruction test-reconstruction.exe
