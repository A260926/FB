# SRAD pthreads CPU build.
# Threading uses pthreads only (part of libSystem on macOS, glibc on Linux);
# no external runtime or library dependency is required.

CC      ?= cc
CFLAGS  ?= -O3

SRCS = src/main.c src/srad.c src/pgm.c src/resize.c src/timer.c
OBJS = $(SRCS:.c=.o)

srad: $(OBJS)
	$(CC) $(OBJS) -pthread -lm -o $@

src/%.o: src/%.c src/define.h
	$(CC) $(CFLAGS) -pthread -c $< -o $@

clean:
	rm -f src/*.o srad

.PHONY: clean
