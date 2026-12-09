CC ?= cc
CFLAGS ?= -O2
LIBDIR = ../src
LIB = $(LIBDIR)/libRmath-julia.$(if $(filter Darwin,$(shell uname)),dylib,so)

# rank_batch: timing/throughput in the per-feature screening shape.
# reftest:    exhaustive exact-bit regression dump for the six d/p/q entries.
# memcheck:   heap high-water and post-cleanup residual.
# threadtest: per-thread results identical to a single-threaded replay.
# lifetest:   double-free safety and rebuild-after-free bit-identity.
PROGS = rank_batch reftest memcheck threadtest lifetest

all: $(PROGS)

rank_batch: rank_batch.c $(LIB)
	$(CC) $(CFLAGS) -DHAVE_WORKING_LOG1P -I../include rank_batch.c -L$(LIBDIR) -lRmath-julia -lm -o $@

reftest: reftest.c $(LIB)
	$(CC) $(CFLAGS) -DHAVE_WORKING_LOG1P -I../include reftest.c -L$(LIBDIR) -lRmath-julia -lm -o $@

memcheck: memcheck.c $(LIB)
	$(CC) $(CFLAGS) -DHAVE_WORKING_LOG1P -I../include memcheck.c -L$(LIBDIR) -lRmath-julia -lm -o $@

threadtest: threadtest.c $(LIB)
	$(CC) $(CFLAGS) -DHAVE_WORKING_LOG1P -I../include threadtest.c -L$(LIBDIR) -lRmath-julia -lm -lpthread -o $@

lifetest: lifetest.c $(LIB)
	$(CC) $(CFLAGS) -DHAVE_WORKING_LOG1P -I../include lifetest.c -L$(LIBDIR) -lRmath-julia -lm -o $@

run: rank_batch
	DYLD_LIBRARY_PATH=$(LIBDIR) LD_LIBRARY_PATH=$(LIBDIR) ./rank_batch

clean:
	rm -f $(PROGS)

.PHONY: run clean all
