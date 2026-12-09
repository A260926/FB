# Decode the sample CAF files with a sanitizer build of alacconvert.
#
# Expected outcomes:
#   tone_ok.caf        -> decodes successfully
#   tone_bad_*.caf     -> the decoder must reject them with a non-zero exit and
#                         produce NO AddressSanitizer/UBSan reports on stderr
CXX ?= clang++
SAN = -g -O1 -fsanitize=address,undefined -fno-sanitize=shift-base,signed-integer-overflow -fno-omit-frame-pointer
SRCS = $(wildcard ../codec/*.c ../codec/*.cpp) ../convert-utility/main.cpp ../convert-utility/CAFFileALAC.cpp

# files that are supposed to decode cleanly versus be rejected
GOOD_SAMPLES = tone_ok
BAD_SAMPLES  = tone_bad_bits tone_bad_count tone_bad_depth

check: build/alacconvert
	@status=0; \
	for n in $(GOOD_SAMPLES); do \
		f=samples/$$n.caf; echo "== $$f (expect success)"; \
		if ./build/alacconvert $$f build/$$n.wav > /dev/null 2> build/$$n.err; then \
			echo "   ok: decoded"; \
		else \
			echo "   FAILED: valid file was rejected"; head -n 5 build/$$n.err; status=1; \
		fi; \
		if grep -Eq "ERROR: AddressSanitizer|runtime error" build/$$n.err; then \
			echo "   FAILED: sanitizer report on valid file"; head -n 5 build/$$n.err; status=1; \
		fi; \
	done; \
	for n in $(BAD_SAMPLES); do \
		f=samples/$$n.caf; echo "== $$f (expect rejection)"; \
		rm -f build/$$n.wav; \
		if ./build/alacconvert $$f build/$$n.wav > /dev/null 2> build/$$n.err; then \
			echo "   FAILED: corrupt file was accepted as valid"; status=1; \
		else \
			echo "   ok: rejected with non-zero exit"; \
		fi; \
		if grep -Eq "ERROR: AddressSanitizer|runtime error" build/$$n.err; then \
			echo "   FAILED: sanitizer report on corrupt file"; head -n 5 build/$$n.err; status=1; \
		fi; \
		if [ -f build/$$n.wav ]; then \
			echo "   FAILED: output produced for rejected packet"; status=1; \
		fi; \
	done; \
	exit $$status

build/alacconvert: $(SRCS)
	mkdir -p build
	$(CXX) -x c++ -w $(SAN) -I../codec $(SRCS) -o $@

clean:
	rm -rf build

.PHONY: check clean
