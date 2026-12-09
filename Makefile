GO ?= go
BIN := $(CURDIR)/.bin
SAMPLES := $(wildcard cmd/lpstat/testdata/*.lp)

.PHONY: build test stream-check clean

build:
	$(GO) build -o $(BIN)/lpstat ./cmd/lpstat

test:
	$(GO) test ./lineprotocol/

# Decode each sample from memory and from a stream and compare the results;
# also report heap allocation of the streaming run.
stream-check: build
	@status=0; for f in $(SAMPLES); do \
		for mode in "" -full; do \
			$(BIN)/lpstat $$mode -whole $$f > $(BIN)/whole.out 2>&1; \
			$(BIN)/lpstat $$mode -mem $$f > $(BIN)/stream.out 2> $(BIN)/stream.err; rc=$$?; \
			size=$$(wc -c < $$f | tr -d " "); \
			if [ $$rc -eq 0 ] && cmp -s $(BIN)/whole.out $(BIN)/stream.out; then res=same; else res=DIFFERENT; status=1; fi; \
			printf "%-28s %-6s %-10s input %8s bytes, %s\n" $$f "$${mode:-basic}" $$res $$size "$$(grep -h "^heap:" $(BIN)/stream.err || tail -n 1 $(BIN)/stream.err)"; \
		done; \
	done; exit $$status

clean:
	rm -rf .bin
