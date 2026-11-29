CC ?= cc
AR ?= ar
CFLAGS ?= -O2 -std=c99 -Wall -Wextra
CPPFLAGS += -Isrc
SOURCES := $(wildcard src/*.c)
OBJECTS := $(patsubst src/%.c,.task-build/%.o,$(SOURCES))
.PHONY: all clean
all: .task-build/libltc.a
.task-build/%.o: src/%.c $(wildcard src/*.h)
	@mkdir -p .task-build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
.task-build/libltc.a: $(OBJECTS)
	rm -f $@
	$(AR) rcs $@ $(OBJECTS)
clean:
	rm -rf .task-build
