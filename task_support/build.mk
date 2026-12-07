include src/mjs_sources.mk
CC ?= cc
AR ?= ar
CPPFLAGS += -I. -Isrc -Isrc/frozen -D_GNU_SOURCE -D_DEFAULT_SOURCE -DCS_ENABLE_STDIO -DMJS_EXPOSE_PRIVATE
CFLAGS += -std=c99 -O1 -g
OBJECTS = $(addprefix .task-build/,$(COMMON_SOURCES:.c=.o) $(MJS_SOURCES:.c=.o))
HEADERS_ALL = $(wildcard src/*.h src/common/*.h src/common/platforms/*.h src/frozen/*.h src/ffi/*.h) mjs.h
LDLIBS += -lm
ifeq ($(shell uname -s),Linux)
LDLIBS += -ldl
endif
.task-build/%.o: src/%.c $(HEADERS_ALL)
	@mkdir -p $(@D)
	@$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
.task-build/libmjs.a: $(OBJECTS)
	@$(AR) rcs $@ $^
.task-build/baseline: task_support/baseline.c .task-build/libmjs.a
	@$(CC) $(CPPFLAGS) $(CFLAGS) $< .task-build/libmjs.a $(LDLIBS) -o $@
.PHONY: baseline
baseline: .task-build/baseline
	@.task-build/baseline
