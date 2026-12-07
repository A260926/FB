![Logo](docs/SRC.png)

This is libsamplerate, `0.2.2`.

libsamplerate (also known as Secret Rabbit Code) is a library for performing sample rate conversion of audio data.

* The [`src/`](https://github.com/libsndfile/libsamplerate/tree/master/src) directory contains the source code for library itself.
* The [`docs/`](https://github.com/libsndfile/libsamplerate/tree/master/docs) directory contains the libsamplerate documentation.
* The [`examples/`](https://github.com/libsndfile/libsamplerate/tree/master/examples) directory contains examples of how to write code using libsamplerate.
* The [`tests/`](https://github.com/libsndfile/libsamplerate/tree/master/tests) directory contains programs which link against libsamplerate and test its functionality.
* The [`Win32/`](https://github.com/libsndfile/libsamplerate/tree/master/Win32) directory contains files to allow libsamplerate to compile under Win32 with the Microsoft Visual C++ compiler.

Additional references:

* [Official website](http://libsndfile.github.io/libsamplerate//)
* [GitHub](https://github.com/libsndfile/libsamplerate)

---

## Build Status

| Branch         | Status                                                                                                            |
|----------------|-------------------------------------------------------------------------------------------------------------------|
| `master`       | ![Build](https://github.com/libsndfile/libsamplerate/workflows/Build/badge.svg)       |

Branches [actively built](https://github.com/libsndfile/libsamplerate/actions) by GitHub Actions.

---

## Win32

There are detailed instructions for building libsamplerate on Win32 in the file [`docs/win32.md`](https://github.com/libsndfile/libsamplerate/tree/master/docs/win32.md).

## macOS

Building on macOS should be the same as building it on any other Unix platform.

## Other Platforms

To compile libsamplerate on platforms which have a Bourne compatible shell, an ANSI C compiler and a make utility should require no more that the following three commands:
```bash
autoreconf -vif
./configure
make
make install
```

## CMake

There is a new [CMake](https://cmake.org/download/)-based build system available:
```bash
mkdir build
cd build
cmake ..
make
```

* Use `cmake -DCMAKE_BUILD_TYPE=Release ..` to make a release build.
* Use `cmake -DBUILD_SHARED_LIBS=ON ..` to build a shared library.

## Contacts

libsamplerate was written by [Erik de Castro Lopo](mailto:erikd@mega-nerd.com).

---

## Non-blocking callback API

The blocking `src_callback_new()` / `src_callback_read()` pair assumes the
supplier callback always has the next block of PCM ready. When the converter is
pulled by a fragmented decoder that can distinguish "no frame right now" from
"the recording has ended", use the non-blocking pair instead:

```c
SRC_STATE *src_callback_new_nonblocking (src_callback_t func, int converter_type,
        int channels, int *error, void *cb_data) ;

long src_callback_read_nonblocking (SRC_STATE *state, double src_ratio,
        long frames, float *out, int *status) ;
```

Only the three SINC converters are accepted: `SRC_SINC_BEST_QUALITY`,
`SRC_SINC_MEDIUM_QUALITY` and `SRC_SINC_FASTEST`. `SRC_LINEAR` and
`SRC_ZERO_ORDER_HOLD` are explicitly rejected, as are the existing converter
numbers, ratio limits and interpolation semantics, which are unchanged. The
classic `src_simple()`, `src_process()` and blocking callback APIs keep their
old behaviour.

### Callback contract and read status

The same `src_callback_t` supplies data, but its return value now carries four
meanings:

| Callback return | Meaning |
|-----------------|---------|
| positive `n`    | `*data` points at `n` interleaved input frames |
| `0`             | permanent end of the recording (EOF) |
| `-1`            | temporarily no frame available (WAIT) |
| other negative  | irrecoverable source failure |

`src_callback_read_nonblocking()` returns the number of frames actually
generated and writes one of the following to `*status`:

| Status | Meaning |
|--------|---------|
| `SRC_CB_DATA`  | normal progress; the requested capacity was filled or the call made progress |
| `SRC_CB_WAIT`  | the source had no frame right now; retry later |
| `SRC_CB_EOF`   | EOF was confirmed and the converter filter has been fully drained |
| `SRC_CB_ERROR` | source failure or invalid arguments; the instance latches the failure |

`SRC_CB_WAIT`, `SRC_CB_EOF` and `SRC_CB_ERROR` may all be returned together with
a non-zero, already generated valid prefix. A read first consumes the frames and
filter state already held by the instance; it only pulls the next source block if
the output capacity is not yet full, and it polls the source at most once per
read. A `-1` is never treated as end-of-input and never zero-pads the filter, so
consecutive WAITs neither lose nor duplicate audio and the ratio may still be
changed between reads. EOF is acknowledged to the source exactly once; the
filter can then be drained through arbitrarily small output slots, and once
empty every further read returns `0` / `SRC_CB_EOF` without calling the source
again — a new recording requires `src_reset()`, after which the caller rewinds
its own source cursor. A source failure latches `SRC_CB_ERROR` until
`src_reset()`.

A zero `frames` value never calls the source and never advances state, returning
`0` / `SRC_CB_DATA`. An invalid ratio, a negative `frames`, or a NULL output
pointer with non-zero `frames` is rejected before the source is touched, and
output positions that were not written keep their previous contents.

### Buffer lifetime and ownership

The array handed back by the callback is only guaranteed to remain valid until
the next callback invocation or the return of the read that consumed it,
whichever happens first. The converter therefore copies every frame it has not
consumed into an internal hold buffer before the read returns; the caller may
overwrite or reuse that array immediately without changing any later audio.
Memory grows only with the SINC filter window and the current callback block —
the whole recording is never accumulated, and no background thread is created.

`src_clone()` independently copies the held input remainder, the filter window
and the EOF/failure progress. It does not copy or advance the user's `cb_data`
or the underlying source. `src_reset()` clears the held audio and the terminal
EOF/failure state (keeping the allocations) so the same callback can be reused.

