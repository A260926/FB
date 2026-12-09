# Standalone build of the preprocessor level check, both float and fixed-point.
#   make            build levelcheck-float and levelcheck-fixed
#   make run        run both with the default levels

CC      ?= cc
CFLAGS  ?= -O2
LIBDIR   = ../libspeexdsp
LIBSRC   = $(filter-out $(LIBDIR)/test%.c,$(wildcard $(LIBDIR)/*.c))
INCS     = -Iinclude -I../include -I$(LIBDIR)
DEFS     = -DEXPORT= -DHAVE_STDINT_H

all: levelcheck-float levelcheck-fixed

levelcheck-float: levelcheck.c $(LIBSRC) $(wildcard $(LIBDIR)/*.h)
	$(CC) $(CFLAGS) $(DEFS) -DFLOATING_POINT -DUSE_SMALLFT $(INCS) -o $@ levelcheck.c $(LIBSRC) -lm

levelcheck-fixed: levelcheck.c $(LIBSRC) $(wildcard $(LIBDIR)/*.h)
	$(CC) $(CFLAGS) $(DEFS) -DFIXED_POINT -DUSE_KISS_FFT $(INCS) -o $@ levelcheck.c $(LIBSRC) -lm

run: all
	./levelcheck-float
	./levelcheck-fixed

clean:
	rm -f levelcheck-float levelcheck-fixed

.PHONY: all run clean
