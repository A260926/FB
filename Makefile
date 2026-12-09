CXX      ?= c++
CXXFLAGS ?= -O2 -std=c++11
INC      := -Ishared/DSPFilters/include
SRC      := $(wildcard shared/DSPFilters/source/*.cpp)
OBJ      := $(patsubst shared/DSPFilters/source/%.cpp,build/obj/%.o,$(SRC))

all: build/stepgain build/arraybench build/arraybench96 build/validate_golden \
     build/smoke_legacy build/smoke_fastpath

build/obj/%.o: shared/DSPFilters/source/%.cpp
	@mkdir -p build/obj
	$(CXX) $(CXXFLAGS) $(INC) -c $< -o $@

build/libDSPFilters.a: $(OBJ)
	ar rcs $@ $^

build/%: tools/%.cpp build/libDSPFilters.a
	$(CXX) $(CXXFLAGS) $(INC) $< build/libDSPFilters.a -o $@

# same analog designs at several channel sample rates
demo: build/stepgain
	@for fs in 50 200 1000; do ./build/stepgain lp 8 $$fs 0.001 30000; done
	@./build/stepgain lp 12 1000 0.001 30000
	@./build/stepgain hp 8 1000 0.001 30000
	@./build/stepgain cheb1 9 200 0.002 80000

bench: build/arraybench
	@./build/arraybench

bench96: build/arraybench96
	@./build/arraybench96

# Numerical correctness against the 50-digit golden step responses, plus smoke
# tests for the legacy filter families and the fast-path audio range.
check: build/validate_golden build/smoke_legacy build/smoke_fastpath
	@./build/validate_golden golden
	@./build/smoke_legacy
	@./build/smoke_fastpath

clean:
	rm -rf build

.PHONY: all demo bench bench96 check clean
