// Shared-pivot selection rotation checks. Registers the affine, winding, snapping and capture
// groups through task_support/check.h; task_support/driver.c provides main().

#include "tiny-gizmo.hpp"
#include "task_support/check.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

using namespace tinygizmo;
using namespace minalg;

namespace
{
    const double PI = 3.14159265358979323846;
    const float4x4 IDENTITY = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
    const float4 NO_ROTATION = { 0, 0, 0, 1 };
    const int RING_VERTICES = 264; // one lathed ring: (32 slices + 1) * 8 profile points
    const int RING_TRIANGLES = 448; // 32 slices * 7 quads * 2 triangles

    // Press angle for capture. The perpendicular ring tubes interlink near the axis-aligned
    // angles (0/90/180/270 degrees), so a press ray aimed there can catch a neighboring ring
    // first; 45 degrees is maximally clear of those overlap zones.
    const double PRESS = PI / 4;

    // Minimal immediate-mode harness: one gizmo context plus the last rendered mesh
    struct rig
    {
        gizmo_context context;
        gizmo_application_state state { };
        geometry_mesh drawn;

        rig()
        {
            state.viewport_size = { 640, 480 };
            state.cam.position = { 0, 0, 5 };
            state.cam.orientation = { 0, 0, 0, 1 };
            state.cam.yfov = 1.f;
            state.cam.near_clip = 0.1f;
            state.cam.far_clip = 100.f;
            state.ray_origin = { 8, 8, 5 };
            state.ray_direction = { 0, 0, -1 };
            context.render = [this](const geometry_mesh & mesh) { drawn = mesh; };
        }

        selection_feedback frame(const std::string & name, std::vector<affine_node> & nodes, const std::vector<uint32_t> & selected, const float3 & pivot, const float4 & orientation, bool cancel = false)
        {
            context.update(state);
            const selection_feedback feedback = rotate_selection_gizmo(name, context, nodes, selected, pivot, orientation, cancel);
            context.draw();
            return feedback;
        }
    };

    void ring_axes(int axis, float3 & normal, float3 & arm1, float3 & arm2)
    {
        switch (axis)
        {
        case 0: normal = { 1, 0, 0 }; arm1 = { 0, 1, 0 }; arm2 = { 0, 0, 1 }; break;
        case 1: normal = { 0, 1, 0 }; arm1 = { 0, 0, 1 }; arm2 = { 1, 0, 0 }; break;
        default: normal = { 0, 0, 1 }; arm1 = { 1, 0, 0 }; arm2 = { 0, 1, 0 }; break;
        }
    }

    // Deterministic ray whose rotation-plane intersection sits at ring-local angle theta; at radius
    // 1.05 (scaled) the ray passes through the actual ring tube, so it works for the capture press too
    void aim(rig & g, int axis, double theta, const float3 & pivot, const float4 & orientation, float draw_scale, double radius = 1.05)
    {
        float3 normal, arm1, arm2;
        ring_axes(axis, normal, arm1, arm2);
        const float3 local = (arm1 * (float)std::cos(theta) + arm2 * (float)std::sin(theta)) * (float)(radius * draw_scale);
        const float3 hit = pivot + qrot(orientation, local);
        const float3 direction = qrot(orientation, normal);
        g.state.ray_origin = hit + direction * 5.f;
        g.state.ray_direction = direction * -1.f;
    }

    selection_feedback held(rig & g, const std::string & name, std::vector<affine_node> & nodes, const std::vector<uint32_t> & selected, const float3 & pivot, const float4 & orientation, bool cancel = false)
    {
        g.state.mouse_left = true;
        return g.frame(name, nodes, selected, pivot, orientation, cancel);
    }

    selection_feedback held_at(rig & g, const std::string & name, std::vector<affine_node> & nodes, const std::vector<uint32_t> & selected, const float3 & pivot, const float4 & orientation, int axis, double theta, float draw_scale = 1.f)
    {
        aim(g, axis, theta, pivot, orientation, draw_scale);
        return held(g, name, nodes, selected, pivot, orientation);
    }

    // Press on a ring at the fixed safe angle; the accumulated angle reads zero here
    selection_feedback press_on(rig & g, const std::string & name, std::vector<affine_node> & nodes, const std::vector<uint32_t> & selected, const float3 & pivot, const float4 & orientation, int axis, float draw_scale = 1.f)
    {
        return held_at(g, name, nodes, selected, pivot, orientation, axis, PRESS, draw_scale);
    }

    // Drag to an accumulated angle relative to the press
    selection_feedback drag_to(rig & g, const std::string & name, std::vector<affine_node> & nodes, const std::vector<uint32_t> & selected, const float3 & pivot, const float4 & orientation, int axis, double theta, float draw_scale = 1.f)
    {
        return held_at(g, name, nodes, selected, pivot, orientation, axis, PRESS + theta, draw_scale);
    }

    selection_feedback released(rig & g, const std::string & name, std::vector<affine_node> & nodes, const std::vector<uint32_t> & selected, const float3 & pivot, const float4 & orientation)
    {
        g.state.mouse_left = false;
        return g.frame(name, nodes, selected, pivot, orientation);
    }

    int find_node(const std::vector<affine_node> & nodes, uint32_t id)
    {
        for (size_t i = 0; i < nodes.size(); ++i) if (nodes[i].id == id) return (int)i;
        return -1;
    }

    // Independent world-matrix computation: product of the current locals along the parent chain
    double4x4 world_of(const std::vector<affine_node> & nodes, int index)
    {
        std::vector<double4x4> chain;
        for (int cursor = index; cursor >= 0;)
        {
            chain.push_back(double4x4(nodes[cursor].local));
            const uint32_t parent = nodes[cursor].parent;
            cursor = parent == 0 ? -1 : find_node(nodes, parent);
        }
        double4x4 world(IDENTITY);
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) world = mul(world, *it);
        return world;
    }

    // Rodrigues' formula, built independently of the library's quaternion path
    double4x4 rodrigues(const double3 & axis, double angle)
    {
        const double c = std::cos(angle), s = std::sin(angle), C = 1.0 - c;
        const double x = axis.x, y = axis.y, z = axis.z;
        return double4x4 {
            { c + C * x * x, s * z + C * x * y, C * x * z - s * y, 0 },
            { C * x * y - s * z, c + C * y * y, s * x + C * y * z, 0 },
            { s * y + C * x * z, C * y * z - s * x, c + C * z * z, 0 },
            { 0, 0, 0, 1 } };
    }

    double4x4 rotation_about(const float3 & pivot, const float3 & unit_axis, double angle)
    {
        const double3 p(pivot);
        return mul(translation_matrix(p), mul(rodrigues(double3(unit_axis), angle), translation_matrix(-p)));
    }

    float3 ring_world_axis(const float4 & orientation, int axis)
    {
        float3 normal, arm1, arm2;
        ring_axes(axis, normal, arm1, arm2);
        return normalize(qrot(normalize(orientation), normal));
    }

    bool near_matrix(const float4x4 & actual, const double4x4 & expected, double tolerance)
    {
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r)
            if (!std::isfinite(actual[c][r]) || std::abs((double)actual[c][r] - expected[c][r]) > tolerance) return false;
        return true;
    }

    bool near_world(const double4x4 & actual, const double4x4 & expected, double tolerance)
    {
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r)
            if (!std::isfinite(actual[c][r]) || std::abs(actual[c][r] - expected[c][r]) > tolerance) return false;
        return true;
    }

    bool identical_matrix(const float4x4 & a, const float4x4 & b)
    {
        return std::memcmp(&a, &b, sizeof(float4x4)) == 0;
    }

    bool near_angle(double actual, double expected, double tolerance = 1e-5)
    {
        return std::isfinite(actual) && std::abs(actual - expected) <= tolerance;
    }

    //////////////////////////////////
    //   Group: affine              //
    //////////////////////////////////

    int affine_hierarchy_once()
    {
        rig g;
        const float4x4 local1 = mul(translation_matrix(float3 { 1, 2, 3 }), mul(rotation_matrix(rotation_quat(float3 { 0, 1, 0 }, 0.3f)), scaling_matrix(float3 { 2.f, 0.5f, -1.f })));
        const float4x4 local2 = { { 1, 0.4f, 0.1f, 0 }, { 0.3f, 1, 0, 0 }, { 0, 0.2f, 1, 0 }, { 0.5f, -1, 2, 1 } };
        const float4x4 local3 = mul(translation_matrix(float3 { -0.5f, 0.25f, 1 }), rotation_matrix(rotation_quat(normalize(float3 { 1, 1, 0 }), 0.8f)));
        const float4x4 local4 = translation_matrix(float3 { 5, 5, 5 });
        std::vector<affine_node> nodes = { { 1, 0, local1 }, { 2, 1, local2 }, { 3, 2, local3 }, { 4, 0, local4 } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1, 3 }; // ancestor and descendant, unselected node between them
        const float3 pivot = { 0.5f, -1, 2 };
        const float4 frame = rotation_quat(normalize(float3 { 1, 2, 3 }), 0.7f);
        const float3 axis = ring_world_axis(frame, 2);

        TASK_CHECK(released(g, "affine", nodes, selected, pivot, frame).event == selection_event::idle);
        TASK_CHECK(press_on(g, "affine", nodes, selected, pivot, frame, 2).event == selection_event::preview);
        selection_feedback feedback;
        for (int i = 1; i <= 11; ++i) feedback = drag_to(g, "affine", nodes, selected, pivot, frame, 2, 0.1 * i);
        TASK_CHECK(feedback.event == selection_event::preview);
        feedback = released(g, "affine", nodes, selected, pivot, frame);
        TASK_CHECK(feedback.event == selection_event::committed);
        TASK_CHECK(near_angle(feedback.rotation_radians, 1.1));

        const double4x4 D = rotation_about(pivot, axis, feedback.rotation_radians);
        const double4x4 world1 = world_of(original, 0), world2 = world_of(original, 1), world3 = world_of(original, 2);

        // The selected root is rotated about the shared pivot; every other local is bit-for-bit unchanged
        TASK_CHECK(near_matrix(nodes[0].local, mul(D, world1), 1e-5));
        TASK_CHECK(identical_matrix(nodes[1].local, local2));
        TASK_CHECK(identical_matrix(nodes[2].local, local3));
        TASK_CHECK(identical_matrix(nodes[3].local, local4));

        // The selected descendant receives D exactly once through the hierarchy, the unselected
        // intermediate follows, and the separate subtree is untouched
        TASK_CHECK(near_world(world_of(nodes, 1), mul(D, world2), 1e-5));
        TASK_CHECK(near_world(world_of(nodes, 2), mul(D, world3), 1e-5));
        TASK_CHECK(near_world(world_of(nodes, 3), world_of(original, 3), 0.0));
        return 0;
    }

    int affine_shear_reflection()
    {
        rig g;
        // The parent mixes rotation with non-uniform negative scale, so the child's world carries shear and reflection
        const float4x4 local1 = mul(translation_matrix(float3 { -2, 0, 1 }), mul(rotation_matrix(rotation_quat(float3 { 0, 0, 1 }, 0.5f)), scaling_matrix(float3 { -2.f, 3.f, 0.5f })));
        const float4x4 local2 = { { 1, 0.6f, 0, 0 }, { 0.2f, 1, 0.3f, 0 }, { 0, 0.1f, 1, 0 }, { 1, 0.5f, -0.5f, 1 } };
        std::vector<affine_node> nodes = { { 1, 0, local1 }, { 2, 1, local2 } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 2 };
        const float3 pivot = { 1, 1, 1 };

        TASK_CHECK(press_on(g, "shear", nodes, selected, pivot, NO_ROTATION, 1).event == selection_event::preview);
        selection_feedback feedback;
        for (int i = 1; i <= 7; ++i) feedback = drag_to(g, "shear", nodes, selected, pivot, NO_ROTATION, 1, -0.1 * i);
        feedback = released(g, "shear", nodes, selected, pivot, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed);
        TASK_CHECK(near_angle(feedback.rotation_radians, -0.7));

        const float3 axis = ring_world_axis(NO_ROTATION, 1);
        const double4x4 D = rotation_about(pivot, axis, feedback.rotation_radians);
        const double4x4 parent_world = world_of(original, 0);
        const double4x4 expected = mul(inverse(parent_world), mul(D, world_of(original, 1)));

        const int child = find_node(nodes, 2);
        TASK_CHECK(near_matrix(nodes[child].local, expected, 1e-5));
        TASK_CHECK(identical_matrix(nodes[find_node(nodes, 1)].local, local1));

        // The full affine result is kept: still affine, determinant preserved, shear not decomposed away
        const float4x4 & result = nodes[child].local;
        TASK_CHECK(std::abs(result[0][3]) <= 1e-6f && std::abs(result[1][3]) <= 1e-6f && std::abs(result[2][3]) <= 1e-6f && std::abs(result[3][3] - 1) <= 1e-5f);
        const double det_before = determinant(double4x4(local2)), det_after = determinant(double4x4(result));
        TASK_CHECK(std::isfinite(det_after) && std::abs(det_after / det_before - 1.0) < 1e-4);
        bool shear_present = false;
        for (int c = 0; c < 3 && !shear_present; ++c) for (int r = 0; r < 3 && !shear_present; ++r)
            if (r != c && std::abs(expected[c][r]) > 0.05) shear_present = true;
        TASK_CHECK(shear_present);
        return 0;
    }

    int affine_unselected_subtree()
    {
        rig g;
        const float4x4 local1 = mul(translation_matrix(float3 { 0, 1, 0 }), rotation_matrix(rotation_quat(float3 { 1, 0, 0 }, 0.2f)));
        const float4x4 local2 = scaling_matrix(float3 { 1.5f, 0.5f, 2.f });
        const float4x4 local3 = translation_matrix(float3 { 0.25f, -0.5f, 1 });
        const float4x4 local4 = rotation_matrix(rotation_quat(float3 { 0, 0, 1 }, 1.0f));
        std::vector<affine_node> nodes = { { 1, 0, local1 }, { 2, 1, local2 }, { 3, 2, local3 }, { 4, 0, local4 } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };
        const float3 pivot = { 0, 1, 0 };
        const float4 frame = rotation_quat(normalize(float3 { 0, 3, 1 }), -0.4f);

        TASK_CHECK(press_on(g, "subtree", nodes, selected, pivot, frame, 0).event == selection_event::preview);
        selection_feedback feedback;
        for (int i = 1; i <= 9; ++i) feedback = drag_to(g, "subtree", nodes, selected, pivot, frame, 0, 0.1 * i);
        feedback = released(g, "subtree", nodes, selected, pivot, frame);
        TASK_CHECK(feedback.event == selection_event::committed);
        TASK_CHECK(near_angle(feedback.rotation_radians, 0.9));

        const double4x4 D = rotation_about(pivot, ring_world_axis(frame, 0), feedback.rotation_radians);
        // Unselected descendants keep their locals bit-for-bit but follow through the edited root
        TASK_CHECK(identical_matrix(nodes[1].local, local2));
        TASK_CHECK(identical_matrix(nodes[2].local, local3));
        TASK_CHECK(identical_matrix(nodes[3].local, local4));
        TASK_CHECK(near_world(world_of(nodes, 1), mul(D, world_of(original, 1)), 1e-5));
        TASK_CHECK(near_world(world_of(nodes, 2), mul(D, world_of(original, 2)), 1e-5));
        TASK_CHECK(near_world(world_of(nodes, 3), world_of(original, 3), 0.0));
        return 0;
    }

    int affine_order_independence()
    {
        const float4x4 local1 = mul(translation_matrix(float3 { 1, 2, 3 }), scaling_matrix(float3 { 2.f, 1.f, 0.5f }));
        const float4x4 local2 = { { 1, 0.3f, 0, 0 }, { 0, 1, 0.2f, 0 }, { 0.1f, 0, 1, 0 }, { 0, 1, 0, 1 } };
        const float4x4 local3 = rotation_matrix(rotation_quat(normalize(float3 { 1, 0, 1 }), 0.6f));
        const float4x4 local4 = translation_matrix(float3 { -3, 0, 2 });
        const float3 pivot = { 1, 0, -1 };
        const float4 frame = rotation_quat(normalize(float3 { 2, 1, 0 }), 0.5f);

        std::vector<affine_node> run[3];
        run[0] = { { 1, 0, local1 }, { 2, 1, local2 }, { 3, 2, local3 }, { 4, 0, local4 } };
        run[1] = { { 4, 0, local4 }, { 3, 2, local3 }, { 2, 1, local2 }, { 1, 0, local1 } };
        run[2] = { { 2, 1, local2 }, { 4, 0, local4 }, { 1, 0, local1 }, { 3, 2, local3 } };
        const std::vector<uint32_t> selections[3] = { { 1, 3 }, { 3, 1 }, { 3, 1 } };

        for (int k = 0; k < 3; ++k)
        {
            rig g;
            TASK_CHECK(press_on(g, "order", run[k], selections[k], pivot, frame, 1).event == selection_event::preview);
            for (int i = 1; i <= 6; ++i)
            {
                if (k == 2 && i == 3) std::reverse(run[k].begin(), run[k].end()); // list permutations are permitted mid-gesture
                TASK_CHECK(drag_to(g, "order", run[k], selections[k], pivot, frame, 1, 0.15 * i).event == selection_event::preview);
            }
            TASK_CHECK(released(g, "order", run[k], selections[k], pivot, frame).event == selection_event::committed);
        }
        for (uint32_t id = 1; id <= 4; ++id)
        {
            const float4x4 & a = run[0][find_node(run[0], id)].local;
            const float4x4 & b = run[1][find_node(run[1], id)].local;
            const float4x4 & c = run[2][find_node(run[2], id)].local;
            TASK_CHECK(identical_matrix(a, b) && identical_matrix(a, c));
        }
        return 0;
    }

    //////////////////////////////////
    //   Group: winding             //
    //////////////////////////////////

    int winding_positive_turns()
    {
        rig g;
        std::vector<affine_node> nodes = { { 1, 0, translation_matrix(float3 { 1, 0, 0 }) } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };
        const double total = 5.0 * PI; // two and a half turns
        const int steps = 16;

        TASK_CHECK(press_on(g, "wind", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2).event == selection_event::preview);
        selection_feedback feedback;
        for (int i = 1; i <= steps; ++i)
        {
            feedback = drag_to(g, "wind", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, total * i / steps);
            TASK_CHECK(feedback.event == selection_event::preview);
        }
        feedback = released(g, "wind", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed);
        TASK_CHECK(near_angle(feedback.rotation_radians, total)); // whole turns are kept, not wrapped
        const double4x4 expected = mul(rotation_about({ 0, 0, 0 }, { 0, 0, 1 }, feedback.rotation_radians), world_of(original, 0));
        TASK_CHECK(near_matrix(nodes[0].local, expected, 1e-5));
        TASK_CHECK(released(g, "wind", nodes, selected, { 0, 0, 0 }, NO_ROTATION).event == selection_event::idle);
        return 0;
    }

    int winding_negative_turns()
    {
        rig g;
        std::vector<affine_node> nodes = { { 1, 0, translation_matrix(float3 { 0, 1, 0 }) } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };
        const double total = -5.0 * PI; // two and a half turns backwards
        const int steps = 16;

        TASK_CHECK(press_on(g, "windneg", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 0).event == selection_event::preview);
        selection_feedback feedback;
        for (int i = 1; i <= steps; ++i) feedback = drag_to(g, "windneg", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 0, total * i / steps);
        feedback = released(g, "windneg", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed);
        TASK_CHECK(near_angle(feedback.rotation_radians, total));
        const double4x4 expected = mul(rotation_about({ 0, 0, 0 }, { 1, 0, 0 }, feedback.rotation_radians), world_of(original, 0));
        TASK_CHECK(near_matrix(nodes[0].local, expected, 1e-5));
        return 0;
    }

    int winding_cross_pi()
    {
        rig g;
        std::vector<affine_node> nodes = { { 1, 0, IDENTITY } };
        const std::vector<uint32_t> selected = { 1 };

        // Sweep through +pi without jumping back to -pi
        TASK_CHECK(press_on(g, "cross", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2).event == selection_event::preview);
        selection_feedback feedback;
        for (int i = 1; i <= 7; ++i) feedback = drag_to(g, "cross", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, 0.5 * i);
        TASK_CHECK(feedback.rotation_radians > PI);
        TASK_CHECK(near_angle(feedback.rotation_radians, 3.5));
        feedback = released(g, "cross", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed && near_angle(feedback.rotation_radians, 3.5));
        TASK_CHECK(near_matrix(nodes[0].local, rotation_about({ 0, 0, 0 }, { 0, 0, 1 }, feedback.rotation_radians), 1e-5));

        // And through -pi on a fresh gesture
        TASK_CHECK(press_on(g, "cross", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2).event == selection_event::preview);
        for (int i = 1; i <= 7; ++i) feedback = drag_to(g, "cross", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, -0.5 * i);
        TASK_CHECK(feedback.rotation_radians < -PI);
        feedback = released(g, "cross", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed && near_angle(feedback.rotation_radians, -3.5));
        return 0;
    }

    int winding_invalid_ray_resume()
    {
        rig g;
        std::vector<affine_node> nodes = { { 1, 0, translation_matrix(float3 { 0.5f, 0, 0 }) } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };
        const float3 pivot = { 0, 0, 0 };

        TASK_CHECK(press_on(g, "resume", nodes, selected, pivot, NO_ROTATION, 2).event == selection_event::preview);
        selection_feedback feedback = drag_to(g, "resume", nodes, selected, pivot, NO_ROTATION, 2, 0.5);
        feedback = drag_to(g, "resume", nodes, selected, pivot, NO_ROTATION, 2, 1.0);
        TASK_CHECK(feedback.event == selection_event::preview && near_angle(feedback.rotation_radians, 1.0));
        const double held_angle = feedback.rotation_radians;
        const std::vector<affine_node> preview = nodes;

        // Invalid rays keep the previous valid arm, angle and preview
        const float3 origins[5] = { { 0, 2, 5 }, { 0, 2, 5 }, { 0, 0, 5 }, { std::numeric_limits<float>::quiet_NaN(), 2, 5 }, { 0, 2, 5 } };
        const float3 directions[5] = { { 1, 0, 0 }, { 0, 0, 1 }, { 0, 0, -1 }, { 0, 0, -1 }, { 0, 0, 0 } };
        for (int i = 0; i < 5; ++i)
        {
            g.state.ray_origin = origins[i];
            g.state.ray_direction = directions[i];
            feedback = held(g, "resume", nodes, selected, pivot, NO_ROTATION);
            TASK_CHECK(feedback.event == selection_event::preview);
            TASK_CHECK(feedback.rotation_radians == held_angle);
            TASK_CHECK(identical_matrix(nodes[0].local, preview[0].local));
        }

        // The next valid input continues from the last valid arm
        feedback = drag_to(g, "resume", nodes, selected, pivot, NO_ROTATION, 2, 1.4);
        TASK_CHECK(feedback.event == selection_event::preview && near_angle(feedback.rotation_radians, 1.4));
        feedback = released(g, "resume", nodes, selected, pivot, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed && near_angle(feedback.rotation_radians, 1.4));
        const double4x4 expected = mul(rotation_about(pivot, { 0, 0, 1 }, feedback.rotation_radians), world_of(original, 0));
        TASK_CHECK(near_matrix(nodes[0].local, expected, 1e-5));
        return 0;
    }

    int winding_fresh_preview()
    {
        rig g;
        const float4x4 local = mul(translation_matrix(float3 { 1, 0, 0 }), rotation_matrix(rotation_quat(float3 { 0, 1, 0 }, 0.4f)));
        std::vector<affine_node> nodes = { { 1, 0, local } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };
        const float3 pivot = { 0.5f, 0, 0.5f };

        TASK_CHECK(press_on(g, "fresh", nodes, selected, pivot, NO_ROTATION, 1).event == selection_event::preview);
        selection_feedback feedback;
        for (int i = 1; i <= 50; ++i) feedback = drag_to(g, "fresh", nodes, selected, pivot, NO_ROTATION, 1, 0.1 * i);
        feedback = released(g, "fresh", nodes, selected, pivot, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed);
        TASK_CHECK(near_angle(feedback.rotation_radians, 5.0));
        // Re-derived from the pressed-time snapshot: 50 frames of drag leave no accumulated drift
        const double4x4 expected = mul(rotation_about(pivot, { 0, 1, 0 }, feedback.rotation_radians), world_of(original, 0));
        TASK_CHECK(near_matrix(nodes[0].local, expected, 1e-6));
        return 0;
    }

    //////////////////////////////////
    //   Group: snapping            //
    //////////////////////////////////

    int snapping_cumulative()
    {
        rig g;
        g.state.snap_rotation = (float)(PI / 4);
        const double snap = g.state.snap_rotation;
        std::vector<affine_node> nodes = { { 1, 0, translation_matrix(float3 { 1, 0, 0 }) } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };

        TASK_CHECK(press_on(g, "snap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2).event == selection_event::preview);
        const double angles[4] = { 0.6, 1.2, 1.9, 2.0 };
        selection_feedback feedback;
        float4x4 previous = nodes[0].local;
        for (int i = 0; i < 4; ++i)
        {
            feedback = drag_to(g, "snap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, angles[i]);
            TASK_CHECK(feedback.event == selection_event::preview);
            TASK_CHECK(near_angle(feedback.rotation_radians, angles[i])); // the reported angle stays unsnapped
            const double snapped = std::round(feedback.rotation_radians / snap) * snap;
            const double4x4 expected = mul(rotation_about({ 0, 0, 0 }, { 0, 0, 1 }, snapped), world_of(original, 0));
            TASK_CHECK(near_matrix(nodes[0].local, expected, 1e-5));
            if (i == 2) TASK_CHECK(identical_matrix(nodes[0].local, previous)); // 1.9 snaps to the same step as 1.2
            previous = nodes[0].local;
        }
        feedback = released(g, "snap", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed);
        TASK_CHECK(near_angle(feedback.rotation_radians, 2.0)); // the committed angle is unsnapped too
        const double snapped = std::round(feedback.rotation_radians / snap) * snap;
        TASK_CHECK(near_matrix(nodes[0].local, mul(rotation_about({ 0, 0, 0 }, { 0, 0, 1 }, snapped), world_of(original, 0)), 1e-5));
        return 0;
    }

    int snapping_negative_and_boundary()
    {
        rig g;
        g.state.snap_rotation = 0.5f;
        std::vector<affine_node> nodes = { { 1, 0, translation_matrix(float3 { 1, 0, 0 }) } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };

        // Negative direction snaps to the nearest multiple
        TASK_CHECK(press_on(g, "negsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2).event == selection_event::preview);
        selection_feedback feedback = drag_to(g, "negsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, -0.6);
        TASK_CHECK(near_angle(feedback.rotation_radians, -0.6));
        TASK_CHECK(near_matrix(nodes[0].local, mul(rotation_about({ 0, 0, 0 }, { 0, 0, 1 }, -0.5), world_of(original, 0)), 1e-5));
        TASK_CHECK(released(g, "negsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION).event == selection_event::committed);

        // Around the half-step boundary both signs round away from zero; below it the originals come back
        nodes = original;
        TASK_CHECK(press_on(g, "negsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2).event == selection_event::preview);
        feedback = drag_to(g, "negsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, 0.251);
        TASK_CHECK(near_matrix(nodes[0].local, mul(rotation_about({ 0, 0, 0 }, { 0, 0, 1 }, 0.5), world_of(original, 0)), 1e-5));
        feedback = drag_to(g, "negsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, 0.249);
        TASK_CHECK(identical_matrix(nodes[0].local, original[0].local));
        feedback = drag_to(g, "negsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, -0.249);
        TASK_CHECK(identical_matrix(nodes[0].local, original[0].local));
        feedback = drag_to(g, "negsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, -0.251);
        TASK_CHECK(near_matrix(nodes[0].local, mul(rotation_about({ 0, 0, 0 }, { 0, 0, 1 }, -0.5), world_of(original, 0)), 1e-5));
        feedback = released(g, "negsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed && near_angle(feedback.rotation_radians, -0.251));
        return 0;
    }

    int snapping_accumulated_not_increments()
    {
        rig g;
        g.state.snap_rotation = 0.1f;
        const double snap = g.state.snap_rotation;
        std::vector<affine_node> nodes = { { 1, 0, translation_matrix(float3 { 1, 0, 0 }) } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };

        TASK_CHECK(press_on(g, "accsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2).event == selection_event::preview);
        selection_feedback feedback;
        for (int i = 1; i <= 18; ++i)
        {
            const double theta = 0.05 * i;
            feedback = drag_to(g, "accsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, theta);
            TASK_CHECK(feedback.event == selection_event::preview);
            TASK_CHECK(near_angle(feedback.rotation_radians, theta));
            // Snapping applies to the accumulated angle, never to per-frame increments
            const double snapped = std::round(feedback.rotation_radians / snap) * snap;
            const double4x4 expected = snapped == 0.0 ? world_of(original, 0) : mul(rotation_about({ 0, 0, 0 }, { 0, 0, 1 }, snapped), world_of(original, 0));
            TASK_CHECK(near_matrix(nodes[0].local, expected, 1e-5));
        }
        feedback = released(g, "accsnap", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed && near_angle(feedback.rotation_radians, 0.9));
        return 0;
    }

    //////////////////////////////////
    //   Group: capture             //
    //////////////////////////////////

    int capture_press_release_commit()
    {
        rig g;
        std::vector<affine_node> nodes = { { 1, 0, translation_matrix(float3 { 0.5f, 0.2f, 0 }) } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };

        selection_feedback feedback = released(g, "press", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::idle && feedback.rotation_radians == 0.0);
        TASK_CHECK(g.drawn.vertices.size() == 3 * RING_VERTICES); // exactly one set of three rings
        TASK_CHECK(g.drawn.triangles.size() == 3 * RING_TRIANGLES);

        feedback = press_on(g, "press", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 0);
        TASK_CHECK(feedback.event == selection_event::preview && feedback.rotation_radians == 0.0);
        TASK_CHECK(identical_matrix(nodes[0].local, original[0].local)); // angle zero: untouched

        feedback = drag_to(g, "press", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 0, 0.8);
        TASK_CHECK(feedback.event == selection_event::preview && near_angle(feedback.rotation_radians, 0.8));
        TASK_CHECK(g.drawn.vertices.size() == 3 * RING_VERTICES);

        feedback = released(g, "press", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed && near_angle(feedback.rotation_radians, 0.8));
        const double4x4 expected = mul(rotation_about({ 0, 0, 0 }, { 1, 0, 0 }, feedback.rotation_radians), world_of(original, 0));
        TASK_CHECK(near_matrix(nodes[0].local, expected, 1e-5));
        const float4x4 committed = nodes[0].local;

        feedback = released(g, "press", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::idle && feedback.rotation_radians == 0.0);
        TASK_CHECK(identical_matrix(nodes[0].local, committed)); // the commit is kept
        return 0;
    }

    int capture_miss_and_invalid_press()
    {
        rig g;
        std::vector<affine_node> nodes = { { 1, 0, IDENTITY } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };

        // A press that misses every ring is idle
        g.state.ray_origin = { 8, 8, 5 };
        g.state.ray_direction = { 0, 0, -1 };
        selection_feedback feedback = held(g, "miss", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::idle && feedback.rotation_radians == 0.0);
        TASK_CHECK(g.drawn.vertices.size() == 3 * RING_VERTICES); // the rings still show
        // ...and no capture starts while the button stays down
        feedback = drag_to(g, "miss", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, 0.5);
        TASK_CHECK(feedback.event == selection_event::idle);
        TASK_CHECK(identical_matrix(nodes[0].local, original[0].local));
        released(g, "miss", nodes, selected, { 0, 0, 0 }, NO_ROTATION);

        // Non-finite and zero-direction rays simply miss as well
        g.state.ray_origin = { std::numeric_limits<float>::quiet_NaN(), 0, 5 };
        g.state.ray_direction = { 0, 0, -1 };
        TASK_CHECK(held(g, "miss", nodes, selected, { 0, 0, 0 }, NO_ROTATION).event == selection_event::idle);
        released(g, "miss", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        g.state.ray_origin = { 1.05f, 0, 5 };
        g.state.ray_direction = { 0, 0, 0 };
        TASK_CHECK(held(g, "miss", nodes, selected, { 0, 0, 0 }, NO_ROTATION).event == selection_event::idle);
        released(g, "miss", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(identical_matrix(nodes[0].local, original[0].local));

        // A clean press still captures afterwards
        feedback = press_on(g, "miss", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2);
        TASK_CHECK(feedback.event == selection_event::preview);
        feedback = released(g, "miss", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed);
        return 0;
    }

    int capture_axis_locked()
    {
        rig g;
        std::vector<affine_node> nodes = { { 1, 0, translation_matrix(float3 { 0, 1, 0 }) } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1 };

        TASK_CHECK(press_on(g, "lock", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 0).event == selection_event::preview);
        selection_feedback feedback = drag_to(g, "lock", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 0, 0.5);
        TASK_CHECK(near_angle(feedback.rotation_radians, 0.5));

        // The captured ring keeps its own color while the others stay highlighted
        int base = 0, highlight = 0;
        for (const geometry_vertex & v : g.drawn.vertices)
        {
            if (v.color == float4 { 1, 0.5f, 0.5f, 1 }) ++base;
            else if (v.color == float4 { 0, 1, 0, 1 } || v.color == float4 { 0, 0, 1, 1 }) ++highlight;
        }
        TASK_CHECK(base == RING_VERTICES && highlight == 2 * RING_VERTICES);

        // Hovering another ring mid-drag does not switch the axis: this ray pierces the Y ring tube,
        // yet the frozen X plane still drives the angle (its arm lands at ring-local 90 degrees,
        // PRESS + 45 degrees from the press arm)
        g.state.ray_origin = { 3, 0, 0.02f };
        g.state.ray_direction = { -1, 0, 0 };
        feedback = held(g, "lock", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::preview);
        TASK_CHECK(near_angle(feedback.rotation_radians, PI / 2 - PRESS));
        feedback = released(g, "lock", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed && near_angle(feedback.rotation_radians, PI / 2 - PRESS));
        const double4x4 expected = mul(rotation_about({ 0, 0, 0 }, { 1, 0, 0 }, feedback.rotation_radians), world_of(original, 0));
        TASK_CHECK(near_matrix(nodes[0].local, expected, 1e-5));
        return 0;
    }

    int capture_cancel_restore()
    {
        rig g;
        const float4x4 local1 = mul(translation_matrix(float3 { 1, 0, 0 }), rotation_matrix(rotation_quat(float3 { 0, 0, 1 }, 0.3f)));
        const float4x4 local2 = { { 1, 0.5f, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0.2f, 1, 0 }, { 0.5f, 1, 0, 1 } };
        std::vector<affine_node> nodes = { { 1, 0, local1 }, { 2, 1, local2 } };
        const std::vector<affine_node> original = nodes;
        const std::vector<uint32_t> selected = { 1, 2 };

        TASK_CHECK(press_on(g, "cancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2).event == selection_event::preview);
        selection_feedback feedback = drag_to(g, "cancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, 0.9);
        TASK_CHECK(feedback.event == selection_event::preview && near_angle(feedback.rotation_radians, 0.9));
        TASK_CHECK(!identical_matrix(nodes[0].local, original[0].local)); // the preview is live

        // Cancel while held: pressed-time locals come back, cancelled fires once with the accumulated angle
        feedback = held(g, "cancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, true);
        TASK_CHECK(feedback.event == selection_event::cancelled && near_angle(feedback.rotation_radians, 0.9));
        TASK_CHECK(identical_matrix(nodes[0].local, original[0].local));
        TASK_CHECK(identical_matrix(nodes[1].local, original[1].local));

        // Held frames afterwards are idle and unchanged; recapture needs a release first
        feedback = drag_to(g, "cancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, 0.3);
        TASK_CHECK(feedback.event == selection_event::idle && feedback.rotation_radians == 0.0);
        TASK_CHECK(identical_matrix(nodes[0].local, original[0].local));
        feedback = released(g, "cancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::idle);

        // A fresh gesture works after the release
        feedback = press_on(g, "cancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2);
        TASK_CHECK(feedback.event == selection_event::preview && feedback.rotation_radians == 0.0);
        feedback = drag_to(g, "cancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, 0.4);
        feedback = released(g, "cancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::committed && near_angle(feedback.rotation_radians, 0.4));
        const double4x4 D = rotation_about({ 0, 0, 0 }, { 0, 0, 1 }, feedback.rotation_radians);
        TASK_CHECK(near_matrix(nodes[0].local, mul(D, world_of(original, 0)), 1e-5));
        TASK_CHECK(identical_matrix(nodes[1].local, original[1].local)); // the child followed through its local
        TASK_CHECK(near_world(world_of(nodes, 1), mul(D, world_of(original, 1)), 1e-5));
        return 0;
    }

    int capture_cancel_while_idle()
    {
        rig g;
        std::vector<affine_node> nodes = { { 1, 0, IDENTITY } };
        const std::vector<uint32_t> selected = { 1 };

        // Cancel with no active gesture is simply idle (the rings still draw)
        selection_feedback feedback = g.frame("idlecancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, true);
        TASK_CHECK(feedback.event == selection_event::idle && feedback.rotation_radians == 0.0);
        TASK_CHECK(g.drawn.vertices.size() == 3 * RING_VERTICES);

        // A cancel frame does not capture even with the button pressed on a ring
        aim(g, 2, PRESS, { 0, 0, 0 }, NO_ROTATION, 1.f);
        feedback = held(g, "idlecancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, true);
        TASK_CHECK(feedback.event == selection_event::idle);
        feedback = drag_to(g, "idlecancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2, 0.5);
        TASK_CHECK(feedback.event == selection_event::idle); // still no capture without a new press
        TASK_CHECK(identical_matrix(nodes[0].local, IDENTITY));
        released(g, "idlecancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION);

        feedback = press_on(g, "idlecancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION, 2);
        TASK_CHECK(feedback.event == selection_event::preview);
        TASK_CHECK(released(g, "idlecancel", nodes, selected, { 0, 0, 0 }, NO_ROTATION).event == selection_event::committed);
        return 0;
    }

    int capture_empty_selection()
    {
        rig g;
        std::vector<affine_node> nodes = { { 1, 0, IDENTITY } };
        const std::vector<uint32_t> empty;
        selection_feedback feedback = released(g, "empty", nodes, empty, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::idle && feedback.rotation_radians == 0.0);
        TASK_CHECK(g.drawn.vertices.empty()); // no rings without a selection
        feedback = press_on(g, "empty", nodes, empty, { 0, 0, 0 }, NO_ROTATION, 2);
        TASK_CHECK(feedback.event == selection_event::idle); // and no capture
        TASK_CHECK(g.drawn.vertices.empty());
        std::vector<affine_node> no_nodes;
        feedback = released(g, "empty", no_nodes, empty, { 0, 0, 0 }, NO_ROTATION);
        TASK_CHECK(feedback.event == selection_event::idle);
        return 0;
    }

    int capture_invalid_inputs()
    {
        const float4x4 nan_matrix = { { 1, 0, 0, 0 }, { 0, 1, 0, std::numeric_limits<float>::quiet_NaN() }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
        const float4x4 bad_row = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 2 } };
        const float4x4 bad_projection = { { 1, 0, 0, 0.5f }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
        const float4x4 singular = scaling_matrix(float3 { 1, 0, 1 });
        const float4x4 reflection = scaling_matrix(float3 { -1, 1, 1 });
        const float3 good_pivot = { 0, 0, 0 };
        const float4 good_frame = { 0, 0, 0, 1 };

        struct scenario { std::vector<affine_node> nodes; std::vector<uint32_t> selected; float3 pivot; float4 frame; float snap; };
        const std::vector<scenario> scenarios = {
            { { { 1, 0, IDENTITY }, { 1, 0, IDENTITY } }, { 1 }, good_pivot, good_frame, 0 },     // duplicate ids
            { { { 0, 0, IDENTITY } }, { 0 }, good_pivot, good_frame, 0 },                         // zero id
            { { { 1, 9, IDENTITY } }, { 1 }, good_pivot, good_frame, 0 },                         // missing parent
            { { { 1, 2, IDENTITY }, { 2, 1, IDENTITY } }, { 1 }, good_pivot, good_frame, 0 },     // cycle
            { { { 1, 0, IDENTITY } }, { 1, 1 }, good_pivot, good_frame, 0 },                      // duplicate selection
            { { { 1, 0, IDENTITY } }, { 2 }, good_pivot, good_frame, 0 },                         // unknown selection
            { { { 1, 0, nan_matrix } }, { 1 }, good_pivot, good_frame, 0 },                       // nonfinite local
            { { { 1, 0, bad_row } }, { 1 }, good_pivot, good_frame, 0 },                          // non-affine last row
            { { { 1, 0, bad_projection } }, { 1 }, good_pivot, good_frame, 0 },                   // non-affine projection
            { { { 1, 0, singular } }, { 1 }, good_pivot, good_frame, 0 },                         // singular local
            { { { 1, 0, IDENTITY } }, { 1 }, good_pivot, { 0, 0, 0, 2 }, 0 },                     // non-unit frame
            { { { 1, 0, IDENTITY } }, { 1 }, good_pivot, { 0, 0, 0, 0 }, 0 },                     // zero frame
            { { { 1, 0, IDENTITY } }, { 1 }, { std::numeric_limits<float>::quiet_NaN(), 0, 0 }, good_frame, 0 }, // nonfinite pivot
            { { { 1, 0, IDENTITY } }, { 1 }, good_pivot, good_frame, -0.5f },                     // negative snap
            { { { 1, 0, IDENTITY } }, { 1 }, good_pivot, good_frame, std::numeric_limits<float>::quiet_NaN() },   // NaN snap
        };
        for (size_t i = 0; i < scenarios.size(); ++i)
        {
            rig g;
            g.state.snap_rotation = scenarios[i].snap;
            std::vector<affine_node> nodes = scenarios[i].nodes;
            const std::vector<affine_node> before = nodes;
            const selection_feedback feedback = released(g, "invalid", nodes, scenarios[i].selected, scenarios[i].pivot, scenarios[i].frame);
            TASK_CHECK(feedback.event == selection_event::invalid && feedback.rotation_radians == 0.0);
            TASK_CHECK(g.drawn.vertices.empty()); // no rings for invalid requests
            bool unchanged = nodes.size() == before.size();
            for (size_t n = 0; n < nodes.size() && unchanged; ++n) unchanged = identical_matrix(nodes[n].local, before[n].local);
            TASK_CHECK(unchanged); // invalid requests leave the nodes untouched
        }

        // Invalid input is rejected on a press frame too
        {
            rig g;
            std::vector<affine_node> nodes = { { 1, 0, singular } };
            TASK_CHECK(press_on(g, "invalid", nodes, { 1 }, good_pivot, good_frame, 2).event == selection_event::invalid);
            TASK_CHECK(g.drawn.vertices.empty());
        }

        // A reflection is well-formed input, not an error
        {
            rig g;
            std::vector<affine_node> nodes = { { 1, 0, reflection } };
            TASK_CHECK(released(g, "valid", nodes, { 1 }, good_pivot, good_frame).event == selection_event::idle);
            TASK_CHECK(g.drawn.vertices.size() == 3 * RING_VERTICES);
        }
        return 0;
    }

    int capture_ring_geometry()
    {
        const float4 highlight[3] = { { 1, 0, 0, 1 }, { 0, 1, 0, 1 }, { 0, 0, 1, 1 } };
        const float eps[3] = { 0.003f, -0.003f, 0.0f }; // per-ring offsets baked into the shared meshes
        const std::vector<uint32_t> selected = { 1 };

        // Expected ring-centroid offset in ring-local space: the lathe duplicates its seam vertex
        // (angle tau/8), biasing the centroid by mean-radius/33 along the seam, plus the eps shift
        const auto centroid_offset = [](int axis, float eps_value, float draw_scale)
        {
            float3 normal, arm1, arm2;
            ring_axes(axis, normal, arm1, arm2);
            return ((arm1 + arm2) * (float)(1.05 * std::cos(PI / 4) / 33.0) + float3 { eps_value, eps_value, eps_value }) * draw_scale;
        };

        // World-sized rings at nonzero pivots, with an identity and a rotated ring frame
        const float4 frames[2] = { NO_ROTATION, rotation_quat(normalize(float3 { 1, 2, 3 }), 0.9f) };
        const float3 pivots[2] = { { 1, 2, 3 }, { -1, 0.5f, 2 } };
        for (int part = 0; part < 2; ++part)
        {
            rig g;
            std::vector<affine_node> nodes = { { 1, 0, IDENTITY } };
            const float4 frame = normalize(frames[part]);
            const float3 pivot = pivots[part];
            TASK_CHECK(released(g, "rings", nodes, selected, pivot, frame).event == selection_event::idle);
            TASK_CHECK(g.drawn.vertices.size() == 3 * RING_VERTICES);
            for (int axis = 0; axis < 3; ++axis)
            {
                const float3 axis_world = ring_world_axis(frame, axis);
                double3 centroid { 0, 0, 0 };
                int count = 0;
                bool shape_ok = true;
                for (const geometry_vertex & v : g.drawn.vertices)
                {
                    if (!(v.color == highlight[axis])) continue;
                    ++count;
                    centroid += double3(v.position);
                    const float3 rel = v.position - pivot;
                    const float axial = dot(rel, axis_world);
                    const float radius = length(rel - axis_world * axial);
                    if (std::abs(axial) > 0.031f || radius < 0.99f || radius > 1.11f) shape_ok = false;
                }
                centroid = centroid / (double)count;
                const float3 expected = pivot + qrot(frame, centroid_offset(axis, eps[axis], 1.f));
                TASK_CHECK(count == RING_VERTICES && shape_ok);
                TASK_CHECK(length(float3(centroid) - expected) < 1e-4f);
            }
        }

        // Screenspace scaling keeps the draw and hit geometry in agreement
        {
            rig g;
            std::vector<affine_node> nodes = { { 1, 0, IDENTITY } };
            const float3 pivot = { 0, 0, 0 };
            const float target_scale = 2.f;
            g.state.screenspace_scale = target_scale * g.state.viewport_size.y / (std::tan(g.state.cam.yfov) * length(pivot - g.state.cam.position));
            TASK_CHECK(released(g, "rings", nodes, selected, pivot, NO_ROTATION).event == selection_event::idle);
            for (int axis = 0; axis < 3; ++axis)
            {
                const float3 axis_world = ring_world_axis(NO_ROTATION, axis);
                double3 centroid { 0, 0, 0 };
                int count = 0;
                bool shape_ok = true;
                for (const geometry_vertex & v : g.drawn.vertices)
                {
                    if (!(v.color == highlight[axis])) continue;
                    ++count;
                    centroid += double3(v.position);
                    const float3 rel = v.position - pivot;
                    const float axial = dot(rel, axis_world);
                    const float radius = length(rel - axis_world * axial);
                    if (std::abs(axial) > 0.031f * target_scale || radius < 0.99f * target_scale || radius > 1.11f * target_scale) shape_ok = false;
                }
                centroid = centroid / (double)count;
                const float3 expected = pivot + qrot(NO_ROTATION, centroid_offset(axis, eps[axis], target_scale));
                TASK_CHECK(count == RING_VERTICES && shape_ok);
                TASK_CHECK(length(float3(centroid) - expected) < 1e-3f);
            }
            // A press aimed with the same scale still captures the ring
            TASK_CHECK(press_on(g, "rings", nodes, selected, pivot, NO_ROTATION, 2, target_scale).event == selection_event::preview);
            TASK_CHECK(released(g, "rings", nodes, selected, pivot, NO_ROTATION).event == selection_event::committed);
        }
        return 0;
    }
}

const task_case task_cases[] = {
    { "affine", "hierarchy_once", affine_hierarchy_once },
    { "affine", "shear_reflection", affine_shear_reflection },
    { "affine", "unselected_subtree", affine_unselected_subtree },
    { "affine", "order_independence", affine_order_independence },
    { "winding", "positive_turns", winding_positive_turns },
    { "winding", "negative_turns", winding_negative_turns },
    { "winding", "cross_pi", winding_cross_pi },
    { "winding", "invalid_ray_resume", winding_invalid_ray_resume },
    { "winding", "fresh_preview", winding_fresh_preview },
    { "snapping", "cumulative", snapping_cumulative },
    { "snapping", "negative_and_boundary", snapping_negative_and_boundary },
    { "snapping", "accumulated_not_increments", snapping_accumulated_not_increments },
    { "capture", "press_release_commit", capture_press_release_commit },
    { "capture", "miss_and_invalid_press", capture_miss_and_invalid_press },
    { "capture", "axis_locked", capture_axis_locked },
    { "capture", "cancel_restore", capture_cancel_restore },
    { "capture", "cancel_while_idle", capture_cancel_while_idle },
    { "capture", "empty_selection", capture_empty_selection },
    { "capture", "invalid_inputs", capture_invalid_inputs },
    { "capture", "ring_geometry", capture_ring_geometry },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
