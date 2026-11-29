# Spectral transfer and the `spectralmix` material

This tree adds a discrete-channel linear reflectance operator and a
`spectralmix` diffuse material for pbrt-v1.  An ordinary per-channel material
can only scale each channel; a spectral transfer coating can move incident
energy from one channel to another (for example, blue in, green out).

## Channel order and energy convention

* Channels are the three `COLOR_SAMPLES` spectral bins used throughout this
  tree, in the order Red, Green, Blue (`Spectrum[0]` = R, `[1]` = G,
  `[2]` = B), matching the XYZ weights in `core/color.cpp`.  Spectral rendering
  with continuously sampled wavelengths is not extended; materials here are
  constant per-channel.
* The transfer matrix `C` is `COLOR_SAMPLES x COLOR_SAMPLES`, row-major.
  Entry `C(i, j)` is the coefficient from **incident channel j** to
  **outgoing channel i**; `out[i] = sum_j C(i, j) * in[j]`.  Rows are
  destinations, columns are sources.
* Energy: both the transfer entries and the diffuse `Kd` are non-negative and
  finite, and for every incident channel `j`,
  `sum_i C(i, j) + Kd[j] <= 1`.  This bounds the total reflected energy leaving
  channel `j` (reflection only, same hemisphere).

## `spectralmix` material (`materials/spectralmix.cpp`)

`CreateSpectralMixMaterial(const Transform&, const TextureParams&)` reads:

| parameter | meaning |
|-----------|---------|
| `transfer` | required; exactly `COLOR_SAMPLES*COLOR_SAMPLES` floats, row-major `C` |
| `Kd`       | optional `Spectrum`; ordinary Lambertian diffuse, default zero |

Both must be non-negative and finite, and each column sum of `C` plus the
matching `Kd` component must not exceed 1.  If any condition fails (or
`transfer` does not have exactly the required count), the factory returns
`NULL` (the caller falls back to `matte`).

The reflected response is built as two lobes in one `BSDF`:

* a `SpectralMix` lobe (diffuse, reflection) with operator reflectance
  `C / pi`, cosine-sampled over the same hemisphere; and
* a `Lambertian` lobe with reflectance `Kd`, i.e. `Kd / pi`.

Because both lobes are cosine-sampled, the mixture is sampled with the usual
component choice and averaged density.  The legacy per-channel `f()`/`rho()`
of the transfer lobe report its **diagonal** part (`C(i,i)/pi`); use the
operator entry points below for the full response.

## The linear operator (`core/spectral_transfer.h/.cpp`)

`SpectralTransfer` is a value-owned `COLOR_SAMPLES x COLOR_SAMPLES` operator:

* `FromDiagonal(Spectrum)`, `Apply(Spectrum)`, `Diagonal()`;
* `operator+`, `operator-`, scalar `operator*`, matrix `operator*`
  (composition: `(A*B).Apply(x) == A.Apply(B.Apply(x))`);
* `IsZero()`, `IsIdentity()`, `IsFinite()`, `IsNonNegative()`,
  `ColumnSumsAtMostOne()`.

## Operator path through BxDF / BSDF

New operator entry points mirror the `Spectrum`-only ones:

* `BxDF::fTransfer`, `BxDF::Sample_fTransfer` (explicit samples, returns the
  operator `F` and writes `pdf`);
* `BSDF::fTransfer`, `BSDF::Sample_fTransfer` (explicit samples, returns `F`
  and writes `pdf`), and `BSDF::Sample_fTransfer(wo, wi, flags, sampledType)`
  (automatic samples, returns `F / pdf` per the old overload's convention).

All ordinary lobes default to treating their `Spectrum` response as a
diagonal operator (`SpectralTransfer::FromDiagonal`), so existing materials
and the original `f`/`Sample_f` results, sampled directions, pdfs and flags
are unchanged.  The transfer lobe overrides these with its full matrix.
Lobe selection, geometric reflection/transmission matching and the averaged
mixture density are shared with the existing `Sample_f`: a non-specular event
returns the sum of all matching lobes' operators, while specular events keep
their discrete-sample rule.  A purely off-diagonal response is not treated as
absorption (`IsZero()` is checked, not the diagonal).

## Transport and integrators

`core/transport.cpp` (`EstimateDirect`) applies the local operator to the
incoming radiance in both MIS branches (light sampling and BSDF sampling).

The path integrator accumulates the eye-to-light operator `T`.  A new
scattering event with operator `F` updates it as `T <- T * F`; emitted and
direct light are passed through `T.Apply(...)`.  Transmittance stays a
`Spectrum` and is inserted as a diagonal operator at the point where it
physically occurs (`T <- T * diag(transmittance)`), never moved across a
matrix product.  The existing specular reflection/refraction, depth limit and
Russian-roulette behaviour are preserved.  No extra random numbers are
consumed, so old materials give identical results for fixed samples.

`integrators/directlighting.cpp` likewise applies the operator to the
recursive radiance for specular reflection/transmission; all three strategies
(`all`, `one`, `weighted`) go through the shared MIS code.

## Building and testing

```
bash task_support/run.sh target
```

compiles the new headers and translation units, builds and runs the tests in
`tests/spectral_transfer.cpp` (groups `algebra`, `mixture`, `transport`, all
checks within 2e-5), renders `examples/spectral_transfer.cpp` to
`.task-build/example-output/spectral.ppm`, and runs the old texture/BSDF
production baseline.

The example takes the output directory as `argv[1]` and writes
`spectral.ppm` there.
