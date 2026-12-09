# Replays synthetic intraday tapes through the AROON / AROONOSC streaming API.
#   make run        build and run the replay
#   make clean
ROOT   := ../../..
CC     ?= cc
CFLAGS ?= -O2 -ffp-contract=off -fno-math-errno
CPPFLAGS += -I$(ROOT)/include -I$(ROOT)/src/ta_common -I$(ROOT)/src/ta_func
OBJDIR := obj
LIBSRC := $(wildcard $(ROOT)/src/ta_common/*.c) $(wildcard $(ROOT)/src/ta_func/*.c)
LIBOBJ := $(patsubst $(ROOT)/src/%.c,$(OBJDIR)/%.o,$(LIBSRC))

all: aroon_feed

$(OBJDIR)/%.o: $(ROOT)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

aroon_feed: aroon_feed.c $(LIBOBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) aroon_feed.c $(LIBOBJ) -o $@ -lm

run: aroon_feed
	./aroon_feed

clean:
	rm -rf $(OBJDIR) aroon_feed

.PHONY: all run clean
