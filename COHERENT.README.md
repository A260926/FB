# Coherent geometry preview

This addition gives MiniLight an off-screen preview of coherent beam
interference. A camera ray is followed through ideal mirrors, two-port beam
splitters, and single-sided coherent emitters. Branches that reach emitters of
the same coherence group have their complex amplitudes added before the
intensity is taken; different groups and different spectral lines add only as
intensities. The ordinary renderer (`RayTracer::getRadiance`,
`Camera::getFrame`, the same random stream) is unchanged.

This is scalar, vacuum, coherent geometric optics. Diffraction, polarization,
beam cross-section changes, and any diffuse wave model are intentionally out
of scope. All ray/scene queries are the original
`Scene`/`SpatialIndex`/`Triangle` nearest-hit queries; no second geometry
tracer exists.

## Units

* Scene coordinates, path lengths, and spectral wavelengths share **one world
  length unit**. Choose it, and express `SpectralLine::wavelength` in the same
  unit; for example a wavelength of `2.0` in a scene measured in metres means
  2 m. There is no hidden conversion.
* `OpticalSurface::phase` is in **radians**. `reflectance` is a dimensionless
  power fraction in `[0, 1]` for mirrors and splitters.
* `OpticalSurface::coherence_group` is an arbitrary non-negative integer
  identity. Non-negative is enforced for sources; other materials ignore it.
* `SpectralLine::sensor` is the non-negative linear-RGB response of that line.
  The returned `CoherentResult::radiance` is linear RGB, i.e.
  sum over groups and lines of `sensor[line] * |field[group][line]|^2`.

## Material table

One `OpticalSurface` per triangle, matched to the scene's input order (the
order in which triangles were read; emissive or not). `surfaces.size()` must
equal `Scene::getTriangleCount()`, and an invalid table throws
`std::invalid_argument` from the `CoherentTracer` constructor.

| kind        | reflectance         | phase   | intensity               | coherence_group | behaviour |
|-------------|---------------------|---------|-------------------------|-----------------|-----------|
| `Absorb`    | ignored             | ignored | must be empty           | ignored         | the branch stops; no contribution |
| `Mirror`    | `[0,1]`, required   | radians | must be empty           | ignored         | mirrors the direction about the triangle normal; coefficient `sqrt(reflectance) * exp(i*phase)`; no transmission |
| `Splitter`  | `[0,1]`, required   | radians | must be empty           | ignored         | emits two branches: reflected with `i * sqrt(reflectance) * exp(i*phase)`, and undeflected transmitted with `sqrt(1-reflectance) * exp(i*phase)`; the same rule applies on both faces; a zero coefficient emits no branch |
| `Source`    | must be `1.0` (unused) | radians | one finite non-negative value per spectral line | `>= 0`, required | single-sided: contributes only when `dot(-D, N) > 0`; field `sqrt(intensity[line]) * exp(i*phase)`; the branch then stops |

Additional configuration rules:

* `lines.size()` is `1..16`; each wavelength is finite and positive; each
  sensor component is finite and non-negative.
* `max_events` is `1..32` and counts surfaces hit along a chain. A source hit
  as the `max_events`-th surface still contributes; a mirror or splitter that
  may not emit its non-zero branch at that point adds to `truncated_paths`.
  Zero-coefficient branches, misses, and absorption are not truncation.
* `max_states` is the total number of `Scene::getIntersection` calls allowed
  in one trace (`>= 1`). Just before one would exceed it, `trace()` throws
  `std::runtime_error` instead of returning a partial result.
* Wavefront phases are reduced per segment (`2*pi * frac(length / wavelength)`)
  so large cycle counts are not turned into one huge angle.

## Propagation and interference

Each branch starts from the previous real hit position and reuses the original
`lastHit` exclusion, so no numerical offset is added to the optical path. A
segment's length is the Euclidean distance between two real hit points, and a
segment contributes `exp(i * 2*pi * length / wavelength)`. All coefficients
along the reciprocal chain are multiplied. One geometric branch carries the
complex amplitude of every spectral line, so the topology is queried once and
shared by all lines (the query count does not grow with `lines.size()`).

`CoherentResult` exposes:

* `radiance` – linear RGB as described above.
* `fields` – for every reached source coherence group, one complex field per
  spectral line. This is the summed amplitude, not squared per path.
* `queries` – actual `Scene::getIntersection` calls.
* `terminal_paths` – geometric branches that reached a front-facing source
  (a zero-intensity source still counts once).
* `truncated_paths` – non-zero mirror/splitter branches suppressed by
  `max_events`.

`trace()` is const and keeps all traversal state local, so repeated and
interleaved traces do not accumulate old fields or counters.

## Camera

`Camera::getCoherentFrame(const CoherentTracer&, const Random&, Image&)` uses
the same pixel loop order, projection, aspect ratio, and two `Random` jitter
samples per pixel as `Camera::getFrame`. The camera-ray construction is shared
production code (`Camera::makeSampleDirection`). The coherent trace itself
consumes no randomness.

For one camera sample, all spectral lines and light paths are combined to an
intensity first, and that intensity is added with `Image::addToPixel`. Across
samples, only intensities accumulate. The frame is rendered into a temporary
buffer using a copy of the random generator; only if every pixel succeeds is
the buffer added to the `Image` and the supplied `Random` advanced to the
copy's final state. On a budget failure the original `Image` and `Random` are
left exactly as they were. Output still goes through the original
`Image::getFormatted` PPM tone mapping.

`Image::getLinearPixel(x, y, iterations)` returns the accumulated intensity
divided by `iterations`, in bottom-origin `addToPixel` coordinates, before
tone mapping. It throws `std::invalid_argument` for an out-of-range pixel or a
non-positive `iterations`.

## Example

`examples/coherent.cpp` takes an output directory and builds a small
interferometer from finite triangles. The camera sits at `(0, 0, -2)` looking
along `+z` with a 40-degree view. Every angled surface lies in a plane
`z = x + c` with normal `(1, 0, -1)/sqrt(2)`, so a `+z` ray reflects to `+x`
and a `+x` ray reflects to `+z`.

* **S1** (splitter) at the origin, plane `z = x`, reflectance `R1 = 0.4`.
  The transmitted `+z` arm gets `sqrt(1 - R1)`; the reflected `+x` arm gets
  `i * sqrt(R1)`.
* **S2** (splitter) at `(0, 0, 1)`, plane `z = x + 1`, on the transmitted
  arm, reflectance `R2 = 1/3`. It transmits toward the source with
  `sqrt(1 - R2)`; its reflected `+x` output is the second port, heading away
  from the mirror and the source and out of the sampled field of view.
* **M** (mirror) at `(2, 0, 0)`, plane `z = x - 2`, on the reflected arm,
  turning `+x` into `+z`; ideal, phase `phiM`.
* **Source**: one front-facing triangle in the plane `z = 3`, one coherence
  group, large enough that both arms land well inside it.

With `R2 = 1/3` the two arms have equal magnitude:
`sqrt(1-R1) * sqrt(1-R2) = sqrt(R1) = sqrt(0.4)`. The transmitted arm's path
is `2 + 1 + 2 = 5`; the reflected arm's is `2 + 2 + 3 = 7`. With a wavelength
of 2 both are half-integer wavelengths, so their propagation phases match and
the arm phase difference is only the splitter's `i` reflection and `phiM`.

The example runs two configurations through the production `CoherentTracer`
and `Camera::getCoherentFrame`:

* `constructive.ppm` -- mirror phase `-pi/2`, so `i * exp(-i*pi/2) = 1` and
  the equal arms add. The centre linear intensity is about `1.6`
  (`4 * 0.4`).
* `destructive.ppm` -- only the mirror phase changes, to `+pi/2`, giving
  `i * exp(+i*pi/2) = -1`; the equal arms cancel to the numerical floor (the
  per-pixel jitter moves the two arm lengths slightly apart, leaving a
  residual near `1e-7`).

Each image is written as standard P6 PPM through the normal `Image` path,
with no analytic pattern pre-filled. The camera's centre ray terminates twice
on the source (`terminal_paths == 2`), one per arm, in both configurations,
so the centre pixel really is the sum of two non-zero source contributions.
The splitter second ports (S1's reflection and S2's reflection) leave the
sampled field of view and never reach the source, so they do not add light to
either image.
