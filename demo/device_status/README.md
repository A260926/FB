# Device status demo — keyed coalescing broadcast

A small, dependency-free demo for Melody's optional **keyed coalescing
broadcast** entry point (`BroadcastCoalesced`). It models a device-status
page:

- A simulator emits a status frame for every device every `25ms` and publishes
  each frame with the business key `device:<id>:status` via
  `m.BroadcastCoalesced(key, payload)`.
- Every `2s` it publishes a command frame via the ordinary `m.Broadcast(...)`.
  Ordinary messages are ordering barriers for coalescing.

No persistence, no message broker, no new dependencies — only the Melody
module and `gorilla/websocket` (already required).

## Run

```bash
go run ./demo/device_status -addr :8080
```

Then open <http://localhost:8080>. The dashboard shows one row per device with
its latest sequence/temperature/CPU and a ordered log of command barriers.

Useful flags:

```bash
go run ./demo/device_status -addr :8080 -devices 5 -rate 10ms
```

## What to observe

On a fast network the browser keeps up and most frames are delivered. To see
the coalescing behavior, throttle the browser tab / network (e.g. Chrome
DevTools → Network → Slow 3G, or leave the page backgrounded) so the
connection's write queue backs up:

- For each device key, only the **newest** still-queued status is written; a
  long tail of stale `dev-x` states cannot fill the per-connection queue.
- Command frames sent through the ordinary path are never merged and always
  appear in order relative to the status frames around them. The queue rule is
  `A1, A2, C, A3 → A2, C, A3`: the two `A` values before the command barrier
  collapse to `A2`, while `C` and the post-barrier `A3` are preserved.
- The server logs aggregate `connections`, `sent_frames` (frames for which the
  write actually succeeded) and `buffer_full` (new slots rejected because the
  queue was at capacity; replacing an existing keyed entry never counts).

## Automated proof

The ordering, capacity, copy, scheduling and callback guarantees are exercised
by the package tests (they use in-memory `net.Pipe` WebSocket connections and a
scripted blocking write end, so no TCP port is required):

```bash
go test -race -count=1 -v \
  -run 'TestWriteQueue|TestWritePump|TestBroadcastCoalesced|TestPipeCoalesced|TestPipeMelodyClose|TestCoalescedBroadcast' \
  .
```

Key tests:

| Test | Proves |
| --- | --- |
| `TestWriteQueueBarrierSplitsInterval` | `A1,A2,C,A3` is dequeued as `A2,C,A3`; barriers split merge intervals |
| `TestWriteQueueCapacityCountsWaitingEntries` | Capacity counts waiting slots; first keyed enqueue can be full; replacement needs no slot; close bypasses capacity |
| `TestWriteQueueCopiesCallerSlice` | Caller-mutated slices cannot pollute queued payloads |
| `TestWriteQueuePoppedEntryIsImmutable` | A popped/in-flight entry cannot be replaced |
| `TestWritePumpBarrierSequenceAndSentCallbacks` | Real `writePump` writes `A2,C,A3`; sent callbacks report exactly those writes |
| `TestWritePumpInFlightWriteIsImmutable` | A write blocked in the network cannot be mutated; queued same-key updates still merge |
| `TestWritePumpErrorCallbackMatchesRealFailure` | Error callback reports the real write failure; no sent callback for the failed frame |
| `TestBroadcastCoalescedFastConnectionNotBlockedBySlow` | A blocked slow session does not delay the broadcast loop or a fast session |
| `TestPipeCoalescedFilterIndependentPerConnection` | Filter is evaluated per connection; non-matching sessions are never enqueued |
| `TestPipeCoalescedSentCallbacksMatchClientReads` | Server sent callbacks mirror the frames the client actually read |
