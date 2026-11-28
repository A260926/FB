[![Linux](https://github.com/Matroska-Org/libmatroska/actions/workflows/linux.yaml/badge.svg)](https://github.com/Matroska-Org/libmatroska/actions/workflows/linux.yaml)
[![Windows](https://github.com/Matroska-Org/libmatroska/actions/workflows/windows.yaml/badge.svg)](https://github.com/Matroska-Org/libmatroska/actions/workflows/windows.yaml)
[![macOS](https://github.com/Matroska-Org/libmatroska/actions/workflows/macos.yaml/badge.svg)](https://github.com/Matroska-Org/libmatroska/actions/workflows/macos.yaml)

# libmatroska
A C++ library to parse and create Matroska files.

# Building and installing

## Building and installing the library

libmatroska is based on `cmake`. It requires a C++ compiler compatible
with the C++17 standard as well as
[libebml](https://github.com/Matroska-Org/libebml). This means that
the normal build process consists of the usual steps:

1. Create a build directory: `mkdir build ; cd build`
2. Generate the make file: `cmake ..`
3. Compilation: `make`
4. Installation (run this as root): `make install`

## Customizing what's built with options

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

## Spooling frame payloads out of memory

A muxer often accumulates compressed frames in Clusters before deciding which
Matroska output file those Clusters are written to. `KaxFrameStore` lets it move
the compressed frame bytes to a backing stream while keeping the block objects,
timestamps, references, flags, duration, lacing information and cue relations
alive. The Cluster can be rendered later without decoding the media.

```cpp
auto backing = std::make_shared<libebml::StdIOCallback>("frames.bin", libebml::MODE_CREATE);
auto store = std::make_shared<libmatroska::KaxFrameStore>(backing);

if (!cluster.SpoolFrames(store)) {
  // nothing was released, the cluster is unchanged, and the caller can retry
}
```

`KaxCluster::SpoolFrames()` walks every BlockGroup directly owned by the
Cluster (from `AddFrame`) and every `KaxBlockBlob` registered with
`AddBlockBlob`, writes all still-resident frames to the store and only then
releases them. A call with the same store again moves only the frames added
since the previous call; an empty store pointer, frames already belonging to a
different store, or a failed write/seek make it return `false` without touching
any block.

### Ownership

The backing stream is supplied by the caller and is shared: `KaxFrameStore` and
each spooled block hold it through `std::shared_ptr`, so it lives until the last
block that needs it is destroyed. The stream is expected to start empty and to
support reading, writing and seeking. `KaxFrameStore` rejects a null stream in
its constructor with `std::invalid_argument`.

Frames are addressed by `(offset, size)`; the store appends and never
interprets bytes on its own. Any trailing bytes left behind by a failed write
are not committed and are never read back as frames.

### Failure and retry

`SpoolFrames()` only commits after every byte has been written. A short write, a
seek error or an exception from the stream returns `false`, keeps every resident
frame in place and leaves the store's committed size unchanged; the Cluster can
still be rendered and the call can be retried once the stream works again.

Rendering a spooled Cluster reads the payload through the store. A short read or
a read failure throws to the caller instead of silently writing a truncated
frame; because the committed store contents are not modified, a new output
stream can export the Cluster again. Rendering also throws `std::logic_error`
if the store object itself has already been destroyed while a spooled block
still refers to it.

After spooling, `GetBuffer()` throws `std::logic_error` for a moved frame rather
than making the whole frame resident again. `UpdateSize()`, lacing selection and
size computation never read the backing stream; only `Render()` does.
`ReleaseFrames()` and the destructor are safe in both states, and each original
payload's free callback runs exactly once. Copying a Cluster or Block after
spooling is not supported.

## Code of conduct

Please note that this project is released with a [Contributor Code of Conduct](CODE_OF_CONDUCT.md). By participating in this project you agree to abide by its terms.
# Packaging status

[![Packaging status](https://repology.org/badge/vertical-allrepos/libmatroska.svg?columns=3&header=libmatroska&exclude_unsupported=1)](https://repology.org/project/libmatroska/versions)
