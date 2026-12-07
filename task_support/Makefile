CC ?= cc
AR ?= ar
CFLAGS := -std=c99 -O0 -g -DLV_CONF_SKIP -DLV_LABEL_TEXT_SELECTION=1 -DLV_USE_STDLIB_MALLOC=LV_STDLIB_CLIB -DLV_USE_STDLIB_STRING=LV_STDLIB_CLIB -DLV_USE_STDLIB_SPRINTF=LV_STDLIB_CLIB -DLV_USE_LOG=0 -I. -Iinclude -Iinclude/lvgl -Iinclude/lvgl_private
SOURCES := $(shell find src -name '*.c')
OBJECTS := $(patsubst %.c,.task-build/%.o,$(SOURCES))
all: .task-build/liblvgl.a .task-build/baseline
.task-build/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@
.task-build/liblvgl.a: $(OBJECTS)
	$(AR) rcs $@ $(OBJECTS)
.task-build/baseline: task_support/baseline.c .task-build/liblvgl.a
	$(CC) $(CFLAGS) $< .task-build/liblvgl.a -lm -o $@
-include $(OBJECTS:.o=.d)
