# Distance-driven animation workspace

Production animation core is copied from GameAnimationProgramming, Chapter12/Sample03/Code. See LICENSE. No GL, cgltf, texture loader, network or binary assets are used.

Requires a C++17 compiler and bash. Run `bash task_support/run.sh baseline` to sample the generated turning/pause clip, test the end versus loop boundary, a zero-origin FastClip, ordinary CrossFadeController, and actual Pose palette times Skeleton inverse-bind.

`checks/fixture.h` builds three joints and a root position path with keys at 2,3,4,5 seconds: (10,0,3), (11,.2,3), (11,0,3), (11,0,5). The XZ path length is 3, with a stationary interval. A second input scales its root XZ coordinates by two. These are authored fixtures, not a distance-mode implementation.

`bash task_support/run.sh target` requires the new `tests/distance_motion.cpp`. It compiles all animation .cpp files and checks four nonempty assertion groups. Missing, empty, skipped or early-exit tests must fail. Add the requested example to this command when implementing the feature.

Portability changes only: explicit template class instantiations in Track.cpp, TransformTrack.cpp and Clip.cpp moved after definitions and written with the class keyword. The runner preincludes vec3.h, quat.h and cstring, which the original MSVC build obtained indirectly. No animation algorithm is changed. New distance mode is not supplied. FastClip with nonzero start has an existing lookup limitation; distance mode targets Clip only.
