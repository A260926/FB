CC ?= cc
CFLAGS ?= -std=c99 -O2
VM_SOURCES := $(wildcard src/vm/*.c)
.PHONY: all
all: .task-build/libvm.a
.task-build/libvm.a: $(VM_SOURCES) src/vm/vm.h
	mkdir -p .task-build/obj
	@for f in $(VM_SOURCES); do $(CC) $(CFLAGS) -Isrc/vm -c $$f -o .task-build/obj/$$(basename $$f .c).o || exit; done
	ar rcs $@ .task-build/obj/*.o
