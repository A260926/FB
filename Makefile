CC ?= cc
AR ?= ar
CFLAGS ?= -std=c11 -O2 -Wall -Wextra
CPPFLAGS ?= -I.
LIBSRC = bs_codec.c oki_codec.c yma_codec.c ymb_codec.c ymz_codec.c $(wildcard yma_timeline.c)
OBJ = $(patsubst %.c,.task-build/%.o,$(LIBSRC))
.PHONY: all clean
all: .task-build/libadpcm.a .task-build/adpcm
.task-build:
	mkdir -p $@
.task-build/%.o: %.c | .task-build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
.task-build/libadpcm.a: $(OBJ)
	$(AR) rcs $@ $^
.task-build/adpcm: adpcm.c .task-build/libadpcm.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $< .task-build/libadpcm.a -lm -o $@
clean:
	rm -rf .task-build
