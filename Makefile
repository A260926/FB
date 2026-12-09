# Serial (no MPI) build of HydroC99_2DMpi.
CC      ?= cc
OPT     ?= -O2
CFLAGS  ?= $(OPT) -g -fgnu89-inline -Wno-deprecated-declarations
LDLIBS  ?= -lm
BUILD   ?= build

SRCS = SplitSurface.c cmpflx.c compute_deltat.c conservar.c constoprim.c \
       equation_of_state.c hydro_funcs.c hydro_godunov.c hydro_utils.c main.c \
       make_boundary.c parametres.c perfcnt.c qleftright.c riemann.c slope.c \
       trace.c utils.c vtkfile.c cclock.c
OBJS = $(addprefix $(BUILD)/,$(SRCS:.c=.o))

all: $(BUILD)/hydro

$(BUILD)/hydro: $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) -o $@ $(LDLIBS)

$(BUILD)/%.o: src/%.c src/*.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD)

.PHONY: all clean
