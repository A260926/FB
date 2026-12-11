# LIFE makefile

# Compiler command
CC=c++
CFLAGS=-O3 -std=c++17 -Wall -Wextra -Wno-unknown-pragmas

# Executable
EXE=LIFE

# Location of source, header and object files
DIR=.
SDIR=$(DIR)/src
HDIR=$(DIR)/inc
ODIR=$(DIR)/obj

# Get the sources and object files
SRCS:=$(wildcard $(SDIR)/*.cpp)
OBJS:=$(addprefix $(ODIR)/,$(notdir $(SRCS:.cpp=.o)))

# Include and library files (LAPACK from Accelerate on macOS, system LAPACK elsewhere)
INC=
ifeq ($(shell uname -s),Darwin)
LIB=-framework Accelerate
else
LIB=-llapack
endif

# Optional OpenMP build: make OMP=1
ifeq ($(OMP),1)
ifeq ($(shell uname -s),Darwin)
LIBOMP?=$(shell brew --prefix libomp 2>/dev/null)
CFLAGS+=-Xpreprocessor -fopenmp -I$(LIBOMP)/include
LIB+=-L$(LIBOMP)/lib -lomp
else
CFLAGS+=-fopenmp
endif
endif

# Build LIFE
$(EXE): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) $(LIB)

# Build object files
$(OBJS): $(ODIR)/%.o : $(SDIR)/%.cpp $(wildcard $(HDIR)/*.h) | $(ODIR)
	$(CC) $(CFLAGS) $(INC) -c -o $@ $<

$(ODIR):
	mkdir -p $(ODIR)

# Clean the project
.PHONY: clean
clean:
	rm -rf $(EXE) $(ODIR) Results *.out && mkdir $(ODIR)
