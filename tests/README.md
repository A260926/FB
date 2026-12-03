# Transactional decode regression suite

This directory contains the Go regression tests for
`securecookie.DecodeMultiTransactional` (the transactional, optionally
validated multi-Codec decode entry added for the gob → JSON migration).

Run the suite from the repository root:

```sh
go test -count=1 -v ./tests
```

Or run it directly from this directory (Go discovers the module root via the
parent `go.mod`):

```sh
cd tests
go test -count=1 -v .
```

The acceptance script used by the task runs the legacy order baseline first
and then this suite:

```sh
bash ../task_support/check.sh
```

Coverage includes:

- Fixed, committed gob and JSON cookies issued by the real Codecs, decoded
  through the new entry with a business validation callback.
- A Codec double that writes ordinary struct fields (including a nested
  slice and map) and then returns an error; the discarded staging state is
  asserted not to reach the caller target. A contrast test shows the old
  `DecodeMulti` passes the target straight through.
- Business validation rejection stops the Codec sequence (later Codecs are
  not called) and returns a distinct `*securecookie.TxValidationError`.
- All-Codec-failed classification (`config`/`decode`/`internal`) and
  sanitized error text (no raw Codec errors or cookie content).
- Invalid targets / empty Codec lists are rejected before any Codec call.
- A panicking validation callback propagates and publishes nothing.
- The legacy `DecodeMulti` order/fallback behavior remains covered.
