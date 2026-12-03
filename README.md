# h264bsd [![Build Status](https://github.com/oneam/h264bsd/actions/workflows/build.yml/badge.svg)](https://github.com/oneam/h264bsd/actions/workflows/build.yml)

This is a software-based library that was extracted from the Android project with the intention of being used elsewhere.

Some modifications have been made to the original project in order to remove the top-level API, add an alloc and free for encoder storage, convert to ARGB format, and add optimizations for certain platforms.

The intention is to provide a simple H.264 decoder that can be easily invoked from [ffi](http://en.wikipedia.org/wiki/Foreign_function_interface) systems.

## Implementation Notes

Currently, the process of decoding modifies the input data. This has tripped me a few times in the past so others should be aware of it.

The decoder only works nicely if it has a single consistent stream to deal with. If you want to change the width/height or restart the stream with a new access unit delimiter, it's better to shutdown and init a new decoder.

## Directories

* *src* The modified source.
* *test* Contains test data available for all platforms.
* *win* Visual Studio project files and test application.
* *posix* Simple c file that loads a test file and runs through a decode loop.
* *js* Pure JavaScript version of the library created using [emscripten](http://emscripten.org/ *Note: this version is largely deprecated and replaced with the wasm version.*
* *wasm* JavaScript WebAssembly version created using [emscripten](http://emscripten.org/).
* *ios* XCode project and objective-c wrapper classes.

This project was heavily inspired by [Broadway.js](https://github.com/mbebenita/Broadway). Much love to them for pioneering the idea.

## Building

This project generally uses [rake](https://github.com/ruby/rake) as a build tool, since I find it simple, clear, and compatible with many different environments.

On Windows, you can download rake along with Ruby using [RubyInstaller](https://rubyinstaller.org)
On Mac, ruby and rake are already installed

In most cases, once you've installed the dependencies, you can build by changing to the desired directory and running:

```
rake
```

Here are very basic instructions for building each version:

### wasm and js

wasm and js use emscripten and Terser.

* Instructions for getting started with emscripten are here: https://emscripten.org/docs/getting_started/index.html
* Terser is available here: https://www.npmjs.com/package/terser (You can override Terser for another compatible uglify tool using the `UGLIFY_JS` environment variable)

### Windows

A Visual Studio project is available for the library as well as a simple test application to ensure it works.

I don't have plans to create a VSCode version of the project any time soon.

### iOS

You should only need Xcode in order to build and test the iOS version of the library. A project file for the library and a simple wrapper application is provided.

### posix

The posix build has been tested with both gcc and clang and the test application only uses POSIX.2 system calls.

### test

The test files are generated from a snippet of the movie ["Big Buck Bunny"](https://peach.blender.org) with uncompressed frames provided by [Xiph.org](https://media.xiph.org)

The encoding is done using [FFMPEG](https://ffmpeg.org)

## Data Partitioning (NAL 2/3/4, partitions A/B/C)

This fork adds an input layer that accepts H.264 data-partitioned access units
as three separately delivered NAL units:

* NAL type **2** — partition **A** (`DPA`): slice header plus macroblock
  control syntax (mb_type, prediction modes/MVs, CBP, mb_qp_delta);
* NAL type **3** — partition **B** (`DPB`): intra residual coefficients;
* NAL type **4** — partition **C** (`DPC`): inter residual coefficients.

The public API is declared in `src/h264bsd_partition.h` and uses the same
`storage_t` initialized with `h264bsdInit`:

```c
u32 h264bsdDpBegin(storage_t *s, uint64_t auTag, u32 picId, u32 maxBytes); /* 0 ok, 2 error */
u32 h264bsdDpPush (storage_t *s, uint64_t auTag, const u8 *nal, u32 len);   /* 0 ok, 2 error */
u32 h264bsdDpEnd  (storage_t *s, uint64_t auTag);                           /* 1 ok, 2 error */
```

### Feeding parameter sets and the initial IDR first

The partition path does **not** accept SPS/PPS or ordinary slice NALs.  Bring
the decoder up exactly as before with the original entry point: feed the SPS
(NAL 7), PPS (NAL 8) and the initial ordinary IDR (NAL 5, or an IDR carried
as a normal slice) through `h264bsdDecode` (Annex-B start codes or a single
standalone NAL are both accepted), then drain the IDR with
`h264bsdNextOutputPicture`.  Only after the parameter sets are active and the
initial reference is committed may `h264bsdDpBegin` be called.  Later
partitioned non-IDR I/P pictures then reference that IDR (and subsequent
committed pictures) normally; no new IDR is required after a failed `End`.

Each `h264bsdDpPush` receives one complete partition NAL: one header byte
followed by the original EBSP with emulation-prevention bytes, **without** an
Annex-B start code.  The bytes are copied synchronously.  Within one AU the
A/B/C NALs may arrive in any order (B/C may precede A) and slices may be
interleaved; A slices are restored in `first_mb_in_slice` order and assigned
consecutive slice ids from 0.  B/C NALs are associated to the canonical
slices by arrival order within their kind.  Exact duplicate NALs are
accepted and do not consume `maxBytes`; conflicting duplicates, wrong tags,
capacity overflow (`maxBytes` in [1, 1048576]), illegal NAL types and
malformed syntax make `Push`/`End` return 2 while previously received
content is retained until `End`.

Only a fully successful `h264bsdDpEnd` runs the merge, the unchanged decoder
(deblocking, POC, reference marking and DPB commit).  On failure the whole
staging AU is discarded and the committed references/POC/output are untouched;
a larger, strictly greater `auTag` may resend the same picture.  While an AU
is active, ordinary `h264bsdDecode` calls return `H264BSD_ERROR` with
`readBytes = 0`; `h264bsdFlushBuffer` aborts staging and then flushes the DPB
with its original semantics; `h264bsdShutdown` releases staging.

### Lifetime of the borrowed output pointer

After a successful `End`, call `h264bsdNextOutputPicture`.  The returned
`u8 *` points directly into the decoder-owned DPB image (tightly packed
I420: Y plane `width*height`, then Cb and Cr each `width/2*height/2`, with
`width = 16*h264bsdPicWidth`, `height = 16*h264bsdPicHeight`).  It is a
**borrowed** pointer: it remains valid only until the next
`h264bsdDecode` / `h264bsdDpEnd` (which may decode another picture and
recycle DPB buffers), or until `h264bsdFlushBuffer` / `h264bsdShutdown`.
Copy the three planes out immediately if the pixels must survive the next
decode call.  With `h264bsdInit(&dec, 1)` (no reordering) and POC type 2 the
picture is handed out in display order as soon as it commits.

### Scope and verification

The partition support is limited to the declared stream range:
`profile_idc = 88` (Extended), 8-bit 4:2:0, CAVLC, 4x4 transform, fixed
SPS/PPS, one slice group, POC type 2, no frame_num gaps, short-term
references only, and non-IDR I/P slices (I4x4, I16x16, all P partitions and
sub-partitions including skip), with mixed MB types in one slice and both
`constrained_intra_pred_flag` values.  I_PCM data partitioning, B/SP/SI
slices, CABAC, weighted prediction, field coding, redundant slices and FMO
are rejected.  The legacy Baseline/ordinary entry path is unchanged.

Build and run the task checks:

```
bash task_support/run.sh baseline   # original I_PCM IDR + P-skip reference
bash task_support/run.sh target     # rebuild src/*.c, run tests/partition_cases.c
                                    # (entropy/assembly/reference groups), the
                                    # examples/partition_decode.c --self-test and
                                    # the baseline production check
```

The command-line example is documented in `examples/partition_decode.c`:

```
examples/partition_decode initial.264 manifest.txt out.yuv
examples/partition_decode --self-test out.yuv
```

The manifest is a text file whose lines are `auTag picId partitionNalFile`;
adjacent lines with the same `auTag` form one access unit.
