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
--------

Old devices only accept GLSL 120, which forbids recursive function calls, but
procedural materials often describe recursion naturally.  The library provides
a dedicated entry point that lowers recursive HLSL helpers into an iterative,
bounded execution model while keeping the same `Translate`/`GetShader` flow:

```cpp
int Hlsl2Glsl_ParseBoundedRecursion(
    const ShHandle handle, const char* shaderString,
    int maxDepth,                 // 1..64
    ETargetVersion targetVersion, // must be ETargetGLSL_120
    Hlsl2Glsl_ParseCallbacks* callbacks, unsigned options /* must be 0 */);
```

Usage:

```cpp
Hlsl2Glsl_Initialize();
ShHandle h = Hlsl2Glsl_ConstructCompiler(EShLangFragment);
Hlsl2Glsl_ParseBoundedRecursion(h, source, 8, ETargetGLSL_120, 0, 0);
Hlsl2Glsl_Translate(h, "main", ETargetGLSL_120, 0);
const char* glsl = Hlsl2Glsl_GetShader(h);
```

`examples/bounded_material.cpp` generates a real recursive procedural material
(with a loop and a non-recursive helper) at depth 8; run it as
`bounded_material out.glsl`.

### Semantics

* Parameters are passed **by value**.  Every active recursion frame has its own
  copy of the parameters and locals, so the result is identical to ordinary
  by-value source evaluation.  Each recursive call's value parameters and
  locals are independent; a suspended caller keeps its operands and locals
  across a nested call.
* Direct and mutual recursion are supported.  Different overloads of the same
  name are distinguished by their resolved identity and may belong to different
  recursive groups; each group is lowered to its own iterative dispatcher.  The
  generated GLSL function-call graph is acyclic.
* The entry point and non-recursive helpers are translated by the ordinary
  pipeline; they do not consume recursion depth and their output/reflection is
  unchanged.  Ordinary (non-bounded) `Parse` on recursive input fails with a
  diagnostic naming the call cycle instead of crashing.
* `maxDepth` bounds the number of **simultaneously active lowered recursion
  frames** in one fragment invocation (nested groups share this budget).
  Using exactly `maxDepth` frames still succeeds.
* On overflow (an attempt to push frame `maxDepth + 1`) lowered execution stops
  and the final `COLOR0` is exactly `(1, 0, 1, 1)`.  No out-of-bounds frame
  write or uninitialized return is performed.  The overflow state and frame
  stacks are reset at each fragment entry, so repeated invocations and
  sequential calls never leak state.
* Internal frame/state arrays are implementation data emitted as plain globals;
  they never appear as host-visible uniforms.

### Supported subset inside recursive components

`float`, `float2/3/4`, `int`, `bool` values; literals, constructors, swizzles,
read-only uniforms, in-only value parameters and initialized locals; ordinary
arithmetic and comparisons, common numeric built-ins; `if`, `for`, `while`,
`do`, short-circuit `&&`/`||`, `break`, `continue` and early `return`.  Calls may
appear on either side of an arithmetic expression, in argument lists, in
conditional expressions, short-circuit operands, loop conditions/bodies/
increments, and return expressions.  Selected expressions are evaluated left to
right, so a completed operand survives a later nested call.

Arrays, matrices, structs, `out`/`inout`, mutable globals, textures/resources,
`discard` and screen-space derivatives are not supported inside reachable
recursive code; reaching them produces an error with a source position rather
than a partial shader.  Unsupported functions that are never called do not
block a valid material.
