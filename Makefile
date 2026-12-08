CFLAGS?=-std=c89 -ansi -pedantic -O4 -Wall -fPIC 

default: multipart_parser.o

multipart_parser.o: multipart_parser.c multipart_parser.h

solib: multipart_parser.o
	$(CC) -shared -Wl,-soname,libmultipart.so -o libmultipart.so multipart_parser.o

tools/replay: tools/replay.c multipart_parser.c multipart_parser.h
	$(CC) -O2 -Wall -o $@ tools/replay.c multipart_parser.c

tools/fuzz: tools/fuzz.c multipart_parser.c multipart_parser.h
	$(CC) -O2 -Wall -o $@ tools/fuzz.c multipart_parser.c

replay: tools/replay
	./tools/replay

fuzz: tools/fuzz
	./tools/fuzz

clean:
	rm -f *.o *.so tools/replay tools/fuzz
