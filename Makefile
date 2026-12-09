# Serial build of SWE (single block, f-wave solver, VTK output, no MPI/NetCDF).
CXX      ?= c++
CXXFLAGS ?= -O2 -g
CXXFLAGS += -std=c++20 -W -Wall -Wextra -DWITH_SOLVER_FWAVE -ISource -ISolvers
BUILD    ?= build

LIB_SRCS := $(wildcard Source/Blocks/*.cpp) $(wildcard Source/Scenarios/*.cpp) \
            $(wildcard Source/Writers/*.cpp) $(wildcard Source/Tools/*.cpp)
LIB_OBJS := $(patsubst %.cpp,$(BUILD)/%.o,$(LIB_SRCS))
HDRS     := $(wildcard Source/*.hpp Source/*/*.hpp Solvers/*.hpp)

all: $(BUILD)/SWE-Serial-Runner

$(BUILD)/%.o: %.cpp $(HDRS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/libswe.a: $(LIB_OBJS)
	ar rcs $@ $^

$(BUILD)/SWE-Serial-Runner: Source/Runners/Serial-Runner.cpp $(BUILD)/libswe.a
	$(CXX) $(CXXFLAGS) $< $(BUILD)/libswe.a -o $@

# Parabolic bowl (Thacker) at a few resolutions
demo: $(BUILD)/SWE-Serial-Runner
	./run_bowl.sh

clean:
	rm -rf $(BUILD)

.PHONY: all demo clean
