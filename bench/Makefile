CXX ?= c++
CXXFLAGS ?= -O3 -std=c++11 -DUSE_COEFFICIENTS -DNDEBUG -DASSEMBLE_REDUCTION_MATRIX

ripser_bench: ripser_bench.cpp ../src/ripser/ripser.cpp
	$(CXX) $(CXXFLAGS) -o $@ ripser_bench.cpp

run: ripser_bench
	./ripser_bench

clean:
	rm -f ripser_bench

.PHONY: run clean
