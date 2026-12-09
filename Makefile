CXX      ?= c++
CXXFLAGS ?= -O2 -std=c++11 -Wall -Wextra -pedantic
CPPFLAGS += -Iinclude

EXAMPLES := checkpoints checkpoints2 distributions helpers multi_channel \
            multi_channel_disabled_channels two_dimensional_distribution vegas \
            vegas_stop_after_precision long_run

BIN := build

all: $(addprefix $(BIN)/,$(EXAMPLES))

$(BIN)/%: examples/%.cpp $(wildcard include/hep/*.hpp include/hep/mc/*.hpp)
	@mkdir -p $(BIN)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

run-long: $(BIN)/long_run
	./$(BIN)/long_run

clean:
	rm -rf $(BIN)

.PHONY: all run-long clean
