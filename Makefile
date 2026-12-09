# Minimal build of the GSL statistics, sort and err modules.
#   make            build $(BUILD)/libgslstats.a and the public headers
#   make report     build and run tools/robust_report

BUILD  ?= build
CC     ?= cc
CFLAGS ?= -O2 -g
AR     ?= ar

MODULES  = statistics sort err
HEADERS  = $(wildcard gsl_*.h $(addsuffix /gsl_*.h,sys permutation block vector complex $(MODULES)))
SRCS     = $(filter-out %_source.c,$(wildcard $(addsuffix /*.c,$(MODULES))))
TEMPLATES = templates_on.h templates_off.h $(wildcard $(addsuffix /*_source.c,$(MODULES)))
OBJS     = $(patsubst %.c,$(BUILD)/obj/%.o,$(SRCS))
INC      = $(BUILD)/include
CPPFLAGS = -DHAVE_CONFIG_H -I. -I$(INC)

.PHONY: all lib headers report clean

all: lib

lib: $(BUILD)/libgslstats.a

headers: $(INC)/gsl/.stamp

$(INC)/gsl/.stamp: $(HEADERS)
	@mkdir -p $(INC)/gsl
	cp $(HEADERS) $(INC)/gsl/
	@touch $@

$(BUILD)/obj/%.o: %.c $(INC)/gsl/.stamp $(TEMPLATES) config.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CPPFLAGS) -I$(dir $<) -c $< -o $@

$(BUILD)/libgslstats.a: $(OBJS)
	rm -f $@
	$(AR) rcs $@ $(OBJS)

$(BUILD)/robust_report: tools/robust_report.c $(BUILD)/libgslstats.a
	$(CC) $(CFLAGS) -I$(INC) $< $(BUILD)/libgslstats.a -lm -o $@

report: $(BUILD)/robust_report
	$(BUILD)/robust_report

clean:
	rm -rf $(BUILD)
