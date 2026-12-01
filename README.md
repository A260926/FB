superctr/adpcm production codecs, Unlicense. Original C/H and LICENSE are unchanged.
The local Makefile builds the codec archive and upstream converter, and includes yma_timeline.c when supplied.
No third-party library is required; use a C11 compiler, make, ar and the system C/math runtime.
Run bash task_support/run.sh baseline. Target expects tests/timeline_test.c and examples/timeline.c.

## yma_timeline: continuous-predictor ADPCM-A clips

`yma_timeline.h` adds an immutable, reference-counted `yma_clip` that describes
a mono ADPCM-A sample timeline by composition instead of by materializing
samples:

```c
yma_clip *yma_clip_new(const uint8_t *data, size_t bytes,
                       uint64_t first_nibble, uint64_t count);
yma_clip *yma_clip_concat(const yma_clip *a, const yma_clip *b);
yma_clip *yma_clip_repeat(const yma_clip *a, uint64_t times);
yma_clip *yma_clip_slice(const yma_clip *a, uint64_t first, uint64_t count);
uint64_t yma_clip_length(const yma_clip *clip);
void yma_clip_release(yma_clip *clip);
```

Positions and lengths count decoded mono samples; every nibble yields one
sample and the high nibble comes first. `yma_clip_new` copies the input bytes
and accepts at most 1048576 bytes; `data` may be NULL only with `bytes == 0`.
Constructors return NULL for out-of-range requests, `uint64_t` length
overflow, allocation failure, or structure depth above 64, and they leave
existing objects usable. A leaf has depth 1; any other clip has depth
1 + the largest child depth.

`yma_cursor` walks a clip with the real hardware predictor:

```c
yma_cursor *yma_cursor_new(const yma_clip *clip);
void yma_cursor_free(yma_cursor *cursor);
int yma_cursor_seek(yma_cursor *cursor, uint64_t position);
uint64_t yma_cursor_tell(const yma_cursor *cursor);
int yma_cursor_read(yma_cursor *cursor, int16_t *out, size_t capacity,
                    size_t *written);
void yma_cursor_stats(const yma_cursor *cursor, yma_seek_stats *stats);
```

A cursor owns an independent reference to the track and starts at position 0
with predictor history 0 and step index 0. Seeking to any position yields the
same predictor state as decoding every preceding nibble from the start,
including across cut points and repeat boundaries. Seeking to `length` is a
recoverable EOF; out-of-range seeks fail and change neither position nor
state. Reads produce real PCM (the 12 bit predictor value scaled by 16) and
never pad at EOF. `capacity == 0` permits `out == NULL`; the other pointer
arguments must be valid.

`yma_seek_stats` reports `scalar_steps` (per-sample predictor steps actually
executed) and `map_entries` (transition map entries inspected) for the most
recent seek or read. Querying does not reset the counters. Summary
construction is not charged to the cursor.

### Continuous prediction vs. resetting the predictor

ADPCM-A is stateful: every decoded sample feeds the next predictor step. A
loop that restarts the predictor at each repeat (history = 0, step index = 0)
produces a discontinuity at the loop point, and the same is true for a splice
that resets state. A `yma_clip_repeat` or `yma_clip_concat` here deliberately
does **not** reset: the decoder simply continues from the state reached at the
end of the previous piece, so the loop seam is part of one long prediction
run. If you want the behavior of a hardware channel that restarts per
iteration, build separate cursors (or reset state yourself) instead of one
repeated clip.

Because the predictor's next step index depends only on the current step
index and nibble, and its history update is an addition modulo 4096, a run of
nibbles is a transition on the 49 step indices plus a ring delta. Those
transitions compose and can be raised to a power by squaring, so a track that
repeats a clip 2^40 times is seekable in bounded work without expanding it or
caching decoded PCM.
