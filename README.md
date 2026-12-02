edupt
=====

eduptはC++で書かれたパストレーシングによるシンプルでコンパクトな物理ベースレンダラです。 ソースコードはGithubで公開されており、日本語によるコメントが付けられています。  
さらに、パストレーシング・物理ベースレンダリング・eduptのソースコード、の解説スライドも公開しています。 

http://kagamin.net/hole/edupt/index.htm

=====
Crystal beam bench (forward, windowless optical preview)
=========================================================

`optics/bench.h` / `optics/bench.cpp` add a forward monochromatic beam tracer
for uniaxial crystal boxes, independent of the RGB path tracer above
(`edupt::render`, `main.cpp` keep working unchanged). A polarized beam enters
one or more rigid-transformed crystal boxes; ordinary and extraordinary modes
split at every interface and land at different detector positions. Black
spheres still use the existing `Sphere::intersect`, and the detector image is
still written as PPM.

Conventions (full contract: `task_support/crystal-contract.md`): fields use
`exp(i(k.x - omega*t))` with `c = mu = omega = 1`; a uniaxial medium is
`epsilon = no^2 I + (ne^2-no^2) a a^T` with a unit world director `a`
(`no == ne` selects isotropic glass). `H = k x E`,
`S = 0.5 Re(E x conj(H))`. Interfaces match the tangential wave vector and
solve the four tangential E/H continuity equations (no Snell/Schlick shortcut,
no energy split by index); power is transported as signed normal Poynting
flux ratios. Evanescent roots participate in the boundary solve but spawn no
rays. A propagating ray advances along the normalized energy flow `S/|S|`,
never along `k/|k|`, so a tilted optical axis at normal incidence still yields
two separate paths even though both wave vectors stay parallel.

Typical call:

```cpp
#include "optics/bench.h"
using namespace edupt::optics;

CrystalBox box = /* origin, orthonormal axes, positive half extents, material */;
CrystalScene scene;
scene.boxes.push_back(box);                 // 1..4 disjoint boxes
scene.spheres.push_back(/* black occluder, 0..16 */);
scene.detector = /* finite rectangle in air, pixel size and orientation */;

Beam beam;                                  // starts in air
beam.position = ...; beam.wave_vector = ...;       // unit direction
beam.electric_field = ...;                 // transverse complex E sets polarization
beam.power = 1.0;                          // E scaling never rescales power

TraceResult r = trace_scene(scene, beam, TraceConfig{/*max_events*/32,
                                                     /*max_live_branches*/100000,
                                                     /*min_power*/1e-12});
// r.pixels holds LINEAR power; exposure never feeds back into the ledger.
write_detector_ppm(".task-build/crystal.ppm", r, /*exposure*/1.0);
```

The result reports `detected_power`, `absorbed_power`, `escaped_power`,
`pending_power` (their sum equals the launch power within 1e-8), per-interface
`EventRecord`s (box/face/history/mode, k, E, S, powers, residual), and the
detector hits. Edge/corner hits, optical-axis degeneracies and exact critical
roots return `ok == false` with a diagnostic instead of a fabricated split.
Each `trace_scene` call owns its branch state; calls never inherit branches
from one another.

Coherence scope: the two transverse polarizations on an isotropic side share
one wave vector and are recombined into a single complex field before the next
interface (they are one coherent beam). After a crystal interface splits a
history into ordinary/extraordinary branches, the branches are never coherently
recombined: at the detector their powers simply add, without cross-history
interference. Repeated internal reflections are likewise separate histories.

Demonstration and checks:

```bash
bash task_support/run.sh target   # builds optics + tests/crystal_checks.cpp,
                                  # runs interface/transport/detector groups,
                                  # writes .task-build/crystal.ppm, then baseline
bash task_support/run.sh baseline # only the existing sphere/emitter/PPM checks
```

The reference plate uses `no=1.5, ne=1.7`, director `(1,0,1)/sqrt(2)`,
thickness 10 at normal incidence. The ordinary image has zero lateral
displacement and the extraordinary image is displaced by
`1.24513618677043` (walk-off along the energy-flow direction, not the wave
vector). Rotating the polarization changes how power is divided between the
two images; rotating the crystal (and optionally the occluder) makes branches
leave through other faces.

=====
以下ライセンス

Copyright (c) 2014 hole
This software is released under the MIT License (http://kagamin.net/hole/license.txt).
A part of this software is based on smallpt (http://www.kevinbeason.com/smallpt/) and
released under the MIT License (http://kagamin.net/hole/smallpt-license.txt).
