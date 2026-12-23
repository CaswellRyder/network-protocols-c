CC      ?= gcc
CFLAGS  ?= -std=gnu2x -Wall -Werror -pedantic -O1 -g
CPPFLAGS = -Isrc/include
LDLIBS   = -pthread

SRC  = $(wildcard src/*.c)
LIB  = $(filter-out src/sans.c,$(SRC))
HDR  = $(wildcard src/include/*.h)

all: build/sans

build/sans: $(SRC) $(HDR) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SRC) -o $@ $(LDLIBS)

build/rudp_loss: tests/rudp_loss.c $(LIB) $(HDR) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/rudp_loss.c $(LIB) -o $@ $(LDLIBS)

build:
	mkdir -p $@

test: build/sans build/rudp_loss
	./build/rudp_loss
	python3 tests/test_cli.py

clean:
	rm -rf build

.PHONY: all test clean
