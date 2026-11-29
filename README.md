[![Linux](https://github.com/Matroska-Org/libmatroska/actions/workflows/linux.yaml/badge.svg)](https://github.com/Matroska-Org/libmatroska/actions/workflows/linux.yaml)
[![Windows](https://github.com/Matroska-Org/libmatroska/actions/workflows/windows.yaml/badge.svg)](https://github.com/Matroska-Org/libmatroska/actions/workflows/windows.yaml)
[![macOS](https://github.com/Matroska-Org/libmatroska/actions/workflows/macos.yaml/badge.svg)](https://github.com/Matroska-Org/libmatroska/actions/workflows/macos.yaml)
[![GCC10](https://github.com/Matroska-Org/libmatroska/actions/workflows/linux-gcc10.yaml/badge.svg)](https://github.com/Matroska-Org/libmatroska/actions/workflows/linux-gcc10.yaml)

# libmatroska
a C++ library to parse and create Matroska files

# Building and installing

## Building and installing the library

libmatroska is based on `cmake`. It requires a C++ compiler compatible
with the C++14 standard as well as
[libebml](https://github.com/Matroska-Org/libebml). This means that
the normal build process consists of the usual steps:

1. Create a build directory: `mkdir build ; cd build`
2. Generate the make file: `cmake ..`
3. Compilation: `make`
4. Installation (run this as root): `make install`

## Customizing what's build with options

By default only a static library is built.

This library supports the usual `cmake` options for specifying
installation paths (e.g. `-DCMAKE_INSTALL_PREFIX=/opt/libmatroska`). The
following additional `cmake` options are supported:

* `-DEbml_DIR=/path/to/libebml` — if `libebml` was installed in a
  non-default location, you have to tell `cmake` where to find
  it. Point this variable to the directory containing the
  `EbmlConfig.cmake` file.
* `-DDISABLE_PKGCONFIG=YES` — don't generate and install the
  `libebml.pc` package configuration module for `pkg-config`
* `-DDISABLE_CMAKE_CONFIG=YES` — don't generate and install the
  package configuration module for `cmake`
* `-DBUILD_SHARED_LIBS=YES` — build the shared library instead of the
  static one (default: no)

## Code of conduct

Please note that this project is released with a [Contributor Code of Conduct](CODE_OF_CONDUCT.md). By participating in this project you agree to abide by its terms.

# Ordered chapter reader

`matroska/KaxOrderedReader.h` provides `libmatroska::KaxOrderedReader`, which
plays several linked, finite Matroska files through Matroska ordered chapters
without first muxing them into a single file. Only metadata and frame file
offsets are kept in memory; every frame payload is re-read from the original
`libebml::IOCallback` while playing.

Open a set of seekable sources by passing shared IO callbacks, the index of the
root source that holds the edition, the ordered `EditionUID` and the
`TrackUID` of the video track to read. On failure `Open` resets its output
argument to `nullptr` and returns `false`.

```cpp
std::vector<std::shared_ptr<libebml::IOCallback>> sources = /* ... */;
std::unique_ptr<libmatroska::KaxOrderedReader> reader;
if (!libmatroska::KaxOrderedReader::Open(sources, /*rootSource=*/0,
                                         editionUID, trackUID, reader))
  return 1;

libmatroska::KaxOrderedReader::Packet packet;
while (reader->ReadNext(packet) == libmatroska::KaxOrderedReader::Status::Ok) {
  // packet.kind is Config (codec private data) or Frame.
}
```

`Seek(programNS)` moves to a half-open program position, falls back to the
latest keyframe not later than the target and re-emits a `Config` packet plus
the preroll frames. Seeking to `DurationNS()` is legal and ends playback; a
position past the duration fails without changing the reader state.

The `examples/ordered_reader` program dumps the whole program as a plain text
manifest. Its command line is:

```
ordered_reader MANIFEST ROOT_SOURCE EDITION_UID TRACK_UID INPUT...
```

For example:

```
ordered_reader manifest.txt 0 91 71 part-a.mkv part-b.mkv
```

Each line is either a configuration event or a frame, with decimal
space-separated fields and a trailing newline:

```
C chapter source track source_ns program_ns size
F chapter source track source_ns program_ns duration_ns visible_begin_ns visible_duration_ns size
```

