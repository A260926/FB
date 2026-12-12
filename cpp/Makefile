CXX ?= c++
CXXFLAGS ?= -O2 -std=c++11 -Wall

all: fc_batch fc_gen

fc_batch: fc_batch.cpp linkage_vector.hpp ward_fast.hpp ../src/fastcluster.cpp
	$(CXX) $(CXXFLAGS) -o $@ fc_batch.cpp

fc_gen: fc_gen.cpp
	$(CXX) $(CXXFLAGS) -o $@ fc_gen.cpp

demo: all
	./demo.sh

clean:
	rm -f fc_batch fc_gen

.PHONY: all demo clean
