# BufferedWriter vs Writer

This repository adds `Conn.BufferedWriter(ctx, typ) (BufferedMessageWriter, error)`
alongside the original `Conn.Writer`. Both stream one WebSocket message and
both reuse the same frame writer, locks and permessage-deflate machinery in
`write.go` / `compress.go`. They differ in **when the compression decision is
made** and in the delivery guarantees of `Flush`.

## The problem with the original Writer

`Writer` preserves the library's historical, immediately streaming behavior:
the permessage-deflate decision is made from the **first `Write` only**.
In `msgWriter.Write`, compression is enabled when the first write starts the
message (`opcode != opContinuation`) and `len(p) >= c.flateThreshold`.

That means the same logical text can take a different compression path
depending on how the caller chunks it:

| Call pattern (threshold = 8) | Decision |
| --- | --- |
| one `Write([]byte("aa" + 16×"b"))` (18 bytes) | compressed, first frame `RSV1=1` |
| `Write("aa")` then `Write(16×"b")` via `Writer` | first write is 2 bytes < 8 and the opcode becomes `continuation` after the first plain frame, so compression is **never** enabled |

The bytes on the wire are still a valid WebSocket message in both cases, but
the compression choice (and therefore the `RSV1` bit on the first frame and
the wire size) is an artifact of write boundaries.

## What BufferedWriter does differently

`BufferedWriter` decides from the **accumulated length of the whole message
before the first data frame is emitted**:

1. **No negotiated compression** (`copts == nil`): no accumulation. Every
   `Write` is framed immediately, exactly like the ordinary `Writer`.
2. **Compression negotiated, still below threshold**: accepted bytes are held
   in a bounded prefix cache (`msgWriter.prefix`). The cache never reaches the
   threshold as a whole: the write that crosses it is fed to the compressor
   directly instead of being appended, so no unbounded message buffer is
   allocated.
3. **Cumulative length reaches `CompressionThreshold`**: the cached prefix and
   the crossing write are handed, in order, to the **same** `flate.Writer`
   (with the existing `trimLastFourBytesWriter` that strips the terminal
   `00 00 ff ff` marker). The first emitted frame uses the message's initial
   opcode (`text`/`binary`) and `writeFrame` sets `RSV1`; later frames are
   `continuation` with `RSV1` clear.
4. **`Close` before the threshold**: the cached prefix is sent as one final
   plaintext frame (`fin=1`, `RSV1=0`, initial opcode). An empty message is
   closed with one empty final frame.

Because the decision is based on cumulative bytes, `Write("aa")` +
`Write(16×"b")` and one 18-byte `Write` now make the same choice.

## Flush semantics

`BufferedMessageWriter` adds `Flush() error` (it embeds `io.WriteCloser`):

- **Before the threshold with cached prefix**: `Flush` delivers the prefix as
  the first plaintext frame and **commits the entire message to plaintext**.
  `bufPlain` locks the decision: every later write, even a very large one, is
  sent as plaintext continuation frames. `RSV1` can never appear midway through
  a fragmented message. A `Flush` with an empty prefix only records the
  commitment and creates no empty data frame.
- **Compression already active**: `Flush` calls `flate.Writer.Flush` for real
  so pending compressed output is pushed through the trim writer into
  non-final frames, then flushes the underlying `bufio.Writer`. The message is
  **not** ended (no final frame) and the `flate.Writer` is neither reset nor
  returned to the pool, so the cross-message context-takeover dictionary is
  preserved. A repeated `Flush` with no new input skips the compressor flush
  (an idle `flate.Flush` would emit another sync marker and could create
  redundant frames); it only pushes already framed bytes.
- **Plaintext streaming / after an early commit**: `Flush` just flushes the
  `bufio.Writer` so frames reach the connection promptly; it never creates a
  frame itself.
- `Flush` with no pending content never emits an empty data frame. `Close`
  still always terminates the message, including the zero-write empty case.

All buffer flushes of the shared `*bufio.Writer` go through
`Conn.flushWriteBuf`, which takes `writeFrameMu`; therefore a `Ping` (or any
control frame) can be sent independently while bytes sit in the prefix cache
and interleaves safely with data frames.

## Compression contexts and failure conventions

The buffered path reuses the single `msgWriter` owned by the `Conn`, so it
inherits the library's existing lifecycle and locking:

- `mu` serializes whole-message lifetimes (the same lock `Writer` and the
  one-shot `Write` use), so the two entries remain mutually exclusive.
- `writeMu` serializes individual `Write`/`Flush`/`Close` calls and is
  released by `defer` on every return path; a failed operation never leaves it
  held.
- `CompressionContextTakeover`: the `*flate.Writer` (and its 32 KiB sliding
  window) stays attached to `msgWriter` across messages. A short plaintext
  message never touches the compressor, so it cannot pollute the next
  compressed message's dictionary.
- `CompressionNoContextTakeover`: each compressed `Close` returns the
  `*flate.Writer` to `flateWriterPool` and clears the reference, matching the
  original strategy.
- On write errors the accepted-byte count and error propagation follow the
  existing `msgWriter` conventions; the prefix is released only after it has
  been accepted by the compressor and there is no retry path that could send
  it twice.

## Compatibility

The original `Writer`, `Conn.Write` and all existing behavior are unchanged:
`msgWriter.reset` always selects the legacy mode, and the legacy
first-`Write` decision (including the small-first-chunk behavior) is
preserved. `Flush` exists on the shared concrete writer but is only part of
the new `BufferedMessageWriter` interface; callers of `Writer` see exactly
`io.WriteCloser` as before.

The behavior is verified by `task_cases_test.go` (`TestTaskNormal`,
`TestTaskInteraction`, `TestTaskFailure`, recorded through
`task_support/taskcheck`) and by the fixed public frame consumer copied in by
`task_support/run.sh target`, which inspects the `RSV1` bit and the final
frame on the wire.
