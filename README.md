# Fast-Quadric-Mesh-Simplification


**Summary**

Since I couldn't find any code that's fast, memory efficient, free and for high quality, I developed my version of the quadric based edge collapse mesh simplification method. It uses a threshold to determine which triangles to delete, which avoids sorting but might lead to lesser quality. It is about four times faster than Meshlab. Note that this algorithm is fast and works well for watertight volumes without without thin sections.

![img](https://github.com/sp4cerat/Fast-Quadric-Mesh-Simplification/blob/master/screenshot.png?raw=true)

**Compiling and Usage**

You can compile and execute the minimal command line program:

```
git clone git@github.com:sp4cerat/Fast-Quadric-Mesh-Simplification.git
cd Fast-Quadric-Mesh-Simplification/src.cmd
make
./simplify ../data/wall.obj ./simple.obj 0.05
```

Running the `simplify` executable without any arguments will provide further helpful usage instructions.

This simple program simplifies meshes stored in [OBJ](https://en.wikipedia.org/wiki/Wavefront_.obj_file) format. This is a simple reader/writer, so don't try to use this tool when multiple objects are embedded into one file.

Note that you can compile with `make sanitize` to create an executable with debugging capabilities. Finally, you can compile with `make wasm` to create WebAssembly code, as showcased [live demo web page](https://neurolabusc.github.io/simplifyjs/).

**For Developers**

The functionality is contained in Simplify.h. The function to call is *simplify_mesh(target_count)*. The code is kept pretty slim, so the main method has just around 400 lines of code.

**Analytic reverse-mode recording**

`simplify_mesh` and `simplify_mesh_lossless` also accept an optional, trailing
`Simplify::GradientTape*` (default `nullptr`); the public type lives in
`src.cmd/SimplifyTrace.h` and the implementation in `src.cmd/SimplifyTrace.cpp`.
Passing a tape records the *continuous* computations performed by the original
collapse loop and lets `tape.pullback(position_cotangents, uv_cotangents)` map a
cotangent of the simplified mesh back to the vertices and per-corner uvs of the
mesh as it was before simplification (an `InputGradient`, with
`std::array<double,3>` entries). Calls without a tape are unchanged, and the
build without `SimplifyTrace.cpp` is unaffected.

The pullback is the exact derivative of the recorded forward pass, with one
important caveat: the **discrete decisions are fixed**. The candidate order,
threshold comparisons, flip rejection, deleted sets, border test, singular /
non-singular branch and the final endpoint / midpoint choice are all inherited
from the forward run and are not differentiated. Consequently:

* a cotangent only flows through vertices and corners that the chosen collapses
  actually touched — unselected candidates have no output dependency, and
  parameters that did not contribute to the final mesh get zero gradient;
* the gradient is meaningful only for perturbations small enough not to change
  those decisions (and hence the output topology); if a perturbation does change
  them, the finite-difference comparison legitimately disagrees;
* every continuous operation is differentiated: the unit-plane quadric of each
  initial triangle, the accumulated vertex QEM, the non-singular collapse
  position, and the barycentric uv weights computed by `update_uvs` from the old
  triangle before the position is committed. The singular path propagates the
  actual endpoint or midpoint that was selected, never a generic midpoint.

The tape owns its data independently of the global mesh. `pullback` is `const`
and may be called repeatedly with different adjoints; recording a second mesh, a
failed forward call (which restores the public mesh and leaves the tape intact),
or freeing the source arrays cannot change earlier results. Reverse mode does no
numerical differencing, no re-simplification and no dense Jacobian; its cost
grows with the recorded continuous dependencies. Bad indices, mismatched adjoint
lengths and non-finite adjoints are rejected with `std::invalid_argument`, and
non-finite continuous operations fail explicitly.

`examples/trace.cpp` is a small end-to-end example: it simplifies a generated
mesh, pulls a mixed position/uv cotangent back, and writes `trace.txt`.

**Translations, Implementations and Live Demos**

 - [C++](https://github.com/sp4cerat/Fast-Quadric-Mesh-Simplification) (this page).
 - [C++ in Slicer](https://github.com/Slicer/SlicerSurfaceToolbox/blob/09d5bf61655c1f276541797f6d2593a61eabf98d/Decimation/Simplify.h) is available as a [Linux, MacOS or Windows](https://download.slicer.org/) desktop application.
 - [C](https://github.com/neurolabusc/nii2mesh) translation with Marching Cubes.
 - [C# for Unity mesh simplification](https://github.com/Whinarn/UnityMeshSimplifier).
 - [C# for .NET mesh simplification](https://github.com/Whinarn/MeshDecimator).
 - [Java mesh simplifier by Jayfella](https://hub.jmonkeyengine.org/t/isosurface-mesh-simplifier/41046).
 - JavaScript [ThreeJS](https://github.com/timknip/mesh-decimate) for native [JavaScript](https://gist.github.com/zz85/a317597912d68cf046558006d7647381) and Web Assembly implementations, illustrated with a [live demo web page](https://neurolabusc.github.io/simplifyjs/).
 - JavaScript [live demo](https://github.com/neurolabusc/niivue-simplify) that compares four implementations of this algorithm including C++ WASM (this page), C WASM (nii2mesh), [mXrap](https://mxrap.com/js_docs/lib_QuadricMeshSimplification.html) pure JavaScript and NiiVue pure javascript. 
 - JavaScript [NiiVue](https://github.com/niivue/niivue-mesh) for converting voxels to meshes and simplifying meshes with [live demo web page](https://niivue.github.io/niivue-mesh/).
 - [JavaScript translation](https://github.com/ataber/mesh-simplify) available from [npm](https://www.npmjs.com/package/mesh-simplify).
 - [JavaScript WebAssembly](https://github.com/MyMiniFactory/Fast-Quadric-Mesh-Simplification) port with [live demo](https://myminifactory.github.io/Fast-Quadric-Mesh-Simplification/).
 - [Pascal](https://github.com/neurolabusc).
 - Pascal [Surf-Ice](https://www.nitrc.org/plugins/mwiki/index.php/surfice:MainPage) desktop application for Windows, Linux and MacOS.
 - [Python pyfqmr is a Cython wrapper for fast quadric mesh reduction](https://github.com/Kramer84/pyfqmr-Fast-Quadric-Mesh-Reduction).