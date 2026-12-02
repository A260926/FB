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


Optional ES 100 precision planning
--------

HLSL2GLSLFork can emit GLSL ES 100 `mediump`/`highp` declarations that follow the
`half`/`float` source types. A normal translation always emits those qualifiers
from the source types. An optional precision-planning path additionally decides,
from caller-supplied ranges and output budgets, which `half` declarations should
be promoted to `highp`; the decision is applied to the typed AST before the
ordinary code generator runs, so the emitted shader and the audit report agree
without string rewriting.

The audit model is documented in `task_support/precision_contract.md`. In short:

* `highp` is treated as ideal exact storage. Arithmetic between writes is exact.
* Every write to an unpromoted `half` (initialization, reassignment, helper
  parameter copy-in, return copy-out) adds the finite quantization error
  `Q = 2^-10 * (M(I) + E) + 2^-24`; the ideal interval is unchanged.
* Multiplication errors include the cross terms `M(Ia)*Eb + M(Ib)*Ea + Ea*Eb`.
* `dot` is the product/sum chain; constructors and swizzles pass components
  through. Division is supported only by a non-zero literal constant.
* A branch is stable only if the ideal interval clears the threshold by more
  than the accumulated error; otherwise the plan is rejected with its line.

### Configuration

Supply `Hlsl2Glsl_SetPrecisionConfig` before `Hlsl2Glsl_Parse`:

```c
Hlsl2Glsl_PrecisionRange inputs[1];
inputs[0].name = "uv";
inputs[0].components = 2;
inputs[0].low[0] = 0.1;  inputs[0].high[0] = 0.2;
inputs[0].low[1] = 0.3;  inputs[0].high[1] = 0.4;

Hlsl2Glsl_PrecisionRange uniforms[1];
uniforms[0].name = "gain";
uniforms[0].components = 1;
uniforms[0].low[0] = 0.5; uniforms[0].high[0] = 0.75;

Hlsl2Glsl_PrecisionConfig config;
memset(&config, 0, sizeof(config));
config.entryName = "main";
config.entryInputs = inputs;  config.entryInputCount = 1;
config.uniforms = uniforms;   config.uniformCount = 1;
config.outputBudget[0] = config.outputBudget[1] = 1e-4;
config.outputBudget[2] = config.outputBudget[3] = 1e-4;
Hlsl2Glsl_SetPrecisionConfig(handle, &config);
```

The handle keeps a deep copy of the arrays; the caller may free them after the
call. Invalid input (missing name, reversed range, non-finite value, wrong
component count, negative budget) returns 0 and leaves the previous
configuration intact. A range that is absent for a reachable entry input or
uniform, or that does not match a declaration, fails the following `Parse`.

### Candidate IDs and the plan

Candidates are the reachable `half` local declarations, `half` helper
parameters, and `half` helper return slots. A whole vector is promoted together
and costs its component count. At most 12 candidates are allowed. Each candidate
has a stable ID made from the function signature plus `paramN`/`localN`/`ret`,
for example `h(float1,float1)|param0` or `xlat_main(float2)|local1`. A helper
declaration pays its promotion cost once regardless of how many call sites or
loop iterations write it, but its error is evaluated per real call range and per
write.

The planner enumerates every promotion subset and picks the feasible one with
the smallest total cost. Equal-cost plans are broken by the 0/1 promotion vector
in stable-ID order (lexicographically smallest). "Promote everything" is never
assumed to be optimal.

### The report

`Hlsl2Glsl_GetPrecisionReport` returns a handle-owned report from the most recent
`Parse`. It lists every candidate's ID, source line, component count and whether
it was promoted, and the final ideal interval and absolute error bound of each of
the four entry return components. Use `Hlsl2Glsl_ClonePrecisionReport` to keep a
readable copy after another translation or another handle is used;
`Hlsl2Glsl_DestroyPrecisionReport` releases a clone.

Status values: `Ok`; `InvalidConfig`, `MissingRange`, `Unsupported` for setup or
reachable-code rejection; `UnstableBranch`, `HalfRangeOverflow`,
`OutputOverBudget` as concrete reasons; `NoFeasiblePlan` when auto-planning finds
no feasible subset (`PrecisionReportReason` then names the concrete first
failure); and `AuditRejected` for a caller-specified set.

`Hlsl2Glsl_AuditPrecisionPromotions` audits an explicit set of promotion IDs
against the model retained from the last `Parse` and returns a caller-owned
report. On rejection it reports the first unstable branch, half range overflow
or output-over-budget location and source line. Unknown or duplicate IDs are
rejected as an invalid configuration.

### Failure diagnostics

`Hlsl2Glsl_PrecisionReportReason` narrows the status to the concrete model
violation and `Hlsl2Glsl_PrecisionReportFailureLine` gives the HLSL source line
(0 when the failure is not tied to a source location). `PrecisionReportMessage`
carries a human-readable description. Reachable operations outside the modelled
subset (matrices, textures, `out`/`inout` parameters, recursion, non-constant or
out-of-range loops, unsupported operators) are rejected with their line rather
than silently approximated.

If no precision configuration is installed (or it is cleared with
`Hlsl2Glsl_ClearPrecisionConfig`), the ordinary translation output is emitted
byte-for-byte as before.

