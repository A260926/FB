# tinygizmo

<p align="center">
  <img src="https://raw.githubusercontent.com/ddiakopoulos/tinygizmo/master/preview.png"/>
</p>

This project is a lightweight, self-contained library for gizmo editing commonly found in many game engines. It includes mechanisms for manipulating 3d position, rotation, and scale. Implemented in C++11, the library does not perform rendering directly and instead provides a per-frame buffer of world-space triangles. 

An included example is built on top of GLFW (with an OpenGL 3.3 context). Known limitations include hardcoded assumptions about a right-handed, Y-up coordinate system. While the gizmos are provided with vertex normals, the example does not perform any fancy shading. Furthermore, mouse-drag input with certain gizmos at extreme interaction grazing angles is known to produce anomalous output. 

# Motivation

This project was born out of mild frustration with other immediate-mode gizmo libraries. Instead of 4x4 matrices and euler angles, the library exposes a `rigid_transform` consisting of a 3d position, rotation quaternion, and scale. The library is implemented in around 1200 lines of code, which also includes a complete 3d math library in ~400 LoC - [linalg.h](https://github.com/sgorsten/linalg). Alternatives include [ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo) and [Im3D](https://github.com/john-chapman/im3d). Tinygizmo fits in-between these projects by being fully self-contained (no dependency on Dear ImGui), and by being provided in the public domain. 

# Features
* Both axis-aligned global and object-local transform modes for translational and rotational gizmos
* Optional ability draw the gizmos with a constant screen-space scale
* Snap-to-unit (both linear and angular)
  * Set any of the `snap_` values in the `gizmo_application_state` struct. 
* VR ready (the user must call `update(...)` and `draw()` for each eye)
* Hotkeys for transitioning between translation, rotation, and scaling:
  * `ctrl-t` to activate the translation gizmo
  * `ctrl-r` to activate the rotation gizmo
  * `ctrl-s` to activate the scale gizmo
  * `ctrl-l` to toggle between global and local transform modes

# Shared-pivot selection rotation

`rotate_selection_gizmo(...)` rotates an arbitrary selection of scene-graph nodes around one shared world-space pivot, using the same ring geometry, screenspace scaling, and ray/snap state as the single-object gizmo. Every node carries a stable id, its parent id (`0` = world), and its **full local affine matrix**. Matrices are never decomposed into TRS, so shear, non-uniform scale, and negative scale (reflection) survive the edit untouched. Every selected node receives the world rotation exactly once — selected ancestors carry their selected descendants along, and unselected descendants follow through their unchanged locals.

```cpp
tinygizmo::gizmo_context context;
std::vector<tinygizmo::affine_node> nodes = scene.nodes(); // {id, parent, local}
const std::vector<uint32_t> selection = { 3, 8, 11 };

// Once per frame, between update() and draw(). Do not mix with transform_gizmo() in the same frame.
context.update(state);
tinygizmo::selection_feedback fb = tinygizmo::rotate_selection_gizmo(
    "scene-rotate", context, nodes, selection,
    pivot,             // shared world-space pivot
    frame_orientation, // unit quaternion mapping the ring axes into world space
    cancel_requested);
context.draw();

switch (fb.event)
{
case tinygizmo::selection_event::preview:    // nodes hold the live preview
case tinygizmo::selection_event::committed:  // drag finished; keep the edited locals
    use_angle(fb.rotation_radians);          // unsnapped signed total since the press, whole turns included
    break;
case tinygizmo::selection_event::cancelled:  // pressed-time locals were restored
    break;
case tinygizmo::selection_event::invalid:    // rejected graph/matrix/frame/snap input; nodes untouched
case tinygizmo::selection_event::idle:
    break;
}
```

The rings can be dragged through multiple turns without the angle wrapping at ±π; `snap_rotation` snaps the accumulated angle (half steps round away from zero). Releasing commits the last valid preview, while passing `cancel = true` during a drag restores the pressed-time matrices and blocks recapture until the mouse is released. Malformed scenes (duplicate/zero ids, missing parents, cycles, unknown or duplicate selection ids, non-finite/non-affine/singular matrices, bad frame quaternions, invalid pivots or snap steps) are reported as `invalid` and leave the input untouched.

# Attribution

This project would not have been possible without reference implementations in the public-domain [workbench](https://github.com/sgorsten/workbench) project. 

# License 

This is free and unencumbered software released into the public domain. For more information, please refer to <http://unlicense.org>