# Rational patches with cubic trim loops

Create src/Render/Software/TrimmedPatchSoft.h/.cpp, in namespace SoftGL:

```cpp
struct PatchControlSoft { glm::dvec3 position; double weight; };
struct TrimCurveSoft { std::array<glm::dvec2,4> control; };
struct TrimLoopSoft { std::vector<TrimCurveSoft> curves; };
struct TrimmedPatchSoft {
    std::array<PatchControlSoft,16> control; // [4*j+i], U fastest
    std::vector<TrimLoopSoft> trims;
    uint64_t id;
};
struct PatchOptionsSoft {
    double uvTolerance = 1e-7;
    double residualTolerance = 1e-8;
    uint64_t maxBoxes = 200000;
};
struct PatchDrawStatsSoft {
    uint64_t boxes, roots, trimTests, shadedRoots;
};
```

RendererSoft adds:

```cpp
PatchDrawStatsSoft drawTrimmedPatches(
    const std::vector<TrimmedPatchSoft>& patches,
    const glm::dmat4& worldToClip, const PatchOptionsSoft& options = {});
```

ShaderBuiltin adds `glm::vec2 PatchCoord; glm::vec3 PatchNormal; uint64_t PatchId;`. Existing shaders remain source compatible. This entry uses the currently bound software fragment shader and pipeline; it does not execute the vertex shader. The explicit patch controls are world-space geometry. A patch fragment shader reads these new builtins and the ordinary FragCoord/FrontFacing, writes FragColor/discard. It must not read user varyings or implicit derivative-based samplers in this mode; explicit textureLod is permitted. No implicit derivative support is requested for patches.

S(u,v)=sum B_i^3(u) B_j^3(v) weight_ij P_ij / sum B_i^3(u) B_j^3(v) weight_ij on [0,1]^2. clip(u,v)=worldToClip*(S,1). At each ordinary pixel center, solve clip.x/clip.w = screenNdcX and clip.y/clip.w = screenNdcY for all isolated regular parameter roots. Use the active viewport mapping (no vertical reversal) and keep roots with clip.z/clip.w in [0,1]. FragCoord.z is that depth, FragCoord.w=1/clip.w. Input controls are finite, each position component in [-8,8], weights in [0.1,10], and every transformed weighted homogeneous control has w>=0.05. worldToClip is finite/invertible with infinity-norm condition number <=1e6. These conditions allow a positive rational convex-hull bound; z near/far clipping still occurs per actual root. Empty patch arrays are valid no-ops once target, program, pipeline and options are valid.

A trim curve is an exact cubic Bezier in UV. Loop segments join with endpoint error <=1e-10 and the last closes onto the first. All UV controls are within [0,1]^2. Caller supplies simple loops with disjoint boundaries: outer loops and holes have opposite orientation, up to reversing all loops. Multiple islands/holes are allowed. No loops means the whole square. Keep a root when the sum of oriented loop winding numbers is nonzero. A point within uvTolerance of the exact curve boundary is included. Horizontal-ray winding must count crossing roots with half-open endpoint ownership and not count a tangent twice. Do not flatten curves into fixed or adaptive polylines for this classification. Empty loops, broken joins, nonfinite/out-of-range controls and zero-length curves are invalid; geometric self-intersection detection of caller-invalid loops is not required. At most 32 curves per loop and 16 loops per patch are supported; other valid arrays have no artificial small limits.

Retain all distinct parameter roots before applying trim and fragment results. A rejected nearest root must not suppress later roots. Sort remaining roots for each pixel by increasing depth; ties use patch input order then (u,v). Deduplicate the same parameter root found by multiple subdivision boxes, not different parameters projecting to the same pixel. PatchCoord is (u,v). PatchNormal is normalized Su cross Sv in world space, without flipping for backfaces. FrontFacing is determined by the sign of the projected screen Jacobian (positive means front); apply existing face-cull state accordingly. Exact singular roots/zero Jacobians may raise unresolved; ordinary regular near-flat surfaces must render. Reset discard=false before each FS call. If depth fails, do not execute FS; if discard is true, do not write color/depth and try the next root. The first nondiscard root passing depth terminates this pixel's patch list, with the existing color clamp/blend/byte conversion and depth-mask semantics. Existing opaque triangle depth participates normally. Blend is allowed but only this first accepted patch root is submitted, not every back sheet. With depth test disabled the same increasing-depth policy applies; rejected discard roots still reveal later roots.

Only a valid single-sample color+depth FrameBuffer, bound program, pipeline and viewport wholly within that target are supported. Reject other configurations with std::invalid_argument before writes. Entire-call validation and all root/trim decisions complete before any shader invocation or attachment write. If a conservative region cannot be excluded or resolved within maxBoxes, throw std::runtime_error before writes; this includes unresolved potentially nearer branches. Ordinary FS exceptions retain the old renderer's behavior; transactionality does not cover arbitrary user callbacks. Invalid patch/options input also leaves attachments unchanged. `boxes` counts actual parameter boxes visited, including trim root work if used; Each isolated root has a distinct terminal parameter region/certificate and consumes at least one box unit, even when a closed-form subsolver is used. `roots` counts distinct geometric roots before trim; `trimTests` counts root-in-trim classification calls; `shadedRoots` counts actual FS calls. Counters describe real operations, not estimates.

Root isolation can use conservative Bernstein subdivision plus interval/verified local refinement or equivalent. A single Newton seed, fixed UV/time samples or fixed tessellation is insufficient. Supported regular fixtures have roots separated by >=1e-4 in UV and nonsingular projected Jacobian singular values >=1e-3 in NDC units; valid nonboundary trim roots are at least 1e-5 away from the exact trim. At uvTolerance=1e-7,residualTolerance=1e-8,maxBoxes=200000, render ordinary planar, positive rational, separable three-root folded fixtures at up to 16x16 without unresolved. Root UV error <=2e-6, NDC position/depth residual <=2e-6, unit normal error <=2e-5. Test finite values before comparing. Exact tangent curves in the winding ray are supported; exact tangency of camera ray with the surface may explicitly report unresolved. Boundary and duplicate-box handling must be deterministic.

Tests register roots, trim_visibility, pipeline, failure via task_support/check.h. Use actual RendererSoft, actual fragment callbacks, texture readback and depth readback; a standalone solver-only test is insufficient. Construct a separable folded S(u,v) with three known ordinary roots; cubic circular/oval trim loops are convenient for excluding its front UV branch, then let the shader discard the second. Compare the final surviving third root's UV, world normal, depth and byte color. Include negative winding orientation, a thin curved hole, tangent winding cases, two patches at different depths, a foreground ordinary triangle, no-op, repeated calls, invalid arrays/options/target and tiny budget with exact old attachment preservation. No production implementation is supplied in this seed.
