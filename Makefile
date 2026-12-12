RUSTC ?= rustc
.PHONY: demo clean
demo: bulletin
	./bulletin
libtextwrap.rlib: $(shell find src -name '*.rs')
	$(RUSTC) -O --edition 2021 --crate-name textwrap --crate-type rlib src/lib.rs -o $@
bulletin: bulletin.rs libtextwrap.rlib
	$(RUSTC) -O --edition 2021 bulletin.rs --extern textwrap=libtextwrap.rlib -o $@
clean:
	rm -f bulletin libtextwrap.rlib
