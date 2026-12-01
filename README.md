# hls.js — `preserveBufferOnLevelSwitch`

This task snapshot adds an opt-in level-switch strategy for the quality menu
path (`hls.nextLevel = index`, which calls `StreamController.nextLevelSwitch()`).
The upstream fast switch (estimate the fetch delay from the **old** playlist's
average segment duration and search for a flush position inside the old
buffer) remains the default and is unchanged.

## Configuration

```js
const hls = new Hls({
  // Defaults to false: the legacy fast-switch behavior is used.
  preserveBufferOnLevelSwitch: true,
});
```

| Option | Type | Default | Used by |
| --- | --- | --- | --- |
| `preserveBufferOnLevelSwitch` | `boolean` | `false` | `StreamController.nextLevelSwitch()` |

When `false` (the default), `nextLevel` behaves exactly as before
(`calculateOptimalSwitchPoint()` + `scheduleTrackSwitch()`). The baseline
check (`task_support/run.sh baseline`) covers that path.

## What the new mode does

With `preserveBufferOnLevelSwitch: true`, the switch is planned at a
**timeline-aligned target segment boundary** `b` that preserves the continuous
playback prefix instead of estimating a flush offset inside the old buffer.

Candidate boundaries are the start points of the **target** playlist's
fragments. The two playlists are never matched by equal sequence number;
alignment is by shared timeline time.

For every candidate `b` (target fragment `f` with its **own** duration
`f.duration`), the estimated arrival delay in seconds is

```
T = 1 + ttfbEstimate/1000
      + maxBitrate * f.duration / (bandwidthEstimate * abrBandWidthUpFactor)
```

The candidate is accepted only when all of the following hold:

1. **The currently playing old fragment is preserved.** `b` is not earlier
   than the end of the old-level fragment covering the playhead
   (`b >= oldFragment.end`).
2. **The boundary is inside the real continuous buffered interval of the
   playhead.** The raw `SourceBuffer`/media `buffered` `TimeRanges` are used —
   the hole-tolerant ranges merged by `BufferHelper` (`maxBufferHole`) are
   deliberately **not** the continuity basis. A candidate in another raw
   range (across a hole) is rejected.
3. **No discontinuity is crossed.** The target fragment at `b` has the same
   continuity counter as the old fragment at the playhead (`f.cc ===
   oldFragment.cc`).
4. **The segment can arrive in time.**
   - playing: `currentTime + playbackRate * T <= b`;
   - paused: playback advancement is zero (`currentTime <= b`).
5. **Estimates are legal.** Bandwidth, `abrBandWidthUpFactor`, target max
   bitrate and candidate duration must all be finite and positive; otherwise
   no decision is made and the buffer is not flushed.

The **earliest feasible** `b` is selected. Only after the decision is computed
does the controller flush `[b, Infinity)` through the existing
`BufferController` operation queue (`BUFFER_FLUSHING` → SourceBuffer `remove`
→ `BUFFER_FLUSHED`), cancel the now-superseded in-flight fragment through the
normal `abortCurrentFrag()`/`FragmentTracker` path, and let the regular tick
scheduling load the target fragment starting at `b`. The queue,
`FragmentTracker` eviction and the next fragment selection stay consistent;
no direct SourceBuffer mutation, seek, pause or MediaSource rebuild is used.

If the target details are not loaded yet, no boundary is aligned, no candidate
is feasible, the playlist does not declare independent segments, or the
estimate is illegal, the existing buffer and useful in-flight requests are
kept and normal sequential loading continues. The original
`LEVEL_LOADED` playlist event re-runs the attempt with the then-current
playhead, playback rate, bandwidth estimate and latest target level. Only the
target of the most recent `hls.nextLevel` request may trigger that retry, so a
late playlist for a superseded target cannot execute a stale switch; the
same `target@boundary` is not flushed twice.

### Worked example (from the task spec)

Playhead `1s`, `playbackRate = 2`, the old fragment covers `[0,4]` and the
old buffer is continuously buffered to `16s`; bandwidth `2 Mbps`, target
max bitrate `1 Mbps`, TTFB `100 ms`, `abrBandWidthUpFactor = 1`:

- target fragment starting at `4` with duration `4`: `T = 3.1s`, playhead at
  arrival `1 + 2*3.1 = 7.2 > 4` → cannot switch at `4`;
- target fragment starting at `8` with duration `2`: `T = 2.1s`, playhead at
  arrival `1 + 2*2.1 = 5.2 <= 8` → `b = 8` is the earliest feasible boundary.

## Playlist requirement and supported scope

The target media playlist must declare
[`EXT-X-INDEPENDENT-SEGMENTS`](https://datatracker.ietf.org/doc/html/rfc8216#section-4.3.2.2)
so the boundary segment is independently decodable. The parser now retains
this information on `LevelDetails.independentSegments`
(`src/loader/level-details.ts`, set in `src/loader/m3u8-parser.ts`).
A playlist without the tag falls back to keeping the buffer and normal
sequential loading — no early replacement is performed.

Supported in this mode:

- same codec between the old and target renditions;
- muxed audio/video **complete segment** playlists (no LL-HLS parts);
- VOD (`#EXT-X-ENDLIST`) and live sliding playlists;
- the main playlist chain (`hls.nextLevel` → `StreamController`).

Out of scope (the new mode declines and keeps normal loading):

- alternate audio tracks / audio-only renditions (`AudioStreamController` and
  alt-audio switching are not extended);
- Low-Latency HLS `EXT-X-PART` playlists;
- codec conversion between levels (different codec sets).

The legacy fast switch remains available and is still the default for
`preserveBufferOnLevelSwitch: false`.

## Tests and demo

```bash
# Baseline (legacy switch numeric/flush behavior) — must print HLS_BASELINE ...
bash task_support/run.sh baseline

# New feature: runs tests/target-switch.cjs (candidates/events/playout groups)
# and examples/target-switch.cjs, then checks the GROUP/TARGET_COMPLETE markers.
bash task_support/run.sh target
```

- `tests/target-switch.cjs` exports
  `{ group, name, run(check) }` cases in the `candidates`, `events` and
  `playout` groups. It uses the production `M3U8Parser`, `Hls` controllers,
  `FragmentTracker` and `BufferController`; the clock/network and the strict
  SourceBuffer that rejects overlapping `remove`/`append` while `updating` are
  doubles from `tests/helpers/target-switch-kit.cjs`. Candidate algorithm and
  state transitions are never implemented in the doubles. The playout cases
  manually complete the real queued remove/append and assert the actual target
  fragment is requested and produces `FRAG_BUFFERED`, while the old prefix is
  not deleted and tracker state matches the flushed suffix.
- `examples/target-switch.cjs` constructs two aligned playlists itself, drives
  the same chain and prints the operation log; success ends with
  `HLS_SWITCH_DEMO_OK`.

## Implementation files

- `src/config.ts` — new `preserveBufferOnLevelSwitch` config (default `false`).
- `src/loader/level-details.ts` — `LevelDetails.independentSegments`.
- `src/loader/m3u8-parser.ts` — parse `EXT-X-INDEPENDENT-SEGMENTS`.
- `src/controller/preserve-buffer-switch.ts` — pure candidate evaluation and
  the specified `T` formula.
- `src/controller/base-stream-controller.ts` — opt-in branch in
  `nextLevelSwitch()` and the `preserveBufferOnLevelSwitch` hook.
- `src/controller/stream-controller.ts` — main-playlist execution, scope/codec
  guards, playing-fragment resolution, flush/abort/state wiring and the
  `LEVEL_LOADED` retry with superseded-request protection.
- `tests/target-switch.cjs`, `tests/helpers/target-switch-kit.cjs`,
  `examples/target-switch.cjs` — verification and demo.

The rest of this repository is the vendored hls.js source snapshot described
in `UPSTREAM_README.md`.
