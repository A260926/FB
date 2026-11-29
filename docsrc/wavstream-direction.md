# Bidirectional WavStream playback

For clip review ("scrubbing") a playing WAV must be able to switch between
forward and reverse playback at any time, and continue forward from the same
spot afterwards. SoLoud provides this through a single new call:

```cpp
result Soloud::setWavStreamDirection(handle voice, int direction);
```

`direction` is only accepted as `+1` (forward) or `-1` (reverse). Any other
value, and any unsupported handle or configuration, returns
`INVALID_PARAMETER` and leaves playback state untouched.

## Scope

The feature is deliberately limited to the straightforward streaming case so
that every other configuration keeps its existing behaviour:

- the voice plays a `SoLoud::WavStream`,
- the underlying file is a RIFF WAV containing mono or stereo PCM16 or
  IEEE float32 samples,
- the voice is on the root mixer (not routed through a `Bus`),
- the voice is not looping and has no per-stream filters,
- the voice is not a 3D-processed voice.

Voice group handles, plain `Wav` sources, OGG/FLAC/MP3 streams, looping,
filtered, bussed or 3D voices are all rejected. Voices that were never
switched continue to use the original forward-only resampler unchanged; the
legacy rejection of non-positive relative play speeds is also preserved.

The source may arrive through any of `WavStream::load`, `loadMem`,
`loadToMem` (and the matching `File` entry points).

## Enabling and the material coordinate

The default pipeline is forward-only and is not changed by merely loading a
stream. Bidirectional playback is enabled by the first *successful*
`setWavStreamDirection` call on a voice. From that point on, forward playback
uses the same bidirectional machinery as reverse playback.

The enabled voice maintains a coordinate `x`, measured in source sample
frames, that identifies the material position of the **next** output frame.
When the feature is enabled, `x` is seeded from the coordinate the legacy
resampler has actually delivered — never from the decoder's read-ahead
position — so playback continues seamlessly.

`x` is stored with 20 fractional bits, matching the mixer's fixed-point
resampler. Each output frame is produced first and the coordinate is then
advanced by

```
h = floor((sourceSampleRate * relativePlaySpeed / outputSampleRate) * 2^20) / 2^20
x_next = x + direction * h
```

so the fractional part is carried by the coordinate itself. Reversing only
flips the sign of the step; it never mirrors the fractional part.

## Sampling

Both mixer resamplers are supported:

- `RESAMPLER_POINT` uses the sample at `floor(x)`.
- `RESAMPLER_LINEAR` interpolates between the samples at `floor(x)` and
  `floor(x) + 1`. At the final material frame the right neighbour is taken to
  be a copy of the last frame.

A frame only produces sound while `0 <= x < materialFrameCount`. Once the
coordinate leaves that range, the remainder of the current mix buffer is
filled with silence. The existing auto-stop setting then applies exactly as
for the forward path: an auto-stopped voice ends, while a voice with
auto-stop disabled stays alive with its coordinate clamped at the relevant
endpoint and can be driven back into the material by switching direction or
seeking.

## Direction changes, speed, pause and seek

- Switching direction keeps `x` unchanged, including its fractional part.
  Setting the direction the voice already has is a harmless no-op.
- `setRelativePlaySpeed` still only accepts positive absolute speeds;
  changing the speed changes the step but never moves `x`.
- Pausing freezes `x`; no coordinate advancement or stream time is counted
  while paused.
- `seek` continues to use material seconds and accepts the range
  `[0, length)`. On success `x = floor(seconds * sourceSampleRate)`, the
  current direction and the accumulated `getStreamTime` are preserved, and
  the old decode window and resampler leftovers are discarded. An out-of-range
  seek fails and preserves all state.

Control calls happen between mixes; there is no audio-callback re-entrancy to
consider.

## Queries

- `getStreamPosition` returns the next-frame coordinate as
  `x / sourceSampleRate`. It does not move while paused and is clamped to the
  material endpoints once the coordinate walks out of range.
- `getStreamTime` only counts output time that actually participated in the
  mix (audible frames). It keeps increasing during reverse playback; delayed
  and out-of-range silent frames are not counted.

Replaying a source through `play` always creates a fresh handle; an existing
handle cannot be retargeted, and enabling the feature never resets panning or
gain.

## Fixed-size streaming window

Disk reads and decoding use a fixed-size, per-voice window that holds at most
2048 source frames of decoded PCM plus a 512-frame raw read scratch. These
sizes are independent of the file length; the whole stream is never expanded
into memory and no second player is created.

While playback stays inside the resident window no file access occurs. When
the coordinate leaves the window, a new window is loaded with one decoder
seek followed by fixed 512-frame block reads, so continuous reverse playback
issues at most a handful of reads per 2048 traversed frames rather than a seek
per output frame. The same window and coordinate rules apply to the first
frames after a direction switch, when crossing 512-frame read boundaries, and
when the source and output sample rates differ.

## Example

```cpp
SoLoud::WavStream clip;
clip.load("take.wav");
handle h = soloud.play(clip, 1.0f, 0.0f, true);
soloud.setAutoStop(h, false);
soloud.setPause(h, false);

// First successful call enables the bidirectional pipeline.
soloud.setWavStreamDirection(h, +1);
/* ... user holds the reverse button ... */
soloud.setWavStreamDirection(h, -1);
/* ... releases it; playback resumes forward from the same coordinate ... */
soloud.setWavStreamDirection(h, +1);
```
