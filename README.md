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

## H.264 data partitions (NAL unit types 2/3/4)

The decoder additionally accepts H.264 data partitioned pictures through the
out-of-band API declared in `src/h264bsd_partition.h`.

A partitioned access unit splits a coded slice into three NAL units:

* partition A (NAL 2): slice header and macroblock control syntax, including
  intra prediction modes and the coded block pattern / qp delta of intra
  macroblocks,
* partition B (NAL 3): intra macroblock residual,
* partition C (NAL 4): inter macroblock prediction, coded block pattern /
  qp delta and residual.

The three partitions of one access unit may be delivered in any order and a
partition may arrive before the others; they are reassembled internally and
decoded with the same inverse transform, prediction, clipping and deblocking
machinery as a conventional slice.

The parameter sets (SPS/PPS) and the first IDR reference picture are still
fed through the conventional `h264bsdDecode` entry point. A decoder instance
must therefore have produced its initial IDR before a partitioned access unit
is opened. The supported configuration is Extended profile (`profile_idc`
88), progressive 8-bit YUV 4:2:0, `pic_order_cnt_type` 2, a single slice
group, CAVLC and short term references only; I_PCM, B/SP/SI slices, field
coding, redundant slices, CABAC and weighted prediction are not supported
through this path.

The lifecycle is:

1. `h264bsdDpBegin(storage, auTag, picId, maxBytes)` opens an access unit.
   `auTag` must be strictly greater than every tag used before on this
   instance and `maxBytes` bounds the total number of NAL bytes held.
2. `h264bsdDpPush(storage, auTag, nal, length)` hands in one raw NAL unit
   (single header byte plus EBSP, no start code). Byte identical duplicates
   are acknowledged without using capacity; conflicting duplicates, stale
   tags, capacity overruns and malformed NAL units return an error while the
   already accepted content is retained.
3. `h264bsdDpEnd(storage, auTag)` assembles and decodes the picture. On
   success deblocking, picture order count, reference marking and DPB
   output are committed atomically; on failure all staged data is discarded
   and the previously committed decoder state is left untouched.
4. `h264bsdDpDiscard(storage)` drops any staged partition data without
   decoding it.

Decoded pictures stay in the decoder's DPB and are retrieved in display
order with the existing `h264bsdNextOutputPicture`; `h264bsdFlushBuffer`
drains the remaining output queue. Nothing is emitted before a successful
`h264bsdDpEnd`.

An example command line program lives in `examples/partition_decode.c`. It
runs a built in self test with

```
partition_decode --self-test out.yuv
```

or decodes a conventional prefix plus a text manifest of partition NAL
files with

```
partition_decode initial.264 manifest.txt out.yuv
```

Each manifest line is `<auTag> <picId> <nalFile> [<nalFile> ...]`.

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
