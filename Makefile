CC ?= cc
BUILD ?= /tmp/workbench-workbench-build
CASE ?= baseline
CFLAGS = -std=c11 -O0 -DLV_CONF_INCLUDE_SIMPLE -I. -Isrc
SOURCES := $(shell find src -name '*.c')
OBJECTS := $(patsubst %.c,$(BUILD)/%.o,$(SOURCES))
.PHONY: run
run: $(BUILD)/$(CASE)
	@$(BUILD)/$(CASE)
$(BUILD)/$(CASE): $(OBJECTS) task-support/$(CASE).c task-support/fixture.h
	@$(CC) $(CFLAGS) task-support/$(CASE).c $(OBJECTS) -lm -o $@
$(BUILD)/%.o: %.c lv_conf.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) -c $< -o $@
