CC ?= cc
AR ?= ar
CFLAGS ?= -O2 -std=c99 -Wall -Wextra
CPPFLAGS += -I. -Iinclude -Ilibmpeg2
SOURCES := $(wildcard libmpeg2/*.c)
OBJECTS := $(patsubst libmpeg2/%.c,.task-build/%.o,$(SOURCES))
all: .task-build/libmpeg2.a
.task-build:
	mkdir -p $@
.task-build/%.o: libmpeg2/%.c | .task-build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
.task-build/libmpeg2.a: $(OBJECTS)
	$(AR) rcs $@ $^
clean:
	rm -rf .task-build
.PHONY: all clean
