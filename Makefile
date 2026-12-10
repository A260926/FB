# Serial (no MPI) build of HydroC99_2DMpi.
CC      ?= cc
OPT     ?= -O3
CFLAGS  ?= $(OPT) -g -fgnu89-inline -Wno-deprecated-declarations
LDLIBS  ?= -lm
BUILD   ?= build

# The numerical kernels already carry OpenMP pragmas.  Enable OpenMP when the
# compiler selected through CC supports it.  The Apple command-line clang
# ships without OpenMP; if the default CC cannot compile it, fall back to the
# Homebrew LLVM toolchain when it is installed.  If neither works the code
# builds and runs as a pure serial program.
OPENMP_FLAGS :=
ifeq ($(shell $(CC) -fopenmp -x c -c /dev/null -o /dev/null 2>/dev/null && echo yes),yes)
  OPENMP_FLAGS := -fopenmp
else ifneq ($(wildcard /opt/homebrew/opt/llvm/bin/clang),)
  CC := /opt/homebrew/opt/llvm/bin/clang
  OPENMP_FLAGS := -fopenmp
endif
CFLAGS  += $(OPENMP_FLAGS)
LDLIBS  += $(OPENMP_FLAGS)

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
