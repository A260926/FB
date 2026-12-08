# Build UnQLite from the split sources under src/ and the power-loss
# replay harness in tools/crashsim.c.
CC      ?= cc
CFLAGS  ?= -O2 -w -Wno-implicit-function-declaration
SRCS    := $(wildcard src/*.c)
SEEDS   ?= 1 2 3 4
TRIALS  ?= 60

all: build/crashsim

build/crashsim: tools/crashsim.c $(SRCS) $(wildcard src/*.h) unqlite.h
	@mkdir -p build
	$(CC) $(CFLAGS) -I. -Isrc tools/crashsim.c $(SRCS) -o $@

# Pull the plug at random I/O operations and check what survives.
crashtest: build/crashsim
	@fail=0; for s in $(SEEDS); do ./build/crashsim crash $$s $(TRIALS) || fail=1; done; exit $$fail

# Crash-free runs; prints how many bytes went to the journal and the database.
iobytes: build/crashsim
	@for s in $(SEEDS); do ./build/crashsim bytes $$s load; ./build/crashsim bytes $$s mixed; done

clean:
	rm -rf build

.PHONY: all crashtest iobytes clean
