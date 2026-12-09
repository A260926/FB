CXX      ?= c++
CXXFLAGS ?= -O2 -std=c++11 -w

all: build/plate_conduction

build/plate_conduction: apps/plate_conduction.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -I. $< -o $@

# Grid-refinement study of the plate model: SI assembly with the default
# preconditioner settings, then the scaled assembly with a stronger fill setting.
demo: build/plate_conduction
	./build/plate_conduction si 20 1e-3 80 160 320 640
	./build/plate_conduction scaled 150 1e-4 80 160 320 640

clean:
	rm -rf build

.PHONY: all demo clean
