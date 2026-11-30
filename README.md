# Software Renderer
With this project, I am trying to implement the GPU rendering pipeline in software to understand the steps deeper. This project can be used for learning purposes (I try to keep the code clean).

# Features

* Indexed triangle rasterization
* Depth testing
* Blending
* Texture sampling with clamp, repeat, and mirror address modes
* Custom shader support (by extending the Shader class)
* Point and linear texture filtering

# Usage

Just include the headers from the sr directory in your project and build. You can check the code in the demo directory and build the demo project to see how to use the library.

# Texture fitting

`sr/MipTexture.hpp` and `sr/TextureFit.hpp` add a float mip texture and a re-differentiable draw record. They are also reachable through `sr/sr.hpp`.

```cpp
sr::MipTexture texture(width, height, baseTexels);   // baseTexels.size() == width * height
sr::Color c = texture.sample(u, v, lod);            // clamped UV, bilinear, linear LOD mix

auto frame = sr::drawTextureFit(texture, vertices, indices, mvp, width, height);
const std::vector<sr::Color>& pixels = frame.getPixels();
sr::TextureFitGradient grad = frame.backward(outputAdjoint);  // per-pixel d(sum adjoint*pixel)
// grad.baseTexels : one entry per base texel, in original order
// grad.vertexUV   : entry per input vertex, d/d texCoords[0] only
```

- `MipTexture` stores finite linear RGBA (no clamping or quantisation). Level `n+1` is built from level `n`: each child averages the parent integer rectangle `[floor(i*P/C), floor((i+1)*P/C))` on each axis, so odd rows/columns are partitioned rather than dropped. Sides shrink as `max(1, parent/2)` until 1x1.
- `sample` maps `u,v` to `u*(levelWidth-1), v*(levelHeight-1)`, bilinearly interpolates (a one-texel axis is constant), clamps the LOD to the level range and linearly mixes the floor and next level. Interior grid and LOD boundaries use the floor/right branch; derivatives at the clamp endpoints are zero.
- `drawTextureFit` shares the viewport mapping, integer sample positions, inclusive barycentric coverage, perspective weights and the depth comparator with `drawTriangles`, without changing the old function-pointer/`Texture`/8-bit frame-buffer path. It handles only finite, non-degenerate in-volume triangles with positive `clip.w`; clipping, blending and lighting are not extended, and position/coverage/depth are not differentiated.
- Per fragment the LOD is chosen from the perspective UV footprint: `A=(W0*du/dx, H0*dv/dx)`, `B=(W0*du/dy, H0*dv/dy)`, `rho=sqrt((dot(A,A)+dot(B,B))/2)`, `LOD=clamp(log2(max(1,rho)),0,Lmax)`. The LOD is not treated as a constant during the backward pass: UV changes move the footprint and the cross-level weight, and that chain is included.
- `backward` returns gradients with respect to the base texels (after pushing every level through the box reductions) and to the first UV set of each input vertex; shared vertices accumulate every winning use and unused vertices are zero. It recomputes from zero on every call, does not perturb or redraw, and uses no numerical differentiation or automatic-differentiation library. Each frame owns its forward state, so changing or destroying the texture/mesh, or interleaving another frame, does not affect later calls.
- Work is O(recorded fragments + total mip texels + vertices). Storage is float with double intermediates.

`examples/texture_fit.cpp` takes an output directory, draws a generated non-uniform texture on an oblique quad and runs a few gradient-descent steps against a fixed target, writing `before.ppm`, `after.ppm` and `loss.csv`.

# Showcase

The demonstration app is in the demo directory and it can be built for macOS/iOS/tvOS (Xcode project or GNU makefile), Linux/Solaris/BSD (GNU makefile), Windows (Visual Studio project or GNU makefile) and Haiku (GNU makefile). This is a sample output of the renderer (a box with one side transparent and another colored):
![SR sample](https://elviss.lv/files/sr_sample_filtered.png)