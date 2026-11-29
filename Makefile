CC ?= cc
AR ?= ar
CFLAGS ?= -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter
CPPFLAGS += -Iinclude -Isrc
SOURCES := $(wildcard src/*.c)
OBJECTS := $(patsubst src/%.c,.task-build/%.o,$(SOURCES))
all: .task-build/libbcg729.a
.task-build:
	mkdir -p $@
.task-build/%.o: src/%.c | .task-build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
.task-build/libbcg729.a: $(OBJECTS)
	$(AR) rcs $@ $^
clean:
	rm -rf .task-build
.PHONY: all clean
