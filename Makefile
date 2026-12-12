CXXFLAGS ?= -O2 -std=c++17
.PHONY: demo clean
demo: rail_demo
	./rail_demo
rail_demo: fem1d_lagrange.cpp fem1d_lagrange.hpp rail_demo.cpp
	$(CXX) $(CXXFLAGS) fem1d_lagrange.cpp rail_demo.cpp -o $@
clean:
	rm -f rail_demo
