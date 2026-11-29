# spectralmix: discrete channel-transfer material

`spectralmix` is a pbrt material whose reflection can move energy from one
discrete spectrum channel to another.  A material built only from per-channel
multiplication (a diagonal reflectance) cannot describe a coating that, for
example, takes incident blue energy and re-emits part of it in green.  The
`spectralmix` transfer term is a full `COLOR_SAMPLES x COLOR_SAMPLES` linear
operator in channel space, applied before the usual cosine-weighted diffuse
response.

## Parameters

| parameter  | type                          | default | meaning |
|------------|-------------------------------|---------|---------|
| `transfer` | exactly `COLOR_SAMPLES*COLOR_SAMPLES` elements, row-major | required | channel-transfer coefficients `C[i][j]` |
| `Kd`       | `Spectrum`                    | `0`     | ordinary Lambertian diffuse reflectance added on top of the transfer term |

`transfer` must have exactly `COLOR_SAMPLES*COLOR_SAMPLES` = 9 elements for
pbrt's three-channel `Spectrum`.  It may be given either as one flat float
array of 9 numbers or as 3 colors (one per row), which is the same 9 numbers.
Any other element count is a construction error and the factory returns null.

Both `transfer` and `Kd` must be finite and non-negative.  Additionally, for
every incident channel `j`, the column sum of `C` plus the same channel of
`Kd` must not exceed 1:

```
sum_i C[i][j] + Kd[j] <= 1        for each j
```

This bounds the energy reflected out of any single incident channel; if it is
violated the factory prints an error and returns null.  The factory is

```cpp
extern "C" Material *CreateSpectralMixMaterial(const Transform &xform,
                                               const TextureParams &mp);
```

## Channel order and energy convention

`COLOR_SAMPLES` is 3 and the channel index order is the order in which pbrt's
`Spectrum` stores its samples (`color.h`).  The same ordering is used to form
XYZ and then RGB for output, so channel 0, 1, 2 correspond to the three
spectral samples in that storage order.  If you think of them as a coarse
RGB-like triple, use that same ordering throughout: `C[i][j]` is the
coefficient that takes incident channel `j` into outgoing channel `i`, and the
matrix is stored row-major, i.e. `transfer` element `i*COLOR_SAMPLES + j` is
`C[i][j]`.

The transfer lobe's BSDF is

```
f_transfer(wo -> wi) = C / pi
```

on the hemisphere, and it is cosine-sampled exactly like a Lambertian lobe, so
its directional sampling density matches the cosine-weighted `pdf`.  The full
material BSDF is the sum of this lobe and, when `Kd` is non-zero, an ordinary
`Lambertian` lobe.  Both lobes live in a single `BSDF`, so component selection,
the mixture pdf and the summed operator response are exactly what the generic
multi-lobe BSDF path produces.

`Kd` is a constant `Spectrum`; wavelength-continuous spectra are not
supported, matching the constant-parameter scope of this material.

## Behaviour in the renderer

The discrete operator is carried through the ordinary BxDF/BSDF interface, not
around it:

* Every `BxDF` has an operator-valued response; by default this is its own
  `Spectrum` response treated as a diagonal operator.  `ChannelTransfer`
  overrides it with `C / pi`.
* `BSDF::fOperator` / `BSDF::Sample_fOperator` mirror `BSDF::f` /
  `BSDF::Sample_f`, including component selection, the geometric
  reflection/transmission decision, and the mixture pdf.  Specular events keep
  the original discrete-sample rules.
* The legacy `Spectrum` queries are defined, for a transfer lobe, as the
  diagonal part of the operator.  A purely off-diagonal but non-zero response
  therefore has a black legacy Spectrum value yet is not absorption.
* `EstimateDirect`, the direct-lighting integrator's `all`/`one`/`weighted`
  strategies, and the path integrator apply the local operator to the incident
  radiance rather than multiplying spectra channel-wise.
* The path integrator accumulates a throughput operator `T` in eye-to-light
  order.  A new scattering operator `F` updates it as `T <- T . F`; emitted and
  direct light are obtained by applying `T`.  Volume transmittance is a
  per-channel `Spectrum`; wherever it occurs it is inserted as the diagonal
  operator at that position in the product, never moved to the other side of a
  channel-transfer operator.

## Building and running

```sh
bash task_support/build.sh target    # compiles the new core/material sources
```

The example renders the transfer coating to a PPM:

```sh
.task-build/example <output-directory>   # writes <output-directory>/spectral.ppm
```

The material is also usable from a pbrt scene description:

```
MakeMaterial "spectralmix" "color transfer" [ 0.3 0 0  0 0.25 0.55  0 0 0.15 ] "color Kd" [ 0.1 0.1 0.1 ]
```

The `transfer` array in that form is one row per color, i.e. three colors of
three channels each.
