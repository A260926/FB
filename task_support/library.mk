CC = cc
CFLAGS = -std=gnu11 -O1 -D_GNU_SOURCE -DHAVE_STDBOOL_H=1 -DBUCKETS_128 -DCHECKSUM_1B -DUSE_NO_PROC -Ilibyara/include -Ilibyara -pthread
ifeq ($(shell uname -s),Darwin)
CFLAGS += -DHAVE_STRLCPY=1 -DHAVE_STRLCAT=1 -DHAVE_MEMMEM=1
endif
SOURCES = $(wildcard libyara/*.c) libyara/proc/none.c $(wildcard libyara/tlshc/*.c) libyara/modules/tests/tests.c libyara/modules/elf/elf.c libyara/modules/math/math.c libyara/modules/time/time.c libyara/modules/pe/pe.c libyara/modules/pe/pe_utils.c libyara/modules/console/console.c libyara/modules/string/string.c
HEADERS = $(shell find libyara -name '*.h' -type f) libyara/modules/module_list task_support/library.mk
OBJECTS = $(patsubst %.c,.task-build/obj/%.o,$(SOURCES))
.task-build/libyara.a: $(OBJECTS) FORCE
	$(RM) $@
	ar rcs $@ $(OBJECTS)
.task-build/obj/%.o: %.c $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Werror=implicit-function-declaration -c $< -o $@
.PHONY: FORCE
FORCE:
