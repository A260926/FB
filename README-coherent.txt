Coherent geometry preview
======================================================================

A scalar, vacuum, finite-spectrum coherent-optics preview layered onto
MiniLight's existing geometry. It is not a full wave-optics simulation: there
is no diffraction, no polarization, and no diffuse wave transport. It is meant
for inspecting how split-and-recombine mirror paths add as complex amplitudes
instead of as independent RGB radiance.

The ordinary renderer (Scene, RayTracer::getRadiance, Camera::getFrame,
Random) is untouched; the coherent path is a separate opt-in entry point.


Contents
--------

* Units
* Material table
* Two-arm layout and the leaked port
* Interface
* Example and tests


Units
-----

* Wavelengths and distances are world length units (the same units the model
  triangles use). One wavelength is the length over which the propagation
  phase advances by 2*pi.
* `phase` is in radians.
* `sensor` is a non-negative linear RGB response applied to a spectral line's
  intensity. Radiance is `sum_groups sum_lines sensor[line] * |field|^2`, so
  the result is linear RGB before tone mapping.
* `intensity` is a non-negative emitted intensity per spectral line (not
  radiance and not irradiance; the preview treats it as the scalar source
  amplitude squared).
* Time is not modelled; the fields are phasors in one chosen phase convention.


Material table
--------------

Each triangle, in input order, gets exactly one `OpticalSurface`. The length of
`CoherentConfig::surfaces` must equal `Scene::getTriangleCount()`, and the
triangle at input position i uses surfaces[i]. Triangle identity is resolved
from the pointer returned by the original `Scene::getIntersection`; the tracer
builds a pointer-to-surface-index map once at construction and never scans the
scene per event.

| kind      | coefficient / action                                                                                       |
|-----------|------------------------------------------------------------------------------------------------------------|
| Absorb    | Terminates the branch. No contribution.                                                                     |
| Mirror    | Reflects: `D -> D - 2*(D dot N)*N`, coefficient `sqrt(reflectance)*exp(i*phase)`.                           |
| Splitter  | Two ports. Reflected: `i*sqrt(reflectance)*exp(i*phase)`. Transmitted: `sqrt(1-reflectance)*exp(i*phase)`, undeviated. The `i` reflection phase shift is mandatory. Same rule on both faces. |
| Source    | Single-sided emitter. Contributes `sqrt(intensity[line])*exp(i*phase)` only when `dot(-D,N) > 0`, then terminates. `coherence_group >= 0` selects interference partners. |

Zero-coefficient ports (for example reflectance 0 or 1) are not generated.
Propagation multiplies each segment by `exp(i*2*pi*length/wavelength)`, where
length is the Euclidean distance between two real geometric points. No
numerical origin offset is added to the path length. Per-segment phase uses
fmod, so the accumulated angle stays small.


Two-arm layout and the leaked port
----------------------------------

The example `examples/coherent.cpp` (run with an output directory) builds:

* a tilted splitter at z ~= 1 spanning x in [-2, 2];
* a tilted mirror at z ~= 1, x in [0, 4];
* two front-facing source triangles near z = 2.5.

The camera at the origin looks down +Z. A camera ray hits the splitter and
splits:

1. The transmitted port continues straight to the left source.
2. The reflected port goes to the mirror and returns to the right source.

Both endpoints lie on the same camera sample, so their complex amplitudes are
summed within coherence group 0. The 2-unit detour equals one full wavelength
of the 2-unit line, so the two arms are path-equal modulo a wave. Setting the
right source phase to `-pi/2` cancels the splitter's reflection `i` factor and
the arms add constructively (centre linear intensity 2). Adding `pi` to that
source phase makes the arms cancel (centre linear intensity ~0). Both images
are produced through the production camera/tracer entry points and written as
standard P6 PPM.

Because the splitter is a two-port device, the other port always leaks: the
second output image contains the arm that is not aimed at the chosen source,
so off-centre pixels show partial or single-arm intensity. This is expected.
The example prints the centre linear intensity for each scene in addition to
writing the two PPMs.


Interface
---------

`#include "Coherent.hpp"` after creating a `Scene` gives:

```cpp
CoherentConfig config;          // lines, surfaces, max_events, max_states
CoherentTracer tracer( scene, config );
CoherentResult r = tracer.trace( origin, unitDirection );
```

* `CoherentResult::radiance` is the assembled linear RGB.
* `fields` maps coherence group -> per-line complex field (each vector has
  `lines.size()` entries).
* `queries`, `terminal_paths`, `truncated_paths` are actual counts for this
  trace only. They are never accumulated across traces.

In a camera frame, use `camera.getCoherentFrame( tracer, random, image )`. It
shares the existing view, aspect, loop order and two per-pixel random jitters
with `getFrame`, traces without consuming Random, and only commits the frame
if every pixel succeeds. The linear mean for a pixel is available through
`image.getLinearPixel( x, y, iterations )` (bottom-origin pixel coordinates as
used by `addToPixel`).


Example and tests
-----------------

Build and run the example:

```
c++ -std=c++17 -O2 -I. -Isrc examples/coherent.cpp <objects> -o example
./example <output-directory>
```

The target tests live in `tests/coherent_target.cpp` and are registered for
`task_support/driver.c` under the `optics`, `transport` and `camera` groups.
`bash task_support/run.sh target` builds the coherent unit, runs the example
and image checks, then runs the target tests and the ordinary baseline.
