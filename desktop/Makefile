# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
#
# Desktop build: make -C desktop, then ./desktop/story from the root.
# Each target is made when its sources are there.

CC      ?= cc
CFLAGS  ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
CFLAGS  += -DRENDER_PROBE -std=gnu11 -I../src $(shell sdl2-config --cflags) $(EXTRA_CFLAGS)
LDLIBS  += $(shell sdl2-config --libs) -lm -lpthread
FAST    := -O3 -ffast-math -fno-finite-math-only
HDRS    := $(wildcard ../src/*.h)

ALL := $(if $(wildcard setview.c),setview) $(if $(wildcard castview.c),castview) $(if $(wildcard ../src/story.c),story)
all: $(ALL)

stage.o: ../src/stage.c $(HDRS)
	$(CC) $(CFLAGS) $(FAST) -c -o $@ $<

# a look at the set alone (tools/space: scene.py, bake.py, pack.py)
setview: setview.c ../src/set.c ../src/arcade.c ../src/sfx_stub.c ../src/meter.c stage.o $(HDRS)
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.o,$^) $(LDLIBS)

# a look at the cast alone (tools/space/crew.py)
castview: castview.c ../src/crew.c ../src/moves.c ../src/meter.c stage.o $(HDRS)
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.o,$^) $(LDLIBS)

# the story
story: story.c ../src/story.c ../src/set.c ../src/arcade.c ../src/sfx_stub.c ../src/crew.c ../src/moves.c ../src/meter.c ../src/text.c ../src/overlay.c ../src/music.c stage.o $(HDRS)
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.o,$^) $(LDLIBS)

clean:
	rm -f setview castview story *.o

# one part's own clean: make clean-setview
clean-%:
	rm -f $*

.PHONY: all clean
