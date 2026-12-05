# Progressive JPEG structured replay format (version 1)

This document describes the versioned, human-readable text format used by the
structured progressive-JPEG fuzzing/replay harness
(`fuzz/progressive_replay.cc`, `fuzz/progressive_fuzzer.cc`).  A file in this
format is a **complete, directly replayable** description of one test sample:
a small deterministic 8-bit RGB image, the sampling/restart parameters, a
progressive scan script and the exact byte-supply plan fed to a suspending
JPEG source manager.

The format is line oriented.  Tokens are separated by whitespace.  Any text
after `#` is a comment, and blank lines are ignored.  The first non-comment
directive must be `FORMAT`.

## Directives

```
FORMAT progressive-replay <version>
```
Declares the format.  Only version `1` is accepted; a different version is a
hard parse error.

```
IMAGE <width> <height> seed=<image-seed>
```
Dimensions are in pixels and each must be in `1..64`.  The image itself is
never stored.  Instead `<image-seed>` deterministically generates the same
8-bit RGB raster (R,G,B row order) on every run.  Mutation never changes the
dimensions or the seed, so the **image identity is preserved** across edits.

```
SAMPLING <h0> <v0> <h1> <v1> <h2> <v2>
```
Horizontal/vertical sampling factors for the three components.  Each factor
is in `1..4`.

```
RESTART <mcu-interval>
```
Restart interval in MCUs; `0` disables restart markers, otherwise the value is
in `1..65535`.

```
QUALITY <q>
```
libjpeg-turbo quality factor in `1..100`.

```
SUPPLY <feed> <suspend> [<feed> <suspend> ...]
```
The byte-supply plan consumed by the custom suspending source manager.  Each
pair is one phase:

* `feed` – number of JPEG bytes to make available when this phase is entered.
  `feed = 0` delivers nothing and models a **zero-byte suspension**.
* `suspend` – number of consecutive `fill_input_buffer()` calls that return
  `JPEG_SUSPENDED` (FALSE) before the next phase.  These are repeated
  no-data resumes; the source never fabricates an EOI marker.

The phases are processed strictly in order.  Feed counts are cumulative
release positions into the encoded stream; the final feed may be larger than
the remaining stream and is simply clamped.  A serialized file always
contains a complete plan whose feeds together cover the whole stream.  If the
plan is exhausted early the replay fails explicitly with
`SUPPLY_EXHAUSTED`; a bounded number of fill advances
(`kMaxAdvanceSteps`) turns a runaway suspension into `ADVANCE_LIMIT`.

```
SCAN <ncomps> <c0> [c1 ...] <Ss> <Se> <Ah> <Al>
```
One entry of the progressive scan script, mirroring `jpeg_scan_info`:

* `ncomps` – number of components in the scan (`1..4`).
* component indices in strictly increasing SOF order (`0`, `1`, `2`).
* `Ss`,`Se` – spectral selection band, `0..63`, with `Se >= Ss`.
* `Ah`,`Al` – successive-approximation bit positions, `0..10`.

`Ss = 0` implies `Se = 0` (a DC scan); any AC scan (`Ss > 0`) must contain
exactly one component.

```
MUTATION seed=<mutation-seed>
```
Optional.  Present only on files produced by `--mutate` or the custom
mutator; it records the seed that selected the edit so a mutated sample can
be regenerated and replayed independently.

## Structural validation and predecessor bit planes

A description is validated **before any JPEG object is created**.  The
validator keeps, for every component and every one of the 64 coefficients, the
last delivered bit position (`Al`), i.e. the coefficient's **predecessor bit
plane**.  The rules mirror `jcmaster.c` `validate_script()` and add the
"complete to `Al = 0`" requirement:

* the first scan touching a coefficient must use `Ah = 0`;
* every later scan of that coefficient must set `Ah` to the previous `Al` and
  `Al = Ah - 1` (a one-bit refinement);
* an AC scan may not precede the first DC scan of its component;
* every component receives a DC scan and every coefficient ends at `Al = 0`.

Illegal descriptions are rejected with the scan number and the violated rule;
they are never handed to the encoder.

## What a replay does

For every legal description the harness:

1. encodes the progressive JPEG with the production libjpeg-turbo compressor
   using the script verbatim (integer DCT, fixed sampling/quality);
2. decodes it once from a complete in-memory source and once through the
   custom suspending source manager replaying the `SUPPLY` plan;
3. compares all valid DCT blocks of every component, the image dimensions and
   the final RGB output between the two decoders;
4. re-encodes the same image as a **sequential** JPEG and compares its
   quantized coefficients against the progressive result, so two progressive
   paths cannot share the same mistake.

Only comparable outputs are compared: the DCT method and sampling parameters
are fixed, and JPEG bytes are never compared across encoding modes.  A
successful replay prints `CONSISTENT`; a failure reports the component,
block, coefficient or pixel position of the first divergence.

## Mutation model

Mutation edits an existing description in place.  It never regenerates a new
description: the image identity and every scan not involved in the chosen
edit are preserved.  The structured operations are: moving an AC spectral-band
boundary, reordering scans with disjoint component sets, adding or removing an
AC refinement layer, and editing the restart interval.  Each candidate is
re-validated; only legal edits are emitted, and the result is deterministic
from the mutation seed.

## Limits

* dimensions: `1..64`;
* at most `128` scans;
* encoded JPEG at most `1 MiB`;
* at most `kMaxAdvanceSteps` (1,000,000) source-manager advances;
* sampling factors `1..4`, `Ah/Al` `0..10`.
