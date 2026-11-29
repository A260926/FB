CC ?= cc
CFLAGS ?= -std=c99 -D_POSIX_C_SOURCE=200809L -O2
CORE_SOURCES := src/demangler_util.c $(wildcard src/cplusplus/v3/*.c)
.PHONY: all FORCE
all: .task-build/libdemangle.a
.task-build/libdemangle.a: FORCE
	mkdir -p .task-build/obj
	rm -f .task-build/obj/*.o .task-build/libdemangle.a
	@for f in $(CORE_SOURCES); do $(CC) $(CFLAGS) -Isrc -Iinclude -c $$f -o .task-build/obj/$$(basename $$f .c).o || exit; done
	ar rcs $@ .task-build/obj/*.o
