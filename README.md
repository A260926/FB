## Overview
This repository contains an (evolving) reference implementation for the following publications:
* [Real-Time Polygonal-Light Shading with Linearly Transformed Cosines](https://eheitzresearch.wordpress.com/415-2/) (2016)
* [Real-Time Area Lighting: a Journey From Research to Production](https://blog.selfshadow.com/publications/s2016-advances/) (2016)
* [Linear-Light Shading with Linearly Transformed Cosines](https://blogs.unity3d.com/2017/04/17/linear-light-shading-with-linearly-transformed-cosines/) (2017)
* [Real-Time Line- and Disk-Light Shading](https://blog.selfshadow.com/publications/s2017-shading-course/) (2017)

## Notes:
* The Linearly Transformed Cosine (LTC) tables in this implementation differ in their parameterisation and storage compared to [the original paper](https://eheitzresearch.wordpress.com/415-2/). See fitting code and WebGL demos for details.

## WebGL Demos
[Quad lights](http://blog.selfshadow.com/ltc/webgl/ltc_quad.html)  
[Line lights](http://blog.selfshadow.com/ltc/webgl/ltc_line.html)  
[Disk lights](http://blog.selfshadow.com/ltc/webgl/ltc_disk.html)  

## Anisotropic GGX LTC extension

The original isotropic table, fitting entry point and demos are unchanged.
Alongside them, a full 3x3 anisotropic LTC fit is implemented entirely with
the bundled GLM/CImg and a C++11 toolchain (no Python):

* `fit/aniso_ggx.h` — the F=1, height-correlated Smith G2, cosine-weighted
  anisotropic GGX target and its deterministic hemisphere quadrature.
* `fit/aniso_ltc.h` — the unit LTC density `q = inverse(M) L`,
  `p(L) = max(q.z,0)/(pi |det M| |q|^4)`, a unique canonical matrix gauge
  (collapsing the `M Rz(beta)` and positive-scale equivalences, with a
  positive-determinant convention), the multi-start Nelder-Mead fitter, and
  an independent normalized-L1 error measurement.
* `fit/aniso_table.h` — the four dimensional table
  `[alpha_x, alpha_y, mu=V.z, phi]`, 4 knots per axis (log-spaced alpha,
  linear mu, first-quadrant phi), quadrilinear lookup, reflection-based
  full-circle azimuth folding, exact axis-swap and equal-width rotation
  symmetries, and the `aniso.js` export/reader.
* `fit/aniso_area.h` — the spherical-edge quadrilateral integral plus an
  independent deterministic integral directly over the rectangle's surface
  area (the cross-check used by the tests never reuses the edge code path).
* `fit/aniso_preview.h` — the headless material grid (`aniso-grid.ppm`).
* `webgl/ltc_quad_aniso.html` and
  `webgl/shaders/ltc/ltc_quad_aniso.fs` — the WebGL2 page, whose JS upload
  and GLSL decode use the same axis order, cell layout, column-major matrix
  order and fold rules as the C++ side.

### Shared data and layout

`fit/results/aniso.js` is produced by the C++ target and consumed verbatim by
both the WebGL page and the headless preview. Each cell stores 10 floats: the
9 entries of the canonical matrix M in column-major order, then the
hemisphere-integrated target magnitude. The matrix is inverted only at the
point of use; tables interpolate M directly, never the inverse.

### Running

```
bash task_support/run.sh baseline   # original GGX fit and pack check
bash task_support/run.sh target     # builds fits, writes aniso.js and the
                                    # headless PPM, runs the brdf/gauge/fit/
                                    # runtime task groups, then the baseline
```

For the page, serve the repository over HTTP so the table file can load, e.g.
`python3 -m http.server` from the repo root and open
`webgl/ltc_quad_aniso.html`. The `alpha_x` / `alpha_y` sliders set the two
brushed widths and `Tangent Rotation` turns the brushed direction about the
normal; rotating the camera or the tangent turns the highlight continuously.

