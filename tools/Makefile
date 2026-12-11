# Build the command line tools against the in-tree library sources.
#   make            build wfsim and ldscan
#   make demo       simulate a data set and scan LD around a few focal sites

CC ?= cc
CFLAGS ?= -O2 -g
CPPFLAGS += -I.. -I../subprojects/kastore
LDLIBS += -lm

LIB_SOURCES = $(wildcard ../tskit/*.c) ../subprojects/kastore/kastore.c
LIB_HEADERS = $(wildcard ../tskit/*.h) ../tskit.h ../subprojects/kastore/kastore.h

all: wfsim ldscan

wfsim: wfsim.c $(LIB_SOURCES) $(LIB_HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ wfsim.c $(LIB_SOURCES) $(LDLIBS)

ldscan: ldscan.c $(LIB_SOURCES) $(LIB_HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ ldscan.c $(LIB_SOURCES) $(LDLIBS)

demo: all
	./wfsim 3000 2000 40000 1.5e-5 7 demo.trees
	./ldscan demo.trees focal 10
	./ldscan demo.trees block 1000
	./ldscan demo.trees block 400 3

clean:
	rm -rf wfsim ldscan demo.trees *.dSYM

.PHONY: all demo clean
