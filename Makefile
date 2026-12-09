# Convenience wrapper around the CMake build plus the stream_check tool.
BUILD ?= build
CXX ?= c++

all: $(BUILD)/stream_check

$(BUILD)/libsnappy.a: $(wildcard *.cc *.h) CMakeLists.txt
	cmake -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=Release -DSNAPPY_BUILD_TESTS=OFF -DSNAPPY_BUILD_BENCHMARKS=OFF >/dev/null
	cmake --build $(BUILD) -j4 >/dev/null

$(BUILD)/stream_check: tools/stream_check.cc $(BUILD)/libsnappy.a
	$(CXX) -std=c++17 -O2 -fno-rtti -I. -I$(BUILD) $< $(BUILD)/libsnappy.a -o $@

check: $(BUILD)/stream_check
	$(BUILD)/stream_check samples/*.sz

clean:
	rm -rf $(BUILD)

.PHONY: all check clean
