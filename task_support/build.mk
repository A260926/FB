include src/mjs_sources.mk
CFLAGS=-std=c99 -O1 -g -DMJS_EXPOSE_PRIVATE -D_DARWIN_C_SOURCE -I. -Isrc -Isrc/frozen
LIBSRC=$(addprefix src/,$(MJS_SOURCES) $(COMMON_SOURCES)) $(wildcard src/mjs_bcode_verify.c)
OBJ=$(patsubst %.c,.task-build/%.o,$(LIBSRC))
.task-build/libmjs.a: $(OBJ)
	ar rcs $@ $^
.task-build/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
