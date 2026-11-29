# Shared-pivot selection rotation

Add the following public declarations to `tiny-gizmo.hpp`, in namespace `tinygizmo`:

```cpp
struct affine_node { uint32_t id, parent; minalg::float4x4 local; };
enum class selection_event { idle, preview, committed, cancelled, invalid };
struct selection_feedback { selection_event event; double rotation_radians; };
selection_feedback rotate_selection_gizmo(
    const std::string& name, gizmo_context& context,
    std::vector<affine_node>& nodes, const std::vector<uint32_t>& selected,
    const minalg::float3& world_pivot, const minalg::float4& frame_orientation,
    bool cancel = false);
```

Matrices are column-major and multiply column vectors. Parent 0 denotes the world. IDs are nonzero and unique. Input order is arbitrary. World matrices are the product of current local matrices along the parent chain. `frame_orientation` is a unit quaternion mapping the three ring axes to world space; it is explicit and ignores `hotkey_local`. This entry always displays rotation rings, independent of the old mode hotkeys. It uses `update`, `draw`, `screenspace_scale`, camera, ray, and `snap_rotation` from the existing application state. Per context, call one selection entry once per update/draw frame; do not mix the old single-object entry in that frame.

Idle with a nonempty selection displays one set of the existing three rotation rings at `world_pivot` in `frame_orientation`. A press captures the nearest ring actually intersected by the ray (X, Y, Z order resolves equal distances). A miss is idle. A captured press returns preview with angle zero. During capture the same axis remains active even when hovering another ring. The ring frame, draw scale, pivot, snap step, original node locals/worlds, and selection set freeze at press. Draw and hit geometry must agree at nonzero pivots and with screenspace scaling; selection geometry must not inherit mesh shear.

Unwrap signed incremental angle around the frozen axis from successive valid ray-plane intersections. Positive follows the right hand rule. The unsnapped sum, including whole turns, is returned as double `rotation_radians`. Matrix rotation uses this sum, or its nearest snap multiple when snap_rotation>0; ties round away from zero. It is derived afresh from the original snapshot about the frozen pivot. Successive valid angle changes are strictly below pi. Invalid intersections do not alter the previous valid arm, angle or preview: invalid means normalized ray/axis plane denominator magnitude <=1e-6, intersection t<0, arm length <=1e-6, or any nonfinite ray value. Ray directions need not be unit length but must be nonzero to be valid. Noncaptured invalid rays simply miss.

Every selected node has target world `D * originalWorld`, where `D` is the snapped rotation about the shared world pivot. Unselected descendants follow through their local matrices. A selected node with a selected ancestor also receives D exactly once, including when unselected intermediate nodes connect them. Change only selected nodes without a selected ancestor; all other locals stay bit-for-bit unchanged. For those roots, convert target world through the original actual parent world inverse. Preserve full affine shear/reflection. No decomposing these matrices into TRS. Node/selection input permutations cannot change the result.

On release, keep the last valid preview, emit committed once, and clear capture; a subsequent idle frame emits idle with angle zero. While active `cancel=true` restores original locals for edited roots, emits cancelled once with the last accumulated angle, and blocks recapture until a release frame; subsequent held frames are idle and unchanged. Cancel while idle is idle. An empty selection is idle and emits no rings. No external topology, selection membership, locals, pivot, frame or snap edits occur during a gesture; list permutations alone are permitted. Calls use independent data, never keep pointers into caller vectors between frames.

At idle, validate before drawing or mutation: duplicate/zero IDs, missing parents, cycles, duplicate or unknown selection IDs, nonfinite/nonaffine/singular local matrices, invalid frame quaternion, pivot or snap step return invalid with angle zero. All nodes supplied form the scene scope. Use affine last-row tolerance 1e-6, quaternion length tolerance 1e-5; require finite inverse with an infinity-norm condition number <=1e8 for local and parent world matrices. Invalid requests leave nodes unchanged and draw no rings. This is numerical rejection of unstable transforms, not a requirement to repair them. Validate negative/NaN snap steps as invalid; zero disables snapping. Tests use ordinary well-conditioned scales or clearly singular cases. No concurrent calls on one context are required.

New tests register task_cases/task_case_count through task_support/check.h. Groups: affine, winding, snapping, capture. A generic passing arithmetic test cannot substitute for production use: `api_consumer.cpp` is a required, linked API caller executed before the registered groups. `baseline.cpp` verifies the old single-object path and must stay runnable.

For ordinary-scale data, matrix and accumulated-angle comparisons use absolute tolerance 1e-5. Check finiteness before numeric comparisons.
