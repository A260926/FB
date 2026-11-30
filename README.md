AviSynth+
=========

**AviSynth+** is an improved version of the [AviSynth frameserver](http://avisynth.nl/index.php/Main_Page), with improved
features and developer friendliness.

Visit our [forum thread](http://forum.doom9.org/showthread.php?t=181351) for compilation instructions and support.


Platform availability
---------------------

| Supported OSes |
|----------------|
| Windows        |
| macOS          |
| Linux          |
| *BSD           |
| Haiku          |

| Supported CPU architectures |
|-----------------------------|
| x86(-64)                    | 
| ARM                         |
| PowerPC                     |
| SPARC                       |
| RISC-V                      |
| MIPS                        |
| LoongArch                   |
| z/Architecture              |

Not all OS/CPU combinations possible from either the OS' standpoint or AviSynth+'s.
MIPS, LoongArch, and z/Architecture enabled by request to allow source compilation to succeed, but not tested on either hardware or VM


Packaging status
----------------

[![Packaging status](https://repology.org/badge/vertical-allrepos/avisynthplus.svg)](https://repology.org/project/avisynthplus/versions)


Headers for applications which dynamically load AviSynth+:
----------------------------------------------------------

The expected use-case of AviSynth+ is as a dynamically
loaded library (using LoadLibrary on Windows or dlopen
everywhere else).

Due to this, it's not actually necessary to build the
AviSynth+ library itself in order for applications using
it this way to find it.

To facilitate this, we support using CMake to do a
limited, headers-only install.

### Using CMake:

#### To install:

> mkdir avisynth-build && cd avisynth-build
> <br>cmake ../ -DHEADERS_ONLY:bool=on
> <br>make install

`-DCMAKE_INSTALL_PREFIX` can be used to override the
install location if need be.

#### To uninstall:

>make uninstall


Building the documentation:
---------------------------
(Note: the bundled documentation lags behind the descriptions found in the wiki.
You can always check the online documentation at http://avisynth.nl/index.php/Main_Page)

AviSynth+'s documentation can be generated into HTML by using Sphinx.

### Set-up:

Make sure that Sphinx is installed. This requires that Python is already
installed and the pip tool is available.

>pip install sphinx

For various Linux distributions, a Sphinx package should be available
in the distro's repositories.  Often under the name 'python-sphinx'
(as it is in Ubuntu's repositories).

### Building the documentation

Once Sphinx is installed, we can build the documentation.

> cd distrib/docs/english
> <br>make html


ColorMatch
----------

`ColorMatch(source, reference, strength=1.0)` transfers the joint color
distribution of a *source* clip onto that of a *reference* clip. It matches
both the mean and the **full 3x3 covariance** of the colors (not three
independent histograms) in a normalized BT.709 Y/Cb/Cr working space.

The optimal transport is the symmetric positive definite linear map

> A = Cs^(-1/2) (Cs^(1/2) Cr Cs^(1/2))^(1/2) Cs^(-1/2)

where Cs and Cr are the source and reference population covariances, each
regularized with `1e-6 I`. Every matrix root is the symmetric positive
(principal) root, so constant-color and near rank-deficient frames still
produce finite, stable results.

### Inputs and frame pairing

- The two clips are paired by frame number. If the reference has a single
  frame, frame 0 is reused for every source frame; otherwise both clips must
  have the same frame count.
- Each clip may be independently 8/10/12/14/16-bit planar YUV or YUVA, in
  4:4:4 or 4:2:0. Width, height, bit depth and chroma sampling may differ
  between the two clips. The output keeps the source's format, dimensions,
  frame count, audio, alpha and frame properties.
- `strength` is a finite value in `[0, 1]`. At `0.0` the source is returned
  byte for byte; otherwise each color is `(1-strength)*x + strength*mapped`.

### Normalization and frame properties

Content is treated as progressive BT.709. Each frame's `_ColorRange` selects
the code-to-normalized mapping (absent means limited):

- **limited** (`_ColorRange=1`): luma uses `[16,235]` and chroma is centered on
  128 with span 224, scaled with bit depth.
- **full** (`_ColorRange=0`): luma is divided by the maximum code value;
  chroma is centered on `2^(bits-1)` and divided by the maximum code value.

Illegal range values are rejected, and so is an explicit `_Matrix` that names
a concrete non-BT.709 matrix (anything other than BT.709 `1`). The legacy
ST170 (`6`) and "unspecified" (`2`) values that stock source clips such as
`BlankClip` emit by default are tolerated as the unlabeled/legacy default,
since they carry no explicit contrary matrix. Out-of-range samples are *not*
clipped before statistics or the transform; clipping to the output code
domain happens only at the final quantization (round to nearest, halves up).

### Sampling and alpha weights

- For 4:2:0, chroma is center sited (`_ChromaLocation` absent or `1`; other
  values are rejected) and bilinearly reconstructed onto every luma pixel
  center, extending edges to the nearest valid chroma sample.
- Each clip is weighted per pixel by its alpha divided by the maximum code
  value; clips without alpha have weight 1. The two population statistics are
  computed on this common luma grid. Fully transparent hidden colors never
  enter the statistics. If a whole frame has zero total coverage weight on
  either side, the source frame is returned unchanged.
- On output, 4:4:4 fully transparent pixels and 4:2:0 fully transparent luma
  positions keep their original YUV; a 4:2:0 chroma footprint whose coverage
  weight is zero keeps its original U/V. 4:2:0 U/V are produced by a
  source-alpha-weighted average of the transformed luma-grid colors over each
  2x2 footprint, quantized once. Alpha is always copied verbatim.

### Example

```avisynth
source    = AviSource("graded_a.avi")
reference = ImageSource("still_reference.png").ConvertToYUV444()
ColorMatch(source, reference, strength=0.8)
```

The reference may be a single still or a clip with the same frame count.

