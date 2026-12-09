# ALAC hardening harness
#
# Builds the codec plus a standalone test driver that exercises the public
# ALACDecoder interface with exact-size packet and output buffers (no readable
# padding, mirroring mapped-file packet slices).
#
#   make asan    sanitizer build (AddressSanitizer + UBSan, project policy:
#                signed integer overflow in the predictor is an intentional
#                two's-complement wrap and stays disabled)
#   make opt     optimized build for benchmarking
#   make clean
#
# Then:
#   ./alac_harness gen  <file>                 generate a valid corpus
#   ./alac_harness verify <file>               byte-exact PCM round-trip check
#   ./alac_harness edge                        hand-crafted pathological packets
#   ./alac_harness fuzz <file> <iters> [seed]  deterministic mutation fuzzing
#   ./alac_harness bench <file> [rounds] [full]
#         env BENCH_DEPTH/BENCH_CH/BENCH_MINRATIO select subsets; BENCH_MINRATIO
#         isolates the high-entropy (noisy, incompressible) frames that model
#         the field/vinyl workload where the entropy coder dominates.

REPO := ../..
CODEC := $(REPO)/codec
SRCS := $(wildcard $(CODEC)/*.c $(CODEC)/*.cpp)
HDRS := $(wildcard $(CODEC)/*.h)
CXX ?= clang++

.PHONY: all asan opt clean

all: opt

opt: alac_harness

asan: alac_harness_asan

alac_harness: alac_harness.cpp $(SRCS) $(HDRS)
	$(CXX) -x c++ -O3 -w -I$(CODEC) alac_harness.cpp $(SRCS) -o $@

alac_harness_asan: alac_harness.cpp $(SRCS) $(HDRS)
	$(CXX) -x c++ -g -O1 -fsanitize=address,undefined \
		-fno-sanitize=signed-integer-overflow -fno-omit-frame-pointer -w \
		-I$(CODEC) alac_harness.cpp $(SRCS) -o $@

clean:
	rm -f alac_harness alac_harness_asan
