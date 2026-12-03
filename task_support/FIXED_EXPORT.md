# Fixed-length export mode for Sonic

## Problem

When a voice-over is tempo-compressed with Sonic and placed back onto a
locked picture track, the exported PCM must end on exactly the editor's last
frame. In the default streaming API the final output length is only known
after `sonicFlushStream()`, and frames already returned by
`sonicRead*FromStream()` have left the library and cannot be taken back.

This directory adds an **optional fixed-length export mode** to the stock
Sonic stream (`sonic.h` / `sonic.c`). A stream that never calls
`sonicFixedBegin()` behaves exactly as before; the provided
`task_support/run.sh` baseline still passes unchanged.

## Frame convention

Every count in the new API is a **frame**: one time instant across all
channels, i.e. `numChannels` interleaved samples — the same unit as the
`numSamples` argument of `sonicWrite*ToStream()` and the return value of
`sonicRead*FromStream()`. A stereo export of `T` frames contains `2*T`
interleaved 16-bit samples (and a read buffer must hold
`maxSamples * numChannels` values).

## API

```c
#include "sonic.h"

/* Commit the picture frame budget BEFORE any non-empty write.
 * targetFrames      : exact final frame count T (must be > 0)
 * maxSilenceFrames  : max zero frames finish may append when Sonic's
 *                     natural output is short (must be >= 0)
 * Returns 1 on success, 0 on invalid arguments, duplicate begin, or a
 * begin after a non-empty write has already been accepted. */
int sonicFixedBegin(sonicStream stream, int targetFrames,
                    int maxSilenceFrames);

/* After all writes: flush Sonic's tail and resolve the end to exactly T.
 * Returns one of the SONIC_FIXED_STATUS_* codes (see sonic.h).
 * Idempotent: repeated calls return the cached status and never flush or
 * pad twice. */
int sonicFixedFinish(sonicStream stream);

/* Accounting / diagnosis, all in frames. */
int sonicFixedGetStatus(sonicStream stream);     /* cached finish code */
int sonicFixedTargetFrames(sonicStream stream);  /* T */
int sonicFixedMaxSilenceFrames(sonicStream stream); /* silence cap C */
int sonicFixedSentFrames(stream);                /* frames delivered by reads */
int sonicFixedPendingFrames(stream);             /* frames the budgeted read
                                                    path can still deliver */
int sonicFixedActualFrames(stream);              /* Sonic's natural total G
                                                    after the final flush */
int sonicFixedPaddingFrames(stream);             /* silence appended */
int sonicFixedTruncatedFrames(stream);           /* surplus cut */
int sonicFixedIsFinished(stream);
```

Status codes:

| Code | Meaning |
|---|---|
| `SONIC_FIXED_STATUS_NOT_FINISHED (-1)` | `sonicFixedFinish` not called yet |
| `SONIC_FIXED_STATUS_OK (0)` | Natural output was already exactly `T` |
| `SONIC_FIXED_STATUS_TRUNCATED (1)` | Natural output `G > T`; `G-T` surplus frames cut |
| `SONIC_FIXED_STATUS_PADDED (2)` | `G < T`; `T-G` silence frames appended, `T-G <= C` |
| `SONIC_FIXED_STATUS_TOO_SHORT (3)` | `T-G > C`; export **not** complete; `sonicFixedActualFrames()` reports the real `G`; no padding is added and no success file may be written |
| `SONIC_FIXED_STATUS_INVALID (4)` | NULL stream or finish/getter on a non-fixed stream |
| `SONIC_FIXED_STATUS_IO_ERROR (5)` | Buffer allocation / flush failure |

## Streaming rules

- Writes keep all three original formats
  (`sonicWriteShortToStream`, `sonicWriteFloatToStream`,
  `sonicWriteUnsignedCharToStream`) and any chunking. Speed, pitch, rate,
  volume, quality, sample rate and channel settings are untouched by the
  mode.
- Reads keep the original three functions and may be called any number of
  times. In fixed mode each read is capped so that cumulative delivered
  frames never exceed `T` (`readCap = min(maxSamples, T - sentFrames)`).
  Consequently every released frame is inside the committed budget and is
  the stable prefix of Sonic's append-only output; the tail decision
  (cut or pad) happens only at `sonicFixedFinish()`.
- `sonicFixedPendingFrames()` is the budgeted readable count
  (`min(sonicSamplesAvailable(), T - sent)`); the raw
  `sonicSamplesAvailable()` may additionally count surplus frames that a
  truncating finish will discard.
- After a successful finish, drain the remaining tail with the normal read
  calls; total delivered frames is exactly `T`. Once `T` frames have been
  delivered, further reads return `0`. Reads after a `TOO_SHORT` finish still
  return the genuine remaining Sonic tail for diagnostics; the caller must
  treat the finish status as failure.
- Calling the ordinary `sonicFlushStream()` before `sonicFixedFinish()` is
  supported: the finish reuses that flush instead of flushing twice. After
  a sealed finish, `sonicFlushStream()` is a no-op.

## Typical exporter loop

```c
sonicStream s = sonicCreateStream(48000, 2);
sonicSetSpeed(s, 1.5f);          /* tempo compression, pitch preserved */
sonicFixedBegin(s, pictureFrames, maxSilencePad);

while (haveInputChunk)
    sonicWriteShortToStream(s, chunk, chunkFrames);

int st = sonicFixedFinish(s);
if (st == SONIC_FIXED_STATUS_TOO_SHORT) {
    fprintf(stderr, "need %d frames, Sonic produced %d (cap %d)\n",
            sonicFixedTargetFrames(s), sonicFixedActualFrames(s),
            sonicFixedMaxSilenceFrames(s));
    /* abort the export; do not write a short file */
    sonicDestroyStream(s);
    return 1;
}

short buf[4096 * 2];              /* maxFrames * numChannels */
int written = 0, r;
while ((r = sonicReadShortFromStream(s, buf, 4096)) > 0) {
    fwrite(buf, sizeof(short) * 2, r, out);   /* r frames */
    written += r;
}
/* written == pictureFrames exactly for OK/TRUNCATED/PADDED */
sonicDestroyStream(s);
```

## Verification and numeric evidence

`task_support/fixed_export_check.c` is a self-contained, assertion-based
demo/test (253 checks, exits non-zero on any failure). It generates
locatable pulse PCM — mono with eight increasing-amplitude markers, and
stereo with positive left markers at one frame set and negative right
markers at a different set — and, for every scenario, compares the fixed
export sample-for-sample against a default-mode Sonic reference run using
the identical write chunk schedule.

Run everything:

```sh
sh task_support/run_fixed_export.sh     # baseline + 253-check suite
python3 task_support/verify_wav.py      # independent stdlib WAV parser
```

Captured outputs: `task_support/fixed_export_report.txt`
(253 checks, 0 failures) and `task_support/verify_wav_report.txt`
(83 independent WAV checks, 0 failures). WAV artifacts are written under
`fixed_export_artifacts/` (12 files).

Headline numbers (16 kHz pulse signal, 6400 input frames, speed 2.0;
reference natural length `G_one = 3113` one-shot and `G_chunk = 3114` with
512-frame chunks):

| Scenario | T (picture) | Finish | G | Tail action | Export frames | Prefix vs default Sonic |
|---|---:|---|---:|---|---:|---|
| mono one-shot write, budget above tail | 3209 | PADDED | 3113 | +96 zero frames `[3113,3209)` | 3209 | MATCH 3113×1 |
| mono write-while-read, budget below tail | 2986 | TRUNCATED | 3114 | cut 128 (`T-1=2985`) | 2986 | MATCH 2986×1 |
| mono write-while-read, budget above tail, finish×3 | 3274 | PADDED | 3114 | +160 zero frames | 3274 | MATCH 3114×1 |
| mono tiny budget, queued output | 240 | TRUNCATED | 3114 | cut 2874; raw queue reached 2734 while `budgetPending=0`, `sent=240` | 240 | MATCH 240×1 |
| stereo same four cases | 3209 / 2986 / 3274 / 320 | same | 3113/3114 | same | exactly T | MATCH in both channels; cross-channel leak 0/32767 at anchors |
| mono 22050 Hz, speed 1.25 | 5040 / 4816 / 5104 / 320 | PADDED/TRUNC/PADDED/TRUNC | 4944 | +96 / −128 / +160 / −4624 | exactly T | MATCH; tail gaps timed at 22050 Hz |

The independent Python parser reproduces the C pulse locator positions and
tail-gap milliseconds on every WAV (e.g. stereo stream-trunc last anchor at
frame 2680, `R=-11505`, 19.12 ms before the budget boundary; mono 22050
tiny budget last anchor frame 245, 3.40 ms before the tail), and confirms
the pad files' last 96/160 frames are exact silence and every WAV header
frame count equals the committed `T`.

Contract tests additionally cover: begin validation and begin-after-write
rejection; default-mode immediate pre-flush reads (original baseline
length window); `TOO_SHORT` reporting `actual=G` with no padding and
terminal idempotency; repeated finish returning the same status; zero reads
after drain; caller `sonicFlushStream()` before finish (no double flush)
and no-op flush after seal; empty input (pad whole budget or
`TOO_SHORT` with `actual=0`); float-write/float-read and unsigned-char
stereo-write/read paths with byte-exact reference comparison; and
preservation of sample rate, channels, speed, pitch, rate, volume and
quality settings. The suite is also clean under
`-fsanitize=address,undefined` (the one pre-existing UB in the upstream
unsigned-char input shift was replaced by an equivalent multiply).

## Files

- `sonic.h`, `sonic.c` — fixed-length mode implementation and docs; all
  original API/behavior preserved; new symbols are included in the
  `SONIC_INTERNAL` rename block.
- `task_support/fixed_export_check.c` — contract tests + pulse comparison
  demo (also writes the WAV artifacts).
- `task_support/run_fixed_export.sh` — builds and runs the baseline and the
  check with the repository compiler.
- `task_support/verify_wav.py` — independent WAV/header/pulse verification.
- `fixed_export_artifacts/` — the 12 demonstration WAV files.
