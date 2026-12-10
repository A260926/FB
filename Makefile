# Standalone build for libzck (read/write core) plus two small command-line tools.
# Needs a C compiler and zstd (headers + library) discoverable via pkg-config.
#
#   make            build build/libzck.a, build/zckpack, build/zckcat and
#                   build/heapwatch.dylib (macOS heap high-water shim)
#   make demo       unpack every archive under examples/ and report what happened
#   make SAN=1      same, with AddressSanitizer + UndefinedBehaviorSanitizer

CC      ?= cc
BUILD   ?= build
ZSTD_CFLAGS := $(shell pkg-config --cflags libzstd)
ZSTD_LIBS   := $(shell pkg-config --libs libzstd)
CFLAGS  ?= -O2 -g
ifeq ($(SAN),1)
CFLAGS  += -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS += -fsanitize=address,undefined
endif
CPPFLAGS += -DZCHUNK_ZSTD -I$(BUILD)/include -Isrc/lib $(ZSTD_CFLAGS)

LIB_SRCS := $(shell find src/lib -name '*.c' -not -path '*/win32/*' -not -path '*/openssl/*')
LIB_OBJS := $(patsubst %.c,$(BUILD)/obj/%.o,$(LIB_SRCS))
VERSION  := $(shell sed -n "s/.*version : '\([0-9.]*\)'.*/\1/p" meson.build | head -n1)

all: $(BUILD)/zckpack $(BUILD)/zckcat $(BUILD)/heapwatch.dylib

$(BUILD)/include/zck.h: include/zck.h.in
	@mkdir -p $(dir $@)
	sed 's/@version@/$(VERSION)/' $< > $@

$(BUILD)/obj/%.o: %.c $(BUILD)/include/zck.h src/lib/zck_private.h
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -w -c $< -o $@

$(BUILD)/libzck.a: $(LIB_OBJS)
	rm -f $@
	ar rcs $@ $^

$(BUILD)/%: tools/%.c $(BUILD)/libzck.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(BUILD)/libzck.a $(LDFLAGS) $(ZSTD_LIBS) -o $@

$(BUILD)/heapwatch.dylib: tools/heapwatch.c
	@mkdir -p $(dir $@)
	$(CC) -O2 -dynamiclib $< -o $@

demo: all
	@sh examples/demo.sh $(BUILD)/zckcat $(BUILD)/heapwatch.dylib

clean:
	rm -rf $(BUILD)

.PHONY: all demo clean
