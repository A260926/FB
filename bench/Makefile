CC ?= cc
CFLAGS ?= -O2
LIBDIR = ../src

rank_batch: rank_batch.c $(LIBDIR)/libRmath-julia.$(if $(filter Darwin,$(shell uname)),dylib,so)
	$(CC) $(CFLAGS) -DHAVE_WORKING_LOG1P -I../include rank_batch.c -L$(LIBDIR) -lRmath-julia -lm -o $@

run: rank_batch
	DYLD_LIBRARY_PATH=$(LIBDIR) LD_LIBRARY_PATH=$(LIBDIR) ./rank_batch

clean:
	rm -f rank_batch

.PHONY: run clean
