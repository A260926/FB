# ALAC encoder: optional intra-packet parallel element encoding

This directory contains the offline C++ tests and build/run scripts for the
optional parallel mode added to `codec/ALACEncoder` (the Apple ALAC encoder
from this repository).

## What was implemented

For multichannel packets (3–8 channels) the encoder previously walked the
channel-layout map (`sChannelMaps`) and encoded each selected element
(`ID_SCE` single channel, `ID_CPE` channel pair, `ID_LFE` LFE) serially into
the packet bitstream. The new optional mode keeps the **same layout mapping,
the same SCE/CPE/LFE division and the same LFE branch**, but turns every
layout element of one packet into an independent `ALACElementJob`:

* Each job owns its private mix/predictor/shift/work buffers and its own
  bit output (`ALACElementJob::bitStorage`).
* Each job starts from a private snapshot of the persistent per-channel
  prediction state (`mCoefsU/mCoefsV[channelIndex]` and
  `mLastMixRes[channelIndex]`). Every element owns a distinct channel slot,
  so the snapshot at packet start is exactly the state the serial loop would
  see when it reaches that element.
* A CPE is still encoded as one synchronous unit — the left/right matrix
  (`mix16/24/32`, predictor searches, escape handling) is never split.
* Jobs are executed by an `ALACElementScheduler`. The built-in
  `ALACThreadPoolScheduler` is a fixed pool of worker threads created with
  `ALACEncoder::SetParallelWorkers(n)` (`n >= 2`). `n == 0` (default) or
  `n == 1` uses the untouched legacy serial path.
* After all jobs succeed, their bit strings (each including its 7-bit
  tag/instance prefix and ending possibly mid-byte) are spliced in canonical
  element order with `BitBufferAppendBits()`. The packet tail (`ID_END`,
  byte alignment) is still written once, at whole-packet granularity, by
  `ALACEncoder::Encode()`.
* New prediction history, encoding statistics (`mTotalBytesGenerated`,
  `mMaxFrameBytes`, which feed the magic cookie) and the published output
  length are committed only after the whole packet succeeds. A task error or
  an assembly error aborts the packet with no state/output publication, so
  the caller can retry the same packet from the identical committed state.
* `Encode()` calls on one encoder instance remain serial (the caller submits
  packets in order); parallelism is only between elements of one packet. Each
  encoder owns its pool and all task storage is per-packet/per-job, so several
  independent encoder instances — even sharing one scheduler/pool — do not
  interfere.

The element algorithms were refactored into workspace-parameterized cores
(`EncodeStereoCore`, `EncodeStereoFastCore`, `EncodeMonoCore`,
`EncodeStereoEscape`); the original method signatures remain as thin serial
wrappers that bind the encoder's own member workspace. The default path is
therefore the same code and data flow as upstream.

### Public API (`codec/ALACEncoder.h`, `codec/ALACParallel.h`)

```cpp
encoder.SetParallelWorkers(4);          // 0/1 = legacy serial (default)
encoder.SetElementScheduler(myScheduler); // optional custom scheduler (tests/embedders)
```

The `alacconvert` utility gained an optional ` -j N` option, e.g.
`alacconvert in.wav out.caf -j 4`; without it behavior and output are
unchanged.

## Running the tests

```bash
bash tests/run.sh          # build modified codec + test suite, run all checks,
                           # then compare serial dumps against the pristine
                           # upstream codec extracted from git HEAD
bash tests/run_tsan.sh     # same suite under ThreadSanitizer (race check)
bash tests/e2e_converter.sh # build alacconvert and check the -j CLI end-to-end
bash task_baseline/baseline.sh # original provided baseline (serial round-trip)
```

`tests/run.sh` builds `tests/alac_parallel_test.cpp` against the modified
codec and `tests/ref_dump.cpp` against a pristine copy of `codec/` extracted
with `git archive HEAD`. It then:

1. Runs 921 checks covering:
   - signal properties (CPE L/R correlated; distinct mono elements
     uncorrelated);
   - layouts 5.1 (6ch) and 7/8-channel, depths 16/24 (plus a 32-bit smoke
     case), multiple full packets and a short trailing packet;
   - serial (default), explicit `workers=1`, the 4-worker pool, a
     scripted scheduler that runs elements in reversed/rotated completion
     order, and a real-thread scheduler where the LFE element finishes last;
   - per-packet byte equality of every parallel mode vs serial, equality of
     the post-stream cookie/statistics, and exact decoded PCM via
     `ALACDecoder`;
   - deterministic and real-thread failure injection on a late element:
     `Encode` returns the error, the output buffer/length/statistics/
     prediction history are unchanged (snapshot comparison), and retrying
     the packet reproduces the serial reference with the rest of the stream
     identical;
   - three interleaved independent encoders with private pools and two
     encoders sharing one scheduler pool.
2. Dumps serial packets for 6ch/16, 8ch/24 and 7ch/24 from the modified
   encoder's `--dump-serial` mode and `cmp`s them against the pristine
   upstream dumper — byte-for-byte equality of the legacy path.

Verified results in this environment: `921 checks=0 failures`, five
consecutive repeated runs clean, ThreadSanitizer clean, pristine byte
comparisons OK, and the converter e2e produces byte-identical CAF files for
serial / `-j 1` / `-j 4` with exact lossless PCM round-trips.

## Files

* `signal_gen.hpp` — deterministic correlated-pair / uncorrelated-mono PCM
  generator and record-format helpers (shared with the reference dumper).
* `alac_parallel_test.cpp` — the offline C++ test suite.
* `ref_dump.cpp` — packet dumper built against the pristine codec.
* `make_wave.mjs` — WAV generator/CAF comparator used by the e2e script.
* `run.sh`, `run_tsan.sh`, `e2e_converter.sh` — build/run entry points.
* `build/`, `build-tsan/`, `refsrc/`, `*.log` — generated artifacts/logs.
