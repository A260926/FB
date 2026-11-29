PROG ?= mqtt-props-walk
SOURCES = main.c ../../mongoose.c
CFLAGS ?= -std=c99 -W -Wall -Wextra -g -I../..
# Enable the sanitizers used by the project's test driver.
CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer

all: example

example: $(PROG)

$(PROG): $(SOURCES)
	$(CC) $(SOURCES) $(CFLAGS) -o $(PROG)

run: $(PROG)
	./$(PROG)

clean:
	rm -f $(PROG) *.o
