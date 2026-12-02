# Ambisonic Translation (Listening-Origin Shift)

The `AmbisonicTranslator` class moves the **listening origin** of an existing 3D
ACN/SN3D B-Format recording by a short three-dimensional displacement
`d = (d_x, d_y, d_z)` (metres) before the signal is sent to an
`AmbisonicDecoder`, `AmbisonicBinauralizer` or any other existing consumer.

It does **not** re-locate or separate the original sound sources, and it does
**not** recover spatial information that the recording did not capture. It is a
*finite-order angular-spectrum transposition*: the fixed-order spherical
harmonic representation (orders 0 to 3, i.e. 1, 4, 9 or 16 channels) is given
a direction-dependent linear fractional delay for every direction represented
by the truncated spectrum and then projected back onto the same ACN/SN3D basis.
High-order spatial detail that was absent from the recording cannot be
reconstructed by this operation.

If you instead want to rotate the whole sound field (head tracking, orientation
changes), use [`AmbisonicRotator`](AmbisonicRotation.md); the two effects are
covariant under rotation (see [Rotation covariance](#rotation-covariance)
below).

## Coordinate and units convention

The class follows the library convention used by `AmbisonicSource` and
`Coordinates.h`:

- `+X` is **front**, `+Y` is **left**, `+Z` is **up** (a right-handed
  front/left/up frame).
- Angles in the rest of the library are in **radians**; the displacement itself
  is a Cartesian vector in **metres**.
- The sound speed is fixed at `c = 343 m/s` by default (an optional argument
  allows another value).
- Supported configurations are Ambisonic orders `0..3`, 3D (`b3D = true`) and
  sample rates from `8000 Hz` to `96000 Hz`.
- The displacement length is bounded by the configured maximum radius `R`
  (`|d| <= R`); the task envelope for this effect is `R <= 0.2 m` and
  `|d| <= 0.2 m`.

## The fixed discrete definition

Let `Y_a(u)` be the real SN3D coefficient of `AmbisonicSource` for ACN channel
`a = l(l+1) + m` evaluated at the unit direction `u = (u_x, u_y, u_z)` in the
library frame. This is exactly the basis used when encoding (channel order
`W, Y, Z, X, V, T, R, S, U, ...`).

At configuration time a maximum displacement radius `R` is given and the
**common delay**

```math
D = \left\lceil \frac{f_s R}{c} \right\rceil + 1
```

is computed once. **Every kernel prepared for that configuration uses the same
`D`**, and each input-to-output FIR matrix has `2D + 1` taps indexed by
`k = 0 .. 2D`.

The FIR coefficient from input channel `b` to output channel `a` for
displacement `d` is

```math
H_{ab}[k,d] = \frac{2l_b+1}{4\pi}
  \int_{S^2} Y_a(u)\,Y_b(u)\,
  \max\!\left(1-\left|k-D+\frac{f_s\,\langle d,u\rangle}{c}\right|,\,0\right)
  \,d\Omega .
```

The integral is over the **whole sphere** (numerically integrated at
preparation time with converging Gauss-Legendre / periodic quadrature; no FFT
or analytic closed form is required). The factor `(2l_b+1)/(4π)` is the
inverse Gram normalization of the library's SN3D basis, which makes the
zero-displacement kernel exact:

```math
H_{ab}[k,0] = \delta_{ab}\,\delta_{kD}.
```

So with `d = 0` every channel is delayed by exactly `D` frames with unity
gain — there is no normalization gain.

The processed signal is the time-domain convolution

```math
y_a[n] = \sum_b \sum_{k=0}^{2D} H_{ab}[k,d]\; x_b[n-k],
```

with `x_b[m] = 0` for negative `m` (zero padding from configuration time
onwards). Because the triangular window is evaluated at integer tap positions,
each sphere direction only contributes to the two taps surrounding its
fractional delay; the preparation integrator exploits this exactly.

The coefficient matrix is checked against an independent high-precision
spherical integration in `checks/translation_contract.cpp`; the contract
requires an absolute error no larger than `2e-5`, and the production quadrature
is substantially tighter.

## Classes and workflow

### `AmbisonicTranslationKernel` — the prepared coefficient object

`AmbisonicTranslationKernel` is a self-contained, copyable/movable owner of one
`C × C × (2D+1)` coefficient matrix (`C = (order+1)²`). It is produced by the
static factory

```cpp
static bool AmbisonicTranslationKernel::Prepare(
    unsigned order, unsigned sampleRate, double maxRadiusR,
    const double displacement[3],        // (x front, y left, z up), metres
    AmbisonicTranslationKernel& kernel,
    double speedOfSound = 343.0);
```

It returns `false` (and leaves the kernel invalid) for unsupported order or
sample rate, non-finite `R`/`d`, or `|d| > R`. The kernel does not hold any
pointer into caller audio arrays; its coefficients can be inspected with
`GetCoefficient(a, b, k)` or `GetCoefficients()` (layout
`[(a*C + b)*T + k]`, `T = 2D+1`).

### `AmbisonicTranslator` — the streaming processor

Configure once with the maximum block length and `R`:

```cpp
spaudio::AmbisonicTranslator translator;
translator.Configure(/*order*/ 3, /*b3D*/ true,
                      /*maxBlockSize*/ 512, /*sampleRate*/ 48000,
                      /*maxRadiusR*/ 0.1 /*m*/);
```

Then prepare a kernel and hand it over **between two `Process()` calls**:

```cpp
double d[3] = { 0.0, 0.06, 0.0 }; // 6 cm to the listener's left
spaudio::AmbisonicTranslationKernel kernel;
bool ok = spaudio::AmbisonicTranslationKernel::Prepare(
    3, 48000, 0.1, d, kernel);
ok &= translator.ReplaceKernel(kernel, /*fadeFramesF*/ 0);
```

Processing accepts separate input and output `BFormat` objects (or the same one
for in-place operation):

```cpp
translator.Process(&inputBFormat, &outputBFormat, nSamples);
// or, in place:
translator.Process(&sameBFormat, nSamples);
```

`nSamples` must be at most the configured maximum block size. A call with
`nSamples == 0` is a no-op and advances neither history nor the fade clock.

The processor keeps the input history from configuration time in a fixed-size
circular delay line and snapshots each input block before writing output, so
in-place processing is safe. `Process()` itself performs no heap allocation or
deallocation; all storage is sized at configuration/replacement time from the
order, `R`, sample rate and maximum block length. The memory upper bound does
not grow with track length or with the number of kernel replacements.

## The kernel-switching clock and fades

`ReplaceKernel(kernel, F)` installs a new kernel. The fade length `F` is counted
in **output frames starting with the first frame of the next `Process()`
call**; the counter continues across block boundaries. For fade frame `j`
(`j = 0` based), the new kernel's weight is

```math
w_j = \min\!\left(\frac{j+1}{F},\,1\right),
```

and the output is the mix of the two kernels' convolutions of the **same
retained history**:

```math
y[j] = (1 - w_j)\,(\text{old kernel convolution})
     + w_j\,(\text{new kernel convolution}).
```

- `F = 0` switches to the new kernel immediately.
- `F = 1` gives weight `1` to the new kernel on the very next frame (a
  one-frame switch).
- For `F > 0` the fade spans `F` frames, possibly across several `Process()`
  calls and block boundaries; frames past `F` use the new kernel only.
- A second `ReplaceKernel()` while a fade is running returns `false`; the
  current sound and the fade progress are preserved. A kernel whose order,
  channel count, sample rate or common delay `D` does not match the
  configuration is also rejected.
- `Reset()` clears the history (and the input snapshot), ends any running fade
  and promotes the fade's **final target kernel** to the active kernel. The
  configuration (order, sample rate, block size, `R`, `D`) and the final target
  displacement are retained.

Rejected replacements (non-finite displacement, `|d| > R`, mismatched order or
sample rate, replacement during a fade) never disturb a running processor.

## Flushing the FIR tail

The FIR spans `2D + 1` taps, so after the last real input frame the caller
should feed **`2D` zero input frames** (in whatever block chunks are
convenient, padding to the block size if desired) so that the end of the
history is not lost. The contract's `history_zero_tail_flush` case verifies
this against a direct reference convolution.

## Rotation covariance

Because the integral is defined isotropically on the sphere with
`<d, u>`, the translation kernels transform covariantly with the library's
`AmbisonicRotator` matrices `M` (the same ACN/SN3D rotation convention):

```math
H_{Qd}[k] = M\,H_d[k]\,M^{\mathsf T}.
```

Consequently, rotating the track with `AmbisonicRotator` and then translating
by the *rotated* displacement `Qd` equals translating by `d` first and then
rotating the track. Keeping the displacement fixed in the unrotated frame and
only rotating the track is generally **not** equal (unless `d` lies on the
rotation axis). The `spatial` contract group checks both the covariance
identity (yaw and combined yaw/pitch/roll) and the non-equality of the naive
ordering.

## Full example

`examples/translate_recording.cpp` synthesizes a four-directional 3rd-order
recording with `AmbisonicEncoder`, runs it through `AmbisonicTranslator` for
`d = 0`, a lateral shift `d = (0, 0.06, 0)` and two non-collinear shifts
`d = (0.05, 0, 0)` and `d = (0.03, 0.04, 0.02)`, writes the non-zero
before/after peak values to `.task-build/translation.csv`, and renders the
diagonal shift through `AmbisonicDecoder` with the stereo layout to floating
point PCM. It prints:

```
TRANSLATION_RENDER_OK frames=49664
```

The numerical and streaming contract is exercised by
`checks/translation_contract.cpp` (groups `kernel`, `spatial`, `history`,
`render`), built and run by `bash task_support/run.sh target`.

A minimal processing sketch:

```cpp
#include "AmbisonicTranslator.h"
#include "AmbisonicDecoder.h"
#include "BFormat.h"

using namespace spaudio;

const unsigned order = 3, sampleRate = 48000, block = 512;
const double R = 0.1; // metres

AmbisonicTranslator translator;
translator.Configure(order, true, block, sampleRate, R);

double d[3] = { 0.0, 0.05, 0.0 }; // shift the origin 5 cm to the left
AmbisonicTranslationKernel kernel;
AmbisonicTranslationKernel::Prepare(order, sampleRate, R, d, kernel);
translator.ReplaceKernel(kernel, /*fadeFrames*/ 256);

BFormat input, output;
input.Configure(order, true, block);
output.Configure(order, true, block);

AmbisonicDecoder decoder;
decoder.Configure(order, true, block, sampleRate,
                  Amblib_SpeakerSetUps::kAmblib_Stereo);
float* stereo[2] = { leftBlock, rightBlock };

for (unsigned blockIndex = 0; blockIndex < totalBlocks; ++blockIndex)
{
    // ... fill input from the recording ...
    translator.Process(&input, &output, block);
    decoder.Process(&output, block, stereo);
}
// ... feed 2*D zero frames to flush the FIR tail ...
```

## Limitations

- Only 3D ACN/SN3D B-Format of orders `0..3` is supported (the library's
  existing format); 2D B-Format is not part of this effect.
- The operation is a truncated angular-spectrum effect. It applies the
  direction-dependent delay implied by a rigid origin shift to the harmonics
  that are present; it is not a full wave-field translation and does not add
  higher-order spatial resolution.
- `R` and the block size fix the delay/history bounds; choose `R` at least as
  large as every displacement that will be handed to the processor.
- The processor is intended for single-threaded use, like the rest of the
  library's processing classes.
