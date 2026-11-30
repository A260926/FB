<div align="center">
<img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/logo.jpg" width="600" />
</div>

<div align="center">
  
[![C/C++ CI](https://github.com/leonmavr/freestyle_raytracer/actions/workflows/c-cpp.yml/badge.svg?branch=master)](https://github.com/leonmavr/freestyle_raytracer/actions/workflows/c-cpp.yml)
</div>

My first fully working ray tracer, running on the CPU.  
I wrote it by relying on various sources without faithfully following any of them, often relying on my own intuition - hence the name.  
It is not physically based as it uses the Phong lighting model and some easy to compute approximations.

## Features

* Phong lighting model (ambient, diffuse, specular light)
* Shadows with softness heuristics
* Reflection and  refraction
* Various solids and shapes (sphere, block, quad, triangle)
* Texture mapping
* Moving camera
* Emissive materials (only spheres currently)
* Misc: background image/color, gamma correction, minimal rendering of OBJ files

Future ideas:
- [ ] Matte materials via Lambertian
- [ ] Cylinders
- [ ] Pinhole camera with spherical projection surface (instead of plane)
- [ ] Perlin noise textures


## Build instructions

<details>
<summary>Show build instructions</summary>

You can build this project with or without (by default) textures.

You will need GNU make (`make`) and a C++17 compiler.

Optionally (to render textures), you will need `imagemagick` to convert
the pre-rendered textures to .ppm.

### Without textures

Each demo is found at `src/demoXX.cpp`. The binaries are found at
`build/demoXX`. To target a specific demo, set make's `DEMO` variable
(by default demo00). You can execute:

```
make                 # by default builds demo00
make run             # by default builds and runs demo00
make DEMO=demo01     # change the target to demo01
make run DEMO=demo01 # build and run demo01
```
You can run it manually as:
```
./build/demoXX
```
Demo files also accept command like arguments, such as the camera position and rotation - read their source for more.

Other commands:
```
make clean            # remove objects and executables
make rebuild          # clean and build
```
The outputs are generated as .ppm files.

### With textures

Some demos (demo00, demo04) can run with texture mapping enabled.
Texture files are large so first you will need to fetch them from git LFS.
To install git LFS if you haven't already:

| Arch-based | Debian-based |
|---|---|
| `pacman -S --noconfirm git-lfs` | `apt-get install -y git-lfs` |
| `git lfs install`               | `git lfs install`            |


If everything is installed, update LFS and fetch textures:

```bash
git lfs fetch --all
git lfs checkout
```

At this stage, most files will be fetched as jpg/png. You will need `imagemagick` installed 
to convert them to .ppm, so with `imagemagick` installed run:

```
make convert # calls ./scripts/textures2ppm.sh
```
Then you can continue by following the instructions from the previous subsection but with `use-textures` appended to the arguments, i.e.:

```
make DEMO=demoXX run use-textures
```

If you're having trouble, you can refer to how the
[CI pipeline](https://github.com/leonmavr/freestyle_raytracer/blob/master/.github/workflows/c-cpp.yml) does it.

### Running the demos and moving the camera

If everything went fine, you will build your binary at `./build/demoXX`. Most
demos are run with optional command like arguments as:

```
./build/demoXX <output_file.ppm> <camera_x> <camera_y> <camera_z>
               <camera_rotation_x_degrees> <cam_rot_y_deg> <cam_rot_z_deg>
```
They will write their output as PPM.

</details>

### Building tips:

1. If you want to gain performance at the expense of resolution
decrease the camera's depth, or define non-reflective/non-transparent materials.

## How this implementation works

<details>
<summary>Implementation details</summary>

In a nutshell, when a ray hits an object, the resulting color consists of the
sum of direct light `D` (which is modelled as the sum of ambient, diffuse, and
specular light and it's straightforward), the reflectiion, and the refraction.
To compute the reflection and the refraction, we keep a depth counter `d` 
(maximum number of ray bounces) and recursively trace the ray by
reflecting it about the normal and refracting it into the new medium (Snell's
law) respectively, decrementing the depth counter. The reflection, refraction,
and direct lights are weighed and summed to compute the final color.

The excerpt below formulates the idea skipping several details (you can 
ignore the fancy T (tint) operator).

<div align="center">
  <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/docs/tutorials/ray_tracing_algo/algo_cheat_sheet.png" alt="Algorithm cheat sheet" />
</div>

</details>

More technical information in `docs/tutorials`.

## Demo scenes

| demo name   | description                                                                                                       | textures |
|-------------|-------------------------------------------------------------------------------------------------------------------|----------|
| `demo00`    | Challenging scene with objects floating above a plane, overlap between an object and the plane, various materials, reflectivities and transparencies. Textures can be toggled. | ✓      |
| `demo01`    | Smaller scene with objects enclosed in a huge box; try moving around the camera to spot reflections on the inner walls.                              | ✗        |
| `demo02`    | Minimal .obj file renderer. Handles vertices and faces only, ignoring normals and textures.                      | ✗        |
| `demo03`    | Text rendered as tightly packed spheres.                                                                         | ✗        |
| `demo04`    | Emissive spheres in a randomly generated arrangement of cubes.                                                   | ✓        |


## Gallery

|        |       |   |   |   |
|--------|-------|---|---|---|
| demo00 | <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo00_textures/out_001.jpg" width="300" /> | <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo00_textures/out_077.jpg" width="600" /> | <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo00_textures/out_320.jpg" width="600" /> | <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo00_textures/out_001_no_textures.jpg" width="600" /> 
| demo01 | <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo01/output_demo01_00.jpg" width="300" /> |<img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo01/output_demo01_02.jpg" width="600" />  |<img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo01/output_demo01_03.jpg" width="600" />   |   |
| demo02 | <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo02/out_068.png" width="600" /> |   |   |   |
| demo03 | <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo03/output.jpg" width="600" />  |   |   |   |
| demo04 | <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo04/start.jpg" width="600" />   | <img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo04/end.jpg" width="600" /> | *<img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo04/start_no_textures.jpg" width="600" /> | **<img src="https://raw.githubusercontent.com/leonmavr/freestyle_raytracer/refs/heads/master/gallery/demo04/start_magnolia_textures.jpg" width="600" /> |

<sup>* Background color was changed to (97, 24, 0).</sup>

<sup>** The crystal flower (magnolia) is not in the original scene. Found it [here](https://people.sc.fsu.edu/~jburkardt/data/obj/obj.html). </sup>

Below I rendered some precomputed trajectories in the scene of demo00, demo02 and demo04:

https://github.com/user-attachments/assets/fd27e267-274b-4560-ad38-9d659ba376b2

https://github.com/user-attachments/assets/1ba50575-3636-45cb-96cf-993deae79462

https://github.com/user-attachments/assets/03360831-f8e3-4316-8e42-f1d67b59de47


## References

1. [G. Gambeta's "Computer Graphics From Scratch"](https://gabrielgambetta.com/computer-graphics-from-scratch/)
2. [Reflections and Refractions in Ray Tracing - B. de Greve](https://graphics.stanford.edu/courses/cs148-10-summer/docs/2006--degreve--reflection_refraction.pdf)
3. [Fresnel equations derivation P263](http://physics.gmu.edu/~ellswort/p263/feqn.pdf)
4. [Pfister's slides](https://www.doc.ic.ac.uk/~dfg/graphics/graphics2010/GraphicsSlides11.pdf)
5. [D. Sokolov's tinyraytracer](https://github.com/ssloy/tinyraytracer)

## Polarimetric tensor-texture mode

`src/polar` adds a monochromatic, straight-line transmission mode that
fits a volumetric 3D optical texture to multi-angle polarization
measurements. It reuses the existing `Object::Intersects`,
`NormalAt`, `SampleColor` and `Camera` ray generation verbatim; the old
`Trace`, Phong materials and byte image are unchanged. Only C++17
standard-library facilities are used.

### Data model and direction conventions

* Each grid vertex stores one symmetric 3x3 tensor as six entries
  `{B_xx, B_yy, B_zz, B_xy, B_xz, B_yz}` (`polar::Tensor`). Nodes are
  stored x-fastest, then y, then z, and interpolated trilinearly.
* A camera ray points toward the scene with normalized direction `d`;
  **light propagates the other way**, along `k = -d`, with physical
  path length `s` increasing in direction `k`.
* The transverse basis is built from the observation reference: `u` is
  the normalized projection of the reference perpendicular to `k`, and
  `v = cross(k, u)`. The incident Stokes vector and the analyzer angle
  are interpreted in this `(u, v)` basis.
* The polarization vector `P = (Q, U, V)` obeys
  `dP/ds = g × P`, with
  `g = (uᵀBu − vᵀBv, 2 uᵀBv, 0)`. The intensity `I` is constant.
* The analyzer intensity is
  `½ (I + Q cos 2α + U sin 2α)`; values are returned as raw doubles
  with no clamping, quantization or gamma.
* Under a transverse change of basis `u' = cos ψ u + sin ψ v`, the
  Stokes components rotate by the double angle
  `Q' = cos 2ψ Q + sin 2ψ U`, `U' = −sin 2ψ Q + cos 2ψ U`, and using
  `analyzer' = analyzer − ψ` leaves the intensity unchanged.
* The ray is clipped against the field AABB and the nearest real object
  hit. A hit object is an opaque unlit terminal whose
  `SampleColor(...).x / 255` multiplies the terminal Stokes; on a miss
  the solid background `red / 255` is used (image backgrounds are
  rejected). Empty segments preserve the terminal Stokes exactly.

### Discrete propagation (CF4)

The clipped world segment is split at every crossed grid plane; each
cell interval is divided into `steps_per_cell` equal subintervals and
traversed far-to-near. Every step of length `h` samples the field at
Gauss-Legendre positions `c₁ = ½ − √3/6`, `c₂ = ½ + √3/6` and applies
the two-exponential commutator-free fourth-order map (Blanes & Moan,
*Applied Numerical Mathematics* 56 (2006), eq. 43)

```
P_new = R(h(a₁g₁ + a₂g₂)) · R(h(a₂g₁ + a₁g₂)) · P_old
a₁ = (3 − 2√3)/12,  a₂ = (3 + 2√3)/12
```

where `R(w) = exp([w]×)` is a genuine Rodrigues rotation (with a
continuous small-angle Taylor limit) and the rightmost factor acts
first. The two rotations are generally non-coaxial and do not commute,
so the per-step order is preserved instead of averaging coefficients.
`I` and `|P|` are conserved without post-normalization, and refinement
against an independent RK4 ODE reference shows fourth-order convergence.

### Analytic linearization and joint inversion

`Linearization` records every step's trilinear stencils, both rotation
exponentials and their surrounding ordered products. `Jvp` / `Vjp`
differentiate the exact discrete CF4 map (both rotation exponentials,
the tensor contractions and the shared voxel weights) analytically — no
finite differences, frozen rotations, dense Jacobian or autodiff. The
record owns all field-dependent data and stays valid after the source
texture or tracer is destroyed.

`FitPolar` solves one joint damped Gauss-Newton problem over all six
components at all nodes:

```
E(B) = ½ Σᵢ wᵢ (fᵢ(B) − targetᵢ)²
     + ½ λ Σ_edges ‖B_p − B_q‖²₆ + ½ μ Σ_nodes ‖B_p − B0_p‖²₆
```

The normal operator `JᵀWJ + λL + μI` is applied matrix-free through the
production `Jv`/`Jᵀv` and solved by conjugate gradients; neither the
observation×parameter Jacobian nor a parameter-square matrix is formed.
Each accepted step is chosen by Armijo backtracking against a fully
recomputed objective, and convergence is declared only from the
recomputed gradient infinity norm. Inputs, the scene and prior
linearization records are never modified.

### Demonstration and tests

```
bash task_support/run.sh target     # builds, probes, tests and runs the demo
bash task_support/run.sh baseline   # the original tracer, unchanged
```

`examples/polar_texture.cpp <output_dir>` builds a spatially varying
truth field, generates multi-view/multi-analyzer measurements through
the real scene, fits from a different field, and writes `before.ppm`,
`after.ppm` and `fit.csv` (accepted iteration, full objective and
gradient norm). `tests/polar_texture.cpp` checks ordered transport,
non-commuting layers, world-length scaling, real geometry truncation,
analyzer basis invariance, two-size finite-difference and adjoint
identities for the operators, and the joint step against an
independently assembled dense normal system.
