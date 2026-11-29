Run the fixed CPU baseline with bash task_support/run.sh baseline.
Run the future regression suite with bash task_support/run.sh target.

C++17, NO_OMP, and the standard library are sufficient; no package manager, GPU, assets or downloads are needed. Every build compiles the current source directly. No CMake/Make incremental objects are reused. In target mode, both the suite and the baseline link the new photon_budget object, so a real VertexCM call into it is supported.

Add src/photon_budget.hxx/.cxx and tests/photon_budget.cpp. The header must be self-contained and declare PhotonBudgetStats and PhotonInclusionScale exactly as described in the request; VertexCM must expose SetPhotonBudget and GetPhotonBudgetStats. The fixed consumer runs the real VertexCM and checks a small normal result. reservoir/replay/render cases register via task_cases/task_case_count and TASK_CHECK. A case must execute an assertion and reach its normal return. No implementation of the requested feature is included here.

Document the production path observer, RNG cursors and all stats units here when implementing. SOURCE_MANIFEST.json lists the original MIT source, modes, blob IDs, SHA256 and excluded unused project/build frontend files. src, LICENSE and README are preserved from the pinned commit without production changes.
