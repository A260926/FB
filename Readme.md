# KABOOM! in 180 lines of bare C++

This repository is a teaching aid for my computer graphics lectures. It is not meant to produce the ultimate or even physically realistic renders. It is meant to be **simple**. This project is distributed under the [DO WHAT THE FUCK YOU WANT TO PUBLIC LICENSE](https://en.wikipedia.org/wiki/WTFPL).

**Check [the article](https://github.com/ssloy/tinykaboom/wiki) that accompanies the source code.**

This project is closely related to my  [software raytracer](https://github.com/ssloy/tinyraytracer/wiki). If you are looking for a software rasterizer, check the [other part of the lectures](https://github.com/ssloy/tinyrenderer/wiki).

In my lectures I tend to avoid third party libraries as long as it is reasonable, because it forces to understand what is happening under the hood. So, the raytracing in 180 lines of plain C++ produces this result:
![](https://raw.githubusercontent.com/ssloy/tinykaboom/master/out.jpg)

## volumetric transport preview

Alongside the original implicit-surface renderer there is a second, strictly
separate preview mode. Instead of accumulating the surface colour along each
camera ray, it discretizes the scene into an adaptive dyadic leaf medium and
solves a six-direction finite-volume transport system:

```sh
# original surface render, writes ./out.ppm
./tinykaboom
# volumetric preview with the default albedo 0.85, writes transport.ppm
./tinykaboom --transport transport.ppm
# zero-scattering control (same emission, no multiple scattering)
./transport_preview transport_single.ppm
```

Directions are fixed to `+X,-X,+Y,-Y,+Z,-Z` with equal angular weight 1/6.
Each leaf stores a constant RGB radiance per direction; internal leaf
interfaces are sliced by the actual overlap area, coarse faces touching several
fine faces exchange flux by area rather than by neighbour count, and no
uniform finest-level voxel grid is ever built. The full `6N` system (with the
in-scattering source `sigma_s * M` coupling all six directions) is solved to a
true residual by a preconditioned Krylov method; iterative sweeps alone or
"the previous two rounds barely changed" are not accepted as convergence.

The camera preview uses the same converged in-scattering source and integrates
emission/absorption along each pixel ray with its actual world-space length.
This is a **six-direction discrete approximation**: radiance is constant inside
each leaf, so anisotropic scattering and oblique boundary layers are blurred,
and the preview is not a physically exact solution of the radiative transfer
equation. It is meant to show visible multiple scattering (light leaking
around the emission region) that the original surface renderer cannot produce.
The scene functions (`fractal_brownian_motion`, `signed_distance`,
`palette_fire`) are shared through `fire_media.hpp`.

## compilation
```sh
git clone https://github.com/ssloy/tinykaboom.git
cd tinykaboom
mkdir build
cd build
cmake ..
make
```

You can open the project in Gitpod, a free online dev evironment for GitHub:

[![Open in Gitpod](https://gitpod.io/button/open-in-gitpod.svg)](https://gitpod.io/#https://github.com/ssloy/tinykaboom)

On open, the editor will compile & run the program as well as open the resulting image in the editor's preview.
Just change the code in the editor and rerun the script (use the terminal's history) to see updated images.

## Homework
The possibilities are infinte. For example, you can add the environment map and some transparency:  
![](https://raw.githubusercontent.com/ssloy/tinykaboom/homework_assignment/envmap1.jpg)

Add other objects and illuminate them:
![](https://raw.githubusercontent.com/ssloy/tinykaboom/homework_assignment/envmap2.jpg)
