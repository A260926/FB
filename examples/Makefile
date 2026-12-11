# Build the C++ core directly (no Python packaging needed) and run the
# relaxation example in the same physical setup written in two unit systems.
CXX      ?= c++
CXXFLAGS ?= -O2 -std=c++11 -DNDEBUG -w
INC      := -I../include -I../src
SRCS     := $(filter-out ../src/test.cpp,$(shell find ../src -name '*.cpp'))
OBJS     := $(patsubst ../src/%.cpp,build/%.o,$(SRCS))

all: build/relaxation

build/%.o: ../src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INC) -c $< -o $@

build/relaxation: relaxation.cpp $(OBJS)
	$(CXX) $(CXXFLAGS) $(INC) $< $(OBJS) -o $@

run: build/relaxation
	./build/relaxation 32 3 2    1    0 0.25
	./build/relaxation 32 3 2    1e-4 0 0.25
	./build/relaxation 32 3 1000 1    1 0.05
	./build/relaxation 32 3 1000 1e-4 1 0.05

clean:
	rm -rf build

.PHONY: all run clean
