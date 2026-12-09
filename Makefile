CC ?= cc
CFLAGS ?= -std=c99 -O2 -Wall

wavinfo: tools/wavinfo.c dr_wav.h
	$(CC) $(CFLAGS) -o $@ tools/wavinfo.c -lm

check: wavinfo
	./wavinfo samples/*.wav samples/*.w64

clean:
	rm -f wavinfo

.PHONY: check clean
