# Decode the sample CAF files with a sanitizer build of alacconvert.
CXX ?= clang++
SAN = -g -O1 -fsanitize=address,undefined -fno-sanitize=shift-base,signed-integer-overflow -fno-omit-frame-pointer
SRCS = $(wildcard ../codec/*.c ../codec/*.cpp) ../convert-utility/main.cpp ../convert-utility/CAFFileALAC.cpp

check: build/alacconvert
	@for f in samples/*.caf; do \
		n=$$(basename $$f .caf); echo "== $$f"; \
		./build/alacconvert $$f build/$$n.wav > /dev/null 2> build/$$n.err \
			&& echo "   ok" || { echo "   FAILED (see build/$$n.err)"; head -n 3 build/$$n.err; }; \
	done

build/alacconvert: $(SRCS)
	mkdir -p build
	$(CXX) -x c++ -w $(SAN) -I../codec $(SRCS) -o $@

clean:
	rm -rf build

.PHONY: check clean
