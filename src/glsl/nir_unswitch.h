// Optional uniform-invariant loop unswitching on real NIR.
//
// This is the single production implementation of the
// kGlslOptionUnswitchUniformLoops feature: the public compile path in
// glsl_optimizer.cpp calls glslopt_unswitch_uniform_loops() exactly like the
// direct NIR tests do. It is not a test-only entry point and it does not
// perform source-level rewriting or rely on full loop unrolling.
//
// The pass runs after function inlining, continue-construct lowering and
// local-variable SSA construction, while structured loops/ifs are still
// present and the shader is still in SSA (before nir_convert_from_ssa).
#pragma once

#include "glsl_optimizer.h"
#include "compiler/nir/nir.h"

#ifdef __cplusplus
extern "C" {
#endif

// Version one candidate if per qualifying original loop: hoist the safe
// uniform-invariant condition slice to the loop preheader, wrap the loop in
// an if on that condition and keep two specialized loop clones (the
// impossible candidate branch is removed from each clone).
//
// budget is the cumulative conservative NIR-instruction charge cap; 0 means
// no versioning is performed and the stats are zeroed. stats is always reset
// to zero on entry (when non-NULL) and receives the real decisions.
// Returns true if the IR was changed by at least one versioning.
bool glslopt_unswitch_uniform_loops(nir_shader* nir, unsigned budget,
                                    glslopt_loop_unswitch_stats* stats);

#ifdef __cplusplus
}
#endif
