# SRAD OpenMP CPU build.
# Uses the compiler's OpenMP support; on macOS with Apple clang, libomp from
# Homebrew is picked up automatically if present. OMP=0 builds a serial binary.

CC      ?= cc
CFLAGS  ?= -O3
OMP     ?= 1

UNAME_S := $(shell uname -s)
LIBOMP  := $(firstword $(wildcard /opt/homebrew/opt/libomp /usr/local/opt/libomp))

ifeq ($(OMP),1)
  ifeq ($(UNAME_S),Darwin)
    ifneq ($(LIBOMP),)
      OMPFLAGS = -Xpreprocessor -fopenmp -I$(LIBOMP)/include
      OMPLIBS  = -L$(LIBOMP)/lib -lomp
    endif
  else
    OMPFLAGS = -fopenmp
    OMPLIBS  = -fopenmp
  endif
endif

SRCS = src/main.c src/srad.c src/pgm.c src/resize.c src/timer.c
OBJS = $(SRCS:.c=.o)

srad: $(OBJS)
	$(CC) $(OBJS) $(OMPLIBS) -lm -o $@

src/%.o: src/%.c src/define.h
	$(CC) $(CFLAGS) $(OMPFLAGS) -c $< -o $@

clean:
	rm -f src/*.o srad

.PHONY: clean
