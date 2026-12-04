PROG ?= example
DELETE = rm -rf
SOURCES = main.c ../../mongoose.c
CFLAGS = -W -Wall -Wextra -std=c99 -g -I../..
CFLAGS_MONGOOSE = -DMG_ENABLE_LOG=0

all: $(PROG)
	$(RUN) ./$(PROG) $(ARGS)

$(PROG): $(SOURCES)
	$(CC) $(SOURCES) $(CFLAGS) $(CFLAGS_MONGOOSE) $(EXTRA_CFLAGS) -o $(PROG)

clean:
	$(DELETE) $(PROG) *.o *.dSYM
