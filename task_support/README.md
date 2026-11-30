The fixed API consumer is validation scaffolding, not an implementation. It calls the required new class on a real tetra Mesh, checks actual initial/advanced cap area, retained output Mesh identity and event-free update counters. KineticCap must compile to its own class and load through this consumer. No production files or test/example answers are supplied.
JDK 17+ and POSIX shell are sufficient. Each invocation compiles the three complete upstream core source roots in a fresh directory, without Gradle or dependency caches. The baseline uses original Camera clipping, scene ray collision and DefaultTechniqueDefLogic submission; its projection-only observation does not require the new feature to remain absent and can be rerun normally after implementation.
The required example receives a new output path via argv[0] and TASK_DEMO_OUTPUT. Its JSON has a frames array with three records, each with offset and the requested mesh/collision/stats content. The framing checker only confirms a fresh nonempty artifact; the requested tests must validate real semantic content.
TaskChecks is reused unchanged assertion accounting from the prior task support. It supplies no geometric algorithm. No serialization or raw instance attribute extension from the retired draft is required.

## SweptSectionNode usage notes

Sweep direction: the constructor normal need not be unit length. The node
normalizes `(normal, offset)` together, so every offset passed later is still
expressed in the constructor normal's units (it is divided by the original
normal length internally). The retained half is always
`normal · worldPosition <= offset`; `advanceTo` only moves toward increasing
offset and refuses to go backwards, while `reset(offset)` may establish a new
starting plane in either direction and is the only operation besides
construction allowed to rebuild the whole cap. Mount the node under a parent
whose world transform is the identity.

Input limits: the source must be a welded, outward-oriented,
non-self-intersecting closed triangle 2-manifold with pairwise distinct
heights on the section normal; handles, holes, interior cavities and
disjoint shells are accepted, overlapping solids are not. Skeletal, morph,
LOD and extra vertex attribute meshes are rejected, as are non-finite or
non-invertible world transforms with non-positive determinant. Requested
end offsets never pass through a source vertex; the sweep itself handles
every vertex crossing in between.

Between source vertex events the cap only consumes kinetic empty-circle
certificates and flips the interior edges whose moving points invalidate
them; a vertex event touches just that vertex's triangle star. Counts in
`getLastUpdateStats()` reflect the real work: `fullBuilds` is zero for every
`advanceTo`, `sourceTriangleTests` is zero when no vertex is crossed.

