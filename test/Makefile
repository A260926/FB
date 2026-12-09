CC=cc
CFLAGS=-g -Wall -O2 -I..
PROGS=ksort_test kquant_demo

all:$(PROGS)

clean:
		rm -fr $(PROGS) *.dSYM a.out *.o

ksort_test:ksort_test.c ../ksort.h
		$(CC) $(CFLAGS) -o $@ ksort_test.c

kquant_demo:kquant_demo.c ../kquant.h ../ksort.h
		$(CC) $(CFLAGS) -o $@ kquant_demo.c -lm
