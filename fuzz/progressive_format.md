# Progressive JPEG replay description format, version 1

`progressive_replay` reads and writes a small, versioned text format that
fully describes one progressive JPEG fuzzing sample: a tiny RGB image, the
encoder parameters, a progressive scan script and a byte-supply plan.  A file
in this format is a *scan description*.  It is deliberately terse, so a
mutation can be reviewed by eye, and it is canonical: serialising a parsed
description reproduces the original bytes exactly.

## Grammar

Every line is a record.  Tokens are separated by whitespace, and a line whose
first non-blank character is `#` is a comment.  Records must appear in the
order shown below, each at most once, except `scan`, which repeats.

```
progressive-jpeg-replay 1        # mandatory header and format version
image WIDTH HEIGHT               # 1..64 each
quality QUALITY                  # 1..100
dct int|float                    # DCT/IDCT method (fixed for comparison)
sampling H0 V0 H1 V1 H2 V2       # per-component sampling factors, 1..4
restart INTERVAL                 # 0..65535 MCUs between restart markers
pixels HEX                       # WIDTH*HEIGHT*3 bytes, interleaved RGB
comment HEX                      # optional COM payload (0..4096 bytes)
supply N1 N2 ...                 # byte-supply plan, one non-negative entry each
scan COMPONENTS Ss Se Ah Al      # one or more progressive scans
end                              # mandatory terminator
```

* `WIDTH`, `HEIGHT`, `QUALITY` and the supply counts are decimal integers.
* `HEX` is a lowercase hexadecimal string with an even number of digits.
  `pixels` must contain exactly `WIDTH*HEIGHT*3` bytes; the image is
  interleaved 8-bit RGB.
* `COMPONENTS` is a comma-separated list of component indexes in `0..2`,
  strictly increasing within the scan, mirroring SOF order.
* `supply` entries are unsigned decimal byte counts.  A zero entry is a
  *pause*: the suspending source manager returns without providing bytes, and
  the decoder is expected to return `JPEG_SUSPENDED` and be resumed.  The
  total number of non-zero bytes must be enough to read the whole encoded
  datastream; a plan that runs dry is a hard error, never padded with a
  synthetic EOI.  At most 20000 entries are allowed and no single entry may
  exceed 1 MiB.

## Validity rules

A description is rejected *before* the encoder is called when:

* any record is missing, duplicated, out of order or unknown;
* the header version is not 1, or the trailing `end` is missing;
* the image is outside 1..64 pixels in either dimension, the pixel payload
  has the wrong length, or the quality is outside 1..100;
* a sampling factor is outside 1..4 or the three components need more than
  10 blocks per MCU;
* the scan script is empty, has more than 128 scans, references a component
  outside 0..2, has non-increasing component indexes, mixes DC and AC
  coefficients in one scan, uses an AC scan with more than one component, or
  has `Ah`/`Al` outside 0..10 with `Al != Ah-1` for refinement scans.

The progressive scan script must also be a legal successive-approximation
progression.  The validator maintains, for every component and every one of
the 64 coefficients, the predecessor bit plane (`Al` of the most recent scan
that transmitted it, initially "not transmitted"):

* a first (non-refinement) scan has `Ah == 0`;
* a refinement scan may only touch coefficients whose predecessor `Al` equals
  the scan's `Ah`, and it then sets their bit plane to `Al = Ah-1`;
* each coefficient may be introduced at most once;
* every coefficient of every component must finish at `Al == 0`, so the
  description is a complete progressive datastream, not a truncated one.

Only scripts whose first scan is a proper progressive scan are accepted:
a scan covering `Ss=0, Se=63` marks a sequential script, and `Ss!=0, Se=0`
marks a lossless one; both are rejected with an explicit reason.

## Canonical serialisation

`progressive_replay --generate`, `--mutate` and the failure artefacts all use
the canonical form: fixed record order, one space between tokens, lowercase
hex, no blank lines and no comments.  A file produced this way is directly
replayable with `--replay`, and parsing then re-serialising it returns the
same bytes.

`--replay` requires canonical input.  A file whose bytes differ from the
canonical serialisation of its records (for example because it was edited by
hand, concatenated, or has trailing garbage) is rejected with the line where
the two diverge, rather than being silently normalised into a different
sample.  Files written by `--mutate` carry one leading `# mutation-seed N`
comment recording their provenance, and the replay tool strips it before the
canonicality check so the seed survives a standalone replay.

## Mutation

`progressive_replay --mutate INPUT SEED OUTPUT` and the libFuzzer custom
mutator both edit the *given* description.  The image, quality, DCT method,
sampling factors, restart interval, comment and supply plan are copied
verbatim; only the scan script changes, and only in one of these ways:

* **band split** - one multi-coefficient AC scan is divided into two adjacent
  sub-bands at a random cut;
* **band merge** - two adjacent sub-bands of the same component that share
  `Ah`/`Al` are merged;
* **scan reorder** - a small contiguous window of scans is permuted; the
  result is kept only if it is still a legal progression;
* **refinement layer added** - one refinement chain gains an extra
  successive-approximation pass (`Al` in-creased by one and a matching
  `Ah/Al` scan inserted);
* **refinement layer removed** - one refinement chain loses a pass.

The seed selects the edit deterministically, so the same `INPUT` and `SEED`
always produce the same output.  Scans that are not touched by the chosen
edit keep their exact contents.  A mutation that cannot be completed inside
the format limits (for example because the script would exceed 128 scans) is
reported as an error rather than silently accepted.  The libFuzzer mutator
returns 0 if the mutated description would not fit in `MaxSize`.

## Replay

For each legal description the tool:

1. encodes the progressive JPEG with the libjpeg-turbo encoder using the
   script exactly as written;
2. encodes the same pixels, quality, DCT method, sampling factors and restart
   interval as a single-scan *sequential* JPEG;
3. decodes the progressive JPEG once with the stock in-memory source manager
   (whole file present);
4. decodes it again with a custom suspending source manager that follows the
   `supply` plan, calling `fill_input_buffer` once per step and returning
   `JPEG_SUSPENDED` for every zero entry.  Between calls the application
   retains the bytes from the library's restart point, honours any deferred
   `skip_input_data` distance and appends the next plan chunk - no fake EOI
   and no decoder rebuild;
5. compares every valid DCT block of every component between the two
   progressive decodes and between the progressive and sequential decodes,
   plus the final RGB image at full resolution.

The sequential comparison fixes the DCT method and sampling factors, so the
two encodings share quantized coefficients; only the entropy coding differs.
Raw JPEG bytes are never compared across the two coding modes.

A successful replay prints `CONSISTENT` and a summary with the scan count,
pause count, suspension count and number of compared blocks.  A divergence
prints `FAIL` together with the component, block and coefficient (or the
pixel coordinates) of the first difference, and, unless disabled, writes the
failing description, its source description (if any), the mutation seed and
the divergence text into `.progressive-failures/`.  The saved `.case` file
can be replayed on its own with `--replay`.

## Limits

* image dimensions 1..64 pixels per side
* at most 128 scans
* encoded JPEG at most 1 MiB
* at most 20000 supply entries, each at most 1 MiB
* at most 1,000,000 decoder suspension steps

## Example

See `examples/progressive.case`.
