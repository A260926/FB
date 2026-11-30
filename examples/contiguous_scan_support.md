# Contiguous scan mode: supported surface

The streaming "contiguous" block mode (enabled with
`yr_scanner_set_contiguous_mode`) is intentionally narrower than YARA's normal
scan path. It exists to keep a signature alive across memory-block boundaries
and over spans longer than the legacy 4096-byte verification window, while
feeding each input byte exactly once and never reassembling the input.

## What is supported

String declarations compiled in the same process as the running scanner:

- ASCII string literals, including the `nocase` modifier.
- Ordinary regular expressions built from:
  - byte literals and negated literals
  - `.` (with and without the `s` / dotall modifier)
  - character classes and negated classes, including `\w \W \d \D \s \S`
  - concatenation and non-capturing alternation `( ... | ... )`
  - greedy and non-greedy `*` and `+`, and bounded repetitions `{n,m}`
  - start/end anchors `^` and `$`
- The `fullword` modifier.
- Rule conditions that only consume match results: plain string presence, and
  the `#` (count), `@` (offset) and `!` (length) operators together with
  boolean and integer logic.

Anchors and word boundaries are interpreted per contiguous **run**: a run is
a maximal sequence of blocks whose addresses are adjacent. A positive address
gap or a `fetch_data` failure ends a run, so `^`/`$` and `fullword` never span
a gap and are evaluated against the run's real beginning and end.

## What is rejected

Enabling the mode fails with `ERROR_INVALID_ARGUMENT` (before any block is
read) when the rules use anything outside that surface, rather than silently
falling back to block-local behavior:

- hex strings, wide/xor/base64/base64-wide encodings, and chained strings that
  the compiler split around a large gap
- regular expressions that can match the empty string, and the hex-only masked
  literal / wildcard-repeat nodes
- module imports and the `int8/16/32` / `uint8/16/32` memory-reading functions
  in conditions (the engine retains only bounded match prefixes, not arbitrary
  scanned memory)
- `SCAN_FLAGS_FAST_MODE` and process-memory scans
- rules loaded back from a compiled-rules file: the streaming representation is
  kept as side data outside the saved arena, so the historical save/load format
  is unchanged and loaded rules have no representation to enable

## Resource and matching semantics

- `max_states` bounds the total number of live/pending matching states held by
  one scanner. Reaching it fails the scan with `ERROR_TOO_MANY_RE_FIBERS`; no
  candidate is dropped to make room.
- Each state keeps at most `YR_CONFIG_MAX_MATCH_DATA` bytes of real matched
  prefix. The full match length is always retained numerically in
  `YR_MATCH.match_length`; `data_length` is capped, and the snippet is a private
  copy so reusing a block's scratch buffer cannot corrupt it.
- Distinct absolute match starts are counted separately for `#`/`@`/`!`. For a
  single start, a greedy regexp keeps the longest result and other strings keep
  the first (shortest) one; multiple derivations of the same state are not
  double-counted.
- Matches are published through the same notebook and `YR_MATCH` lists as the
  legacy path, so the existing condition VM and rule callbacks consume them
  unchanged. Rule callbacks and the condition VM run only when a scan reaches a
  real end; `ERROR_BLOCK_NOT_READY` suspends the scan while preserving every
  state, and no partial result is published meanwhile.
