# Profile intake check: builds lcms2 from ../../src together with iccintake
# and runs it over the sample profiles.
CC ?= cc
CFLAGS ?= -O1 -g
SRC := $(wildcard ../../src/*.c)
SAMPLES ?= samples/*.icc ../../testbed/test5.icc ../../testbed/crayons.icc

all: iccintake

iccintake: iccintake.c $(SRC)
	$(CC) $(CFLAGS) -w -I../../include -I../../src iccintake.c $(SRC) -o $@ -lm

check: iccintake
	./iccintake $(SAMPLES)

clean:
	rm -f iccintake

.PHONY: all check clean
