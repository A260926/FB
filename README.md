# Ogg

[![GitLab Pipeline Status](https://gitlab.xiph.org/xiph/ogg/badges/main/pipeline.svg)](https://gitlab.xiph.org/xiph/ogg/pipelines)
[![GitHub CI Autotools build](https://github.com/xiph/ogg/actions/workflows/autotools.yml/badge.svg)](https://github.com/xiph/ogg/actions/workflows/autotools.yml)
[![GitHub CI CMake build](https://github.com/xiph/ogg/actions/workflows/cmake.yml/badge.svg)](https://github.com/xiph/ogg/actions/workflows/cmake.yml)
[![AppVeyor Build Status](https://ci.appveyor.com/api/projects/status/github/xiph/ogg?branch=master&svg=true)](https://ci.appveyor.com/project/rillian/ogg)

Ogg project codecs use the Ogg bitstream format to arrange the raw,
compressed bitstream into a more robust, useful form. For example,
the Ogg bitstream makes seeking, time stamping and error recovery
possible, as well as mixing several separate, concurrent media
streams into a single physical bitstream.

## What's here ##
This source distribution includes libogg and nothing else. Other modules
(eg, the modules libvorbis, vorbis-tools for the Vorbis music codec,
libtheora for the Theora video codec) contain the codec libraries for
use with Ogg bitstreams.

Directory:

- `src` The source for libogg, a BSD-license implementation of the public domain Ogg bitstream format

- `include` Library API headers

- `doc` Ogg specification and libogg API documents

- `win32` Win32 projects and build automation

## Contact ##

The Ogg homepage is located at https://www.xiph.org/ogg/ .
Up to date technical documents, contact information, source code and
pre-built utilities may be found there.

## Building ##

#### Building from tarball distributions ####

    ./configure
    make

and optionally (as root):

    make install

This will install the Ogg libraries (static and shared) into
/usr/local/lib, includes into /usr/local/include and API
documentation into /usr/local/share/doc.

#### Building from repository source ####

A standard svn build should consist of nothing more than:

    ./autogen.sh
    ./configure
    make

and as root if desired :

    make install

#### Building on Windows ####

Use the project file in the win32 directory. It should compile out of the box.

#### Cross-compiling from Linux to Windows ####

It is also possible to cross compile from Linux to windows using the MinGW
cross tools and even to run the test suite under Wine, the Linux/*nix
windows emulator.

On Debian and Ubuntu systems, these cross compiler tools can be installed
by doing:

    sudo apt-get mingw32 mingw32-binutils mingw32-runtime wine

Once these tools are installed its possible to compile and test by
executing the following commands, or something similar depending on
your system:

    ./configure --host=i586-mingw32msvc --target=i586-mingw32msvc --build=i586-linux
    make
    make check

(Build instructions for Ogg codecs such as vorbis are similar and may
be found in those source modules' README files)

## Building with CMake ##

Ogg supports building using [CMake](http://www.cmake.org/). CMake is a meta build system that generates native projects for each platform.
To generate projects just run cmake replacing `YOUR-PROJECT-GENERATOR` with a proper generator from a list [here](http://www.cmake.org/cmake/help/v3.2/manual/cmake-generators.7.html):

    mkdir build
    cd build
    cmake -G YOUR-PROJECT-GENERATOR ..

Note that by default cmake generates projects that will build static libraries.
To generate projects that will build dynamic library use `BUILD_SHARED_LIBS` option like this:

    cmake -G YOUR-PROJECT-GENERATOR -DBUILD_SHARED_LIBS=1 ..

After projects are generated use them as usual

#### Building on Windows ####

Use proper generator for your Visual Studio version like:

    cmake -G "Visual Studio 12 2013" ..

#### Building on Mac OS X ####

Use Xcode generator. To build framework run:

    cmake -G Xcode -DBUILD_FRAMEWORK=1 ..

#### Building on Linux ####

Use Makefile generator which is default one.

    cmake ..
    make

## Testing ##

This package includes a collection of automated tests.
Running them is not part of building nor installation but optional.

### Unix-like System or MinGW ###

If build under automake:

    make check

If build under CMake:

    make test

or:

    ctest

### Windows with MSBuild ###

If build with configuration type "Debug", then:

    ctest -C Debug

If build with configuration type "Release", then:

    ctest -C Release

## Ogg/Theora shot-list splicing (`theora_edit`) ##

This tree additionally ships a non-transcoding, packet-copy shot-list editor
for Ogg/Theora material:

- `include/ogg/theora_edit.h` — public C99 API with the opaque
  `ogg_theora_plan` and `ogg_theora_cut { uint32_t stream; uint64_t begin, end; }`
  (half-open `[begin, end)` frame intervals; `begin` must be a keyframe).
- `src/theora_index.c` — strict Ogg page walk/CRC/page-number/continuity
  validation, packet index with source byte intervals, Theora 3.2.1 header
  and granule checks.
- `src/theora_edit.c` — plan create/destroy and the repeatable write path
  that re-reads packets from the original source and re-pages them with
  `ogg_stream_packetin/pageout/flush` (no source page copying, no hand-made
  CRC).
- `examples/theora_edit.c` — command line front end.
- `tests/theora_edit.c` — registered `anchors`/`montage`/`errors` cases
  (no `main`; driven by `task_support/driver.c` via `task_support/check.h`).

Multiple Theora logical streams may be concatenated one after another in one
file (interleaved multi-track is rejected).  Every stream referenced by a cut
must share byte-identical identification and setup packets; comment packets
may differ.  The output keeps the three headers of the first cut's stream,
copies the selected frame packets unchanged in cut order (reverse, overlapping
and repeated cuts are allowed), and writes one continuous new clock with
granule `((k + 1) << shift) + (n - k)` where `n` is the output frame number
and `k` the frame number of the latest output keyframe.

### Running the full task check ###

    bash task_support/run.sh target

This configures and builds the bundled libogg static library with CMake,
compiles `src/theora_index.c` and `src/theora_edit.c` with the new header
force-included, builds and runs the fixed `task_support/api_consumer.c`
check, builds `examples/theora_edit.c`, runs it on
`tests/fixtures/frames.ogv` with the `[0,2)` cut and independently verifies
the output headers, the two preserved frame payloads and the rebased
granule, then builds and runs `task_support/driver.c tests/theora_edit.c`
and checks the `anchors`/`montage`/`errors` group summaries, and finally runs
the baseline fixture check.  A non-zero exit from any step (missing/empty/
failing example or test) propagates the failure.

### Using the example directly ###

    cc -std=c99 -Iinclude -I.task-build/ogg/include \
       examples/theora_edit.c \
       .task-build/theora_index.o .task-build/theora_edit.o \
       .task-build/ogg/libogg.a -o .task-build/example

    .task-build/example tests/fixtures/frames.ogv out.ogv 0 0 2

The arguments are `INPUT OUTPUT STREAM BEGIN END [STREAM BEGIN END ...]`;
each triple is one cut and triples are emitted in command-line order.  The
wrapper removes a stale output before invoking the example, and the fixed
consumer reopens the result and checks the first two frames:

    rm -f out.ogv
    .task-build/example tests/fixtures/frames.ogv out.ogv 0 0 2
    test -s out.ogv
    .task-build/consumer --verify out.ogv

## License ##

THIS FILE IS PART OF THE OggVorbis SOFTWARE CODEC SOURCE CODE.
USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS
GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE
IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.

THE OggVorbis SOURCE CODE IS COPYRIGHT (C) 1994-2019
by the Xiph.Org Foundation https://www.xiph.org/
