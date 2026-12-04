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

The ordinary `Hlsl2Glsl_Parse` / `Hlsl2Glsl_Translate` path only handles acyclic
call graphs: recursive HLSL helpers used to make the linker's cycle walk run
away and crash, and plain parsing now fails cleanly with a diagnostic that
names the call cycle (for example `rec -> rec`).

For fragment materials whose procedural helpers recurse (direct or mutual, with
overloads and non-recursive helpers mixed in), use the opt-in entry point:

```cpp
int Hlsl2Glsl_ParseBoundedRecursion(ShHandle handle, const char* shaderString,
                                    int maxDepth, ETargetVersion targetVersion,
                                    Hlsl2Glsl_ParseCallbacks* callbacks,
                                    unsigned options);
```

`maxDepth` is an integer in `[1, 64]`; the supported target is GLSL 120 with
`options = 0`.  After the call returns 1, the same
`Hlsl2Glsl_Translate(handle, "main", ETargetGLSL_120, 0)` /
`Hlsl2Glsl_GetShader(handle)` / uniform-reflection flow as before is used.

While the typed AST is still alive, `hlslang/GLSLCodeGen/boundedRecursion.cpp`
resolves overload identity, finds the reachable recursive strongly-connected
components, and lowers each component into:

* a per-component frame struct and a fixed `brStk<N>[maxDepth]` stack of
  frames holding every value parameter and local (so sibling operands and
  suspended parent locals never alias);
* a single iterative `br_rc<N>_run` state-machine dispatcher whose `switch`
  cases are the source basic blocks / continuation points;
* one tiny `br_rc<N>_fn<M>` entry trampoline per resolved member, injected as a
  normal `GlslFunction` so the existing linker orders and emits it.

Recursive calls become explicit frame pushes plus return continuations rather
than GLSL calls, so the emitted GLSL function-call graph is acyclic and the
recursion tree is never unrolled or copied by depth: changing `maxDepth` only
changes array bounds / the depth constant, not the number of dispatch states
or statements.  Distinct recursive components get independent dispatchers whose
call graph follows the SCC condensation DAG.  Argument call operands are
processed left to right in the lowered mode; short-circuit `&&`/`||`,
`if`, `for`/`while`/`do`, `break`/`continue`, early `return`, non-tail calls and
multiple calls in one expression resume from the actual suspension point.

Semantics are by-value: when no frame budget is exceeded the generated GLSL
returns exactly what an independent CPU evaluation of the HLSL recursion
would.  `maxDepth` counts all simultaneously active lowered frames across all
recursive components in the fragment invocation (the fragment entry and
ordinary non-recursive helpers do not count).  A push that would create frame
`maxDepth + 1` marks the fragment overflowed, stops the lowered execution, and
the generated wrapper writes the fixed COLOR0 `vec4(1.0, 0.0, 1.0, 1.0)`
(magenta); the stack is bounded and the overflow path never reads an
uninitialized return.  All frame/overflow state is invocation-local GLSL
globals reset by `br_reset_fragment()` at every wrapper `main` entry, so two
calls in one fragment and successive fragment executions cannot leak frames or
overflow state; none of this storage becomes a host-visible uniform.

The first version supports `float`/`float2/3/4`/`int`/`bool` value parameters
and locals, arithmetic/comparison, constructors and swizzles, initialized
locals, read-only uniforms, the structured control flow above and ordinary
scalar/vector numerical builtins.  Arrays, matrices, structs, `out`/`inout`
parameters, writable/ mutable globals, textures, `discard` and screen
derivatives are rejected with a positioned reason when reachable from a
lowered component; functions that are never called do not block a valid
material.

Verification (no GPU or external SDK needed):

```bash
bash task_support/run.sh target
```

This builds the library, the fixed API probe (`task_support/probe.cpp`),
`tests/bounded_recursion.cpp` registered through `task_support/driver.c` (groups
`lowering`, `continuations`, `limits`, `compat`; the tests compile and run the
actual production-generated GLSL with a small C++ execution adapter and compare
against independent CPU references, check the call graph is acyclic, verify
depth 8 vs 32 changes storage but not the dispatch program, the exact depth
boundary and the magenta overflow color, and byte-for-byte ordinary GLSL
compatibility), builds and runs `examples/bounded_material.cpp`, and finally
re-runs the existing numeric translation baseline.

The example material (a recursive vector branch with a loop and a read-only
`uScale` uniform) can be generated directly with:

```bash
c++ -std=c++11 -Iinclude examples/bounded_material.cpp \
    .task-build/libhlsl2glsl.a -pthread -o .task-build/example
.task-build/example .task-build/bounded-material.glsl
```

