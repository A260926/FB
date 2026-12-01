HLSL to GLSL shader language translator
========

> :warning: As of mid-2016, the project will not get any significant developments. Unity has moved to a different
> shader compilation pipeline. So from my side there won't be significant work done on it.
> You might want to look into [glslang](https://github.com/KhronosGroup/glslang),
> [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler) + [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross),
> [HLSLParser](https://github.com/Thekla/hlslparser) or
> [HLSLcc](https://github.com/strandborg/HLSLcc
> instead. :warning:

DX9 style HLSL in, GLSL / GLSL ES out.

A continued development from [ATI's HLSL2GLSL](https://sourceforge.net/projects/hlsl2glsl/), with preprocessor code based on
[mojoshader](https://icculus.org/mojoshader/). I'm changing it to make it work for [Unity's](https://unity.com/) use cases;
might totally not work for yours!

For an opposite tool (GLSL ES to HLSL translator), look at [Google's ANGLE](https://github.com/google/angle).

See badly maintained [change log](Changelog.md).


Notes
--------

* Only Direct3D 9 style HLSL is supported. No Direct3D 10/11 "template like" syntax, no geometry/tesselation/compute shaders, no abstract interfaces.
* Platform support:
	* Windows via Visual Studio 2022 (`hlslang.sln`).
	* Mac via Xcode 15 (`hlslang.xcodeproj`).
	* Other platforms may or might not work. Some people have contributed CMake build scripts, but I am not maintaining them.
* On Windows, the library is built with `_HAS_ITERATOR_DEBUGGING=0,_SECURE_SCL=0` defines, which affect MSVC's STL behavior. If this does not match defines in your application, _totally strange_ things can start to happen!
* The library is not currently thread-safe.


Status
--------

Used in Unity and bitsquid engines, and some other studios -- seems to work quite ok.

Support for DX11 features might or might not get added due to the bad condition the original code is in (very obscure and inefficient),
instead maybe a new cross-compiler will be made. Someday. Maybe.

No optimizations are performed on the generated GLSL, so it is expected that your platform will have a decent GLSL compiler.
Or, use [GLSL Optimizer](https://github.com/aras-p/glsl-optimizer), at Unity we use it to optimize shaders produced by HLSL2GLSL;
gives a substantial performance boost on mobile platforms.


Bounded recursive materials
---------------------------

GLSL 1.20 has no recursion, so a material whose helpers call themselves (directly or
mutually) cannot be emitted as-is. `Hlsl2Glsl_ParseBoundedRecursion` accepts such a
fragment material, rewrites every reachable recursive call component into a bounded,
iterative frame machine while the typed AST is still alive, and leaves the result for the
existing `Hlsl2Glsl_Translate` / `Hlsl2Glsl_GetShader` calls:

```c
Hlsl2Glsl_ParseBoundedRecursion(handle, source, /*maxDepth*/ 8,
                                ETargetGLSL_120, /*callbacks*/ 0, /*options*/ 0);
Hlsl2Glsl_Translate(handle, "main", ETargetGLSL_120, 0);
const char* glsl = Hlsl2Glsl_GetShader(handle);
```

The generated GLSL contains one dispatcher per recursive component plus a fixed-size frame
array; the function-call graph it produces is acyclic, and the depth limit only changes the
frame-array bounds and budget constants - it never unrolls or duplicates the recursive code.
Supported recursive values are `float`, `float2/3/4`, `int` and `bool` (scalars, locals and
in-only value parameters), with ordinary arithmetic, constructors, swizzles, read-only
uniforms, `if`, short-circuit operators, `for`/`while`/`do`, `break`/`continue` and early
`return`. Recursion may be non-tail, mutual, and mixed with overloads and non-recursive
helpers. Arrays, matrices, structs, `out`/`inout`, writable globals, textures, `discard` and
screen derivatives are rejected with a positioned diagnostic if reached from a recursive
component; unreachable functions are left alone.

Semantics
---------

Lowered calls are by value: every in-flight invocation keeps its own copy of its parameters
and locals in a separate frame, so a recursive call can never overwrite a suspended caller's
operands (operands of an expression are evaluated left to right). `maxDepth` limits the total
number of *simultaneously active* frames of lowered recursive components in one fragment;
non-recursive helpers and the entry point do not count. Using exactly `maxDepth` frames
succeeds. Attempting to push one frame more stops the lowered execution and forces the final
`COLOR0` to exactly `(1, 0, 1, 1)` - no out-of-bounds frame write or uninitialised return
read occurs. Everything else (frame stacks, the depth counter and the overflow flag) is
reset at each fragment entry, so separate calls and successive fragments never inherit state.
The internal frame storage is plain shader-local data, never a new host-visible uniform.

Plain `Hlsl2Glsl_Parse` is unchanged: non-recursive shaders still translate byte-for-byte
identically (source and reflection), and recursive input now fails cleanly with a diagnostic
that names the offending call cycle instead of crashing.
