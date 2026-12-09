# CPU-only build of warp-ctc (the CUDA/Torch parts are not part of this tree).
CXX      ?= c++
CXXFLAGS ?= -O2 -std=c++14
CPPFLAGS += -DCTC_DISABLE_OMP -Iinclude
BUILD    := build

all: $(BUILD)/test_cpu $(BUILD)/sharpness_sweep

$(BUILD)/ctc_entrypoint.o: src/ctc_entrypoint.cpp include/ctc.h $(wildcard include/detail/*.h)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

$(BUILD)/libwarpctc.a: $(BUILD)/ctc_entrypoint.o
	ar rcs $@ $^

$(BUILD)/test_cpu: tests/test_cpu.cpp tests/test.h $(BUILD)/libwarpctc.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< $(BUILD)/libwarpctc.a -o $@

$(BUILD)/sharpness_sweep: examples/sharpness_sweep.cpp $(BUILD)/libwarpctc.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< $(BUILD)/libwarpctc.a -o $@

test: $(BUILD)/test_cpu
	./$(BUILD)/test_cpu

demo: $(BUILD)/sharpness_sweep
	./$(BUILD)/sharpness_sweep

clean:
	rm -rf $(BUILD)

.PHONY: all test demo clean
