# NozzleFlow — 1D compressible flow solver
#
#   make            build the solver into ./nozzle
#   make run        build and run the shock-tube example
#   make clean      remove the binary and simulation output

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
SRC       = src/main.cpp src/methods.cpp
BIN       = nozzle

$(BIN): $(SRC) src/methods.h src/constants.h
	$(CXX) $(CXXFLAGS) -o $(BIN) $(SRC)

run: $(BIN)
	./$(BIN) examples/shock_tube.in

clean:
	rm -f $(BIN) salida.dat sonda.dat

.PHONY: run clean
