CC=gcc
CFLAGS=-std=c11 -O2 -Wall -Wextra -pedantic -I./include
LDFLAGS=-lglut -lGL -lGLU -lm -lpthread

SRC=$(wildcard src/*.c)
OBJ=$(SRC:src/%.c=bin/%.o)
BIN=bin/ape_maze_sim

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

bin/%.o: src/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJ) $(BIN)

run: $(BIN)
	./bin/ape_maze_sim config.txt

.PHONY: all clean run
