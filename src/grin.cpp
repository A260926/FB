// Production translation unit for the gradient-index extension.
//
// The GRIN trajectory, intersection and transport routines are header-only
// (see minpt_grin.h) so that the CLI, tests and example share one definition.
// This unit forces compilation of both new headers together with the shared
// scene definitions and is the object file linked into every GRIN binary.
#include "minpt_scene.h"
#include "minpt_grin.h"

namespace grin_detail {

// Compile-time anchor: keeps the translation unit non-empty and lets the
// compiler instantiate the core analytic helpers once here.
[[maybe_unused]] inline F grin_profile_anchor(const GrinConfig& c, F y) {
    return indexAt(c, y);
}

}  // namespace grin_detail
